export enum TokenType {
    Keyword = "KEYWORD",
    Identifier = "IDENTIFIER",
    IntLiteral = "INTLITERAL",
    LongLiteral = "LONGLITERAL",
    StringLiteral = "STRINGLITERAL",
    CharLiteral = "CHARLITERAL",
    BooleanLiteral = "BOOLEANLITERAL",
    Operator = "OPERATOR",
    Separator = "SEPARATOR",
    EOF = "EOF",
}

export interface Token {
    type: TokenType;
    value: string;
    line: number;
    column: number;
}

// В режиме scan тип подписываем только у идентификаторов и литералов.
export function formatTokens(tokens: Token[]): string {
    let output = "";
    for (const token of tokens) {
        const { type, line, value } = token;
        if (type === TokenType.EOF) break;

        if (type === TokenType.Keyword || type === TokenType.Operator || type === TokenType.Separator) {
            output += `${line} ${value}\n`;
        } else {
            output += `${line} ${type} ${value}\n`;
        }
    }
    return output;
}
