"""Low-level IR and control-flow graph (stage 3).

A function is a list of basic blocks. Each block holds simple instructions
close to real x86-64 operations and a list of successor blocks — the CFG
edges. Instructions are tuples ('op', args...) with operands already in
AT&T form: registers '%rax', immediates '$N', memory 'off(%rbp)' or
'global(%rip)'.
"""


class Block:
    def __init__(self, label):
        self.label = label
        self.instrs = []          # tuples, without the label itself
        self.succs = []           # labels of successor blocks (CFG edges)

    def add(self, instr):
        self.instrs.append(instr)


class Function:
    def __init__(self, name, is_main=False):
        self.name = name          # symbol name in the object file
        self.is_main = is_main    # Decaf main(): entry point
        self.blocks = []          # [Block] in layout order

    def block(self, label):
        b = Block(label)
        self.blocks.append(b)
        return b

    def find(self, label):
        for b in self.blocks:
            if b.label == label:
                return b
        return None


def compute_succs(func):
    """Fill block.succs from the terminator instruction of each block."""
    for i, b in enumerate(func.blocks):
        nxt = func.blocks[i + 1].label if i + 1 < len(func.blocks) else None
        term = b.instrs[-1] if b.instrs else None
        if term is None:
            b.succs = [nxt] if nxt else []
        elif term[0] == 'jmp':
            b.succs = [term[1]]
        elif term[0].startswith('j'):
            b.succs = [term[1], nxt] if nxt else [term[1]]
        elif term[0] == 'retq':
            b.succs = []
        else:
            b.succs = [nxt] if nxt else []


def dump(funcs):
    """Human-readable CFG dump for -t cfg."""
    out = []
    for f in funcs:
        out.append(f'function {f.name}' + ('  (entry)' if f.is_main else ''))
        for b in f.blocks:
            out.append(f'  {b.label}:  succ={b.succs}')
            for ins in b.instrs:
                out.append('    ' + ' '.join(str(a) for a in ins))
    return '\n'.join(out)
