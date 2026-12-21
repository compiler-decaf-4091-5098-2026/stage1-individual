#!/usr/bin/env python3
"""Проверка сканера, парсера и семантики Decaf."""

import argparse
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default=str(RUN), help="Готовый компилятор вместо run.sh")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="decaf-test-") as path:
        directory = Path(path)
        check_frontend(args.compiler, directory)


if __name__ == "__main__":
    main()
