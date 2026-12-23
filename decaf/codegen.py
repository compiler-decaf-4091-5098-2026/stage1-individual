"""Code generation: AST -> low-level IR (CFG) -> x86-64 assembly.

Naive stack discipline (permitted by the stage rules): every expression is
evaluated into %rax, intermediate values go through push/pop, all local
variables live in stack slots, globals and arrays in .bss, string literals
in .rodata. No register allocation.

Inside the IR, variable references stay symbolic — ('var', name) — and are
lowered to concrete stack slots / .bss labels only when printing the
assembly. Optimization passes (decaf/opt.py) therefore see plain variable
names and can reason about defs and uses.

Runtime layout:
  - all program symbols are prefixed dc_ / decaf_ so they cannot collide
    with libc (a Decaf field named printf, a method named main, ...);
  - the emitted C entry point main() just calls decaf_main;
  - every value occupies 8 bytes (int, long, bool, pointers);
  - the frame size is a multiple of 16 and outgoing stack args are padded
    so %rsp is 16-byte aligned at every call; %rax is zeroed before every
    call (imports are varargs like printf);
  - a method that returns a value gets a fall-off check at the end of its
    body: a message is printed and the process exits with code 1 — the one
    run-time check required by the spec.
"""

from . import ast_nodes as A
from .lir import Function, compute_succs, dump as cfg_dump

_ARG_REGS = ('%rdi', '%rsi', '%rdx', '%rcx', '%r8', '%r9')
_CC = {'==': 'e', '!=': 'ne', '<': 'l', '<=': 'le', '>': 'g', '>=': 'ge'}
_CC_INV = {'==': 'ne', '!=': 'e', '<': 'ge', '<=': 'g', '>': 'le', '>=': 'l'}
_ARITH = {'+': 'addq', '-': 'subq', '*': 'imulq'}
_ESCAPES = {'n': '\n', 't': '\t', 'r': '\r', 'f': '\f'}


def _lit_val(text):
    body = text[:-1] if text.endswith('L') else text
    try:
        return int(body, 16) if body[:2].lower() == '0x' else int(body, 10)
    except ValueError:
        return int(body, 10)


def _unescape(text):
    """'a\\nb' (verbatim, with quotes) -> real characters between quotes."""
    out, i = [], 1
    while i < len(text) - 1:
        c = text[i]
        if c == '\\' and i + 1 < len(text) - 1:
            nxt = text[i + 1]
            out.append(_ESCAPES.get(nxt, nxt))
            i += 2
        else:
            out.append(c)
            i += 1
    return ''.join(out)


def var(name):
    return ('var', name)


class Codegen:
    def __init__(self, program, opts=()):
        self.prog = program
        self.opts = list(opts)
        self.three = 'regalloc' in self.opts   # three-address IR mode
        self.funcs = []
        self.globals = {}         # name -> element count (scalar = 1)
        self.strings = {}         # gas label -> escaped payload
        self.imports = {i.name for i in program.imports}
        self.f = None             # current Function
        self.b = None             # current Block
        self.nlabel = 0
        self.nvreg = 0            # virtual register counter
        self.loop = None          # {'break': lbl, 'cont': lbl}

    def _vreg(self):
        self.nvreg += 1
        return ('reg', self.nvreg)

    # --- driver ---

    def generate(self):
        for field in self.prog.fields:
            for e in field.entries:
                self.globals[e.name] = _lit_val(e.size) if e.size else 1
        for m in self.prog.methods:
            self._gen_method(m)
        if self.opts:
            from . import opt
            for f in self.funcs:
                opt.run_passes(f, self.opts)
                compute_succs(f)
        return self

    def cfg(self):
        return cfg_dump(self.funcs)

    # --- method scaffolding ---

    def _gen_method(self, m):
        self.f = Function('decaf_' + m.name, is_main=m.name == 'main')
        self.f.globals = frozenset(self.globals)
        self.funcs.append(self.f)
        self.b = self.f.block(self.f.name + '_entry')
        self.epil = self._label('epil')
        self.local_arrays = {}    # name -> element count
        self.f.arrays = ()        # allocator must not grab these
        self.slots = {}           # name -> rbp offset (resolved at print)
        frame = 0
        for i, p in enumerate(m.params):
            if i < 6:
                if not self.three:    # three-address mode: params live in
                    frame += 8        # registers, the allocator decides
                    self.slots[p.name] = -frame
            else:
                # stack params pushed by the caller: 16(%rbp), 24(%rbp)...
                self.slots[p.name] = 16 + 8 * (i - 6)
        arr_bytes = 0

        def collect_fields(block):
            nonlocal frame, arr_bytes
            for field in block.fields:
                for e in field.entries:
                    count = _lit_val(e.size) if e.size else 1
                    if e.size:
                        arr_bytes += 8 * count
                        self.local_arrays[e.name] = count
                        self.slots[e.name] = f'ARR:{arr_bytes}'
                    elif not self.three:
                        frame += 8
                        self.slots[e.name] = -frame
            for st in block.stmts:      # locals declared in nested blocks
                subs = []
                if isinstance(st, A.IfStmt):
                    subs = [st.then_block] + \
                        ([st.else_block] if st.else_block else [])
                elif isinstance(st, (A.WhileStmt, A.ForStmt)):
                    subs = [st.body]
                for sub in subs:
                    if sub is not None:
                        collect_fields(sub)

        collect_fields(m.block)
        arr_base = (frame + arr_bytes + 15) // 16 * 16
        self.frame = arr_base

        b = self.b
        b.add(('pushq', '%rbp'))
        b.add(('movq', '%rsp', '%rbp'))
        if self.three:
            b.add(('subq', 'FRAME', '%rsp'))   # patched by the allocator
        elif arr_base:
            b.add(('subq', f'${arr_base}', '%rsp'))
        for i, p in enumerate(m.params[:6]):
            b.add(('movq', _ARG_REGS[i], var(p.name)))
        self._fix_local_arrays(frame)
        self.f.arrays = frozenset(self.local_arrays)
        self.f.slots = self.slots    # printing needs the right method's slots
        self._stmts(m.block.stmts)
        if m.return_type != 'void':
            # run-time check: control must not fall off a value-returning
            # method (spec section 6). When the body already ends with a
            # terminator, falling off is impossible and no check is needed.
            last = self.b.instrs[-1] if self.b.instrs else None
            if last is None or last[0] not in ('jmp', 'retq'):
                chk = self._label('retchk')
                self.b.add(('jmp', chk))
                b = self.f.block(chk)
                b.add(('leaq', '_fall_off(%rip)', '%rdi'))
                b.add(('xorq', '%rax', '%rax'))
                b.add(('callq', 'printf'))
                b.add(('movq', '$1', '%rdi'))
                b.add(('callq', 'exit'))
        b = self.f.block(self.epil)
        b.add(('movq', '%rbp', '%rsp'))
        b.add(('popq', '%rbp'))
        b.add(('retq',))
        compute_succs(self.f)

    def _fix_local_arrays(self, frame):
        # array i (cumulative bytes cum_i) sits directly below the scalars
        # and below earlier arrays: base at -(frame + cum_i)
        for name, slot in self.slots.items():
            if isinstance(slot, str) and slot.startswith('ARR:'):
                self.slots[name] = -(frame + int(slot[4:]))

    # --- statements ---

    def _stmts(self, stmts):
        for s in stmts:
            self._stmt(s)

    def _stmt(self, s):
        if isinstance(s, A.AssignStmt):
            self._assign(s)
        elif isinstance(s, A.CallStmt):
            if self.three:
                self._call3(s.call, None)
            else:
                self._call(s.call)
        elif isinstance(s, A.IfStmt):
            self._if(s)
        elif isinstance(s, A.WhileStmt):
            self._while(s)
        elif isinstance(s, A.ForStmt):
            self._for(s)
        elif isinstance(s, A.ReturnStmt):
            if s.value is not None:
                if self.three:
                    # a fresh vreg, not fixed %rax: the allocator must be
                    # free to keep subexpressions anywhere
                    t = self._vreg()
                    self._expr3(s.value, t)
                    self.b.add(('movq', t, '%rax'))
                else:
                    self._expr(s.value)
            self.b.add(('jmp', self.epil))
        elif isinstance(s, (A.BreakStmt, A.ContinueStmt)):
            kind = 'break' if isinstance(s, A.BreakStmt) else 'cont'
            self.b.add(('jmp', self.loop[kind]))
        else:
            raise ValueError(f'unhandled statement {s!r}')

    def _assign(self, s):
        if self.three:
            return self._assign3(s)
        loc = s.location
        if (s.op == '=' and isinstance(loc, A.VarLocation)
                and isinstance(s.value, A.LocationExpr)
                and isinstance(s.value.location, A.VarLocation)):
            # plain copy x = y: one instruction, visible to copy propagation
            self.b.add(('movq', var(s.value.location.name), var(loc.name)))
            return
        if s.op in ('++', '--'):
            self._load_loc(loc)
            self.b.add(('addq', '$1' if s.op == '++' else '$-1', '%rax'))
            self._store_loc(loc)
            return
        if s.op == '=':
            self._expr(s.value)
        else:
            self._load_loc(loc)
            self.b.add(('pushq', '%rax'))
            self._expr(s.value)
            self.b.add(('movq', '%rax', '%rcx'))
            self.b.add(('popq', '%rax'))
            self._arith_apply(s.op[:-1])    # '+=' -> '+', ...
        self._store_loc(loc)

    def _load_loc(self, loc):
        if isinstance(loc, A.VarLocation):
            if loc.name not in self.slots and \
                    self.globals.get(loc.name, 1) != 1:
                raise ValueError(f'array {loc.name!r} needs an index')
            self.b.add(('movq', var(loc.name), '%rax'))
        else:
            self._array_addr(loc.name, loc.index)
            self.b.add(('movq', '(%rax)', '%rax'))

    def _store_loc(self, loc):
        if isinstance(loc, A.VarLocation):
            self.b.add(('movq', '%rax', var(loc.name)))
        else:
            self.b.add(('pushq', '%rax'))
            self._array_addr(loc.name, loc.index)
            self.b.add(('popq', '%rcx'))
            self.b.add(('movq', '%rcx', '(%rax)'))

    def _array_addr(self, name, index):
        self._expr(index)                        # %rax = index
        self.b.add(('pushq', '%rax'))
        self.b.add(('leaq', var(name), '%rax'))
        self.b.add(('popq', '%rcx'))
        self.b.add(('leaq', '(%rax,%rcx,8)', '%rax'))

    def _if(self, s):
        else_l, end_l = self._label('else'), self._label('endif')
        self._cond_jump(s.cond, else_l)
        # the conditional jump must stay the last instruction of its block,
        # otherwise the CFG loses the fallthrough edge
        self.b = self.f.block(self._label('then'))
        self._stmts(s.then_block.stmts)
        self.b.add(('jmp', end_l))
        b = self.f.block(else_l)
        if s.else_block is not None:
            self.b = b
            self._stmts(s.else_block.stmts)
            self.b.add(('jmp', end_l))
        self.b = self.f.block(end_l)

    def _while(self, s):
        top, done = self._label('wtop'), self._label('wdone')
        self.b.add(('jmp', top))
        self.b = self.f.block(top)
        self._cond_jump(s.cond, done)
        self.b = self.f.block(self._label('wbody'))
        saved, self.loop = self.loop, {'break': done, 'cont': top}
        self._stmts(s.body.stmts)
        self.loop = saved
        self.b.add(('jmp', top))
        self.b = self.f.block(done)

    def _for(self, s):
        top, cont, done = self._label('ftop'), self._label('fcont'), \
            self._label('fdone')
        if self.three:
            self._expr3(s.init, var(s.var))
        else:
            self._expr(s.init)
            self.b.add(('movq', '%rax', var(s.var)))
        self.b.add(('jmp', top))
        self.b = self.f.block(top)
        self._cond_jump(s.cond, done)
        self.b = self.f.block(self._label('fbody'))
        saved, self.loop = self.loop, {'break': done, 'cont': cont}
        self._stmts(s.body.stmts)
        self.loop = saved
        self.b = self.f.block(cont)
        self._assign(s.update)
        self.b.add(('jmp', top))
        self.b = self.f.block(done)

    # --- conditions ---

    def _cond_jump(self, cond, false_target):
        """Jump to false_target when cond is false; fall through on true."""
        if self.three:
            return self._cond3(cond, false_target)
        if isinstance(cond, A.BinaryExpr) and cond.op in _CC:
            self._expr_cmp(cond)
            self.b.add(('j' + _CC_INV[cond.op], false_target))
        else:
            self._expr(cond)
            self.b.add(('cmpq', '$0', '%rax'))
            self.b.add(('je', false_target))

    # --- expressions ---

    def _expr(self, e):
        if isinstance(e, (A.IntLiteral, A.LongLiteral)):
            self._load_imm(_lit_val(e.text))
        elif isinstance(e, A.CharLiteral):
            self._load_imm(ord(_unescape(e.text)))
        elif isinstance(e, A.BoolLiteral):
            self._load_imm(1 if e.value == 'true' else 0)
        elif isinstance(e, A.StringLiteral):
            lbl = self._string(e)
            self.b.add(('leaq', f'{lbl}(%rip)', '%rax'))
        elif isinstance(e, A.LocationExpr):
            self._load_loc(e.location)
        elif isinstance(e, A.CallExpr):
            self._call(e)
        elif isinstance(e, A.LenExpr):
            count = self.local_arrays.get(e.name) or self.globals[e.name]
            self._load_imm(count)
        elif isinstance(e, A.CastExpr):
            self._expr(e.operand)    # int <-> long: both 8 bytes, no-op
        elif isinstance(e, A.UnaryMinus):
            operand = e.operand
            if isinstance(operand, (A.IntLiteral, A.LongLiteral)):
                self._load_imm(-_lit_val(operand.text))
            else:
                self._expr(operand)
                self.b.add(('negq', '%rax'))
        elif isinstance(e, A.NotExpr):
            self._expr(e.operand)
            self.b.add(('xorq', '$1', '%rax'))
        elif isinstance(e, A.BinaryExpr):
            self._binop(e)
        else:
            raise ValueError(f'unhandled expression {e!r}')

    def _load_imm(self, v):
        op = 'movabsq' if not -(2 ** 31) <= v < 2 ** 31 else 'movq'
        self.b.add((op, f'${v}', '%rax'))

    def _binop(self, e):
        if e.op in _CC:
            self._expr_cmp(e)
            return
        if e.op in ('&&', '||'):
            self._short_circuit(e)
            return
        self._expr(e.left)
        self.b.add(('pushq', '%rax'))
        self._expr(e.right)
        self.b.add(('movq', '%rax', '%rcx'))
        self.b.add(('popq', '%rax'))
        self._arith_apply(e.op)

    def _arith_apply(self, op):
        """%rax = left, %rcx = right -> %rax = left op right."""
        if op in ('/', '%'):
            self.b.add(('cqto',))
            self.b.add(('idivq', '%rcx'))
            if op == '%':
                self.b.add(('movq', '%rdx', '%rax'))
        else:
            self.b.add((_ARITH[op], '%rcx', '%rax'))

    def _expr_cmp(self, e):
        self._expr(e.left)
        self.b.add(('pushq', '%rax'))
        self._expr(e.right)
        self.b.add(('movq', '%rax', '%rcx'))
        self.b.add(('popq', '%rax'))
        self.b.add(('cmpq', '%rcx', '%rax'))
        self.b.add(('set' + _CC[e.op], '%al'))
        self.b.add(('movzbq', '%al', '%rax'))

    def _short_circuit(self, e):
        # a 0/1 result is already in %rax: when the left operand decides the
        # answer, jump past the right operand and keep %rax as it is
        self._expr(e.left)
        self.b.add(('cmpq', '$0', '%rax'))
        rhs, done = self._label('scrhs'), self._label('scdone')
        self.b.add(('je' if e.op == '&&' else 'jne', done))
        self.b = self.f.block(rhs)
        self._expr(e.right)
        self.b.add(('jmp', done))
        self.b = self.f.block(done)

    def _call(self, call):
        n = len(call.args)
        reg_n = min(n, 6)
        stack_args = n - reg_n
        # stack args (right to left, so arg #7 ends up lowest)
        for arg in reversed(call.args[reg_n:]):
            self._expr(arg)
            self.b.add(('pushq', '%rax'))
        # register args left to right, results on the stack, then pop
        for arg in call.args[:reg_n]:
            self._expr(arg)
            self.b.add(('pushq', '%rax'))
        for i in range(reg_n - 1, -1, -1):
            self.b.add(('popq', _ARG_REGS[i]))
        pad = 8 if stack_args % 2 == 1 else 0
        if pad:
            self.b.add(('subq', '$8', '%rsp'))   # keep %rsp 16-byte aligned
        self.b.add(('xorq', '%rax', '%rax'))     # varargs: no float args
        target = call.name if call.name in self.imports \
            else 'decaf_' + call.name
        self.b.add(('callq', target))
        if stack_args + pad > 0:
            self.b.add(('addq', f'${8 * stack_args + pad}', '%rsp'))

    # --- three-address mode (values in virtual registers) ---

    def _imm_to(self, v, dst):
        op = 'movq' if -(2 ** 31) <= v < 2 ** 31 else 'movabsq'
        self.b.add((op, f'${v}', dst))

    def _expr3(self, e, dst):
        if isinstance(e, (A.IntLiteral, A.LongLiteral)):
            self._imm_to(_lit_val(e.text), dst)
        elif isinstance(e, A.CharLiteral):
            self._imm_to(ord(_unescape(e.text)), dst)
        elif isinstance(e, A.BoolLiteral):
            self._imm_to(1 if e.value == 'true' else 0, dst)
        elif isinstance(e, A.StringLiteral):
            self.b.add(('leaq', f'{self._string(e)}(%rip)', dst))
        elif isinstance(e, A.LocationExpr):
            self._load_loc3(e.location, dst)
        elif isinstance(e, A.CallExpr):
            self._call3(e, dst)
        elif isinstance(e, A.LenExpr):
            self._imm_to(self.local_arrays.get(e.name) or self.globals[e.name], dst)
        elif isinstance(e, A.CastExpr):
            self._expr3(e.operand, dst)
        elif isinstance(e, A.UnaryMinus):
            if isinstance(e.operand, (A.IntLiteral, A.LongLiteral)):
                self._imm_to(-_lit_val(e.operand.text), dst)
            else:
                self._expr3(e.operand, dst)
                self.b.add(('negq', dst))
        elif isinstance(e, A.NotExpr):
            self._expr3(e.operand, dst)
            self.b.add(('xorq', '$1', dst))
        elif isinstance(e, A.BinaryExpr):
            self._binop3(e, dst)
        else:
            raise ValueError(f'unhandled expression {e!r}')

    def _binop3(self, e, dst):
        if e.op in _CC:
            t = self._vreg()
            self._expr3(e.left, dst)
            self._expr3(e.right, t)
            self.b.add(('cmpq', t, dst))
            # %r11 is the reserved spill scratch and is never allocated,
            # so setcc cannot clobber a value that lives in dst
            self.b.add(('set' + _CC[e.op], '%r11b'))
            self.b.add(('movzbq', '%r11b', dst))
            return
        if e.op in ('&&', '||'):
            return self._sc3(e, dst)
        self._expr3(e.left, dst)
        t = self._vreg()
        self._expr3(e.right, t)
        if e.op in ('/', '%'):
            self.b.add(('movq', dst, '%rax'))
            self.b.add(('cqto',))
            self.b.add(('movq', t, '%rcx'))
            self.b.add(('idivq', '%rcx'))
            self.b.add(('movq', '%rax' if e.op == '/' else '%rdx', dst))
        else:
            self.b.add((_ARITH[e.op], t, dst))

    def _sc3(self, e, dst):
        self._expr3(e.left, dst)
        self.b.add(('cmpq', '$0', dst))
        rhs, done = self._label('scrhs'), self._label('scdone')
        self.b.add(('je' if e.op == '&&' else 'jne', done))
        self.b = self.f.block(rhs)
        self._expr3(e.right, dst)
        self.b.add(('jmp', done))
        self.b = self.f.block(done)

    def _cond3(self, cond, false_target):
        t = self._vreg()
        self._expr3(cond, t)
        if isinstance(cond, A.BinaryExpr) and cond.op in _CC:
            self.b.add(('j' + _CC_INV[cond.op], false_target))
        else:
            self.b.add(('cmpq', '$0', t))
            self.b.add(('je', false_target))

    def _load_loc3(self, loc, dst):
        if isinstance(loc, A.VarLocation):
            if loc.name not in self.slots and \
                    self.globals.get(loc.name, 1) != 1:
                raise ValueError(f'array {loc.name!r} needs an index')
            self.b.add(('movq', var(loc.name), dst))
        else:
            t = self._vreg()
            self._array_addr3(loc.name, loc.index, t)
            self.b.add(('movq', ('mem', t), dst))

    def _array_addr3(self, name, index, dst):
        t = self._vreg()
        self._expr3(index, t)
        self.b.add(('leaq', var(name), dst))
        self.b.add(('leaq', ('mem2', dst, t), dst))

    def _store_loc3(self, loc, val):
        if isinstance(loc, A.VarLocation):
            self.b.add(('movq', val, var(loc.name)))
        else:
            t = self._vreg()
            self._array_addr3(loc.name, loc.index, t)
            self.b.add(('movq', val, ('mem', t)))

    def _assign3(self, s):
        loc = s.location
        if (s.op == '=' and isinstance(loc, A.VarLocation)
                and isinstance(s.value, A.LocationExpr)
                and isinstance(s.value.location, A.VarLocation)):
            self.b.add(('movq', var(s.value.location.name), var(loc.name)))
            return
        if s.op in ('++', '--'):
            t = self._vreg()
            self._load_loc3(loc, t)
            self.b.add(('addq', '$1' if s.op == '++' else '$-1', t))
            self._store_loc3(loc, t)
            return
        # a global target gets a fresh temporary: calls inside the value
        # may reassign the global, and two-operand ops read their dst
        gtarget = isinstance(loc, A.VarLocation) and \
            loc.name in self.globals
        dst = self._vreg() if gtarget or not isinstance(loc, A.VarLocation) \
            else var(loc.name)
        if s.op == '=':
            self._expr3(s.value, dst)
            self._store_loc3(loc, dst)
        else:
            t2 = self._vreg()
            self._load_loc3(loc, t2)
            t1 = self._vreg()
            self._expr3(s.value, t1)
            op = s.op[:-1]
            if op in ('/', '%'):
                self.b.add(('movq', t2, '%rax'))
                self.b.add(('cqto',))
                self.b.add(('movq', t1, '%rcx'))
                self.b.add(('idivq', '%rcx'))
                self.b.add(('movq', '%rax' if op == '/' else '%rdx', t2))
            else:
                self.b.add((_ARITH[op], t1, t2))
            self._store_loc3(loc, t2)

    def _call3(self, call, dst):
        n = len(call.args)
        reg_n = min(n, 6)
        stack_args = n - reg_n
        tmps = []
        for arg in call.args:
            t = self._vreg()
            self._expr3(arg, t)
            tmps.append(t)
        for t in reversed(tmps[reg_n:]):
            self.b.add(('pushq', t))
        for i in range(reg_n):
            self.b.add(('movq', tmps[i], _ARG_REGS[i]))
        pad = 8 if stack_args % 2 == 1 else 0
        if pad:
            self.b.add(('subq', '$8', '%rsp'))
        self.b.add(('xorq', '%rax', '%rax'))
        target = call.name if call.name in self.imports \
            else 'decaf_' + call.name
        self.b.add(('callq', target))
        if stack_args + pad > 0:
            self.b.add(('addq', f'${8 * stack_args + pad}', '%rsp'))
        if dst is not None:
            self.b.add(('movq', '%rax', dst))

    # --- data and assembly output ---

    def _label(self, base):
        self.nlabel += 1
        return f'.L{base}{self.nlabel}'

    def _string(self, lit):
        # real characters -> gas escape sequences
        payload = _unescape(lit.text)
        payload = payload.replace('\\', '\\\\').replace('"', '\\"') \
            .replace('\n', '\\n').replace('\t', '\\t') \
            .replace('\r', '\\r').replace('\f', '\\f')
        lbl = f'.LC{len(self.strings)}'
        self.strings[lbl] = payload
        return lbl

    def _lower(self, o, slots):
        """('var', name) -> concrete stack slot or .bss label."""
        if isinstance(o, tuple) and o[0] == 'var':
            off = slots.get(o[1])
            if off is not None:
                return f'{off}(%rbp)'
            return f'dc_{o[1]}(%rip)'
        return o

    def asm(self):
        out = ['# generated by the Decaf compiler (stage 3/4)', '.text']
        for f in self.funcs:
            out.append(f'.globl {f.name}')
            out.append(f'{f.name}:')
            for b in f.blocks:
                out.append(f'{b.label}:')
                for ins in b.instrs:
                    out.append('    ' + _fmt(ins, lambda o: self._lower(o, f.slots)))
        if self.globals:
            out += ['.bss']
            for name, count in self.globals.items():
                out.append('    .align 8')
                out.append(f'dc_{name}:')
                out.append(f'    .zero {8 * count}')
        if self.strings:
            out += ['.section .rodata']
            for lbl, payload in self.strings.items():
                out.append(f'{lbl}:')
                out.append(f'    .string "{payload}"')
        out += ['.section .rodata',
                '_fall_off:',
                '    .string "runtime error: control reached the end of a '
                'value-returning method\\n"',
                '.text',
                '.globl main',
                'main:',
                '    call decaf_main',
                '    xorq %rax, %rax',
                '    ret',
                '.section .note.GNU-stack,"",@progbits']
        return '\n'.join(out) + '\n'


def _fmt(ins, lower):
    op, args = ins[0], ins[1:]
    if not args:
        return op
    return op + ' ' + ', '.join(lower(a) for a in args)


def generate_asm(program, opts=()):
    """Return the full assembly text for a semantically valid program."""
    return Codegen(program, opts).generate().asm()
