"""Data-flow optimizations over the low-level IR (stages 4 and 5).

const - constant propagation (forward, must): a variable is a known
constant at a point only if every path defines it with the same constant.
Exposed constants are folded by a small peephole (add/sub/mul, compare,
neg, not) and constant conditional branches turn into jmp. Division and
modulo are never folded: x/0 must keep its run-time behavior.
cp    - copy propagation (forward, must): x = y stays valid until x or y
is redefined; reads of x become reads of y.
dce   - dead store removal (backward liveness) + unreachable blocks.

Operands: '$imm' and '%reg' strings, ('var', name) for variables,
('reg', n) for virtual registers (stage 5 register allocator),
('mem', base[, index]) for memory through registers. Globals are opaque:
a call can redefine them, so they are never propagated, never generate
copies and are always "live".
"""

from .lir import compute_succs

_VAL_OPS = frozenset(('movq', 'movabsq', 'pushq', 'cmpq',
                      'addq', 'subq', 'imulq'))
_CC_FN = {
    'e': lambda a, b: a == b, 'ne': lambda a, b: a != b,
    'l': lambda a, b: a < b, 'le': lambda a, b: a <= b,
    'g': lambda a, b: a > b, 'ge': lambda a, b: a >= b,
}
_READ_POS = {'movq': (0,), 'movabsq': (0,), 'leaq': (0,), 'pushq': (0,),
             'cmpq': (0, 1), 'addq': (0, 1), 'subq': (0, 1),
             'imulq': (0, 1), 'xorq': (0, 1), 'negq': (0,), 'notq': (0,),
             'idivq': (0,), 'movzbq': (0,), 'popq': (0,)}
_WRITE_POS = {'movq': (1,), 'movabsq': (1,), 'leaq': (1,), 'addq': (1,),
              'subq': (1,), 'imulq': (1,), 'negq': (0,), 'notq': (0,),
              'movzbq': (1,)}


def parse_flags(spec):
    """'-O const,-cp' -> set of enabled pass names."""
    names = ('const', 'cp', 'dce', 'regalloc')
    sel = set()
    for part in spec.split(','):
        part = part.strip()
        if part == 'all':
            sel.update(names)
        elif part.startswith('-') and part[1:] in names:
            sel.discard(part[1:])
        elif part in names:
            sel.add(part)
        else:
            raise SystemExit(f'unknown optimization {part!r} (known: '
                             'const, cp, dce, regalloc, all, -name)')
    return sel


def _sym(o):
    return isinstance(o, tuple) and o[0] in ('var', 'reg')


def _alloc(o, glob):
    """Is the operand an allocatable symbolic location (not a global)?"""
    return o[0] == 'reg' or (o[0] == 'var' and o[1] not in glob)


def _reads(ins):
    args = ins[1:]
    out = set()
    for i in _READ_POS.get(ins[0], ()):
        if i >= len(args):
            continue
        o = args[i]
        if isinstance(o, tuple):
            if o[0] in ('var', 'reg'):
                out.add(o)
            elif o[0] in ('mem', 'mem2'):
                out.update(x for x in o[1:] if isinstance(x, tuple))
    return out


def _writes(ins):
    args = ins[1:]
    return {args[i] for i in _WRITE_POS.get(ins[0], ())
            if i < len(args) and _sym(args[i])}


def _imm(o):
    if isinstance(o, str) and o.startswith('$'):
        try:
            return int(o[1:])
        except ValueError:
            return None
    return None


def _load(v):
    op = 'movq' if -(2 ** 31) <= v < 2 ** 31 else 'movabsq'
    return (op, f'${v}', '%rax')


def _wrap64(v):
    return ((v + 2 ** 63) % 2 ** 64) - 2 ** 63


def _preds(f):
    preds = {}
    for b in f.blocks:
        for s in b.succs:
            preds.setdefault(s, []).append(b.label)
    return preds


# --- const ---

def _const_step(env, ins, glob):
    env = dict(env)
    src = ins[1] if len(ins) > 1 else None
    for w in _writes(ins):
        if w[0] == 'var' and w[1] in glob:
            continue
        if ins[0] in ('movq', 'movabsq') and src == '%rax':
            env[w] = env.get('%rax', 'NAC')
        else:
            v = _imm(src) if ins[0] in ('movq', 'movabsq') else None
            env[w] = v if v is not None else 'NAC'
    if ins[0] == 'callq':
        for g in glob:
            env[('var', g)] = 'NAC'
    if ins[0] in ('idivq', 'cqto'):
        # idivq rewrites %rax/%rdx, cqto rewrites %rdx: stale %rax
        # tracking must not survive the division idiom
        env['%rax'] = 'NAC'
    # %rax as a pseudo variable: the naive codegen moves every constant
    # through it, so tracking it lets stores and branches see the value
    if len(ins) > 1 and ins[-1] == '%rax' or ins[0] == 'callq':
        if ins[0] in ('movq', 'movabsq') and src is not None:
            if _imm(src) is not None:
                env['%rax'] = _imm(src)
            elif _sym(src):
                env['%rax'] = env.get(src, 'NAC')
            else:
                env['%rax'] = 'NAC'
        else:
            env['%rax'] = 'NAC'
    return env


def _const_meet(dicts):
    acc = dict(dicts[0])
    for d in dicts[1:]:
        for k in list(acc):
            if d.get(k, 'NAC') != acc[k]:
                acc[k] = 'NAC'
    return acc


def _match(code, i):
    """Peephole pattern at i -> (replacement list or None, length) or None.

    A constant branch keeps its movq: %rax can carry a value through the
    branch (short-circuit && / || keep the result there).
    """
    c, n = code, len(code)

    def const(k):
        if i + k < n and c[i + k][0] in ('movq', 'movabsq') \
                and c[i + k][2] == '%rax' and _imm(c[i + k][1]) is not None:
            return _imm(c[i + k][1])
        return None

    a = const(0)
    if a is None:
        return None
    if i + 5 < n and c[i + 1] == ('pushq', '%rax') \
            and c[i + 3] == ('movq', '%rax', '%rcx') \
            and c[i + 4] == ('popq', '%rax') and const(2) is not None:
        b = const(2)
        op = c[i + 5]
        arith = {'addq': a + b, 'subq': a - b, 'imulq': a * b}
        if op in (('addq', '%rcx', '%rax'), ('subq', '%rcx', '%rax'),
                  ('imulq', '%rcx', '%rax')):
            return ([_load(_wrap64(arith[op[0]]))], 6)
        if op == ('cmpq', '%rcx', '%rax') and i + 7 < n \
                and c[i + 6][0].startswith('set') \
                and c[i + 7] == ('movzbq', '%al', '%rax'):
            fn = _CC_FN.get(c[i + 6][0][3:])
            if fn is not None:
                r = fn(a, b)
                return ([('movq', '$1' if r else '$0', '%rax')], 8)
    if i + 1 < n and c[i + 1] == ('negq', '%rax'):
        return ([_load(_wrap64(-a))], 2)
    if i + 1 < n and c[i + 1] == ('xorq', '$1', '%rax') and a in (0, 1):
        return ([_load(1 - a)], 2)
    if i + 2 < n and c[i + 1] == ('cmpq', '$0', '%rax') \
            and c[i + 2][0] in ('je', 'jne'):
        taken = (a == 0) if c[i + 2][0] == 'je' else (a != 0)
        mov = ('movq', f'${a}', '%rax')
        if taken:
            return ([mov, ('jmp', c[i + 2][1])], 3)
        return ([mov], 3)
    return None


def _fold(code):
    changed = False
    i = 0
    while i < len(code):
        hit = _match(code, i)
        if hit is None:
            i += 1
            continue
        repl, n = hit
        code[i:i + n] = repl or []
        changed = True
        i = 0
    return changed


def const_prop(f):
    compute_succs(f)
    glob = getattr(f, 'globals', ())
    preds = _preds(f)
    entry = f.blocks[0].label
    ins = {b.label: {} for b in f.blocks}
    outs = {b.label: {} for b in f.blocks}
    changed = True
    while changed:
        changed = False
        for b in f.blocks:
            ps = preds.get(b.label)
            new_in = {} if b.label == entry or not ps \
                else _const_meet([outs[p] for p in ps])
            new_out = new_in
            for i in b.instrs:
                new_out = _const_step(new_out, i, glob)
            if new_in != ins[b.label] or new_out != outs[b.label]:
                ins[b.label], outs[b.label] = new_in, new_out
                changed = True

    def rewrite(i, env):
        if i[0] in _VAL_OPS and _sym(i[1]) and _alloc(i[1], glob):
            v = env.get(i[1])
            if isinstance(v, int):
                return (i[0], f'${v}') + i[2:]
        return i

    changed = False
    for b in f.blocks:
        env = ins[b.label]
        new = []
        for i in b.instrs:
            r = rewrite(i, env)
            changed = changed or r != i
            env = _const_step(env, r, glob)
            new.append(r)
        changed = _fold(new) or changed
        b.instrs[:] = new
    return changed


# --- copy propagation ---

def _cp_step(avail, ins, glob):
    names = set(_writes(ins))
    if ins[0] == 'callq':
        names = names | {('var', g) for g in glob}
    avail = frozenset(p for p in avail
                      if p[0] not in names and p[1] not in names)
    if ins[0] in ('movq', 'movabsq') and _sym(ins[1]) and _sym(ins[2]) \
            and _alloc(ins[1], glob) and _alloc(ins[2], glob):
        avail = avail | {(ins[2], ins[1])}
    return avail


def copy_prop(f):
    compute_succs(f)
    glob = getattr(f, 'globals', ())
    preds = _preds(f)
    entry = f.blocks[0].label
    ins = {b.label: frozenset() for b in f.blocks}
    outs = {b.label: frozenset() for b in f.blocks}
    changed = True
    while changed:
        changed = False
        for b in f.blocks:
            ps = preds.get(b.label)
            new_in = frozenset() if b.label == entry or not ps \
                else frozenset.intersection(*[outs[p] for p in ps])
            new_out = new_in
            for i in b.instrs:
                new_out = _cp_step(new_out, i, glob)
            if new_in != ins[b.label] or new_out != outs[b.label]:
                ins[b.label], outs[b.label] = new_in, new_out
                changed = True

    def rewrite(i, avail):
        if i[0] in _VAL_OPS and _sym(i[1]) and _alloc(i[1], glob):
            for dst, src in avail:
                if i[1] == dst:
                    return (i[0], src) + i[2:]
        return i

    changed = False
    for b in f.blocks:
        avail = ins[b.label]
        new = []
        for i in b.instrs:
            r = rewrite(i, avail)
            changed = changed or r != i
            avail = _cp_step(avail, r, glob)
            new.append(r)
        b.instrs[:] = new
    return changed


# --- dead code ---

def dead_code(f):
    compute_succs(f)
    glob = set(getattr(f, 'globals', ()))
    gsyms = {('var', g) for g in glob}
    changed = False
    seen, stack = set(), [f.blocks[0].label]
    by_label = {b.label: b for b in f.blocks}
    while stack:
        lbl = stack.pop()
        if lbl in seen:
            continue
        seen.add(lbl)
        stack.extend(by_label[lbl].succs)
    if len(seen) < len(f.blocks):
        f.blocks[:] = [b for b in f.blocks if b.label in seen]
        changed = True

    use_def = {}
    for b in f.blocks:
        use, defs = set(), set()
        for i in b.instrs:
            use |= (_reads(i) - defs)
            defs |= _writes(i)
        use_def[b.label] = (use, defs)
    live_in = {b.label: frozenset() for b in f.blocks}
    stable = False
    while not stable:
        stable = True
        for b in reversed(f.blocks):
            use, defs = use_def[b.label]
            out = frozenset().union(*[live_in[s] for s in b.succs]) \
                if b.succs else frozenset()
            new = frozenset(use | (out - defs))
            if new != live_in[b.label]:
                live_in[b.label] = new
                stable = False

    for b in f.blocks:
        live = set(gsyms)
        for s in b.succs:
            live |= live_in[s]
        keep = []
        for i in reversed(b.instrs):
            wr = _writes(i)
            if wr and not (wr & live) and i[0] in ('movq', 'movabsq') \
                    and _sym(i[2]) and _alloc(i[2], glob):
                changed = True
                continue
            keep.append(i)
            live = (live - wr) | _reads(i)
        b.instrs[:] = keep[::-1]
    return changed


def run_passes(f, opts):
    """Apply the enabled passes; register allocation goes last."""
    opts = set(opts)
    if not opts:
        return
    for _ in range(5):
        changed = False
        if 'const' in opts:
            changed = const_prop(f) or changed
        if 'cp' in opts:
            changed = copy_prop(f) or changed
        if 'dce' in opts:
            changed = dead_code(f) or changed
        if not changed:
            break
    if 'regalloc' in opts:
        from . import regalloc
        regalloc.allocate(f)
