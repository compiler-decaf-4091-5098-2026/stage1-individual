"""IR tree dump (debug output for stage 2).

The AST built by the parser is the compiler's IR: its class hierarchy
mirrors the recommended Ir* layout from the assignment (BinaryExpr
<-> IrBinopExpr, AssignStmt <-> IrAssignStmt, ...). This module renders
that tree as indented lines with source coordinates for debugging.
"""

from . import ast_nodes as A


def dump(program):
    lines = []
    _dispatch(program, 'Program', lines, 0)
    return '\n'.join(lines)


def _node(obj, label, lines, depth):
    pos = f'  @{obj.line}:{obj.col}' if getattr(obj, 'line', None) else ''
    lines.append('  ' * depth + label + pos)
    return '  ' * (depth + 1)


def _list(items, name, lines, depth):
    for item in items:
        _dispatch(item, name, lines, depth)


def _dispatch(obj, label, lines, depth):
    pad = _node(obj, label, lines, depth)
    if isinstance(obj, A.Program):
        for imp in obj.imports:
            lines.append(f'{pad}import {imp.name} @{imp.line}:{imp.col}')
        _list(obj.fields, 'FieldDecl', lines, depth + 1)
        _list(obj.methods, 'MethodDecl', lines, depth + 1)
    elif isinstance(obj, A.FieldDecl):
        for e in obj.entries:
            size = f'[{e.size}]' if e.size else ''
            lines.append(f'{pad}{obj.type_name}{size} {e.name}'
                         f' @{e.line}:{e.col}')
    elif isinstance(obj, A.MethodDecl):
        params = ', '.join(f'{p.type_name} {p.name}' for p in obj.params)
        lines.append(f'{pad}{obj.return_type} {obj.name}({params})')
        _dispatch(obj.block, 'Block', lines, depth + 2)
    elif isinstance(obj, A.Block):
        _list(obj.fields, 'FieldDecl', lines, depth + 1)
        _list(obj.stmts, 'Stmt', lines, depth + 1)
    elif isinstance(obj, A.VarLocation):
        lines.append(f'{pad}var {obj.name}')
    elif isinstance(obj, A.ArrayLocation):
        lines.append(f'{pad}index {obj.name}')
        _dispatch(obj.index, 'Expr', lines, depth + 1)
    elif isinstance(obj, (A.IntLiteral, A.LongLiteral)):
        kind = 'long' if isinstance(obj, A.LongLiteral) else 'int'
        lines.append(f'{pad}literal {kind} {obj.text}')
    elif isinstance(obj, A.CharLiteral):
        lines.append(f'{pad}literal char {obj.text}')
    elif isinstance(obj, A.StringLiteral):
        lines.append(f'{pad}literal string {obj.text}')
    elif isinstance(obj, A.BoolLiteral):
        lines.append(f'{pad}literal bool {obj.value}')
    elif isinstance(obj, A.LocationExpr):
        _dispatch(obj.location, 'Location', lines, depth + 1)
    elif isinstance(obj, A.CallExpr):
        lines.append(f'{pad}call {obj.name}')
        _list(obj.args, 'Arg', lines, depth + 1)
    elif isinstance(obj, A.CastExpr):
        lines.append(f'{pad}cast {obj.type_name}')
        _dispatch(obj.operand, 'Expr', lines, depth + 1)
    elif isinstance(obj, A.LenExpr):
        lines.append(f'{pad}len {obj.name}')
    elif isinstance(obj, A.BinaryExpr):
        lines.append(f'{pad}binop {obj.op}')
        _dispatch(obj.left, 'Expr', lines, depth + 1)
        _dispatch(obj.right, 'Expr', lines, depth + 1)
    elif isinstance(obj, A.UnaryMinus):
        lines.append(f'{pad}neg')
        _dispatch(obj.operand, 'Expr', lines, depth + 1)
    elif isinstance(obj, A.NotExpr):
        lines.append(f'{pad}not')
        _dispatch(obj.operand, 'Expr', lines, depth + 1)
    elif isinstance(obj, A.AssignStmt):
        lines.append(f'{pad}assign {obj.op}')
        _dispatch(obj.location, 'Location', lines, depth + 1)
        if obj.value is not None:
            _dispatch(obj.value, 'Expr', lines, depth + 1)
    elif isinstance(obj, A.CallStmt):
        _dispatch(obj.call, 'Call', lines, depth + 1)
    elif isinstance(obj, A.IfStmt):
        _dispatch(obj.cond, 'Cond', lines, depth + 1)
        _dispatch(obj.then_block, 'Then', lines, depth + 1)
        if obj.else_block is not None:
            _dispatch(obj.else_block, 'Else', lines, depth + 1)
    elif isinstance(obj, A.WhileStmt):
        _dispatch(obj.cond, 'Cond', lines, depth + 1)
        _dispatch(obj.body, 'Body', lines, depth + 1)
    elif isinstance(obj, A.ForStmt):
        lines.append(f'{pad}loop var {obj.var}')
        _dispatch(obj.init, 'Init', lines, depth + 1)
        _dispatch(obj.cond, 'Cond', lines, depth + 1)
        _dispatch(obj.update, 'Update', lines, depth + 1)
        _dispatch(obj.body, 'Body', lines, depth + 1)
    elif isinstance(obj, A.ReturnStmt):
        if obj.value is not None:
            _dispatch(obj.value, 'Expr', lines, depth + 1)
    # Break/Continue/ImportDecl carry no children
