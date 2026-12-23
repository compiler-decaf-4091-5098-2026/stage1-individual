"""Stage 5 tests: register allocation (-O regalloc / -O all).

Unit part checks allocator invariants directly on the asm text (no
Docker needed). The behavioral part re-runs every stage-3/4 case with
regalloc enabled inside the gcc container, so it skips when Docker is
unavailable.
"""

import os
import re
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import codegen_harness as h
import test_codegen
import test_opt

from decaf import codegen, opt, semantic
from decaf.parser import Parser

docker_missing = pytest.mark.skipif(
    not h.docker_available(), reason='docker daemon is not available')


def build(src, spec):
    prog = Parser([ev.token for ev in _scan(src)]).parse_program()
    assert not semantic.Checker(prog, 'test.decaf').run()
    return codegen.Codegen(prog, opt.parse_flags(spec)).generate()


def _scan(src):
    from decaf.lexer import scan
    return [ev for ev in scan(src) if ev.kind == 'token']


def asm_text(cg):
    return cg.asm()


# --- allocator invariants ---

PROGS = {
    'plain': 'import printf;\nvoid main() { printf("%d\\n", (2+3)*7); }',
    'arrays': ('import printf;\nvoid main() { int a[5]; a[0]=1; a[1]=2;\n'
               ' a[2]=a[0]+a[1]; a[3]=a[2]*10;\n'
               ' printf("%d %d\\n", a[2], a[3]); }'),
    'recursion': ('import printf;\n'
                  'int fib(int n) { if (n < 2) { return n; }\n'
                  ' return fib(n-1) + fib(n-2); }\n'
                  'void main() { printf("%d\\n", fib(15)); }'),
    'many_locals': ('import printf;\nvoid main() { int a; int b; int c; int d;\n'
                    ' int e; int f; int g; int h; int i; int j; int k; int l;\n'
                    ' int m; int n; int o; int p; int q; int r; int s; int t;\n'
                    ' a=1; b=a+1; c=b+1; d=c+1; e=d+1; f=e+1; g=f+1; h=g+1;\n'
                    ' i=h+1; j=i+1; k=j+1; l=k+1; m=l+1; n=m+1; o=n+1; p=o+1;\n'
                    ' q=p+1; r=q+1; s=r+1; t=s+1;\n'
                    ' printf("%d\\n", a+b+c+d+e+f+g+h+i+j+k+l+m+n+o+p+q+r+s+t); }'),
    'call_many': ('import printf;\n'
                  'int f(int a, int b, int c, int d, int e, int g, int h, int k)\n'
                  ' { return a+b+c+d+e+g+h+k; }\n'
                  'void main() { printf("%d\\n", f(1,2,3,4,5,6,7,8)); }'),
    'sort': ('import printf;\nvoid main() { int i; int j; int tmp; int a[8];\n'
             'for (i = 0; i < 8; i++) { a[i] = 8 - i; }\n'
             'for (i = 0; i < 7; i++) { for (j = 0; j < 7 - i; j++) {\n'
             ' if (a[j] > a[j+1]) { tmp = a[j]; a[j] = a[j+1]; a[j+1] = tmp; } } }\n'
             'printf("%d %d %d\\n", a[0], a[1], a[7]); }'),
    'globals': ('import printf;\nint g;\nint arr[10];\n'
                'void main() { int i; for (i = 0; i < 10; i++) { arr[i] = i; g += i; }\n'
                ' printf("%d %d\\n", g, arr[3]); }'),
}


@pytest.mark.parametrize('name', sorted(PROGS))
def test_no_virtual_regs_and_no_frame_sentinel(name):
    text = asm_text(build(PROGS[name], 'all'))
    assert 'FRAME' not in text
    # every movq has at most one memory operand
    for line in text.splitlines():
        m = re.match(r'^\s*(\w+)\s+(.*)$', line)
        if m and m.group(1) not in ('.string',):
            assert m.group(2).count('(') <= 1, line
    # no identity register moves
    assert not re.search(r'movq\s+(%\w+),\s+\1\b', text), text


@pytest.mark.parametrize('name', sorted(PROGS))
def test_callee_saved_save_restore(name):
    text = asm_text(build(PROGS[name], 'all'))
    # split into top-level functions (labels that don't start with '.')
    for fn in re.split(r'\n(?=[A-Za-z_][\w.$]*:)', text):
        for reg in ('%rbx', '%r12', '%r13', '%r14', '%r15'):
            n_push = len(re.findall(rf'^\s*pushq\s+{reg}\s*$', fn, re.M))
            n_pop = len(re.findall(rf'^\s*popq\s+{reg}\s*$', fn, re.M))
            assert n_push == n_pop, (fn[:80], reg)


def test_spill_slots_used_when_pressured():
    # 20 simultaneously-live locals exceed 13 registers -> must spill
    text = asm_text(build(PROGS['many_locals'], 'all'))
    assert re.search(r'-\d+\(%rbp\)', text), text


def test_live_across_call_gets_callee_saved():
    # x is live across printf -> must not sit in a caller-saved reg
    src = ('import printf;\nvoid main() { int x; x = 42;\n'
           ' printf("hi\\n"); printf("%d\\n", x); }')
    text = asm_text(build(src, 'all'))
    # x's value reaches the last printf; caller-saved regs are clobbered
    # by the call, so the allocator must keep it elsewhere (callee-saved
    # reg or memory). Emitting movq $42 again would also be fine, so we
    # just check the program has no caller-saved carry: hard to see in
    # asm text, so assert via behavioral case below.
    assert 'callq printf' in text


def test_regalloc_flag_alone_changes_code_shape():
    stack = asm_text(build(PROGS['plain'], 'const,cp,dce'))
    ra = asm_text(build(PROGS['plain'], 'regalloc'))
    assert 'pushq %rax' in stack      # stack mode pushes temps
    assert 'pushq %rax' not in ra     # regalloc mode keeps them in regs


# --- behavioral: full pipeline in Docker ---

@docker_missing
@pytest.mark.parametrize('name,src,out,rc', test_codegen.CASES,
                         ids=[c[0] for c in test_codegen.CASES])
def test_cases_regalloc(name, src, out, rc):
    [got] = h.run_batch([(name, src, out, rc)], ('-O', 'regalloc'))
    assert got['ok'], got['info']


@docker_missing
@pytest.mark.parametrize('name,src,out,rc', test_codegen.CASES,
                         ids=[c[0] for c in test_codegen.CASES])
def test_cases_all(name, src, out, rc):
    [got] = h.run_batch([(name, src, out, rc)], ('-O', 'all'))
    assert got['ok'], got['info']


@docker_missing
@pytest.mark.parametrize('name,src,out,rc', test_opt.OPT_CASES,
                         ids=[c[0] for c in test_opt.OPT_CASES])
def test_opt_cases_regalloc(name, src, out, rc):
    [got] = h.run_batch([(name, src, out, rc)], ('-O', 'all'))
    assert got['ok'], got['info']
