"""Run the compiler over every example program in examples/.

examples/valid/*   must parse clean (exit 0, no output)
examples/invalid/* must produce at least one error and a nonzero exit
"""

import sys
import os
import glob

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from decaf import driver

ROOT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                    'examples')


def test_all_valid_examples(tmp_path, capsys):
    for path in sorted(glob.glob(os.path.join(ROOT, 'valid', '*.decaf'))):
        rc = driver.main(['-t', 'parse', path])
        captured = capsys.readouterr()
        assert rc == 0, f'{path}: expected clean parse, got:\n{captured.err}'
        assert captured.out == '' and captured.err == '', path


def test_all_invalid_examples(tmp_path, capsys):
    for path in sorted(glob.glob(os.path.join(ROOT, 'invalid', '*.decaf'))):
        rc = driver.main(['-t', 'parse', path])
        err = capsys.readouterr().err
        assert rc != 0, f'{path}: expected nonzero exit'
        assert err.count(': error:') >= 1, f'{path}: expected >= 1 error'


def test_scan_runs_on_all_examples(capsys):
    for path in sorted(glob.glob(os.path.join(ROOT, '*', '*.decaf'))):
        rc = driver.main(['-t', 'scan', path])
        assert rc == 0, path
        capsys.readouterr()  # drain output
