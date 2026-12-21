#!/usr/bin/env python3
"""Собирает один Decaf с разными проходами и сравнивает время выполнения."""

import argparse
import os
from pathlib import Path
import statistics
import subprocess
import tempfile
from time import perf_counter


ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", nargs="?", type=Path, default=ROOT / "tests/benchmark.decaf")
    parser.add_argument("--runs", type=int, default=7)
    args = parser.parse_args()
    if args.runs < 1:
        parser.error("--runs must be positive")

    configurations = {
        "baseline": "-all",
        "lab4": "copy,cse,dce",
        "lab5 const+branch": "copy,cse,dce,const,branch",
        "lab5 reg": "copy,cse,dce,reg",
        "lab5 all": "all",
    }
    expected_output = None
    with tempfile.TemporaryDirectory(prefix="decaf-benchmark-") as path:
        directory = Path(path)
        rows = []
        for name, flags in configurations.items():
            asm = directory / "bench.s"
            executable = directory / "bench"
            subprocess.run([ROOT / "run.sh", args.source, "-o", asm, "-O", flags], check=True)
            subprocess.run([os.environ.get("CC", "gcc"), asm, "-o", executable], check=True)

            warmup = subprocess.check_output([executable])
            if expected_output is None:
                expected_output = warmup
            if warmup != expected_output:
                raise RuntimeError(f"Different output for {name}: {warmup!r}")
            timings = []
            for _ in range(args.runs):
                start = perf_counter()
                output = subprocess.check_output([executable])
                timings.append(perf_counter() - start)
                if output != expected_output:
                    raise RuntimeError(f"Different output for {name}: {output!r}")
            rows.append((name, statistics.median(timings)))

        baseline = rows[0][1]
        print(f"Output: {expected_output.decode().strip()}")
        for name, median in rows:
            print(f"{name:20} {median * 1000:8.2f} ms  {baseline / median:5.2f}x")


if __name__ == "__main__":
    main()
