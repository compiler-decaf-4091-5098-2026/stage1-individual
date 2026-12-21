#!/usr/bin/env python3
"""Regression test runner for the Decaf compiler (stage 2).

Usage:
    python3 tests/run_tests.py [--compiler PATH] [--update] [--verbose]

* tests/valid/*.decaf    must compile without diagnostics (exit code 0)
* tests/invalid/*.decaf  must be rejected; diagnostics are compared with the
                         .expected snapshot next to the test
* tests/syntax/*.decaf   same as invalid, but only the lexer/parser stages run

Each .expected line has the form "line:col <message substring>", so the test
also verifies the reported source positions.
"""

import argparse
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DIAG_RE = re.compile(r"^.*?:(\d+):(\d+): (error|note): (.*)$")


def find_compiler(explicit):
    if explicit:
        return explicit
    candidates = [
        os.path.join(ROOT, "build", "decaf"),
        os.path.join(ROOT, "build", "decaf.exe"),
        os.path.join(ROOT, "build", "Release", "decaf.exe"),
        os.path.join(ROOT, "build", "Release", "decaf"),
        os.path.join(ROOT, "decaf.exe"),
        os.path.join(ROOT, "decaf"),
    ]
    for candidate in candidates:
        if os.path.isfile(candidate):
            return candidate
    sys.exit("error: compiler binary not found; build the project or pass --compiler PATH")


def run_compiler(compiler, args):
    proc = subprocess.run([compiler] + args, capture_output=True, text=True)
    return proc.returncode, proc.stdout, proc.stderr


def parse_diagnostics(stderr):
    diags = []
    for line in stderr.splitlines():
        match = DIAG_RE.match(line)
        if not match:
            continue
        diags.append((int(match.group(1)), int(match.group(2)), match.group(4).strip()))
    return diags


def read_expected(path):
    entries = []
    if not os.path.isfile(path):
        return entries
    with open(path, encoding="utf-8") as handle:
        for line in handle:
            line = line.rstrip("\n")
            if not line.strip() or line.lstrip().startswith("#"):
                continue
            position, message = line.split(" ", 1)
            line_no, col = position.split(":")
            entries.append((int(line_no), int(col), message.strip()))
    return entries


def write_expected(path, diags):
    with open(path, "w", encoding="utf-8", newline="\n") as handle:
        for line_no, col, message in diags:
            handle.write(f"{line_no}:{col} {message}\n")


def check_expected(expected, actual):
    """Returns a list of human readable problems."""
    problems = []
    remaining = list(actual)
    for line_no, col, message in expected:
        for index, (a_line, a_col, a_message) in enumerate(remaining):
            if (a_line, a_col) == (line_no, col) and message in a_message:
                del remaining[index]
                break
        else:
            problems.append(f"missing diagnostic at {line_no}:{col} '{message}'")
    for line_no, col, message in remaining:
        problems.append(f"unexpected diagnostic at {line_no}:{col}: {message}")
    return problems


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", help="path to the decaf executable")
    parser.add_argument("--update", action="store_true", help="rewrite .expected snapshots")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()

    compiler = find_compiler(args.compiler)
    if args.verbose:
        print(f"compiler: {compiler}")

    total = 0
    failed = 0
    failures = []

    def fail(name, message):
        nonlocal failed
        failed += 1
        failures.append(f"{name}: {message}")
        print(f"FAIL {name}: {message}")

    # ---- valid programs -------------------------------------------------
    valid_dir = os.path.join(HERE, "valid")
    for name in sorted(os.listdir(valid_dir)):
        if not name.endswith(".decaf"):
            continue
        total += 1
        path = os.path.join(valid_dir, name)
        code, out, err = run_compiler(compiler, [path])
        if code != 0 or err.strip():
            fail(name, f"expected clean compilation, exit={code}, stderr={err.strip()!r}")
            continue
        # The IR stage must produce a dump for every legal program.
        code_ir, out_ir, err_ir = run_compiler(compiler, ["-t", "ir", path])
        if code_ir != 0 or "=== IR ===" not in out_ir or err_ir.strip():
            fail(name, "IR dump stage failed")
            continue
        if args.verbose:
            print(f"PASS {name}")

    # ---- rejected programs ----------------------------------------------
    for folder in ("invalid", "syntax"):
        directory = os.path.join(HERE, folder)
        for name in sorted(os.listdir(directory)):
            if not name.endswith(".decaf"):
                continue
            total += 1
            path = os.path.join(directory, name)
            expected_path = path[:-len(".decaf")] + ".expected"
            code, out, err = run_compiler(compiler, [path])
            diags = parse_diagnostics(err)
            if args.update:
                write_expected(expected_path, diags)
                print(f"updated {os.path.relpath(expected_path, ROOT)} ({len(diags)} diagnostics)")
                continue
            expected = read_expected(expected_path)
            if code == 0:
                fail(name, "expected a non-zero exit code")
                continue
            if not diags:
                fail(name, "expected diagnostics on stderr, got none")
                continue
            problems = check_expected(expected, diags)
            for problem in problems:
                fail(name, problem)
            if not problems and args.verbose:
                print(f"PASS {name}")

    print()
    if args.update:
        print(f"snapshots updated for {total} tests")
        return 0
    print(f"{total - failed}/{total} tests passed")
    if failures:
        print("\nfailures:")
        for failure in failures:
            print("  " + failure)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
