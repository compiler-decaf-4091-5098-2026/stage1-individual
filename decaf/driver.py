#!/usr/bin/env python3
"""Decaf compiler driver.

Usage:
  decaf.py -t scan  <file.decaf>            print the token table
  decaf.py -t parse <file.decaf>            parse + semantic checks
  decaf.py -t ir    <file.decaf>            print the IR tree
  decaf.py -t cfg   <file.decaf> [-O spec]  print the low-level IR / CFG
  decaf.py -t asm   <file.decaf> [-O spec] [-o out.s]
  decaf.py -t assembly                          (alias of asm)

-O spec: comma list of optimization names: const, cp, dce, all;
"-name" removes a pass, e.g. -O all,-cp. Without -O no optimizations run.
"""

import os
import sys

from decaf import codegen, ir, opt, semantic
from decaf.lexer import scan
from decaf.parser import Parser

_STAGES = frozenset(('scan', 'parse', 'ir', 'cfg', 'asm', 'assembly'))

_TYPED_KINDS = frozenset((
    'IDENTIFIER', 'INTLITERAL', 'LONGLITERAL', 'CHARLITERAL',
    'STRINGLITERAL', 'BOOLEANLITERAL',
))


def _parse_argv(argv):
    stage = opt_spec = out = path = None
    i = 0
    while i < len(argv):
        a = argv[i]
        if a in ('-t', '-O', '-o'):
            if i + 1 >= len(argv):
                return None
            if a == '-t':
                stage = argv[i + 1]
            elif a == '-O':
                opt_spec = argv[i + 1]
            else:
                out = argv[i + 1]
            i += 2
        elif a.startswith('-') or path is not None:
            return None
        else:
            path = a
            i += 1
    return stage, opt_spec, out, path


def _report(parser_errors):
    for msg, _, _ in parser_errors:
        print(msg, file=sys.stderr)


def main(argv):
    args = _parse_argv(argv)
    if args is None:
        stage = opt_spec = out = path = None
    else:
        stage, opt_spec, out, path = args
    if stage not in _STAGES or path is None:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    try:
        with open(path, encoding='utf-8') as f:
            src = f.read()
    except OSError as exc:
        print(f'error: cannot read {path}: {exc}', file=sys.stderr)
        return 2
    opts = opt.parse_flags(opt_spec) if opt_spec else set()

    events = scan(src, filename=path)
    if stage == 'scan':
        for ev in events:
            if ev.kind == 'error':
                print(ev.message, file=sys.stderr)
            else:
                tok = ev.token
                if tok.kind in _TYPED_KINDS:
                    print(f'{tok.line} {tok.kind} {tok.text}')
                else:
                    print(f'{tok.line} {tok.text}')
        return 0

    tokens = [ev.token for ev in events if ev.kind == 'token']
    parser = Parser(tokens, path)
    program = parser.parse_program()
    _report(parser.errors)
    if stage == 'ir':
        if not parser.errors:
            print(ir.dump(program))
        return 1 if parser.errors else 0

    semantic_errors = []
    if not parser.errors:
        semantic_errors = semantic.Checker(program, path).run()
        for msg in semantic_errors:
            print(msg, file=sys.stderr)
    if parser.errors or semantic_errors:
        return 1
    if stage == 'cfg':
        print(codegen.Codegen(program, opts).generate().cfg())
        return 0
    if stage not in ('asm', 'assembly'):
        return 0
    text = codegen.generate_asm(program, opts)
    out_path = out or os.path.splitext(path)[0] + '.s'
    with open(out_path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)
    print(out_path)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
