#!/usr/bin/env python3
"""Decaf compiler driver. See decaf/driver.py for the full usage:
-t scan|parse|ir|cfg|asm (assembly), -O const,cp,dce,all,-name, -o <file>.
"""

import sys

from decaf.driver import main

if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
