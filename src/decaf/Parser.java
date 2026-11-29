package decaf;

import java.util.ArrayList;
import java.util.List;

import static decaf.Token.Kind.*;

final class Parser {
    private final List<Token> tokens;
    private int next;

    Parser(List<Token> tokens) {
        this.tokens = tokens;
    }

    Program parse() {
        List<String> imports = new ArrayList<>();
        while (match(IMPORT)) {
            imports.add(expect(IDENTIFIER, "import name").lexeme());
            expect(SEMICOLON, "';'");
        }

        List<Declaration> fields = new ArrayList<>();
        List<Method> methods = new ArrayList<>();
        while (at(VOID) || isType(peek().kind())) {
            Token type = advance();
            Token name = expect(IDENTIFIER, "field or method name");
            if (type.kind() == VOID || at(LEFT_PAREN) || !methods.isEmpty()) {
                methods.add(parseMethod(type, name));
            } else {
                fields.addAll(parseDeclarations(type, name));
            }
        }
        expect(EOF, "end of file");
        return new Program(List.copyOf(imports), List.copyOf(fields), List.copyOf(methods));
    }

    private Method parseMethod(Token type, Token name) {
        expect(LEFT_PAREN, "'('");
        List<Parameter> parameters = new ArrayList<>();
        if (!at(RIGHT_PAREN)) {
            do {
                Token parameterType = expectType();
                Token parameterName = expect(IDENTIFIER, "parameter name");
                parameters.add(new Parameter(parameterType.lexeme(), parameterName.lexeme()));
            } while (match(COMMA));
        }
        expect(RIGHT_PAREN, "')'");
        return new Method(type.lexeme(), name.lexeme(), List.copyOf(parameters), parseBlock());
    }

    private List<Declaration> parseDeclarations(Token type, Token firstName) {
        List<Declaration> declarations = new ArrayList<>();
        Token name = firstName;
        while (true) {
            IntegerLiteral size = null;
            if (match(LEFT_BRACKET)) {
                size = new IntegerLiteral(expect(INTEGER_LITERAL, "integer array size").lexeme());
                expect(RIGHT_BRACKET, "']'");
            }
            declarations.add(new Declaration(type.lexeme(), name.lexeme(), size));
            if (!match(COMMA)) {
                break;
            }
            name = expect(IDENTIFIER, "variable name");
        }
        expect(SEMICOLON, "';'");
        return declarations;
    }

    private Block parseBlock() {
        expect(LEFT_BRACE, "'{'");
        List<Declaration> declarations = new ArrayList<>();
        while (isType(peek().kind())) {
            Token type = advance();
            declarations.addAll(parseDeclarations(type, expect(IDENTIFIER, "variable name")));
        }

        List<Statement> statements = new ArrayList<>();
        while (!at(RIGHT_BRACE) && !at(EOF)) {
            statements.add(parseStatement());
        }
        expect(RIGHT_BRACE, "'}'");
        return new Block(List.copyOf(declarations), List.copyOf(statements));
    }

    private Statement parseStatement() {
        return switch (peek().kind()) {
            case IDENTIFIER -> parseIdentifierStatement();
            case IF -> parseIf();
            case FOR -> parseFor();
            case WHILE -> {
                advance();
                Expression condition = parseParenthesizedExpression();
                yield new WhileStatement(condition, parseBlock());
            }
            case RETURN -> {
                advance();
                Expression value = at(SEMICOLON) ? null : parseExpression(1);
                expect(SEMICOLON, "';'");
                yield new ReturnStatement(value);
            }
            case BREAK, CONTINUE -> {
                Token keyword = advance();
                expect(SEMICOLON, "';'");
                yield new LoopControl(keyword.lexeme());
            }
            default -> throw expected("statement or '}'");
        };
    }

    private Statement parseIdentifierStatement() {
        String name = expect(IDENTIFIER, "identifier").lexeme();
        Statement statement = at(LEFT_PAREN)
                ? new CallStatement(parseCall(name))
                : parseUpdate(parseLocation(name));
        expect(SEMICOLON, "';'");
        return statement;
    }

    private IfStatement parseIf() {
        expect(IF, "'if'");
        Expression condition = parseParenthesizedExpression();
        Block thenBlock = parseBlock();
        Block elseBlock = match(ELSE) ? parseBlock() : null;
        return new IfStatement(condition, thenBlock, elseBlock);
    }

    private ForStatement parseFor() {
        expect(FOR, "'for'");
        expect(LEFT_PAREN, "'('");
        Variable variable = new Variable(expect(IDENTIFIER, "loop variable").lexeme());
        Token equals = expect(ASSIGN, "'='");
        Assignment initializer = new Assignment(variable, equals.lexeme(), parseExpression(1));
        expect(SEMICOLON, "';'");
        Expression condition = parseExpression(1);
        expect(SEMICOLON, "';'");
        String target = expect(IDENTIFIER, "update target").lexeme();
        Update update = parseUpdate(parseLocation(target));
        expect(RIGHT_PAREN, "')'");
        return new ForStatement(initializer, condition, update, parseBlock());
    }

    private Update parseUpdate(Location target) {
        return switch (peek().kind()) {
            case ASSIGN, PLUS_ASSIGN, MINUS_ASSIGN, STAR_ASSIGN, SLASH_ASSIGN, PERCENT_ASSIGN -> {
                Token operator = advance();
                yield new Assignment(target, operator.lexeme(), parseExpression(1));
            }
            case INCREMENT, DECREMENT -> new Increment(target, advance().lexeme());
            default -> throw expected("assignment or increment operator");
        };
    }

    private Location parseLocation(String name) {
        if (match(LEFT_BRACKET)) {
            Expression index = parseExpression(1);
            expect(RIGHT_BRACKET, "']'");
            return new ArrayElement(name, index);
        }
        return new Variable(name);
    }

    private Call parseCall(String name) {
        expect(LEFT_PAREN, "'('");
        List<CallArgument> arguments = new ArrayList<>();
        if (!at(RIGHT_PAREN)) {
            do {
                if (at(STRING_LITERAL)) {
                    arguments.add(new StringLiteral(advance().lexeme()));
                } else {
                    arguments.add(parseExpression(1));
                }
            } while (match(COMMA));
        }
        expect(RIGHT_PAREN, "')'");
        return new Call(name, List.copyOf(arguments));
    }

    private Expression parseParenthesizedExpression() {
        expect(LEFT_PAREN, "'('");
        Expression expression = parseExpression(1);
        expect(RIGHT_PAREN, "')'");
        return expression;
    }

    private Expression parseExpression(int minimumPrecedence) {
        Expression left = parsePrefix();
        int precedence = binaryPrecedence(peek().kind());
        while (precedence >= minimumPrecedence) {
            Token operator = advance();
            Expression right = parseExpression(precedence + 1);
            left = new BinaryExpression(left, operator.lexeme(), right);
            precedence = binaryPrecedence(peek().kind());
        }
        return left;
    }

    private Expression parsePrefix() {
        return switch (peek().kind()) {
            case MINUS, NOT -> new UnaryExpression(advance().lexeme(), parsePrefix());
            case INT, LONG -> new Cast(advance().lexeme(), parseParenthesizedExpression());
            case LEN -> {
                advance();
                expect(LEFT_PAREN, "'('");
                String name = expect(IDENTIFIER, "array name").lexeme();
                expect(RIGHT_PAREN, "')'");
                yield new Length(name);
            }
            case LEFT_PAREN -> parseParenthesizedExpression();
            case IDENTIFIER -> {
                String name = advance().lexeme();
                yield at(LEFT_PAREN) ? parseCall(name) : parseLocation(name);
            }
            case INTEGER_LITERAL -> new IntegerLiteral(advance().lexeme());
            case LONG_LITERAL -> new LongLiteral(advance().lexeme());
            case CHAR_LITERAL -> new CharacterLiteral(advance().lexeme());
            case BOOL_LITERAL -> new BooleanLiteral(advance().lexeme().equals("true"));
            default -> throw expected("expression");
        };
    }

    private static int binaryPrecedence(Token.Kind kind) {
        return switch (kind) {
            case OR -> 1;
            case AND -> 2;
            case EQUAL, NOT_EQUAL -> 3;
            case LESS, LESS_EQUAL, GREATER, GREATER_EQUAL -> 4;
            case PLUS, MINUS -> 5;
            case STAR, SLASH, PERCENT -> 6;
            default -> 0;
        };
    }

    private static boolean isType(Token.Kind kind) {
        return kind == INT || kind == LONG || kind == BOOL;
    }

    private Token expectType() {
        if (!isType(peek().kind())) {
            throw expected("type");
        }
        return advance();
    }

    private Token peek() {
        return tokens.get(next);
    }

    private boolean at(Token.Kind kind) {
        return peek().kind() == kind;
    }

    private Token advance() {
        return tokens.get(next++);
    }

    private boolean match(Token.Kind kind) {
        if (!at(kind)) {
            return false;
        }
        advance();
        return true;
    }

    private Token expect(Token.Kind kind, String description) {
        if (!at(kind)) {
            throw expected(description);
        }
        return advance();
    }

    private IllegalArgumentException expected(String description) {
        Token token = peek();
        String found = token.kind() == EOF ? "end of file" : "'" + token.lexeme() + "'";
        return new IllegalArgumentException(token.position() + ": expected " + description + ", found " + found);
    }

    record Program(List<String> imports, List<Declaration> fields, List<Method> methods) {}

    record Method(String returnType, String name, List<Parameter> parameters, Block body) {}

    record Parameter(String type, String name) {}

    record Block(List<Declaration> declarations, List<Statement> statements) {}

    record Declaration(String type, String name, IntegerLiteral arraySize) {}

    sealed interface Statement permits Update, CallStatement, IfStatement, ForStatement, WhileStatement,
            ReturnStatement, LoopControl {}

    sealed interface Update extends Statement permits Assignment, Increment {}

    record Assignment(Location target, String operator, Expression value) implements Update {}

    record Increment(Location target, String operator) implements Update {}

    record CallStatement(Call call) implements Statement {}

    record IfStatement(Expression condition, Block thenBlock, Block elseBlock) implements Statement {}

    record ForStatement(Assignment initializer, Expression condition, Update update, Block body) implements Statement {}

    record WhileStatement(Expression condition, Block body) implements Statement {}

    record ReturnStatement(Expression value) implements Statement {}

    record LoopControl(String keyword) implements Statement {}

    sealed interface CallArgument permits Expression, StringLiteral {}

    sealed interface Expression extends CallArgument permits Location, Call, BinaryExpression, UnaryExpression,
            Cast, Length, IntegerLiteral, LongLiteral, CharacterLiteral, BooleanLiteral {}

    sealed interface Location extends Expression permits Variable, ArrayElement {}

    record Variable(String name) implements Location {}

    record ArrayElement(String name, Expression index) implements Location {}

    record Call(String name, List<CallArgument> arguments) implements Expression {}

    record BinaryExpression(Expression left, String operator, Expression right) implements Expression {}

    record UnaryExpression(String operator, Expression operand) implements Expression {}

    record Cast(String type, Expression operand) implements Expression {}

    record Length(String name) implements Expression {}

    record IntegerLiteral(String lexeme) implements Expression {}

    record LongLiteral(String lexeme) implements Expression {}

    record CharacterLiteral(String lexeme) implements Expression {}

    record BooleanLiteral(boolean value) implements Expression {}

    record StringLiteral(String lexeme) implements CallArgument {}
}
