"""Stage 4 tests: optimization passes.

Unit level: -O flag parsing and instruction-level effects of the passes
on the low-level IR. Behavioral level: every stage-3 case and several
optimization-specific programs must produce identical stdout / exit code
with -O all (Docker, same harness as test_codegen).
"""

import os
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import codegen_harness as h

from decaf import codegen, driver, opt, semantic
from decaf.lexer import scan
from decaf.parser import Parser
from test_codegen import CASES


def build(src, spec=''):
    events = scan(src, filename='test.decaf')
    tokens = [e.token for e in events if e.kind == 'token']
    p = Parser(tokens, 'test.decaf')
    prog = p.parse_program()
    assert not p.errors, p.errors
    errs = semantic.Checker(prog, 'test.decaf').run()
    assert not errs, errs
    return codegen.Codegen(prog, opt.parse_flags(spec) if spec else set()) \
        .generate()


def all_instrs(cg):
    return [i for f in cg.funcs for b in f.blocks for i in b.instrs]


# --- flag parsing ---

def test_parse_flags_variants():
    assert opt.parse_flags('all') == {'const', 'cp', 'dce', 'regalloc'}
    assert opt.parse_flags('all,-cp') == {'const', 'dce', 'regalloc'}
    assert opt.parse_flags('all,-regalloc') == {'const', 'cp', 'dce'}
    assert opt.parse_flags('const,dce') == {'const', 'dce'}
    assert opt.parse_flags('cp,-dce') == {'cp'}
    assert opt.parse_flags(' all , -cp ') == {'const', 'dce', 'regalloc'}


def test_parse_flags_unknown():
    with pytest.raises(SystemExit):
        opt.parse_flags('cse')
    with pytest.raises(SystemExit):
        opt.parse_flags('-all')


def test_driver_accepts_assembly_alias_and_o(tmp_path):
    src = tmp_path / 'p.decaf'
    src.write_text('void main() { }\n', encoding='utf-8')
    out = tmp_path / 'p.s'
    rc = driver.main(['-t', 'assembly', str(src), '-O', 'all',
                      '-o', str(out)])
    assert rc == 0 and out.exists()
    # default -t asm output path is still <file>.s next to the source
    rc = driver.main(['-t', 'asm', str(src)])
    assert rc == 0 and (tmp_path / 'p.s').exists()


# --- pass effects on the IR ---

def test_const_fold_arith_and_cmp():
    cg = build('import printf;\nvoid main() { int x; bool b;\n'
               '  x = 2 + 3 * 4;\n  b = 5 > 3;\n'
               '  if (b) { printf("%d\\n", x); } else { printf("n\\n"); }\n'
               '}\n', 'const,cp,dce')
    ins = all_instrs(cg)
    assert ('movq', '$14', '%rax') in ins
    assert ('movq', '$1', '%rax') in ins
    assert not any(i[0] in ('imulq', 'addq') for i in ins)
    # constant condition folded to jmp, else block unreachable -> removed
    assert not [f for f in cg.funcs
                for b in f.blocks if '.Lelse' in b.label]


def test_copy_propagation_replaces_reads():
    cg = build('import printf;\nvoid main() { int x; int y;\n'
               '  x = 7;\n  y = x;\n  printf("%d\\n", y);\n}\n', 'all')
    reads = set()
    for i in all_instrs(cg):
        if i[0] in opt._VAL_OPS and len(i) > 1:
            reads.add(i[1])
    assert ('var', 'y') not in reads


def test_dead_store_removed():
    cg = build('import printf;\nvoid main() { int x;\n'
               '  x = 1;\n  x = 2;\n  printf("%d\\n", x);\n}\n', 'all')
    writes = [i for i in all_instrs(cg)
              if i[0] in ('movq', 'movabsq')
              and len(i) > 2 and i[2] == ('var', 'x')]
    assert len(writes) == 0   # x is only read through the propagated const


def test_dead_store_partial_removal():
    cg = build('import printf;\nvoid main() { int x; int y;\n'
               '  x = 1;\n  y = 2;\n  printf("%d\\n", y);\n}\n', 'all')
    writes = [i for i in all_instrs(cg)
              if i[0] in ('movq', 'movabsq')
              and len(i) > 2 and i[2] == ('var', 'x')]
    assert len(writes) == 0


def test_division_not_folded():
    cg = build('import printf;\nvoid main() { int x; int z;\n'
               '  z = 2;\n  x = 6 / z;\n  printf("%d\\n", x);\n}\n', 'all')
    assert any(i[0] == 'idivq' for i in all_instrs(cg))


def test_globals_stay_opaque():
    cg = build('import printf;\nint g;\nvoid setg() { g = 9; }\n'
               'void main() { g = 5;\n  setg();\n'
               '  printf("%d\\n", g);\n}\n', 'all')
    main_f = [f for f in cg.funcs if f.name == 'decaf_main'][0]
    after_call = False
    seen = False
    for b in main_f.blocks:
        for i in b.instrs:
            if i[0] == 'callq':
                after_call = True
            elif after_call and len(i) > 1 and i[1] == ('var', 'g'):
                seen = True
    assert seen, 'global read was optimized away despite setg()'


# --- behavioral (Docker): -O all must not change observable behavior ---

OPT_CASES = [
    ('opt_copy_chain', 'import printf;\nvoid main() { int x; int y; int z;\n'
     '  x = 7;\n  y = x;\n  z = y;\n  printf("%d\\n", z);\n}\n', '7\n', 0),

    ('opt_const_branch', 'import printf;\nvoid main() { int x; bool b;\n'
     '  x = 2 + 3 * 4;\n  b = 5 > 3;\n'
     '  if (b) { printf("%d\\n", x); } else { printf("no\\n"); }\n}\n',
     '14\n', 0),

    # join of two branches: neither constant may reach past the if
    ('opt_join_then', 'import printf;\nint pick() { printf("x"); return 1; }\n'
     'void main() { int x;\n'
     '  if (pick() > 0) { x = 1; } else { x = 2; }\n'
     '  printf("%d\\n", x);\n}\n', 'x1\n', 0),

    ('opt_join_else', 'import printf;\nint pick() { printf("x"); return 1; }\n'
     'void main() { int x;\n'
     '  if (pick() > 5) { x = 1; } else { x = 2; }\n'
     '  printf("%d\\n", x);\n}\n', 'x2\n', 0),

    # 6/0 must keep its run-time behavior (SIGFPE -> shell reports 136)
    ('opt_div_by_zero', 'import printf;\nvoid main() { int x; int z;\n'
     '  z = 0;\n  x = 6 / z;\n  printf("%d\\n", x);\n}\n', '', 136),

    ('opt_dead_store', 'import printf;\nvoid main() { int x; int y;\n'
     '  x = 1;\n  y = x * 0 + 100;\n  printf("%d\\n", y);\n  x = 5;\n}\n',
     '100\n', 0),

    ('opt_global_call', 'import printf;\nint g;\nvoid setg() { g = 9; }\n'
     'void main() { g = 5;\n  setg();\n  printf("%d\\n", g);\n}\n',
     '9\n', 0),
]


@pytest.fixture(scope='module')
def opt_batch():
    return h.run_batch(CASES, ('-O', 'all'))


@pytest.fixture(scope='module')
def opt_only_batch():
    return h.run_batch(OPT_CASES, ('-O', 'all'))


@pytest.mark.skipif(not h.docker_available(),
                    reason='docker daemon is not available')
@pytest.mark.parametrize('name', [c[0] for c in CASES])
def test_stage3_cases_with_opt(opt_batch, name):
    r = next(x for x in opt_batch if x['name'] == name)
    assert r['ok'], f"{name}: {r['info']}"


@pytest.mark.skipif(not h.docker_available(),
                    reason='docker daemon is not available')
@pytest.mark.parametrize('name', [c[0] for c in OPT_CASES])
def test_opt_cases(opt_only_batch, name):
    r = next(x for x in opt_only_batch if x['name'] == name)
    assert r['ok'], f"{name}: {r['info']}"
