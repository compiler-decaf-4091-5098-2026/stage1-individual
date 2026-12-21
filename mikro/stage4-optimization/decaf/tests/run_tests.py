#!/usr/bin/env python3
"""Test runner for the Decaf compiler (stage 4).

The suite has three groups:

* tests/valid/*.decaf   -- the compiler must generate assembly, gcc must
                           assemble and link it, and the produced binary must
                           print exactly the text stored in <name>.out;
* tests/runtime/*.decaf -- the program must fail at run time: <name>.exit holds
                           the expected exit code and <name>.err a substring of
                           the diagnostic printed on stderr;
* tests/invalid, tests/syntax -- semantic/syntax errors must be reported at the
                           positions recorded in <name>.expected.

Stage 4 adds the optimizer: ``--optimize`` compiles all tests with ``-O``, and
tests/optimize/*.decaf are always checked against their ``<name>.ir`` snapshot
(the ``-t opt`` dump) and their ``.out``.

Usage:
    python3 tests/run_tests.py [--compiler PATH] [--cc gcc] [--optimize]
                               [--update] [--verbose]

On Windows this script needs a Linux toolchain (gcc); run it inside WSL:
    wsl -d Ubuntu -- python3 /mnt/c/.../stage4-optimization/decaf/tests/run_tests.py
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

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


def parse_diagnostics(stderr):
    diags = []
    for line in stderr.splitlines():
        match = DIAG_RE.match(line)
        if match:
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


def read_text(path, default=None):
    if not os.path.isfile(path):
        return default
    with open(path, encoding="utf-8") as handle:
        return handle.read()


def write_text(path, text):
    with open(path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(text)


class Runner:
    def __init__(self, compiler, cc, workdir, update, verbose, optimize=False):
        self.compiler = compiler
        self.cc = cc
        self.workdir = workdir
        self.update = update
        self.verbose = verbose
        self.optimize = optimize
        self.total = 0
        self.failed = 0
        self.failures = []

    def opt_flags(self):
        return ["-O"] if self.optimize else []

    def fail(self, name, message):
        self.failed += 1
        self.failures.append(f"{name}: {message}")
        print(f"FAIL {name}: {message}")

    def build_and_run(self, name, path, check_stdout=True):
        base = os.path.splitext(name)[0]
        asm_path = os.path.join(self.workdir, base + ".s")
        exe_path = os.path.join(self.workdir, base + ".bin")
        proc = subprocess.run(
            [self.compiler] + self.opt_flags() + ["-S", path, "-o", asm_path],
            capture_output=True, text=True, timeout=60,
        )
        if proc.returncode != 0:
            self.fail(name, f"code generation failed: {proc.stderr.strip()}")
            return None
        if not os.path.isfile(asm_path) or os.path.getsize(asm_path) == 0:
            self.fail(name, "the compiler produced an empty assembly file")
            return None
        build = subprocess.run(
            [self.cc, "-o", exe_path, asm_path],
            capture_output=True, text=True, timeout=120,
        )
        if build.returncode != 0:
            self.fail(name, f"gcc failed: {build.stderr.strip()[:800]}")
            return None
        stdin_data = read_text(os.path.splitext(path)[0] + ".in", "")
        try:
            run = subprocess.run(
                [exe_path], input=stdin_data, capture_output=True, text=True, timeout=30,
            )
        except subprocess.TimeoutExpired:
            self.fail(name, "program timed out")
            return None
        return run

    def run_valid(self, name, path):
        self.total += 1
        base = os.path.splitext(name)[0]
        # The CFG stage must work for every legal program as well.
        cfg = subprocess.run([self.compiler] + self.opt_flags() + ["-t", "cfg", path],
                             capture_output=True, text=True, timeout=60)
        if cfg.returncode != 0 or "=== CFG ===" not in cfg.stdout:
            self.fail(name, f"CFG stage failed: {cfg.stderr.strip()}")
            return
        run = self.build_and_run(name, path)
        if run is None:
            return
        stem = os.path.splitext(path)[0]
        expected_out_path = stem + ".out"
        expected_exit_path = stem + ".exit"
        expected_exit = 0
        if os.path.isfile(expected_exit_path):
            expected_exit = int(read_text(expected_exit_path).strip())
        if self.update:
            write_text(expected_out_path, run.stdout)
            if run.returncode != 0:
                write_text(expected_exit_path, str(run.returncode) + "\n")
            elif os.path.isfile(expected_exit_path):
                os.remove(expected_exit_path)
            print(f"updated {os.path.relpath(expected_out_path, ROOT)}")
            return
        expected_out = read_text(expected_out_path, "")
        if run.stdout != expected_out:
            self.fail(name, f"stdout mismatch:\n--- expected ---\n{expected_out}"
                            f"--- actual ---\n{run.stdout}")
            return
        if run.returncode != expected_exit:
            self.fail(name, f"expected exit code {expected_exit}, got {run.returncode}")
            return
        if run.stderr:
            self.fail(name, f"unexpected stderr: {run.stderr.strip()}")
            return
        if self.verbose:
            print(f"PASS {name}")

    def run_runtime(self, name, path):
        self.total += 1
        base = os.path.splitext(name)[0]
        run = self.build_and_run(name, path)
        if run is None:
            return
        stem = os.path.splitext(path)[0]
        expected_exit = int(read_text(stem + ".exit", "1").strip())
        expected_err = read_text(stem + ".err", "")
        if run.returncode != expected_exit:
            self.fail(name, f"expected exit code {expected_exit}, got {run.returncode}")
            return
        if expected_err and expected_err.strip() not in run.stderr:
            self.fail(name, f"stderr does not contain {expected_err.strip()!r}: {run.stderr!r}")
            return
        if self.verbose:
            print(f"PASS {name}")

    def run_optimization(self, name, path):
        """tests/optimize/*.decaf: check the optimizer explicitly.

        The optimized IR must match <name>.ir (the -t opt dump), and the
        compiled program must still print <name>.out.
        """
        self.total += 1
        stem = os.path.splitext(path)[0]
        dump = subprocess.run([self.compiler, "-t", "opt", path],
                              capture_output=True, text=True, timeout=60)
        if dump.returncode != 0:
            self.fail(name, f"optimizer failed: {dump.stderr.strip()}")
            return
        if self.update:
            write_text(stem + ".ir", dump.stdout)
            previous = self.optimize
            self.optimize = True
            run = self.build_and_run(name, path)
            self.optimize = previous
            if run is not None:
                write_text(stem + ".out", run.stdout)
            print(f"updated {os.path.relpath(stem + '.ir', ROOT)}")
            return
        expected_ir = read_text(stem + ".ir", "")
        if dump.stdout != expected_ir:
            self.fail(name, "optimized IR mismatch:\n--- expected ---\n"
                            f"{expected_ir}--- actual ---\n{dump.stdout}")
            return
        previous = self.optimize
        self.optimize = True
        run = self.build_and_run(name, path)
        self.optimize = previous
        if run is None:
            return
        expected_out = read_text(stem + ".out", "")
        if run.stdout != expected_out:
            self.fail(name, f"stdout mismatch:\n--- expected ---\n{expected_out}"
                            f"--- actual ---\n{run.stdout}")
            return
        if run.returncode != 0:
            self.fail(name, f"expected exit code 0, got {run.returncode}")
            return
        if run.stderr:
            self.fail(name, f"unexpected stderr: {run.stderr.strip()}")
            return
        if self.verbose:
            print(f"PASS {name}")

    def run_rejected(self, name, path):
        self.total += 1
        expected_path = os.path.splitext(path)[0] + ".expected"
        proc = subprocess.run([self.compiler, path], capture_output=True, text=True, timeout=60)
        diags = parse_diagnostics(proc.stderr)
        if self.update:
            write_expected(expected_path, diags)
            print(f"updated {os.path.relpath(expected_path, ROOT)} ({len(diags)} diagnostics)")
            return
        expected = read_expected(expected_path)
        if proc.returncode == 0:
            self.fail(name, "expected a non-zero exit code")
            return
        if not diags:
            self.fail(name, "expected diagnostics on stderr, got none")
            return
        problems = check_expected(expected, diags)
        for problem in problems:
            self.fail(name, problem)
        if not problems and self.verbose:
            print(f"PASS {name}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", help="path to the decaf executable")
    parser.add_argument("--cc", default="gcc", help="C compiler used to assemble and link")
    parser.add_argument("--update", action="store_true", help="rewrite .out/.expected snapshots")
    parser.add_argument("--verbose", action="store_true")
    parser.add_argument("--keep", action="store_true", help="keep the temporary build directory")
    parser.add_argument("--optimize", action="store_true",
                        help="compile with -O (run the whole suite in optimized mode)")
    args = parser.parse_args()

    compiler = find_compiler(args.compiler)
    if shutil.which(args.cc) is None:
        sys.exit(f"error: '{args.cc}' not found -- run this suite inside WSL or install gcc")

    workdir = tempfile.mkdtemp(prefix="decaf-tests-")
    runner = Runner(compiler, args.cc, workdir, args.update, args.verbose, args.optimize)
    try:
        valid_dir = os.path.join(HERE, "valid")
        for name in sorted(os.listdir(valid_dir)):
            if name.endswith(".decaf"):
                runner.run_valid(name, os.path.join(valid_dir, name))

        runtime_dir = os.path.join(HERE, "runtime")
        if os.path.isdir(runtime_dir):
            for name in sorted(os.listdir(runtime_dir)):
                if name.endswith(".decaf"):
                    runner.run_runtime(name, os.path.join(runtime_dir, name))

        optimize_dir = os.path.join(HERE, "optimize")
        if os.path.isdir(optimize_dir):
            for name in sorted(os.listdir(optimize_dir)):
                if name.endswith(".decaf"):
                    runner.run_optimization(name, os.path.join(optimize_dir, name))

        for folder in ("invalid", "syntax"):
            directory = os.path.join(HERE, folder)
            for name in sorted(os.listdir(directory)):
                if name.endswith(".decaf"):
                    runner.run_rejected(name, os.path.join(directory, name))
    finally:
        if args.keep:
            print(f"build directory kept: {workdir}")
        else:
            shutil.rmtree(workdir, ignore_errors=True)

    print()
    passed = runner.total - runner.failed
    if args.update:
        print(f"snapshots updated for {runner.total} tests")
        return 0
    print(f"{passed}/{runner.total} tests passed")
    if runner.failures:
        print("\nfailures:")
        for failure in runner.failures:
            print("  " + failure)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
