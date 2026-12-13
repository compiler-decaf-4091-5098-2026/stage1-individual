const test = require("node:test");
const assert = require("node:assert/strict");
const { Lexer } = require("../dist/lexer");
const { formatTokens } = require("../dist/token");

function scan(source) {
    return formatTokens(new Lexer(source).tokenize());
}

test("Регистр и границы ключевых слов", () => {
    assert.equal(scan("if IF intfortrue _x2"),
        "1 if\n1 IDENTIFIER IF\n1 IDENTIFIER intfortrue\n1 IDENTIFIER _x2\n");
});

test("Литералы сохраняют исходную запись и точность", () => {
    assert.equal(scan(String.raw`'a' "hi\n" true 0xA1 01L 0xFFL 123456789123456789123`),
        "1 CHARLITERAL 'a'\n" +
        '1 STRINGLITERAL "hi\\n"\n' +
        "1 BOOLEANLITERAL true\n" +
        "1 INTLITERAL 0xA1\n" +
        "1 LONGLITERAL 01L\n" +
        "1 LONGLITERAL 0xFFL\n" +
        "1 INTLITERAL 123456789123456789123\n");
});

test("После комментариев и CRLF сохраняются номера строк и столбцов", () => {
    const tokens = new Lexer("a//text\r\n/* x\ny */  b").tokenize();
    assert.deepEqual(tokens.map(t => [t.value, t.line, t.column]),
        [["a", 1, 1], ["b", 3, 7], ["", 3, 8]]);
    assert.equal(scan("// empty"), "");
});

test("Двухсимвольные операторы читаются целиком", () => {
    const operators = "== != <= >= && || ++ -- += -= *= /= %=";
    const tokens = new Lexer(operators).tokenize();
    assert.deepEqual(tokens.slice(0, -1).map(t => t.value), operators.split(" "));
});

test("Экранирование и знаки комментария внутри строк", () => {
    const source = String.raw`"// /* */ \" \' \\ \t \n \r \f"`;
    assert.equal(scan(source), `1 STRINGLITERAL ${source}\n`);
    assert.equal(scan(String.raw`'\n'`), "1 CHARLITERAL '\\n'\n");
});

test("Ошибочные литералы и одиночные логические операторы", () => {
    for (const source of ["0x", "0xL", "''", "'ab'", '"\\q"', '"ё"', "'\t'", "&", "|"]) {
        assert.throws(() => scan(source), /^Error: 1:\d+:/, source);
    }
});
