const test = require("node:test");
const assert = require("node:assert/strict");
const { Lexer } = require("../dist/lexer");
const { Parser } = require("../dist/parser");

function parse(source) {
    const tokens = new Lexer(source).tokenize();
    return new Parser(tokens).parseProgram();
}

// Берём выражение из единственного return тестовой функции.
function expression(source) {
    const program = parse(`int f() { return ${source}; }`);
    const method = program.children[0];
    const block = method.children.find(child => child.type === "Block");
    return block.children[0].children[0];
}

test("Скобки меняют приоритет, вычитание группируется слева", () => {
    const grouped = expression("(a + b) * c");
    assert.equal(grouped.value, "*");
    assert.equal(grouped.children[0].value, "+");

    const difference = expression("10 - 4 - 2");
    assert.equal(difference.value, "-");
    assert.equal(difference.children[0].value, "-");
    assert.equal(difference.children[1].value, "2");
});

test("Унарные операции, сравнение, равенство и логические операции", () => {
    const tree = expression("!a || b && -x * y + z < n == true");
    assert.equal(tree.value, "||");
    assert.equal(tree.children[0].value, "!");
    const and = tree.children[1];
    assert.equal(and.value, "&&");
    const equality = and.children[1];
    assert.equal(equality.value, "==");
    const comparison = equality.children[0];
    assert.equal(comparison.value, "<");
    const addition = comparison.children[0];
    assert.equal(addition.value, "+");
    const product = addition.children[0];
    assert.equal(product.value, "*");
    assert.equal(product.children[0].value, "-");
});

test("Все виды присваиваний и обновление элемента массива в for", () => {
    parse(`void f() {
        for (i = 0; i < len(a); a[i]++) {
            a[i] = f(); x += 2; x -= 1; x *= 3; x /= 2; x %= 10;
        }
        return;
    }`);
});

test("Семантические проверки отложены до второго этапа", () => {
    parse("");
    parse("void f() { unknown = true + 1; break; }");
});

test("Порядок объявлений, параметры и размеры массивов", () => {
    for (const source of [
        "int a; import f;", "void foo() {} int b;", "void x;", "int f(int a,) {}",
        "int a[1L];", "int a[n];", "int x = 1;", "int a,;", "void f() {"
    ]) {
        assert.throws(() => parse(source), /1:\d+:/, source);
    }
});

test("Ограничения грамматики для инструкций и выражений", () => {
    for (const statement of [
        "for (a[i] = 0; true; i++) {}", "for (i = 0; true; f()) {}",
        "if (x) return;", "while () {}", "f(1,);", 'x = "text";',
        "x = len(a[0]);", "x = y++;", "x = (1 + 2;", "bool(1);"
    ]) {
        assert.throws(() => parse(`void f() { ${statement} }`), /1:\d+:/, statement);
    }
});
