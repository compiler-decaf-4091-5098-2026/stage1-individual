import { Token, TokenType } from "./token";

const keywords = [
    "bool", "break", "continue", "else", "for", "if", "import",
    "int", "len", "long", "return", "void", "while",
];
const doubleOperators = [
    "==", "!=", "<=", ">=", "&&", "||", "++", "--", "+=", "-=", "*=", "/=", "%=",
];

export class Lexer {
    private position = 0;
    private line = 1;
    private column = 1;

    constructor(private readonly source: string) {}

    tokenize(): Token[] {
        const tokens: Token[] = [];

        while (this.peek() !== "") {
            if (/[ \t\r\n\f]/.test(this.peek())) {
                this.advance();
                continue;
            }
            if (this.peek() === "/" && (this.peek(1) === "/" || this.peek(1) === "*")) {
                this.skipComment();
                continue;
            }

            // Сохраняем координаты начала и исходную запись, включая кавычки и 0x.
            const { position, line, column } = this;
            const type = this.readToken();
            const value = this.source.slice(position, this.position);
            tokens.push({ type, value, line, column });
        }

        tokens.push({ type: TokenType.EOF, value: "", line: this.line, column: this.column });
        return tokens;
    }

    private peek(offset = 0): string {
        return this.source[this.position + offset] ?? "";
    }

    private advance(): void {
        const ch = this.source[this.position++];
        if (ch === "\r" && this.peek() === "\n") this.position++;
        if (ch === "\n" || ch === "\r" || ch === "\f") {
            this.line++;
            this.column = 1;
        } else {
            this.column++;
        }
    }

    private readToken(): TokenType {
        const ch = this.peek();
        if (/[a-zA-Z_]/.test(ch)) return this.readIdentifier();
        if (/[0-9]/.test(ch)) return this.readNumber();
        if (ch === '"' || ch === "'") return this.readQuoted();

        // Проверяем два символа раньше одного, чтобы не разделять +=, <= и т. п.
        if (doubleOperators.includes(ch + this.peek(1))) {
            this.advance();
            this.advance();
            return TokenType.Operator;
        }
        if ("+-*/%=!<>".includes(ch)) {
            this.advance();
            return TokenType.Operator;
        }
        if ("()[]{};,".includes(ch)) {
            this.advance();
            return TokenType.Separator;
        }
        throw new Error(`${this.line}:${this.column}: недопустимый символ «${ch}»`);
    }

    private readIdentifier(): TokenType {
        const start = this.position;
        while (/[a-zA-Z0-9_]/.test(this.peek())) this.advance();
        const word = this.source.slice(start, this.position);

        if (word === "true" || word === "false") return TokenType.BooleanLiteral;
        if (keywords.includes(word)) return TokenType.Keyword;
        return TokenType.Identifier;
    }

    private readNumber(): TokenType {
        if (this.peek() === "0" && this.peek(1) === "x") {
            this.advance();
            this.advance();
            if (!/[0-9a-fA-F]/.test(this.peek())) {
                throw new Error(`${this.line}:${this.column}: после 0x нужна шестнадцатеричная цифра`);
            }
            while (/[0-9a-fA-F]/.test(this.peek())) this.advance();
        } else {
            while (/[0-9]/.test(this.peek())) this.advance();
        }

        if (this.peek() === "L") {
            this.advance();
            return TokenType.LongLiteral;
        }
        return TokenType.IntLiteral;
    }

    private readQuoted(): TokenType {
        const { line, column } = this;
        const quote = this.peek();
        this.advance();
        let length = 0;

        while (this.peek() !== quote) {
            const ch = this.peek();
            if (ch === "" || /[\r\n\f]/.test(ch)) {
                throw new Error(`${line}:${column}: не закрыта кавычка ${quote}`);
            }
            if (ch === "\\") {
                // Два символа исходного текста, например \n, обозначают один символ.
                this.advance();
                if (!/["'\\tnrf]/.test(this.peek())) {
                    throw new Error(`${this.line}:${this.column}: неверная escape-последовательность`);
                }
            } else if (ch < " " || ch > "~" || ch === "'" || ch === '"') {
                throw new Error(`${this.line}:${this.column}: недопустимый символ в литерале`);
            }
            this.advance();
            length++;
        }

        this.advance();
        if (quote === '"') return TokenType.StringLiteral;
        if (length !== 1) {
            throw new Error(`${line}:${column}: в одинарных кавычках нужен ровно один символ`);
        }
        return TokenType.CharLiteral;
    }

    private skipComment(): void {
        const { line, column } = this;
        this.advance();
        const singleLine = this.peek() === "/";
        this.advance();

        if (singleLine) {
            while (this.peek() !== "" && !/[\r\n\f]/.test(this.peek())) this.advance();
            return;
        }
        while (this.peek() !== "*" || this.peek(1) !== "/") {
            if (this.peek() === "") {
                throw new Error(`${line}:${column}: не закрыт комментарий /*`);
            }
            this.advance();
        }
        this.advance();
        this.advance();
    }
}
