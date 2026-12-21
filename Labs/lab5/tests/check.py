#!/usr/bin/env python3
"""Проверки интерфейса, семантики, проходов и исполняемых программ Decaf."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
RUN = ROOT / "run.sh"

SEMANTIC_ERRORS = [
    ("int x; bool x; void main() {}", "Duplicate declaration"),
    ("import x; int x; void main() {}", "Duplicate declaration"),
    ("void f(int x) { int x; } void main() {}", "Duplicate declaration"),
    ("void main() { int x, x; }", "Duplicate declaration"),
    ("void main() { x = 1; }", "Undeclared identifier 'x'"),
    ("void f() { g(); } void g() {} void main() {}", "Undeclared identifier 'g'"),
    ("int main() { return 0; }", "void main()"),
    ("void main(int x) {}", "void main()"),
    ("void f() {}", "Missing method"),
    ("void f(int x) {} void main() { f(); }", "Wrong number of arguments"),
    ("void f(int x) {} void main() { f(1L); }", "Argument 1"),
    ("void f() {} void main() { int x; x = f(); }", "cannot be used in an expression"),
    ('void f(int x) {} void main() { f("hello"); }', "Argument 1"),
    ("void f(int x) {} void main() { int a[2]; f(a); }", "Argument 1"),
    ("void main() { return 1; }", "Return value"),
    ("long f() { return 1; } void main() {}", "Return value"),
    ("int f() { return; } void main() {}", "must return a value"),
    ("void f() {} void main() { f = 1; }", "expected a variable"),
    ("void f() {} void main() { int f; f(); }", "not callable"),
    ("void main() { int a; a[0] = 1; }", "is not an array"),
    ("void main() { int a[2]; a[1L] = 1; }", "Array index"),
    ("void main() { int x; x = len(x); }", "requires an array"),
    ("void main() { if (1) {} }", "Condition must"),
    ("void main() { while (1L) {} }", "Condition must"),
    ("void main() { int i; for (i = 0; 1; i++) {} }", "Condition must"),
    ("void main() { bool i; for (i = true; i; i = false) {} }", "for index"),
    ("void main() { int x; x = -true; }", "Invalid operand"),
    ("void main() { int x; x = 1 + 1L; }", "Invalid operands"),
    ("void main() { if (true < 1) {} }", "Invalid operands"),
    ("void main() { if (1 == 1L) {} }", "Invalid operands"),
    ("void main() { if (true && 1) {} }", "Invalid operands"),
    ("void main() { if (!1) {} }", "Invalid operand"),
    ("void main() { int x; x = false; }", "Assignment types"),
    ("void main() { bool x; x += true; }", "requires int or long"),
    ("void main() { bool x; x++; }", "requires int or long"),
    ("void main() { break; }", "requires a loop"),
    ("void main() { continue; }", "requires a loop"),
    ("void main() { int x; x = int(false); }", "Invalid operand"),
    ("void main() { int x; x = 2147483648; }", "outside the range of int"),
    ("void main() { int x; x = -2147483649; }", "outside the range of int"),
    ("void main() { long x; x = 0x8000000000000000L; }", "outside the range of long"),
    ("void main() { long x; x = -9223372036854775809L; }", "outside the range of long"),
    ("void main() { int a[2], b[2]; a = b; }", "scalar operands"),
    ("void main() { int a[0]; }", "Array size must be a positive int"),
]

SEMANTIC_VALID = """
import printf;
int x;
int f(int k) {
    if (k > 0) { int x; x = f(k - 1); return x; }
    return -2147483648;
}
void main() {
    int a[2];
    long low;
    low = -0x8000000000000000L;
    a[0] = f(3);
    printf("%d", a);
}
"""

EXECUTION_CASES = [
    ("control", """
import printf;
int sum(int n) {
    int i, total;
    total = 0;
    for (i = 0; i < n; i++) {
        if (i == 5) { continue; }
        if (i == 8) { break; }
        total += i * 2 + 10;
    }
    return total;
}
void main() { printf("%d\\n", sum(10)); }
""", "116\n", 0),
    ("calls", """
import printf;
import check_arrays;
int count;
int next() { count++; return count; }
int pack(int a, int b, int c, int d, int e, int f, int g, int h, int i) {
    return 100 * a + 10 * b + c + d + e + f + g + h + i;
}
int recurse(int n) {
    int a[2];
    a[0] = n;
    if (n == 0) { return 0; }
    return recurse(n - 1) + a[0];
}
void main() {
    int a[2], result;
    long l[2];
    bool b[2];
    count = 0;
    a[next() - 1] = next();
    l[1] = -9223372036854775808L;
    b[1] = 1 < 2L;
    result = check_arrays(a, l, b, "a\\tb");
    printf("%d %d %d %d\\n", result, recurse(4), pack(1,2,3,4,5,6,7,8,9), count);
}
""", "1 10 162 2\n", 0),
    ("short_circuit", """
import printf;
int calls;
bool mark() { calls++; return true; }
void main() {
    bool b;
    calls = 0;
    if (false && mark()) { printf("wrong\\n"); }
    b = true || mark();
    b = b && mark();
    if (b) { printf("%d\\n", calls); }
}
""", "1\n", 0),
    ("globals", """
import printf;
int x, a[2];
int change() { x += 2; return 3; }
void main() {
    int y;
    x = 10;
    a[0] = 2;
    a[0] += change();
    y = x + change();
    printf("%d %d %d %c\\n", a[0], y, x, 'A');
}
""", "5 15 14 A\n", 0),
    ("constants_and_joins", """
import printf;
int test(bool flag) {
    int a, b, x, y;
    a = 1;
    b = a;
    if (flag) { a = 2; }
    x = b + a;
    y = b + a;
    a = 8;
    return x + y + b;
}
void main() {
    int i, sum;
    long low;
    sum = 0;
    for (i = 0; i < 10; i++) { sum += i; }
    low = -9223372036854775808L;
    printf("%d %d %d %ld\\n", test(true), test(false), sum, low);
}
""", "7 5 45 -9223372036854775808\n", 0),
    ("numeric_width", """
import printf;
void main() {
    int from_long;
    long widened;
    from_long = int(4294967297L);
    widened = long(int(0xffffffffL));
    printf("%d %lld %d %d\\n", from_long, widened, -5 / 2, -5 % 2);
}
""", "1 -1 -2 -1\n", 0),
    ("missing_return", """
int f(bool ready) { if (ready) { return 1; } }
void main() { f(false); }
""", "", 255),
]

C_HELPER = """
#include <stdint.h>
#include <string.h>

int check_arrays(int32_t *a, int64_t *l, int32_t *b, const char *s) {
    return a[0] == 2 && l[1] == INT64_MIN && b[1] == 1 && strcmp(s, "a\\tb") == 0;
}
"""


def run(command, **kwargs):
    return subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=30, **kwargs)


def compile_decaf(compiler, source, *arguments):
    return run([compiler, str(source), *arguments])


def require(result, code, fragment=None, output=None):
    if (result.returncode != code or
            (output is not None and result.stdout != output) or
            (fragment is not None and fragment not in result.stderr)):
        raise AssertionError(
            f"{result.args}: ожидался код {code}, получен {result.returncode}\n"
            f"stdout: {result.stdout!r}\nstderr: {result.stderr!r}"
        )


def check_frontend(compiler, directory):
    count = 0
    for source in sorted((ROOT / "tests").glob("*.decaf")):
        if not source.name.startswith(("lexer_", "parser_")):
            continue
        invalid = source.stem.endswith("_invalid")
        mode = "scan" if source.name.startswith("lexer_") else "parse"
        require(compile_decaf(compiler, source, "-t", mode), int(invalid),
                "error:" if invalid else None, "" if mode == "parse" else None)
        count += 1
    print(f"Лаб. 1: {count} исходных примеров.")

    source = directory / "semantic.decaf"
    source.write_text(SEMANTIC_VALID, encoding="utf-8")
    result = compile_decaf(compiler, source, "-t", "inter", "-d")
    require(result, 0, "AST", "")
    for program, diagnostic in SEMANTIC_ERRORS:
        source.write_text(program, encoding="utf-8")
        require(compile_decaf(compiler, source, "-t", "parse"), 0, output="")
        require(compile_decaf(compiler, source, "-t", "inter"), 1, diagnostic, "")
    source.write_text("void main() { int x; x = y + 1; break; }", encoding="utf-8")
    result = compile_decaf(compiler, source, "-t", "inter")
    require(result, 1, "Undeclared identifier 'y'", "")
    assert result.stderr.count("error:") == 2, result.stderr
    assert "requires a loop" in result.stderr, result.stderr
    source.write_text("void main() { int a[0], x; x = len(a); x = a[0]; }", encoding="utf-8")
    result = compile_decaf(compiler, source, "-t", "inter")
    require(result, 1, "Array size must be a positive int", "")
    assert result.stderr.count("error:") == 1, result.stderr
    print(f"Лаб. 2: {len(SEMANTIC_ERRORS) + 3} проверок семантики.")


def check_passes(compiler, directory):
    source = directory / "passes.decaf"
    source.write_text("""
import printf;
int f(int a) {
    int b, x, y, unused;
    b = a;
    x = b + 3;
    y = b + 3;
    unused = a + 5;
    return x + y;
}
void main() {
    bool reachable;
    reachable = false;
    if (reachable) { printf("wrong"); }
    printf("%d", f(10));
}
""", encoding="utf-8")

    before = compile_decaf(compiler, source, "-t", "assembly", "-d", "-O", "-all")
    require(before, 0, "IR after optimization selection")
    plain = before.stderr.split("IR after optimization selection\n", 1)[1]
    expected = {
        "copy": "+ %0 3",
        "cse": "%6 = copy %5",
        "dce": "return",
        "const,branch,dce": "jump",
    }
    for flags, fragment in expected.items():
        result = compile_decaf(compiler, source, "-d", "-O", flags)
        require(result, 0, "IR after optimization selection")
        after = result.stderr.split("IR after optimization selection\n", 1)[1]
        assert fragment in after and after != plain, (flags, after)
        if flags == "dce":
            assert "+ %0 5" not in after, after
        if flags == "const,branch,dce":
            assert "branch " not in after and after.count("call printf") == 1, after
    explicit = compile_decaf(compiler, source, "-O", "all,-all")
    require(explicit, 0, output=before.stdout)
    no_list = compile_decaf(compiler, source, "-O")
    all_passes = compile_decaf(compiler, source, "-O", "all")
    require(no_list, 0, output=all_passes.stdout)
    allocated = compile_decaf(compiler, source, "-O", "reg")
    require(allocated, 0)
    assert "%r12" in allocated.stdout and "%r12" not in before.stdout

    source.write_text("""
import printf;
void main() {
    int i, dead;
    dead = 0;
    for (i = 0; i < 10; i++) { dead++; }
    printf("%d", i);
}
""", encoding="utf-8")
    result = compile_decaf(compiler, source, "-d", "-O", "dce")
    require(result, 0, "IR after optimization selection")
    after = result.stderr.split("IR after optimization selection\n", 1)[1]
    assert "%1" not in after, after
    print("Лаб. 4–5: запускаются отдельные проходы и их комбинации.")


def check_execution(compiler, directory):
    helper = directory / "helper.c"
    helper.write_text(C_HELPER, encoding="utf-8")
    gcc = os.environ.get("CC", "gcc")
    flags_to_check = ("-all", "copy", "cse", "dce", "const,branch", "reg", "all", "all,-reg")
    for name, program, output, status in EXECUTION_CASES:
        source = directory / f"{name}.decaf"
        asm = directory / f"{name}.s"
        executable = directory / name
        source.write_text(program, encoding="utf-8")
        for flags in flags_to_check:
            require(compile_decaf(compiler, source, "-o", str(asm), "-O", flags), 0, output="")
            require(run([gcc, str(asm), str(helper), "-o", str(executable)]), 0)
            result = run([str(executable)])
            require(result, status, "ended without a return value" if status else None, output)
    print(f"Лаб. 3–5: {len(EXECUTION_CASES) * len(flags_to_check)} сквозных запусков x86-64.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default=str(RUN), help="Готовый компилятор вместо run.sh")
    parser.add_argument("--frontend-only", action="store_true", help="Не компоновать сгенерированный ELF")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="decaf-test-") as path:
        directory = Path(path)
        check_frontend(args.compiler, directory)
        check_passes(args.compiler, directory)
        if not args.frontend_only:
            check_execution(args.compiler, directory)


if __name__ == "__main__":
    main()
