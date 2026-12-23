"""Graph-coloring register allocator (Chaitin-Briggs, stage 5).

Allocatable: virtual registers ('reg', n) and local scalar variables
('var', x). Globals, arrays and stack parameters stay in memory.
Machine registers are precolored graph nodes: a call defines all
caller-saved registers and the division idiom defines %rax/%rdx/%rcx,
so every value live across such an instruction interferes with those
registers and lands in callee-saved ones or spills. %r10/%r11 are
reserved as spill scratch and are never allocated.
"""

from .lir import compute_succs
from . import opt as O

MACHINE = ('%rax', '%rbx', '%rcx', '%rdx', '%rsi', '%rdi',
           '%r8', '%r9', '%r12', '%r13', '%r14', '%r15')
COLOR = {r: i for i, r in enumerate(MACHINE)}
CALLEE = ('%rbx', '%r12', '%r13', '%r14', '%r15')
CALLER = set(MACHINE) - set(CALLEE)
SCRATCH = ('%r10', '%r11')
_DST_NEEDS_REG = {'leaq', 'movzbq'}


def _is_mem(x):
    return isinstance(x, str) and '(' in x


def _mdefs(ins):
    """Machine registers written by the instruction."""
    op = ins[0]
    if op == 'callq':
        return set(CALLER)
    if op == 'cqto':
        return {'%rdx'}
    if op == 'idivq':
        return {'%rax', '%rdx'}
    if op.startswith('set'):
        # setcc writes a byte register; %al is the low byte of %rax
        return {'%rax'} if ins[1] == '%al' else set()
    args = ins[1:]
    return {args[i] for i in O._WRITE_POS.get(op, ())
            if i < len(args) and args[i] in COLOR}


def allocate(f):
    compute_succs(f)
    glob = set(getattr(f, 'globals', ()))
    slots = getattr(f, 'slots', None) or {}

    arrays = set(getattr(f, 'arrays', ()))

    def alloc_var(x):
        s = slots.get(x)
        return x not in glob and x not in arrays \
            and (s is None or (isinstance(s, int) and s < 0))

    def is_alloc(o):
        return isinstance(o, tuple) and (o[0] == 'reg'
                                         or (o[0] == 'var' and alloc_var(o[1])))

    # --- liveness ---
    use_def = {}
    for b in f.blocks:
        use, defs = set(), set()
        for i in b.instrs:
            use |= {r for r in O._reads(i) if is_alloc(r)} - defs
            defs |= {w for w in O._writes(i) if is_alloc(w)}
        use_def[b.label] = (use, defs)
    live_in = {b.label: set() for b in f.blocks}
    stable = False
    while not stable:
        stable = True
        for b in reversed(f.blocks):
            use, defs = use_def[b.label]
            out = set().union(*[live_in[s] for s in b.succs]) \
                if b.succs else set()
            new = use | (out - defs)
            if new != live_in[b.label]:
                live_in[b.label] = new
                stable = False

    # --- interference graph ---
    adj = {}

    def edge(a, b_):
        adj.setdefault(a, set()).add(b_)
        adj.setdefault(b_, set()).add(a)

    for b in f.blocks:
        live = set()
        for s in b.succs:
            live |= live_in[s]
        for i in reversed(b.instrs):
            liveout = live
            defs = {w for w in O._writes(i) if is_alloc(w)}
            uses = {r for r in O._reads(i) if is_alloc(r)}
            for d in defs:
                for n in liveout - defs:
                    if n != d:
                        edge(d, n)
            for m in _mdefs(i):
                for n in liveout - defs - uses:
                    edge(m, n)
            live = (liveout - defs) | uses

    nodes = set()
    for b in f.blocks:
        for i in b.instrs:
            nodes |= {s for s in O._reads(i) | O._writes(i) if is_alloc(s)}

    # Parameters arrive in the argument registers; the entry moves
    # movq %rXX -> param must not clobber an argument not yet read, so
    # each param interferes with every argument register but its own.
    from .codegen import _ARG_REGS
    for ins in f.blocks[0].instrs:
        if len(ins) == 3 and ins[0] == 'movq' and ins[1] in _ARG_REGS \
                and is_alloc(ins[2]):
            for m in _ARG_REGS:
                if m != ins[1]:
                    edge(ins[2], m)

    # --- simplify / optimistic select ---
    k = len(MACHINE)
    order, removed, remaining = [], set(), set(nodes)
    while remaining:
        cand = [n for n in remaining
                if len([m for m in adj.get(n, ()) if m not in removed]) < k]
        if not cand:
            cand = [max(remaining, key=lambda n: len(adj.get(n, ())))]
        n = min(cand, key=lambda n: len(adj.get(n, ())))
        order.append(n)
        removed.add(n)
        remaining.discard(n)

    colors = {}       # name -> machine register string
    spilled = []
    for n in reversed(order):
        used = set()
        for m in adj.get(n, ()):
            if m in colors:
                used.add(colors[m])
            elif m in COLOR:
                used.add(m)
        free = [r for r in MACHINE if r not in used]
        if free:
            colors[n] = free[0]
        else:
            spilled.append(n)

    # --- frame: spill slots, arrays, FRAME patch ---
    spill_loc = {}
    for i, n in enumerate(sorted(spilled, key=str)):
        spill_loc[n] = f'-{8 * (i + 1)}(%rbp)'
    arr_base = (len(spilled) * 8 + 15) // 16 * 16
    for name, s in list(slots.items()):
        if isinstance(s, str) and s.startswith('ARR:'):
            slots[name] = -(arr_base + int(s[4:]))

    def loc_of(o):
        return colors.get(o) or spill_loc[o]

    for b in f.blocks:
        out = []
        for ins in b.instrs:
            if len(ins) == 3 and ins[0] == 'subq' and ins[1] == 'FRAME' \
                    and ins[2] == '%rsp':
                if arr_base:
                    out.append(('subq', f'${arr_base}', '%rsp'))
                continue
            out.extend(_rewrite(ins, loc_of, is_alloc))
        b.instrs[:] = out

    # --- callee-saved registers used -> save/restore ---
    used_callee = [r for r in CALLEE if r in set(colors.values())]
    if used_callee:
        entry = f.blocks[0]
        for i, ins in enumerate(entry.instrs):
            if ins == ('movq', '%rsp', '%rbp'):
                entry.instrs[i + 1:i + 1] = [('pushq', r) for r in used_callee]
                break
        for b in f.blocks:
            for i, ins in enumerate(b.instrs):
                if ins == ('movq', '%rbp', '%rsp'):
                    b.instrs[i:i] = [('popq', r)
                                     for r in reversed(used_callee)]
                    break


def _rewrite(ins, loc_of, is_alloc):
    """Physical locations for symbolic operands + spill loads/stores."""
    op, args = ins[0], list(ins[1:])
    pre, post = [], []
    scratch = {'i': 0}

    def next_scratch():
        s = SCRATCH[scratch['i'] % 2]
        scratch['i'] += 1
        return s

    resolved: list = [None] * len(args)
    for idx, o in enumerate(args):
        if isinstance(o, tuple):
            if o[0] in ('var', 'reg') and is_alloc(o):
                resolved[idx] = loc_of(o)
            elif o[0] in ('mem', 'mem2'):
                parts = []
                for p in o[1:]:
                    l = loc_of(p) if is_alloc(p) else p
                    if _is_mem(l):
                        s = next_scratch()
                        pre.append(('movq', l, s))
                        l = s
                    parts.append(l)
                resolved[idx] = f'({parts[0]})' if len(parts) == 1 \
                    else f'({parts[0]},{parts[1]},8)'
            else:
                resolved[idx] = o        # global / array / stack param
        else:
            resolved[idx] = o

    # spilled defs through scratch for ops that need a register dst
    wpos = set(O._WRITE_POS.get(op, ()))
    for idx in wpos:
        if idx < len(resolved) and _is_mem(resolved[idx]) \
                and op in _DST_NEEDS_REG:
            s = next_scratch()
            pre.append(('movq', resolved[idx], s))
            post.append(('movq', s, resolved[idx]))
            resolved[idx] = s

    # x86 allows one memory operand: memory src + memory dst -> preload
    if len(args) >= 2:
        if _is_mem(resolved[0]) and _is_mem(resolved[1]):
            s = next_scratch()
            pre.append(('movq', resolved[0], s))
            resolved[0] = s

    final = (op, *resolved)
    if op == 'movq' and len(resolved) == 2 and resolved[0] == resolved[1]:
        return pre + post
    return pre + [final] + post
