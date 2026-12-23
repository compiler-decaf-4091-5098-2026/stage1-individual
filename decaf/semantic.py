"""Semantic analysis for Decaf (stage 2).

The AST built by the parser is the IR tree; this module walks it with a
chain of scopes (symbol tables) and checks the 23 semantic rules of the
language spec.

Error strategy: every problem is reported once and the affected node gets
the poison type ERROR, so enclosing expressions stay silent instead of
producing cascade messages. An undeclared identifier is reported on first
use only; a poison placeholder is inserted into the current scope so later
uses of the same name stay quiet too.
"""

from . import ast_nodes as A

INT, LONG, BOOL, VOID, STRING = 'int', 'long', 'bool', 'void', 'string'
ERROR = '<error>'          # poison type: "already reported, do not cascade"
_NUMERIC = (INT, LONG)
_INT_MIN, _INT_MAX = -(2 ** 31), 2 ** 31 - 1
_LONG_MIN, _LONG_MAX = -(2 ** 63), 2 ** 63 - 1
_ARITH_OPS = frozenset(('+', '-', '*', '/', '%'))
_REL_OPS = frozenset(('<', '>', '<=', '>='))
_EQ_OPS = frozenset(('==', '!='))
_COMPOUND_OPS = frozenset(('+=', '-=', '*=', '/=', '%='))


def _parse_literal(text):
    """Parse a verbatim int/long literal ('0x..' or decimal, optional L)."""
    body = text[:-1] if text.endswith('L') else text
    try:
        return int(body, 16) if body[:2].lower() == '0x' else int(body, 10)
    except ValueError:
        return None


class VarSym:
    def __init__(self, name, type_name, line, col):
        self.name = name
        self.type = type_name        # 'int' | 'int[]' | ...
        self.line = line
        self.col = col


class MethodSym:
    def __init__(self, name, ret, param_types, line, col, is_import=False):
        self.name = name
        self.ret = ret
        self.param_types = param_types   # list; None for imports (unchecked)
        self.line = line
        self.col = col
        self.is_import = is_import


class PoisonSym:
    """Placeholder for a name already reported as undeclared."""

    def __init__(self, name):
        self.name = name


class Scope:
    def __init__(self, parent=None):
        self.parent = parent
        self.table = {}

    def declare(self, sym):
        if sym.name in self.table:
            return False
        self.table[sym.name] = sym
        return True

    def resolve(self, name):
        scope = self
        while scope:
            sym = scope.table.get(name)
            if sym is not None:
                return sym
            scope = scope.parent
        return None


class Checker:
    def __init__(self, program, filename='<input>'):
        self.prog = program
        self.filename = filename
        self.errors = []
        self.globals = Scope()
        self.method = None     # MethodSym of the method being checked
        self.loops = 0

    def run(self):
        self._collect_globals()
        self._check_methods()
        return self.errors

    # --- reporting ---

    def _error(self, node, msg):
        self.errors.append(f'{self.filename}:{node.line}:{node.col}: '
                           f'error: semantic: {msg}')

    # --- pass 1: globals ---

    def _collect_globals(self):
        for imp in self.prog.imports:
            sym = MethodSym(imp.name, INT, None, imp.line, imp.col,
                            is_import=True)
            if not self.globals.declare(sym):
                self._error(imp, f"identifier '{imp.name}' is already "
                                 f'declared in this scope')
        for field in self.prog.fields:
            self._declare_fields(field, self.globals)

    def _declare_fields(self, decl, scope):
        for entry in decl.entries:
            if entry.size is not None:
                size = _parse_literal(entry.size)
                if size is None or size < 1 or size > _INT_MAX:
                    self._error(entry, f"array size {entry.size} must be a "
                                       f'positive 32-bit integer')
                type_name = decl.type_name + '[]'
            else:
                type_name = decl.type_name
            sym = VarSym(entry.name, type_name, entry.line, entry.col)
            if not scope.declare(sym):
                self._error(entry, f"identifier '{entry.name}' is already "
                                   f'declared in this scope')

    # --- pass 2: methods ---

    def _check_methods(self):
        saw_main = False
        mains = 0
        for m in self.prog.methods:
            sym = MethodSym(m.name, m.return_type,
                            [p.type_name for p in m.params], m.line, m.col)
            if not self.globals.declare(sym):
                self._error(m, f"identifier '{m.name}' is already declared "
                               f'in this scope')
                continue
            self.method = sym
            self._check_body(m)
            if m.name == 'main':
                mains += 1
                if m.return_type == VOID and not m.params:
                    saw_main = True
                else:
                    self._error(m, "method 'main' must be void and take no "
                                   'parameters')
        if not saw_main and mains == 0:
            self._error(self.prog, 'program has no void main() method '
                                   'without parameters')

    def _check_body(self, m):
        env = Scope(self.globals)
        for p in m.params:
            if not env.declare(VarSym(p.name, p.type_name, p.line, p.col)):
                self._error(p, f"identifier '{p.name}' is already declared "
                               f'in this scope')
        # the top-level block shares the parameter scope (spec 4.2)
        for f in m.block.fields:
            self._declare_fields(f, env)
        for stmt in m.block.stmts:
            self._check_stmt(stmt, env)

    # --- statements ---

    def _check_block(self, block, parent):
        env = Scope(parent)
        for f in block.fields:
            self._declare_fields(f, env)
        for stmt in block.stmts:
            self._check_stmt(stmt, env)

    def _check_stmt(self, stmt, env):
        if isinstance(stmt, A.AssignStmt):
            self._check_assign(stmt, env)
        elif isinstance(stmt, A.CallStmt):
            self._call_type(stmt.call, env, as_expr=False)
        elif isinstance(stmt, A.IfStmt):
            self._need_bool(stmt.cond, env, 'if condition')
            self._check_block(stmt.then_block, env)
            if stmt.else_block is not None:
                self._check_block(stmt.else_block, env)
        elif isinstance(stmt, A.WhileStmt):
            self._need_bool(stmt.cond, env, 'while condition')
            self.loops += 1
            self._check_block(stmt.body, env)
            self.loops -= 1
        elif isinstance(stmt, A.ForStmt):
            self._check_for(stmt, env)
        elif isinstance(stmt, A.ReturnStmt):
            self._check_return(stmt, env)
        elif isinstance(stmt, (A.BreakStmt, A.ContinueStmt)):
            if self.loops == 0:
                kind = 'break' if isinstance(stmt, A.BreakStmt) else 'continue'
                self._error(stmt, f"'{kind}' outside of a loop")

    def _need_bool(self, expr, env, what):
        t = self._expr_type(expr, env)
        if t is not ERROR and t != BOOL:
            self._error(expr, f'{what} must be bool, got {t}')

    def _check_for(self, stmt, env):
        sym = env.resolve(stmt.var)
        loop_var_ok = False
        if sym is None:
            self._error(stmt, f"undeclared loop variable '{stmt.var}'")
            env.declare(PoisonSym(stmt.var))
        elif not isinstance(sym, PoisonSym):
            loop_var_ok = (isinstance(sym, VarSym) and sym.type in _NUMERIC)
            if not loop_var_ok:
                self._error(stmt, f"loop variable '{stmt.var}' must be int "
                                  f'or long')
        init_t = self._expr_type(stmt.init, env)
        if loop_var_ok and init_t not in (ERROR,) + _NUMERIC:
            self._error(stmt.init, f'loop variable {sym.type} cannot be '
                                   f'assigned {init_t}')
        self.loops += 1
        self._need_bool(stmt.cond, env, 'for condition')
        self._check_assign(stmt.update, env, semicolonless=True)
        self._check_block(stmt.body, env)
        self.loops -= 1

    def _check_return(self, stmt, env):
        ret = self.method.ret
        if stmt.value is None:
            if ret != VOID:
                self._error(stmt, f'method {ret} {self.method.name} must '
                                  f'return a value of type {ret}')
            return
        if ret == VOID:
            self._error(stmt, f'return with a value in void method '
                              f'{self.method.name}')
            self._expr_type(stmt.value, env)
            return
        t = self._expr_type(stmt.value, env)
        if t is not ERROR and t != ret:
            self._error(stmt.value, f'return type {t} does not match '
                                    f'declared return type {ret}')

    def _check_assign(self, stmt, env, semicolonless=False):
        loc_t = self._location_type(stmt.location, env, writable=True)
        if stmt.op in ('++', '--'):
            if loc_t is not ERROR and loc_t not in _NUMERIC:
                self._error(stmt.location, f"operand of '{stmt.op}' must be "
                                           f'int or long, got {loc_t}')
            return
        val_t = self._expr_type(stmt.value, env)
        if loc_t is ERROR or val_t is ERROR:
            return
        if stmt.op == '=':
            if loc_t != val_t:
                self._error(stmt, f'cannot assign {val_t} to location of '
                                  f'type {loc_t}')
        elif stmt.op in _COMPOUND_OPS:
            if loc_t not in _NUMERIC or val_t not in _NUMERIC or \
                    loc_t != val_t:
                self._error(stmt, f"operands of '{stmt.op}' must both be int "
                                  f'or both long, got {loc_t} and {val_t}')

    # --- locations ---

    def _location_type(self, loc, env, writable=False):
        if isinstance(loc, A.VarLocation):
            sym = env.resolve(loc.name)
            if sym is None:
                self._error(loc, f"undeclared identifier '{loc.name}'")
                env.declare(PoisonSym(loc.name))
                return ERROR
            if isinstance(sym, PoisonSym):
                return ERROR
            if not isinstance(sym, VarSym):
                self._error(loc, f"'{loc.name}' is a method, not a variable")
                return ERROR
            if writable and sym.type.endswith('[]'):
                self._error(loc, f"array '{loc.name}' cannot be assigned as "
                                 f'a whole')
                return ERROR
            return sym.type
        # ArrayLocation
        sym = env.resolve(loc.name)
        if sym is None:
            self._error(loc, f"undeclared identifier '{loc.name}'")
            env.declare(PoisonSym(loc.name))
        elif isinstance(sym, PoisonSym):
            pass
        elif not isinstance(sym, VarSym) or not sym.type.endswith('[]'):
            self._error(loc, f"'{loc.name}' is not an array")
        idx_t = self._expr_type(loc.index, env)
        if idx_t is not ERROR and idx_t != INT:
            self._error(loc.index, f'array index must be int, got {idx_t}')
        base = sym.type[:-2] if sym is not None and \
            isinstance(sym, VarSym) and sym.type.endswith('[]') else ERROR
        return base

    # --- expressions ---

    def _expr_type(self, expr, env):
        if isinstance(expr, (A.IntLiteral, A.LongLiteral)):
            self._check_literal_range(expr)
            return INT if isinstance(expr, A.IntLiteral) else LONG
        if isinstance(expr, A.CharLiteral):
            return INT
        if isinstance(expr, A.BoolLiteral):
            return BOOL
        if isinstance(expr, A.StringLiteral):
            return STRING
        if isinstance(expr, A.LocationExpr):
            return self._location_type(expr.location, env)
        if isinstance(expr, A.CallExpr):
            return self._call_type(expr, env, as_expr=True)
        if isinstance(expr, A.CastExpr):
            t = self._expr_type(expr.operand, env)
            if t is not ERROR and t not in _NUMERIC:
                self._error(expr, f'cannot cast {t} to {expr.type_name}')
            return expr.type_name
        if isinstance(expr, A.LenExpr):
            sym = env.resolve(expr.name)
            if sym is None:
                self._error(expr, f"undeclared identifier '{expr.name}'")
                env.declare(PoisonSym(expr.name))
            elif isinstance(sym, PoisonSym):
                pass
            elif not isinstance(sym, VarSym) or not sym.type.endswith('[]'):
                self._error(expr, f"operand of len() must be an array, "
                                  f"'{expr.name}' is not")
            return INT
        if isinstance(expr, A.UnaryMinus):
            operand = expr.operand
            if isinstance(operand, (A.IntLiteral, A.LongLiteral)):
                # fold `-lit` into a negative literal before the range check
                # so -2147483648 passes while 2147483648 alone does not
                value = _parse_literal(operand.text)
                is_long = isinstance(operand, A.LongLiteral)
                limit = -_LONG_MIN if is_long else -_INT_MIN
                if value is None or value > limit:
                    self._error(expr, f'integer literal -{operand.text} is '
                                      f'out of range')
                return LONG if is_long else INT
            t = self._expr_type(operand, env)
            if t is not ERROR and t not in _NUMERIC:
                self._error(expr, f'operand of unary minus must be int or '
                                  f'long, got {t}')
            return t
        if isinstance(expr, A.NotExpr):
            t = self._expr_type(expr.operand, env)
            if t is not ERROR and t != BOOL:
                self._error(expr, f"operand of '!' must be bool, got {t}")
            return BOOL
        if isinstance(expr, A.BinaryExpr):
            return self._binop_type(expr, env)
        return ERROR

    def _check_literal_range(self, lit):
        value = _parse_literal(lit.text)
        if isinstance(lit, A.LongLiteral):
            ok = value is not None and _LONG_MIN <= value <= _LONG_MAX
        else:
            ok = value is not None and _INT_MIN <= value <= _INT_MAX
        if not ok:
            self._error(lit, f'integer literal {lit.text} is out of range')

    def _binop_type(self, expr, env):
        lt = self._expr_type(expr.left, env)
        rt = self._expr_type(expr.right, env)
        op = expr.op
        if lt is ERROR or rt is ERROR:
            return ERROR
        if op in _ARITH_OPS or op in _REL_OPS:
            if lt not in _NUMERIC or rt not in _NUMERIC or lt != rt:
                self._error(expr, f"operands of '{op}' must both be int or "
                                  f'both long, got {lt} and {rt}')
                return ERROR
            return lt if op in _ARITH_OPS else BOOL
        if op in _EQ_OPS:
            if lt != rt or lt not in (INT, LONG, BOOL):
                self._error(expr, f"operands of '{op}' must be int, long or "
                                  f'bool of the same type, got {lt} and {rt}')
                return ERROR
            return BOOL
        # && ||
        if lt != BOOL or rt != BOOL:
            self._error(expr, f"operands of '{op}' must be bool, got {lt} "
                              f'and {rt}')
            return ERROR
        return BOOL

    def _call_type(self, call, env, as_expr):
        sym = env.resolve(call.name)
        if sym is None:
            self._error(call, f"undeclared method '{call.name}'")
            env.declare(PoisonSym(call.name))
            self._check_args(call, None, env)
            return ERROR
        if isinstance(sym, PoisonSym):
            self._check_args(call, None, env)
            return ERROR
        if not isinstance(sym, MethodSym):
            self._error(call, f"'{call.name}' is not a method")
            self._check_args(call, None, env)
            return ERROR
        self._check_args(call, sym, env)
        if as_expr and sym.ret == VOID:
            self._error(call, f"void method '{call.name}' cannot be used in "
                              f'an expression')
            return ERROR
        return sym.ret

    def _check_args(self, call, sym, env):
        if sym is not None and not sym.is_import and \
                len(call.args) != len(sym.param_types):
            self._error(call, f"method '{sym.name}' takes "
                              f'{len(sym.param_types)} argument(s), got '
                              f'{len(call.args)}')
        for i, arg in enumerate(call.args):
            if isinstance(arg, A.StringLiteral):
                if sym is not None and not sym.is_import:
                    self._error(arg, 'string literals can only be arguments '
                                     'of imported methods')
                continue
            t = self._expr_type(arg, env)
            if sym is None or sym.is_import or t is ERROR:
                continue
            if i < len(sym.param_types) and sym.param_types[i] != t:
                self._error(arg, f"argument {i + 1} of '{sym.name}' must be "
                                 f'{sym.param_types[i]}, got {t}')
