package decaf;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;

import static decaf.Token.Kind.*;

final class Lexer {
    private static final Map<String, Token.Kind> KEYWORDS = Map.ofEntries(
            Map.entry("import", IMPORT), Map.entry("void", VOID), Map.entry("int", INT),
            Map.entry("long", LONG), Map.entry("bool", BOOL), Map.entry("if", IF),
            Map.entry("else", ELSE), Map.entry("for", FOR), Map.entry("while", WHILE),
            Map.entry("return", RETURN), Map.entry("break", BREAK), Map.entry("continue", CONTINUE),
            Map.entry("len", LEN), Map.entry("true", BOOL_LITERAL), Map.entry("false", BOOL_LITERAL));
    private static final Map<String, Token.Kind> SYMBOLS = Map.ofEntries(
            Map.entry("(", LEFT_PAREN), Map.entry(")", RIGHT_PAREN),
            Map.entry("{", LEFT_BRACE), Map.entry("}", RIGHT_BRACE),
            Map.entry("[", LEFT_BRACKET), Map.entry("]", RIGHT_BRACKET),
            Map.entry(",", COMMA), Map.entry(";", SEMICOLON),
            Map.entry("=", ASSIGN), Map.entry("+=", PLUS_ASSIGN), Map.entry("-=", MINUS_ASSIGN),
            Map.entry("*=", STAR_ASSIGN), Map.entry("/=", SLASH_ASSIGN), Map.entry("%=", PERCENT_ASSIGN),
            Map.entry("++", INCREMENT), Map.entry("--", DECREMENT),
            Map.entry("+", PLUS), Map.entry("-", MINUS), Map.entry("*", STAR),
            Map.entry("/", SLASH), Map.entry("%", PERCENT),
            Map.entry("<", LESS), Map.entry("<=", LESS_EQUAL), Map.entry(">", GREATER),
            Map.entry(">=", GREATER_EQUAL), Map.entry("==", EQUAL), Map.entry("!=", NOT_EQUAL),
            Map.entry("&&", AND), Map.entry("||", OR), Map.entry("!", NOT));

    List<Token> scan(String source) {
        return new Scanner(source.replace("\r\n", "\n").replace('\r', '\n')).scan();
    }

    private static final class Scanner {
        private final String source;
        private int offset;
        private int line = 1;
        private int column = 1;
        private int start;
        private int startLine;
        private int startColumn;

        Scanner(String source) {
            this.source = source;
        }

        List<Token> scan() {
            List<Token> tokens = new ArrayList<>();
            while (!atEnd()) {
                start = offset;
                startLine = line;
                startColumn = column;
                char current = advance();
                switch (current) {
                    case ' ', '\t', '\n', '\f' -> { }
                    case '/' -> {
                        if (match('/')) {
                            while (!atEnd() && peek() != '\n') {
                                advance();
                            }
                        } else if (match('*')) {
                            skipBlockComment();
                        } else {
                            tokens.add(token(scanSymbol(current)));
                        }
                    }
                    default -> tokens.add(token(scanToken(current)));
                }
            }
            tokens.add(new Token(EOF, "", line, column));
            return tokens;
        }

        private Token.Kind scanToken(char current) {
            if (isIdentifierStart(current)) {
                while (isIdentifierStart(peek()) || isDigit(peek())) {
                    advance();
                }
                return KEYWORDS.getOrDefault(lexeme(), IDENTIFIER);
            }
            if (isDigit(current)) {
                return scanNumber(current);
            }
            if (current == '\'' || current == '"') {
                return scanQuotedLiteral(current);
            }
            return scanSymbol(current);
        }

        private Token.Kind scanNumber(char first) {
            if (first == '0' && match('x')) {
                if (!isHexDigit(peek())) {
                    throw error("expected hexadecimal digit after '0x'");
                }
                while (isHexDigit(peek())) {
                    advance();
                }
            } else {
                while (isDigit(peek())) {
                    advance();
                }
            }
            return match('L') ? LONG_LITERAL : INTEGER_LITERAL;
        }

        private Token.Kind scanQuotedLiteral(char quote) {
            String description = quote == '"' ? "string" : "character";
            int characters = 0;
            while (!atEnd() && peek() != '\n' && peek() != quote) {
                char current = advance();
                if (current == '\\') {
                    if (atEnd() || peek() == '\n') {
                        break;
                    }
                    if ("\"'\\tnrf".indexOf(advance()) < 0) {
                        throw error("invalid escape in " + description + " literal");
                    }
                } else if (current < 32 || current > 126 || current == '\'' || current == '"') {
                    throw error("invalid character in " + description + " literal");
                }
                characters++;
            }
            if (!match(quote)) {
                throw error("unterminated " + description + " literal");
            }
            if (quote == '\'' && characters != 1) {
                throw error("character literal must contain exactly one character");
            }
            return quote == '"' ? STRING_LITERAL : CHAR_LITERAL;
        }

        private Token.Kind scanSymbol(char first) {
            if (!atEnd()) {
                Token.Kind pair = SYMBOLS.get(source.substring(start, offset + 1));
                if (pair != null) {
                    advance();
                    return pair;
                }
            }
            Token.Kind single = SYMBOLS.get(String.valueOf(first));
            if (single == null) {
                throw error("unexpected character '" + first + "'");
            }
            return single;
        }

        private void skipBlockComment() {
            while (!atEnd()) {
                if (advance() == '*' && match('/')) {
                    return;
                }
            }
            throw error("unterminated block comment");
        }

        private boolean atEnd() {
            return offset == source.length();
        }

        private char peek() {
            return atEnd() ? '\0' : source.charAt(offset);
        }

        private boolean match(char expected) {
            if (atEnd() || peek() != expected) {
                return false;
            }
            advance();
            return true;
        }

        private char advance() {
            char current = source.charAt(offset++);
            if (current == '\n') {
                line++;
                column = 1;
            } else {
                column++;
            }
            return current;
        }

        private String lexeme() {
            return source.substring(start, offset);
        }

        private Token token(Token.Kind kind) {
            return new Token(kind, lexeme(), startLine, startColumn);
        }

        private IllegalArgumentException error(String message) {
            return new IllegalArgumentException(startLine + ":" + startColumn + ": " + message);
        }
    }

    private static boolean isIdentifierStart(char value) {
        return value == '_' || (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z');
    }

    private static boolean isDigit(char value) {
        return value >= '0' && value <= '9';
    }

    private static boolean isHexDigit(char value) {
        return isDigit(value) || (value >= 'a' && value <= 'f') || (value >= 'A' && value <= 'F');
    }
}
