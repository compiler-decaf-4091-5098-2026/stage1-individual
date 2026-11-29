package decaf;

import java.util.List;

import static decaf.Token.Kind.*;

final class Parser {
    private final List<Token> tokens;
    private int next;

    Parser(List<Token> tokens) {
        this.tokens = tokens;
    }

    Program parse() {
        Token returnType = expect(VOID, "'void'");
        Token name = expect(IDENTIFIER, "method name");
        expect(LEFT_PAREN, "'('");
        expect(RIGHT_PAREN, "')'");
        expect(LEFT_BRACE, "'{'");
        expect(RIGHT_BRACE, "'}'");
        expect(EOF, "end of file");
        return new Program(new Method(returnType.lexeme(), name.lexeme(), new Block()));
    }

    private Token expect(Token.Kind kind, String expected) {
        Token token = tokens.get(next);
        if (token.kind() != kind) {
            String found = token.kind() == EOF ? "end of file" : "'" + token.lexeme() + "'";
            throw new IllegalArgumentException(token.position() + ": expected " + expected + ", found " + found);
        }
        next++;
        return token;
    }

    record Program(Method method) {}

    record Method(String returnType, String name, Block body) {}

    record Block() {}
}
