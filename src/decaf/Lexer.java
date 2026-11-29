package decaf;

import java.util.ArrayList;
import java.util.List;

import static decaf.Token.Kind.*;

final class Lexer {
    List<Token> scan(String source) {
        source = source.replace("\r\n", "\n").replace('\r', '\n');
        List<Token> tokens = new ArrayList<>();
        int offset = 0;
        int line = 1;
        int column = 1;

        while (offset < source.length()) {
            char current = source.charAt(offset);
            if (current == '\n') {
                offset++;
                line++;
                column = 1;
                continue;
            }
            if (current == ' ' || current == '\t' || current == '\f') {
                offset++;
                column++;
                continue;
            }

            int start = offset++;
            Token.Kind kind;
            if (isIdentifierStart(current)) {
                while (offset < source.length() && isIdentifierPart(source.charAt(offset))) {
                    offset++;
                }
                kind = source.substring(start, offset).equals("void") ? VOID : IDENTIFIER;
            } else {
                kind = switch (current) {
                    case '(' -> LEFT_PAREN;
                    case ')' -> RIGHT_PAREN;
                    case '{' -> LEFT_BRACE;
                    case '}' -> RIGHT_BRACE;
                    default -> throw new IllegalArgumentException(
                            line + ":" + column + ": unexpected character '" + current + "'");
                };
            }
            tokens.add(new Token(kind, source.substring(start, offset), line, column));
            column += offset - start;
        }

        tokens.add(new Token(EOF, "", line, column));
        return tokens;
    }

    private boolean isIdentifierStart(char value) {
        return value == '_' || (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z');
    }

    private boolean isIdentifierPart(char value) {
        return isIdentifierStart(value) || (value >= '0' && value <= '9');
    }
}
