"""Recursive-descent parser for Decaf.

Builds an AST and recovers from syntax errors in panic mode: on error it
reports (message goes to the caller via `errors`) and skips tokens until
a synchronization point (`;`, `{`, `}` or a statement-starting keyword).

Expression precedence (high to low, from the spec):
  unary minus  >  !  >  casts int()/long()  >  * / %  >  + -  >
  < <= > >=  >  == !=  >  &&  >  ||
All binary operators are left-associative. The spec grammar itself is
ambiguous; this ladder encodes the precedence table.
"""

from . import ast_nodes as A

_TYPES = frozenset(('int', 'long', 'bool'))
_STMT_START = frozenset(('if', 'for', 'while', 'return', 'break', 'continue'))
_TOP_SYNC = frozenset(('import', 'void')) | _TYPES
_ASSIGN_OPS = frozenset(('=', '+=', '-=', '*=', '/=', '%='))
_REL_OPS = frozenset(('<', '>', '<=', '>='))
_EQ_OPS = frozenset(('==', '!='))


class _ParseError(Exception):
    def __init__(self, message, token):
        super().__init__(message)
        self.message = message
        self.token = token


class Parser:
    def __init__(self, tokens, filename='<input>'):
        self.tokens = tokens
        self.filename = filename
        self.pos = 0
        self.errors = []   # [(formatted_message, line, col)]

    # --- token plumbing ---

    def _peek(self):
        return self.tokens[self.pos] if self.pos < len(self.tokens) else None

    def _kind(self):
        tok = self._peek()
        return tok.kind if tok else None

    def _advance(self):
        tok = self._peek()
        if tok:
            self.pos += 1
        return tok

    def _accept(self, *kinds):
        if self._kind() in kinds:
            return self._advance()
        return None

    def _expect(self, kind, what=None):
        tok = self._peek()
        if tok and (tok.kind == kind or
                    (not isinstance(kind, str) and tok.kind in kind)):
            return self._advance()
        found = repr(tok.text) if tok else 'end of input'
        raise _ParseError(f"expected {what or repr(kind)}, found {found}", tok)

    def _error(self, msg, tok):
        raise _ParseError(msg, tok)

    def report(self, err):
        tok = err.token
        line, col = (tok.line, tok.col) if tok else (0, 0)
        self.errors.append((f'{self.filename}:{line}:{col}: error: syntax: {err.message}',
                            line, col))

    def _sync(self, stop):
        while True:
            k = self._kind()
            if k is None or k in stop:
                return
            self._advance()

    # --- grammar ---

    def parse_program(self):
        imports, fields, methods = [], [], []
        while True:
            try:
                if self._kind() == 'import':
                    imports.append(self._import_decl())
                elif self._kind() in _TYPES:
                    # `type id` starts both a field and a method; a '(' two
                    # tokens ahead means it is a method header
                    nxt = self.tokens[self.pos + 2] if self.pos + 2 < len(self.tokens) else None
                    if nxt is not None and nxt.kind == '(':
                        methods.append(self._method_decl())
                    else:
                        fields.append(self._field_decl())
                elif self._kind() == 'void':
                    methods.append(self._method_decl())
                elif self._kind() is None:
                    break
                else:
                    tok = self._peek()
                    self._error(f'unexpected token {tok.text!r} at top level', tok)
            except _ParseError as err:
                self.report(err)
                self._sync(_TOP_SYNC | {';'})
                self._accept(';')
        if self._kind() is not None:   # unreachable in practice, safety net
            tok = self._peek()
            self.report(_ParseError(f'unexpected token {tok.text!r}', tok))
        return A.Program(1, 1, imports, fields, methods)

    def _import_decl(self):
        imp = self._expect('import')
        name = self._expect('IDENTIFIER', 'identifier after import')
        self._expect(';', "';' after import")
        return A.ImportDecl(imp.line, imp.col, name.text)

    def _field_decl(self):
        type_tok = self._advance()   # caller checked it's a type
        entries = [self._field_entry()]
        while self._accept(','):
            entries.append(self._field_entry())
        self._expect(';', "';' after field declaration")
        return A.FieldDecl(type_tok.line, type_tok.col, type_tok.kind, entries)

    def _field_entry(self):
        name = self._expect('IDENTIFIER', 'identifier')
        entry = A.FieldEntry(name.line, name.col, name.text)
        if self._accept('['):
            size = self._expect('INTLITERAL', 'integer literal as array size')
            entry.size = size.text
            self._expect(']', "']'")
        return entry

    def _method_decl(self):
        void_tok = self._accept('void')
        if void_tok:
            ret = 'void'
            line, col = void_tok.line, void_tok.col
        else:
            tok = self._expect(_TYPES, 'type or void')
            ret = tok.kind
            line, col = tok.line, tok.col
        name = self._expect('IDENTIFIER', 'method name')
        self._expect('(', "'('")
        params = []
        if self._kind() in _TYPES:
            params.append(self._param())
            while self._accept(','):
                params.append(self._param())
        self._expect(')', "')'")
        block = self._block()
        return A.MethodDecl(line, col, ret, name.text, params, block)

    def _param(self):
        t = self._expect(_TYPES, 'parameter type')
        name = self._expect('IDENTIFIER', 'parameter name')
        return A.Param(t.line, t.col, t.kind, name.text)

    def _block(self):
        brace = self._expect('{', "'{'")
        block = A.Block(brace.line, brace.col)
        # NB: '{' must not be a sync point here — a bare block is not a
        # statement, so landing on one would loop forever.
        sync = {';', '}'} | _STMT_START
        while self._kind() in _TYPES:
            try:
                block.fields.append(self._field_decl())
            except _ParseError as err:
                self.report(err)
                self._sync(sync)
                self._accept(';')
        while self._kind() not in (None, '}'):
            try:
                block.stmts.append(self._statement())
            except _ParseError as err:
                self.report(err)
                self._sync(sync)
                self._accept(';')
        self._expect('}', "'}'")
        return block

    def _statement(self):
        k = self._kind()
        if k in _STMT_START:
            return self._keyword_statement()
        tok = self._peek()
        if k == 'IDENTIFIER':
            # location assign ;  |  method_call ;
            save = self.pos
            try:
                call = self._method_call()
                self._expect(';', "';' after method call")
                return A.CallStmt(tok.line, tok.col, call)
            except _ParseError:
                self.pos = save
            loc = self._location()
            return self._assign_tail(loc)
        self._error(f'unexpected token {tok.text!r}, expected a statement', tok)

    def _keyword_statement(self):
        tok = self._advance()
        k = tok.kind
        if k == 'if':
            self._expect('(', "'(' after if")
            cond = self._expr()
            self._expect(')', "')' after if condition")
            then = self._block()
            els = None
            if self._accept('else'):
                els = self._block()
            return A.IfStmt(tok.line, tok.col, cond, then, els)
        if k == 'while':
            self._expect('(', "'(' after while")
            cond = self._expr()
            self._expect(')', "')' after while condition")
            return A.WhileStmt(tok.line, tok.col, cond, self._block())
        if k == 'for':
            self._expect('(', "'(' after for")
            var = self._expect('IDENTIFIER', 'loop variable')
            self._expect('=', "'=' in for header")
            init = self._expr()
            self._expect(';', "';' in for header")
            cond = self._expr()
            self._expect(';', "';' in for header")
            update = self._for_update()
            self._expect(')', "')' after for header")
            return A.ForStmt(tok.line, tok.col, var.text, init, cond, update,
                             self._block())
        if k == 'return':
            value = None
            if self._kind() not in (None, ';', '}'):
                value = self._expr()
            self._expect(';', "';' after return")
            return A.ReturnStmt(tok.line, tok.col, value)
        if k == 'break':
            self._expect(';', "';' after break")
            return A.BreakStmt(tok.line, tok.col)
        # continue
        self._expect(';', "';' after continue")
        return A.ContinueStmt(tok.line, tok.col)

    def _for_update(self):
        loc = self._location()
        stmt = self._assign_tail(loc, semicolon=False)
        stmt.line, stmt.col = loc.line, loc.col
        return stmt

    def _assign_tail(self, loc, semicolon=True):
        """Parse `<assign_op> expr | <increment>` after a location."""
        op = self._peek()
        if op.kind == '++' or op.kind == '--':
            self._advance()
            if semicolon:
                self._expect(';', "';' after statement")
            return A.AssignStmt(loc.line, loc.col, loc, op.kind, None)
        if op.kind in _ASSIGN_OPS:
            self._advance()
            value = self._expr()
            if semicolon:
                self._expect(';', "';' after assignment")
            return A.AssignStmt(loc.line, loc.col, loc, op.kind, value)
        self._error(f"expected assignment operator, found {op.text!r}", op)

    def _method_call(self):
        name = self._expect('IDENTIFIER', 'method name')
        self._expect('(', "'('")
        args = []
        if self._kind() != ')':
            args.append(self._call_arg())
            while self._accept(','):
                args.append(self._call_arg())
        self._expect(')', "')' after call arguments")
        return A.CallExpr(name.line, name.col, name.text, args)

    def _call_arg(self):
        # string literal is legal only in calls (import args); it is not an expr
        if self._kind() == 'STRINGLITERAL':
            tok = self._advance()
            return A.StringLiteral(tok.line, tok.col, tok.text)
        return self._expr()

    def _location(self):
        name = self._expect('IDENTIFIER', 'identifier')
        if self._accept('['):
            index = self._expr()
            self._expect(']', "']'")
            return A.ArrayLocation(name.line, name.col, name.text, index)
        return A.VarLocation(name.line, name.col, name.text)

    # --- expressions: precedence ladder ---

    def _expr(self):
        return self._or_expr()

    def _or_expr(self):
        left = self._and_expr()
        while True:
            op = self._accept('||')
            if not op:
                return left
            left = A.BinaryExpr(op.line, op.col, '||', left, self._and_expr())

    def _and_expr(self):
        left = self._eq_expr()
        while True:
            op = self._accept('&&')
            if not op:
                return left
            left = A.BinaryExpr(op.line, op.col, '&&', left, self._eq_expr())

    def _eq_expr(self):
        left = self._rel_expr()
        while True:
            op = self._accept(*_EQ_OPS)
            if not op:
                return left
            left = A.BinaryExpr(op.line, op.col, op.kind, left, self._rel_expr())

    def _rel_expr(self):
        left = self._add_expr()
        while True:
            op = self._accept(*_REL_OPS)
            if not op:
                return left
            left = A.BinaryExpr(op.line, op.col, op.kind, left, self._add_expr())

    def _add_expr(self):
        left = self._mul_expr()
        while True:
            op = self._accept('+', '-')
            if not op:
                return left
            left = A.BinaryExpr(op.line, op.col, op.kind, left, self._mul_expr())

    def _mul_expr(self):
        left = self._unary_expr()
        while True:
            op = self._accept('*', '/', '%')
            if not op:
                return left
            left = A.BinaryExpr(op.line, op.col, op.kind, left, self._unary_expr())

    def _unary_expr(self):
        if self._accept('-'):
            op = self.tokens[self.pos - 1]
            return A.UnaryMinus(op.line, op.col, self._unary_expr())
        if self._accept('!'):
            op = self.tokens[self.pos - 1]
            return A.NotExpr(op.line, op.col, self._unary_expr())
        return self._primary()

    def _primary(self):
        tok = self._peek()
        if tok is None:
            self._error('unexpected end of input in expression', None)
        k = tok.kind
        if k == '(':
            self._advance()
            e = self._expr()
            self._expect(')', "')'")
            return e
        if k in ('int', 'long'):
            self._advance()
            self._expect('(', "'(' after cast type")
            operand = self._expr()
            self._expect(')', "')' after cast")
            return A.CastExpr(tok.line, tok.col, k, operand)
        if k == 'len':
            self._advance()
            self._expect('(', "'(' after len")
            name = self._expect('IDENTIFIER', 'array name in len()')
            self._expect(')', "')'")
            return A.LenExpr(tok.line, tok.col, name.text)
        if k == 'INTLITERAL':
            self._advance()
            return A.IntLiteral(tok.line, tok.col, tok.text)
        if k == 'LONGLITERAL':
            self._advance()
            return A.LongLiteral(tok.line, tok.col, tok.text)
        if k == 'CHARLITERAL':
            self._advance()
            return A.CharLiteral(tok.line, tok.col, tok.text)
        if k == 'BOOLEANLITERAL':
            self._advance()
            return A.BoolLiteral(tok.line, tok.col, tok.text)
        if k == 'IDENTIFIER':
            save = self.pos
            try:
                return self._method_call()
            except _ParseError:
                self.pos = save
            return A.LocationExpr(tok.line, tok.col, self._location())
        self._error(f'unexpected token {tok.text!r} in expression', tok)
