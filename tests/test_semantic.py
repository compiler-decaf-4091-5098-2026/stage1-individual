"""Semantic checks (stage 2): symbol tables and the 23 spec rules."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from decaf.lexer import scan
from decaf.parser import Parser
from decaf.semantic import Checker


def check(src):
    """Parse + check `src`; assert it is syntactically valid; return errors."""
    events = scan(src, filename='test.decaf')
    parser = Parser([e.token for e in events if e.kind == 'token'],
                    'test.decaf')
    program = parser.parse_program()
    assert not parser.errors, parser.errors
    return Checker(program, 'test.decaf').run()


def ok(src):
    errs = check(src)
    assert errs == [], '\n'.join(errs)


def one(src, fragment):
    errs = check(src)
    assert len(errs) == 1, '\n'.join(errs)
    assert fragment in errs[0], errs[0]
    assert errs[0].startswith('test.decaf:'), errs[0]


# --- declarations and scopes ---

def test_undeclared_reported_once():
    # spec example: x=y+1 with undeclared y must mention y exactly once
    one('void main() { int x; x = y + 1; }', "undeclared identifier 'y'")


def test_for_undeclared_var_reported_once():
    errs = check('void main() { for (i = 0; i < 10; i += 1) { } }')
    assert len(errs) == 1 and "loop variable 'i'" in errs[0], errs


def test_duplicate_declarations():
    one('int a;\nbool a;\nvoid main() {}', "already declared")
    one('void f(int p) { int p; }\nvoid main() { f(1); }',
        "already declared")


def test_shadowing_is_legal():
    ok('int x;\nvoid main() { int x; x = 1; }')
    # a local may shadow a method name (spec 4.2)
    ok('void f() {}\nvoid main() { int f; f = 1; }')


def test_use_before_declaration():
    one('void a() { b(); }\nvoid b() {}\nvoid main() { a(); }',
        "undeclared method 'b'")
    ok('void a() { a(); }\nvoid main() { a(); }')  # recursion is legal


def test_missing_main():
    errs = check('void f() { return; }')
    assert any('void main()' in e for e in errs), errs


def test_wrong_main_signature():
    one('int main() { return 0; }', "'main' must be void")


def test_method_vs_variable():
    one('int f;\nvoid main() { f(); }', "'f' is not a method")
    one('void f() {}\nvoid main() { int x; x = f; }',
        "'f' is a method, not a variable")


# --- methods ---

def test_call_arity_and_types():
    one('int f(int a, long b) { return a; }\n'
        'void main() { f(1); }', 'takes 2 argument(s), got 1')
    one('int f(int a) { return a; }\n'
        'void main() { f(1L); }', 'must be int, got long')
    one('int f(int a) { return a; }\n'
        'void main() { int x; int y[3]; x = f(y); }',
        'got int[]')


def test_void_in_expression():
    one('void v() {}\nvoid main() { int x; x = v(); }',
        "void method 'v' cannot be used")


def test_return_checks():
    one('void v() { return 1; }\nvoid main() { v(); }',
        'return with a value in void method')
    one('int f() { return; }\nvoid main() { f(); }', 'must return a value')
    one('int f() { return true; }\nvoid main() { f(); }',
        'return type bool does not match')


def test_import_calls():
    ok('import printf;\nvoid main() { printf("hi"); }')
    errs = check('void p() {}\nvoid main() { p("hi"); }')
    assert any('string literals' in e for e in errs), errs
    # import args are not type-checked
    ok('import f;\nvoid main() { f(1, true, "s"); }')


def test_string_outside_call_rejected_by_parser():
    events = scan('void main() { int x; x = "s"; }')
    parser = Parser([e.token for e in events if e.kind == 'token'])
    parser.parse_program()
    assert parser.errors


# --- conditions and loops ---

def test_conditions_must_be_bool():
    one('void main() { if (1) { } }', 'if condition must be bool, got int')
    one('void main() { while (1L) { } }',
        'while condition must be bool, got long')
    one('void main() { int i; for (i = 0; i; i += 1) { } }',
        'for condition must be bool, got int')


def test_for_variable():
    one('void main() { for (i = 0; i < 10; i += 1) { } }',
        "undeclared loop variable 'i'")
    ok('void main() { long i; for (i = 0L; i < 10L; i += 1L) { } }')
    one('void main() { bool b; for (b = true; b; b = false) { } }',
        'must be int or long')


def test_break_continue():
    one('void main() { break; }', "'break' outside of a loop")
    one('void main() { continue; }', "'continue' outside of a loop")
    ok('void main() { while (true) { break; } }\n'
       'void f() { int i; for (i = 0; true; i += 1) { continue; } }')


# --- expressions and types ---

def test_arith_and_rel_operands():
    one('void main() { int x; x = 1 + true; }', "operands of '+'")
    one('void main() { int x; x = 1 + 2L; }', "operands of '+'")
    ok('void main() { int x; bool b; x = 1 + 2; b = 1 < 2; }')
    ok("void main() { int x; x = 'A' + 1; }")  # char literal is int
    one('void main() { bool b; b = -true; }', 'unary minus')


def test_eq_and_logic():
    one('void main() { bool b; b = 1 == true; }', "operands of '=='")
    one('void main() { bool b; b = 1 && true; }', "operands of '&&'")
    one('void main() { bool b; b = !1; }', "operand of '!'")
    ok('void main() { bool b; b = true == false && !false || true; }')


def test_assignment_rules():
    one('void main() { int x; x = 1L; }', 'cannot assign long to location')
    one('void main() { int a[3]; a = 1; }',
        "array 'a' cannot be assigned as a whole")
    ok('void main() { int a[3]; a[0] = 1; }')
    one('void main() { int x; x += true; }', "operands of '+='")
    one('void main() { long x; x += 1; }', "operands of '+='")
    ok('void main() { long x; x += 1L; x++; x--; }')
    one('void main() { bool b; b++; }', "operand of '++'")


def test_arrays_and_len():
    one('void main() { int a[3]; a[true] = 1; }',
        'array index must be int, got bool')
    one('void main() { int a[3]; int x; x = a[1L]; }',
        'array index must be int, got long')
    one('void main() { int x; int n; n = len(x); }',
        'operand of len() must be an array')
    ok('void main() { int a[3]; int n; n = len(a); }')


def test_casts():
    one('void main() { int x; x = int(true); }', 'cannot cast bool to int')
    ok('void main() { long x; x = long(1); }')


def test_literal_ranges():
    one('void main() { int x; x = 2147483648; }', 'out of range')
    ok('void main() { int x; x = 2147483647; x = -2147483648; }')
    one('void main() { long x; x = 9223372036854775808L; }', 'out of range')
    ok('void main() { long x; x = 9223372036854775807L; '
       'x = -9223372036854775808L; }')
    one('void main() { int x; x = 0x80000000; }', 'out of range')
    ok('void main() { int x; x = 0x7FFFFFFF; }')


# --- error propagation (no cascades) ---

def test_no_cascade_from_undeclared():
    # exactly one message: the poison type silences '+' and '='
    errs = check('void main() { int x; x = y + 1; x = y * 2; }')
    assert len(errs) == 1, errs


def test_type_error_does_not_cascade_up():
    one('void main() { int x; x = 1 + (true == 2); }',
        "operands of '=='")
