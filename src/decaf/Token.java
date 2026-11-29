package decaf;

record Token(Kind kind, String lexeme, int line, int column) {
    enum Kind {
        VOID, IDENTIFIER, LEFT_PAREN, RIGHT_PAREN, LEFT_BRACE, RIGHT_BRACE, EOF
    }

    String position() {
        return line + ":" + column;
    }
}
