"""Parser tests: AST shape, precedence, error reporting, recovery, exit codes."""

import sys
import os

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import decaf.ast_nodes as A
from decaf.lexer import scan
from decaf.parser import Parser
from decaf import driver as decaf


def parse(src):
    toks = [e.token for e in scan(src, 'test.decaf') if e.kind == 'token']
    p = Parser(toks, 'test.decaf')
    prog = p.parse_program()
    return prog, [m for m, _, _ in p.errors]


def expr_str(e):
    t = type(e)
    if t is A.BinaryExpr:
        return f'({expr_str(e.left)} {e.op} {expr_str(e.right)})'
    if t is A.UnaryMinus:
        return f'(-{expr_str(e.operand)})'
    if t is A.NotExpr:
        return f'(!{expr_str(e.operand)})'
    if t is A.IntLiteral:
        return e.text
    if t is A.LongLiteral:
        return e.text
    if t is A.LocationExpr:
        return expr_str(e.location)
    if t is A.VarLocation:
        return e.name
    if t is A.ArrayLocation:
        return f'{e.name}[{expr_str(e.index)}]'
    if t is A.CastExpr:
        return f'{e.type_name}({expr_str(e.operand)})'
    if t is A.LenExpr:
        return f'len({e.name})'
    if t is A.BoolLiteral:
        return e.value
    if t is A.CallExpr:
        return f'{e.name}({",".join(expr_str(a) for a in e.args)})'
    if t is A.StringLiteral:
        return e.text
    return t.__name__


GOOD = '''
import printf;
int a;
int arr[10];
int i;
bool t;
long z;
void helper(int x, bool b) { return; }
int add(int x, long y) { return x + int(y); }
void main() {
  int x;
  x += 5;
  printf("Hello, World!");
  if (x > 0 && true) { x--; } else { x++; }
  for (i = 0; i < 10; i += 1) { a += arr[i]; }
  while (x != 0) { break; }
  x = -arr[2] * (3 % 2) + int(5L) + len(arr);
  t = !false || x == 3;
  z = long(x);
  helper(x, t);
  return;
}
'''


def test_valid_program_parses_clean():
    prog, errs = parse(GOOD)
    assert errs == []
    assert [i.name for i in prog.imports] == ['printf']
    assert [(m.return_type, m.name, len(m.params)) for m in prog.methods] == [
        ('void', 'helper', 2), ('int', 'add', 2), ('void', 'main', 0)]
    fields = {e.name: f.type_name for f in prog.fields for e in f.entries}
    assert fields == {'a': 'int', 'arr': 'int', 'i': 'int', 't': 'bool',
                      'z': 'long'}
    arr_field = prog.fields[1]
    assert arr_field.entries[0].size == '10'


def test_method_starting_with_type_is_not_a_field():
    prog, errs = parse('int f() { return 0; }\nint x;')
    assert errs == []
    assert prog.methods[0].name == 'f'
    assert prog.fields[0].entries[0].name == 'x'


def test_precedence_ladder():
    prog, errs = parse('void main() { x = -a * 3 % 2 + b - c < d == e && !f || g; }')
    assert errs == []
    got = expr_str(prog.methods[0].block.stmts[0].value)
    assert got == '(((((((((-a) * 3) % 2) + b) - c) < d) == e) && (!f)) || g)'


def test_mul_binds_tighter_than_add():
    prog, _ = parse('void main() { y = 1 + 2 * 3; }')
    assert expr_str(prog.methods[0].block.stmts[0].value) == '(1 + (2 * 3))'


def test_left_associativity():
    prog, _ = parse('void main() { y = 8 - 4 - 2; }')
    assert expr_str(prog.methods[0].block.stmts[0].value) == '((8 - 4) - 2)'


def test_cast_and_len_and_unary():
    prog, errs = parse('void main() { x = int(5L) + len(arr) + -y; }')
    assert errs == []
    e = prog.methods[0].block.stmts[0].value
    assert expr_str(e) == '((int(5L) + len(arr)) + (-y))'


def test_dangling_else_binds_to_nearest_if():
    src = 'void main() { if (a) { if (b) { c(); } } else { d(); } }'
    prog, errs = parse(src)
    assert errs == []
    outer = prog.methods[0].block.stmts[0]
    assert isinstance(outer, A.IfStmt) and outer.else_block is not None
    assert isinstance(outer.then_block.stmts[0], A.IfStmt)
    assert outer.then_block.stmts[0].else_block is None


def test_syntax_error_reported_nonzero_exit(tmp_path):
    f = tmp_path / 'bad.decaf'
    f.write_text('void main() { x = ; }', encoding='utf-8')
    rc = decaf.main(['-t', 'parse', str(f)])
    assert rc != 0


def test_valid_program_exit_zero_and_silent(tmp_path, capsys):
    f = tmp_path / 'good.decaf'
    f.write_text(GOOD, encoding='utf-8')
    rc = decaf.main(['-t', 'parse', str(f)])
    assert rc == 0
    assert capsys.readouterr().out == ''
    assert capsys.readouterr().err == ''


def test_multiple_errors_and_recovery(tmp_path, capsys):
    f = tmp_path / 'multi.decaf'
    f.write_text('void main() { x = ; y = 1; z = 2; w = ; q = 3; }',
                 encoding='utf-8')
    rc = decaf.main(['-t', 'parse', str(f)])
    err = capsys.readouterr().err
    assert rc != 0
    # two independent breaks, both reported, good statements don't crash
    assert err.count(': error: syntax:') >= 2
    assert 'w = ;' not in err  # nothing weird leaked


def test_error_message_has_position(tmp_path, capsys):
    f = tmp_path / 'pos.decaf'
    f.write_text('void main() {\n  x = ;\n}', encoding='utf-8')
    decaf.main(['-t', 'parse', str(f)])
    err = capsys.readouterr().err
    assert 'pos.decaf:2:' in err


def test_scan_flag_outputs_token_table(tmp_path, capsys):
    f = tmp_path / 'h.decaf'
    f.write_text('print("Hello, World!");', encoding='utf-8')
    rc = decaf.main(['-t', 'scan', str(f)])
    out = capsys.readouterr().out
    assert rc == 0
    assert out.splitlines() == [
        '1 IDENTIFIER print',
        '1 (',
        '1 STRINGLITERAL "Hello, World!"',
        '1 )',
        '1 ;',
    ]


def test_string_literal_only_in_call_position():
    # string literal outside a call is a syntax error
    _, errs = parse('void main() { x = "oops"; }')
    assert errs
    # ...but fine as an import-call argument
    _, errs = parse('import p;\nvoid main() { p("ok"); }')
    assert errs == []


def test_for_update_has_no_semicolon():
    _, errs = parse('void main() { for (i = 0; i < 5; i++) { } }')
    assert errs == []


def test_import_requires_semicolon():
    _, errs = parse('import p\nvoid main() { }')
    assert len(errs) == 1


def test_nested_blocks_and_calls():
    src = ('void main() { if (true) { while (false) { f(g(1), arr[h(2)]); } } }')
    _, errs = parse(src)
    assert errs == []


def test_missing_brace_reported():
    _, errs = parse('void main() { x = 1; ')
    assert len(errs) >= 1


def test_truncated_input_does_not_hang_or_crash():
    for src in ('void main() { if (', 'void main() { x = ', 'import',
                'int', 'void main() { for (', 'void m(', '{'):
        _, errs = parse(src)
        assert isinstance(errs, list)


def test_char_literal_in_expression():
    _, errs = parse('void main() { x = c == %s; }' % r"'\n'")
    assert errs == []
