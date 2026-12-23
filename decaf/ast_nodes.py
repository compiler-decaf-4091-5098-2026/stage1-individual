"""AST node definitions for Decaf (stage 1)."""

from dataclasses import dataclass, field
from typing import Optional


@dataclass
class Node:
    line: int
    col: int


@dataclass
class Program(Node):
    imports: list = field(default_factory=list)   # [ImportDecl]
    fields: list = field(default_factory=list)    # [FieldDecl]
    methods: list = field(default_factory=list)   # [MethodDecl]


@dataclass
class ImportDecl(Node):
    name: str = ''


@dataclass
class FieldEntry(Node):
    """One declarator: `id` or `id[size]`."""
    name: str = ''
    size: Optional[str] = None    # INTLITERAL text (verbatim), None for scalar


@dataclass
class FieldDecl(Node):
    type_name: str = ''           # 'int' | 'long' | 'bool'
    entries: list = field(default_factory=list)   # [FieldEntry]


@dataclass
class Param(Node):
    type_name: str = ''
    name: str = ''


@dataclass
class MethodDecl(Node):
    return_type: str = ''         # 'int' | 'long' | 'bool' | 'void'
    name: str = ''
    params: list = field(default_factory=list)    # [Param]
    block: Optional['Block'] = None


@dataclass
class Block(Node):
    fields: list = field(default_factory=list)    # [FieldDecl]
    stmts: list = field(default_factory=list)     # [Stmt]


# --- locations ---

@dataclass
class VarLocation(Node):
    name: str = ''


@dataclass
class ArrayLocation(Node):
    name: str = ''
    index: object = None          # Expr


# --- expressions ---

@dataclass
class IntLiteral(Node):
    text: str = ''                # verbatim, not interpreted


@dataclass
class LongLiteral(Node):
    text: str = ''                # verbatim, not interpreted


@dataclass
class CharLiteral(Node):
    text: str = ''                # with quotes, verbatim


@dataclass
class StringLiteral(Node):
    text: str = ''                # with quotes, verbatim


@dataclass
class BoolLiteral(Node):
    value: str = ''               # 'true' | 'false'


@dataclass
class LocationExpr(Node):
    location: object = None


@dataclass
class CallExpr(Node):
    name: str = ''
    args: list = field(default_factory=list)      # [Expr|StringLiteral]


@dataclass
class CastExpr(Node):
    type_name: str = ''           # 'int' | 'long'
    operand: object = None


@dataclass
class LenExpr(Node):
    name: str = ''


@dataclass
class BinaryExpr(Node):
    op: str = ''
    left: object = None
    right: object = None


@dataclass
class UnaryMinus(Node):
    operand: object = None


@dataclass
class NotExpr(Node):
    operand: object = None


# --- statements ---

@dataclass
class AssignStmt(Node):
    location: object = None
    op: str = ''                  # '=' | '+=' | ... | '++' | '--'
    value: object = None          # Expr, or None for ++/--


@dataclass
class CallStmt(Node):
    call: object = None           # CallExpr


@dataclass
class IfStmt(Node):
    cond: object = None
    then_block: object = None
    else_block: object = None     # Block or None


@dataclass
class WhileStmt(Node):
    cond: object = None
    body: object = None


@dataclass
class ForStmt(Node):
    var: str = ''
    init: object = None
    cond: object = None
    update: object = None         # AssignStmt without ';'
    body: object = None


@dataclass
class ReturnStmt(Node):
    value: object = None          # Expr or None


@dataclass
class BreakStmt(Node):
    pass


@dataclass
class ContinueStmt(Node):
    pass
