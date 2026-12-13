import { ASTNode } from "./ast";
import { Token, TokenType } from "./token";

const types = ["int", "long", "bool"];
const assignments = ["=", "+=", "-=", "*=", "/=", "%="];
const literals = [
    TokenType.IntLiteral, TokenType.LongLiteral, TokenType.CharLiteral, TokenType.BooleanLiteral,
];

export class Parser {
    private position = 0;

    constructor(private readonly tokens: Token[]) {}

    private peek(offset = 0): Token {
        return this.tokens[this.position + offset] ?? this.tokens[this.tokens.length - 1];
    }

    private advance(): Token {
        return this.tokens[this.position++];
    }

    private match(value: string): boolean {
        if (this.peek().value !== value) return false;
        this.advance();
        return true;
    }

    private expected(description: string): never {
        const { line, column, value, type } = this.peek();
        const found = type === TokenType.EOF ? "конец файла" : `«${value}»`;
        throw new Error(`${line}:${column}: ожидается ${description}, получено ${found}`);
    }

    private expect(value: string): void {
        if (!this.match(value)) this.expected(`«${value}»`);
    }

    private identifier(): string {
        if (this.peek().type !== TokenType.Identifier) this.expected("имя");
        return this.advance().value;
    }

    private parseType(): string {
        if (!types.includes(this.peek().value)) this.expected("int, long или bool");
        return this.advance().value;
    }

    // В программе строго соблюдается порядок импортов, полей и методов.
    parseProgram(): ASTNode {
        const children: ASTNode[] = [];
        while (this.match("import")) {
            children.push({ type: "Import", value: this.identifier() });
            this.expect(";");
        }

        // У поля и метода общее начало. Скобка после имени отличает метод.
        while (types.includes(this.peek().value) && this.peek(2).value !== "(") {
            children.push(this.parseFieldDeclaration());
        }
        while (this.peek().type !== TokenType.EOF) {
            children.push(this.parseMethodDeclaration());
        }
        return { type: "Program", children };
    }

    private parseFieldDeclaration(): ASTNode {
        const dataType = this.parseType();
        const children: ASTNode[] = [];

        do {
            const name = this.identifier();
            if (this.match("[")) {
                if (this.peek().type !== TokenType.IntLiteral) this.expected("целое число внутри скобок массива");
                const size = this.advance().value;
                this.expect("]");
                children.push({ type: "Array", value: name, children: [{ type: "Size", value: size }] });
            } else {
                children.push({ type: "Variable", value: name });
            }
        } while (this.match(","));

        this.expect(";");
        return { type: "Declaration", value: dataType, children };
    }

    private parseMethodDeclaration(): ASTNode {
        const resultType = this.match("void") ? "void" : this.parseType();
        const name = this.identifier();
        const parameters: ASTNode[] = [];

        this.expect("(");
        if (!this.match(")")) {
            do {
                const dataType = this.parseType();
                const parameter = this.identifier();
                parameters.push({ type: "Parameter", value: `${dataType} ${parameter}` });
            } while (this.match(","));
            this.expect(")");
        }

        return {
            type: "Method",
            value: name,
            children: [
                { type: "ReturnType", value: resultType },
                { type: "Parameters", children: parameters },
                this.parseBlock(),
            ],
        };
    }

    private parseBlock(): ASTNode {
        const children: ASTNode[] = [];
        this.expect("{");
        while (types.includes(this.peek().value)) {
            children.push(this.parseFieldDeclaration());
        }
        while (!this.match("}")) {
            if (this.peek().type === TokenType.EOF) this.expected("«}»");
            children.push(this.parseStatement());
        }
        return { type: "Block", children };
    }

    private parseStatement(): ASTNode {
        if (this.match("if")) {
            const children = [this.parseParentheses(), this.parseBlock()];
            if (this.match("else")) children.push(this.parseBlock());
            return { type: "If", children };
        }
        if (this.match("while")) {
            return { type: "While", children: [this.parseParentheses(), this.parseBlock()] };
        }
        if (this.match("for")) return this.parseFor();

        if (this.match("return")) {
            const children = this.peek().value === ";" ? [] : [this.parseExpression()];
            this.expect(";");
            return { type: "Return", children };
        }
        if (this.peek().value === "break" || this.peek().value === "continue") {
            const type = this.advance().value === "break" ? "Break" : "Continue";
            this.expect(";");
            return { type };
        }

        if (this.peek().type !== TokenType.Identifier) this.expected("инструкция");
        const name = this.identifier();
        const statement = this.peek().value === "(" ? this.parseCall(name) : this.parseAssignment(name);
        this.expect(";");
        return statement;
    }

    private parseFor(): ASTNode {
        this.expect("(");
        // В начале цикла допустимо только имя = выражение, а в шаге также a[i]++, += и т. д.
        const variable = { type: "Identifier", value: this.identifier() };
        this.expect("=");
        const init = { type: "Assignment", value: "=", children: [variable, this.parseExpression()] };
        this.expect(";");
        const condition = this.parseExpression();
        this.expect(";");
        const update = this.parseAssignment(this.identifier());
        this.expect(")");
        return { type: "For", children: [init, condition, update, this.parseBlock()] };
    }

    private parseLocation(name: string): ASTNode {
        if (!this.match("[")) return { type: "Identifier", value: name };
        const index = this.parseExpression();
        this.expect("]");
        return { type: "Index", value: name, children: [index] };
    }

    private parseAssignment(name: string): ASTNode {
        const target = this.parseLocation(name);
        const operator = this.peek().value;
        if (this.match("++") || this.match("--")) {
            return { type: "Update", value: operator, children: [target] };
        }
        if (!assignments.includes(operator)) this.expected("присваивание, ++ или --");
        this.advance();
        return { type: "Assignment", value: operator, children: [target, this.parseExpression()] };
    }

    private parseCall(name: string): ASTNode {
        const args: ASTNode[] = [];
        this.expect("(");
        if (!this.match(")")) {
            do {
                // Строки разрешены только на месте аргумента вызова.
                if (this.peek().type === TokenType.StringLiteral) {
                    args.push({ type: "StringLiteral", value: this.advance().value });
                } else {
                    args.push(this.parseExpression());
                }
            } while (this.match(","));
            this.expect(")");
        }
        return { type: "Call", value: name, children: args };
    }

    private parseParentheses(): ASTNode {
        this.expect("(");
        const expression = this.parseExpression();
        this.expect(")");
        return expression;
    }

    // Каждый уровень получает операнды от следующего, более высокого приоритета.
    private parseExpression(): ASTNode {
        return this.parseBinary(["||"], () => this.parseLogicalAnd());
    }

    private parseLogicalAnd(): ASTNode {
        return this.parseBinary(["&&"], () => this.parseEquality());
    }

    private parseEquality(): ASTNode {
        return this.parseBinary(["==", "!="], () => this.parseComparison());
    }

    private parseComparison(): ASTNode {
        return this.parseBinary(["<", ">", "<=", ">="], () => this.parseAddition());
    }

    private parseAddition(): ASTNode {
        return this.parseBinary(["+", "-"], () => this.parseMultiplication());
    }

    private parseMultiplication(): ASTNode {
        return this.parseBinary(["*", "/", "%"], () => this.parseUnary());
    }

    private parseBinary(operators: string[], parseOperand: () => ASTNode): ASTNode {
        let left = parseOperand();
        // Собранное поддерево становится левым операндом. Так a - b - c даёт (a - b) - c.
        while (operators.includes(this.peek().value)) {
            const operator = this.advance().value;
            const right = parseOperand();
            left = { type: "BinaryExpression", value: operator, children: [left, right] };
        }
        return left;
    }

    private parseUnary(): ASTNode {
        const operator = this.peek().value;
        if (this.match("!") || this.match("-")) {
            return { type: "UnaryExpression", value: operator, children: [this.parseUnary()] };
        }
        return this.parsePrimary();
    }

    private parsePrimary(): ASTNode {
        const token = this.peek();
        if (literals.includes(token.type)) {
            this.advance();
            return { type: "Literal", value: token.value };
        }
        if (token.type === TokenType.Identifier) {
            const name = this.identifier();
            return this.peek().value === "(" ? this.parseCall(name) : this.parseLocation(name);
        }
        if (token.value === "(") return this.parseParentheses();
        if (this.match("int") || this.match("long")) {
            return { type: "Cast", value: token.value, children: [this.parseParentheses()] };
        }
        if (this.match("len")) {
            this.expect("(");
            const name = this.identifier();
            this.expect(")");
            return { type: "Length", value: name };
        }
        return this.expected("выражение");
    }
}
