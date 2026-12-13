const test = require("node:test");
const assert = require("node:assert/strict");
const { spawnSync } = require("node:child_process");
const { mkdtempSync, readFileSync, rmSync, writeFileSync } = require("node:fs");
const { tmpdir } = require("node:os");
const { join } = require("node:path");

function run(...args) {
    return spawnSync("./run.sh", args, { encoding: "utf8" });
}

for (const file of [
    "examples/example.dcf", "tests/valid/minimal.dcf", "tests/valid/literals.dcf",
    "tests/valid/loops.dcf", "tests/valid/precedence.dcf"
]) {
    test(`Успешный разбор без вывода — ${file}`, () => {
        const result = run(file);
        assert.equal(result.status, 0, result.stderr);
        assert.equal(result.stderr, "");
        assert.equal(result.stdout, "");
    });
}

for (const [file, target, position] of [
    ["bad-character", "scan", "2:11"],
    ["unterminated-comment", "scan", "2:5"],
    ["unterminated-string", "scan", "2:11"],
    ["missing-semicolon", "parse", "4:1"],
    ["expression", "parse", "3:13"],
    ["late-declaration", "parse", "3:5"],
]) {
    test(`Сообщение об ошибке — ${file}`, () => {
        const path = `tests/invalid/${file}.dcf`;
        const result = run("-t", target, path);
        assert.equal(result.status, 1);
        assert.equal(result.stdout, "");
        assert.ok(result.stderr.startsWith(`${path}:${position}:`), result.stderr);
    });
}

test("Сканер пропускает синтаксические ошибки", () => {
    const result = run("-t", "scan", "tests/invalid/missing-semicolon.dcf");
    assert.equal(result.status, 0, result.stderr);
    assert.match(result.stdout, /3 INTLITERAL 10/);
});

test("Дерево для a + b * c", () => {
    const result = run("--target", "parse", "--debug", "tests/valid/precedence.dcf");
    assert.equal(result.status, 0, result.stderr);
    assert.ok(result.stdout.includes(
        "        BinaryExpression (+)\n" +
        "          Identifier (a)\n" +
        "          BinaryExpression (*)\n" +
        "            Identifier (b)\n" +
        "            Identifier (c)\n"
    ), result.stdout);
});

test("Вывод в файл и приём списка оптимизаций", t => {
    const dir = mkdtempSync(join(tmpdir(), "decaf-"));
    t.after(() => rmSync(dir, { recursive: true }));
    const path = join(dir, "tokens.txt");
    const result = run("--target", "scan", "--output", path, "-O", "all", "tests/valid/minimal.dcf");
    assert.equal(result.status, 0, result.stderr);
    assert.equal(result.stdout, "");
    assert.equal(readFileSync(path, "utf8"), "1 void\n1 IDENTIFIER main\n1 (\n1 )\n1 {\n1 }\n");
});

test("Одинаковые пути входа и выхода не должны затирать программу", t => {
    const dir = mkdtempSync(join(tmpdir(), "decaf-"));
    t.after(() => rmSync(dir, { recursive: true }));
    const input = join(dir, "test.dcf");
    const source = "void main() {}";
    writeFileSync(input, source);
    const result = run("-o", input, input);
    assert.equal(result.status, 1);
    assert.equal(readFileSync(input, "utf8"), source);
});

test("Ошибки командной строки", () => {
    for (const args of [[], ["a", "b"], ["-t", "bad"], ["--unknown"], ["-o"], ["missing.dcf"]]) {
        const result = run(...args);
        assert.equal(result.status, 1);
        assert.equal(result.stdout, "");
        assert.ok(result.stderr.length > 0);
    }
});
