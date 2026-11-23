#include "lexer.hpp"
#include "parser.hpp"

#include <iostream>
#include <sstream>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

std::string tokenLines(const ScanResult& result) {
    std::ostringstream out;
    for (const auto& token : result.tokens) {
        if (token.kind == "EOF") break;
        out << token.line << ' ';
        if (!token.kind.empty()) out << token.kind << ' ';
        out << token.text << '\n';
    }
    return out.str();
}

ScanResult scanClean(const std::string& source) {
    ScanResult result = scan(source);
    check(result.ok(), "unexpected lexical errors for: " + source);
    return result;
}

Node parseClean(const std::string& source) {
    ScanResult result = scan(source);
    if (!result.ok()) {
        check(false, "unexpected lexical errors for: " + source);
        return Node{};
    }
    try {
        return parse(result.tokens);
    } catch (const ParseError& error) {
        check(false, "unexpected parse error for: " + source + ": " + error.diagnostic().message);
        return Node{};
    }
}

bool parseRejects(const std::string& source) {
    ScanResult result = scan(source);
    if (!result.ok()) return true;
    try {
        parse(result.tokens);
    } catch (const ParseError&) {
        return true;
    }
    return false;
}

void testScanExample() {
    const std::string expected =
        "1 IDENTIFIER print\n"
        "1 (\n"
        "1 STRINGLITERAL \"Hello, World!\"\n"
        "1 )\n"
        "1 ;\n";
    check(tokenLines(scanClean("print(\"Hello, World!\");")) == expected,
          "scan output for the Hello World example");
}

void testScanCommentsAndLines() {
    const std::string expected =
        "2 IDENTIFIER int_x\n"
        "2 +=\n"
        "2 LONGLITERAL 0xFeL\n"
        "2 ;\n"
        "3 BOOLEANLITERAL true\n";
    check(tokenLines(scanClean("/* a\r\nb */ int_x += 0xFeL; // comment\rtrue")) == expected,
          "comments and CRLF line tracking");
}

void testScanKeywordsAndIdentifiers() {
    const std::string expected =
        "1 if\n"
        "1 IDENTIFIER IF\n"
        "1 IDENTIFIER intfortrue\n"
        "1 IDENTIFIER for1\n"
        "1 IDENTIFIER _x\n"
        "1 BOOLEANLITERAL true\n"
        "1 BOOLEANLITERAL false\n";
    check(tokenLines(scanClean("if IF intfortrue for1 _x true false")) == expected,
          "keywords and identifiers");
}

void testScanLiterals() {
    auto result = scanClean(R"('a' '\n' "a b" "\"")");
    check(result.tokens.size() == 5, "literal token count");
    check(result.tokens[0].kind == "CHARLITERAL" && result.tokens[0].text == R"('a')",
          "character literal");
    check(result.tokens[1].kind == "CHARLITERAL" && result.tokens[1].text == R"('\n')",
          "escaped character literal");
    check(result.tokens[2].kind == "STRINGLITERAL" && result.tokens[2].text == "\"a b\"",
          "string literal");
    check(result.tokens[3].kind == "STRINGLITERAL" && result.tokens[3].text == R"("\"")",
          "escaped string literal");
}

void testScanLargeLiteral() {
    auto result = scanClean("9223372036854775808");
    check(result.tokens.size() == 2, "large literal token count");
    check(result.tokens[0].kind == "INTLITERAL", "large literal kind");
    check(result.tokens[0].text == "9223372036854775808", "large literal text");
}

void testScanErrorRecovery() {
    auto result = scan("@ int x; $ @");
    check(result.errors.size() == 3, "multiple lexical errors");
    check(tokenLines(result) == "1 int\n1 IDENTIFIER x\n1 ;\n", "tokens after lexical errors");
    check(result.errors[0].line == 1 && result.errors[0].column == 1, "first error position");
    check(result.errors[1].line == 1 && result.errors[1].column == 10, "second error position");
    check(result.errors[2].line == 1 && result.errors[2].column == 12, "third error position");
}

void testUnterminatedString() {
    auto result = scan("x = \"abc\nint y;");
    check(result.errors.size() == 1, "one unterminated string error");
    check(result.errors[0].line == 1 && result.errors[0].column == 5, "unterminated string position");
    check(result.errors[0].message.find("unterminated string literal") != std::string::npos,
          "unterminated string message");
    check(tokenLines(result) == "1 IDENTIFIER x\n1 =\n2 int\n2 IDENTIFIER y\n2 ;\n",
          "scanning continues after unterminated string");
}

void testUnterminatedComment() {
    auto result = scan("int x; /* unfinished");
    check(result.errors.size() == 1, "one unterminated comment error");
    check(result.errors[0].message.find("unterminated block comment") != std::string::npos,
          "unterminated comment message");
    check(tokenLines(result) == "1 int\n1 IDENTIFIER x\n1 ;\n", "tokens before unterminated comment");
}

void testInvalidEscapes() {
    auto result = scan(R"(void f(){g("\q");})");
    check(result.errors.size() == 1, "one invalid escape error");
    check(result.errors[0].message.find("invalid escape sequence") != std::string::npos,
          "invalid escape message");
    bool hasString = false;
    for (const auto& token : result.tokens) {
        if (token.kind == "STRINGLITERAL") hasString = true;
    }
    check(!hasString, "invalid literal is not emitted");
}

void testCharacterLiteralLength() {
    auto twoCharacters = scan("'ab'");
    check(twoCharacters.errors.size() == 1, "two character literal error");
    check(twoCharacters.errors[0].message.find("exactly one") != std::string::npos,
          "character literal length message");

    auto empty = scan("''");
    check(empty.errors.size() == 1, "empty character literal error");
}

void testIncompleteHexLiteral() {
    auto result = scan("0x 0x1 0xFL");
    check(result.errors.size() == 1, "one incomplete hexadecimal error");
    check(tokenLines(result) == "1 INTLITERAL 0x1\n1 LONGLITERAL 0xFL\n",
          "hexadecimal tokens after incomplete literal");
}

void testBom() {
    std::string source = std::string("\xEF\xBB\xBF") + "int x;";
    auto result = scanClean(source);
    check(result.tokens[0].text == "int" && result.tokens[0].line == 1,
          "UTF-8 BOM is skipped");
}

void testParserTree() {
    Node tree = parseClean("int f() { return 8 - 3 - 2 * 4; }");
    std::ostringstream out;
    printTree(out, tree);
    const std::string expected =
        "program\n"
        "  method int f\n"
        "    parameters\n"
        "    block\n"
        "      return\n"
        "        -\n"
        "          -\n"
        "            8\n"
        "            3\n"
        "          *\n"
        "            2\n"
        "            4\n";
    check(out.str() == expected, "expression tree and left associativity");
}

void testParserPrograms() {
    parseClean(
        "import print;\n"
        "int data[0x8], count;\n"
        "long sum(int n) {\n"
        "    long total;\n"
        "    int i;\n"
        "    total = 0L;\n"
        "    for (i = 0; i < n && i < len(data); i++) {\n"
        "        total += long(data[i]);\n"
        "    }\n"
        "    return total;\n"
        "}\n"
        "void main() {\n"
        "    if (count > 0) {\n"
        "        print(\"sum\", sum(count));\n"
        "    } else {\n"
        "        print(\"empty\");\n"
        "    }\n"
        "}\n");

    parseClean(
        "int g(int a, long b, bool c) { return a; }\n"
        "void main() {\n"
        "    int x, y[2];\n"
        "    long z;\n"
        "    bool b;\n"
        "    x = int(1L);\n"
        "    z = long(x);\n"
        "    x += 1;\n"
        "    x -= 1;\n"
        "    x *= 2;\n"
        "    x /= 2;\n"
        "    x %= 2;\n"
        "    x++;\n"
        "    y[0] = x;\n"
        "    y[1]--;\n"
        "    if (x > 0) { x = x + 1; } else { x = x - 1; }\n"
        "    while (b && !false) { break; }\n"
        "    for (x = 0; x < len(y); x++) { continue; }\n"
        "    for (x = 0; x < 10; y[0] += 1) { }\n"
        "    g(1, 2L, true);\n"
        "    return;\n"
        "}\n");

    parseClean("");
    parseClean("import print;");
    parseClean("int a[0x10], b; void main() {}");
    parseClean(R"(void main() { p("text", 1, true); })");
    parseClean("void main() { x = x + -9223372036854775808; }");
    parseClean("int f(int a, long b, bool c) { return int(a); }");
}

void testSyntacticallyValidSemanticErrors() {
    const std::string programs[] = {
        "void f() { break; }",
        "void f() { continue; }",
        "int f() { }",
        "void f() { return 1; }",
        "int f() { return; }",
        "void f() { int a[2]; g(a); }",
        "void f() { int x; x = 1L; }",
        "void f() { unknown = 1; }",
        "void f() { if (1) {} }",
        "void f() { while (true) {} }",
        "void f() { int a[2]; a[0] = 1; }",
        ""
    };
    for (const auto& program : programs) {
        parseClean(program);
    }
}

void testParserRejects() {
    const std::string programs[] = {
        "int x; void f() {} int y;",
        "int a[2L];",
        "void f() { return \"text\"; }",
        "void f() { g(); int late; }",
        "void f() { for (a[1] = 0; true; a++) {} }",
        "void f() { if (true) return; }",
        "int f() { return 1 }",
        "void main() { int x = 1; }",
        "void main() { ; }",
        "void main() { \"x\"; }",
        "int;",
        "void main() { a[0] = b[1] = 1; }",
        "void main() { int a[2][3]; }",
        "void main() { if (true) {} else if (false) {} }",
        "void main() { for (i = 0; i < 10; ) {} }",
        "void main() { while (true) ; }",
        "void main() { int x }",
        "void main() { break }"
    };
    for (const auto& program : programs) {
        check(parseRejects(program), "program should be rejected: " + program);
    }
}

void testParseErrorPosition() {
    ScanResult result = scan("void f() { return 1 }");
    check(result.ok(), "error position source is scan-clean");
    try {
        parse(result.tokens);
        check(false, "missing semicolon should be rejected");
    } catch (const ParseError& error) {
        check(error.diagnostic().line == 1 && error.diagnostic().column == 21,
              "parse error position");
    }
}

}

int main() {
    testScanExample();
    testScanCommentsAndLines();
    testScanKeywordsAndIdentifiers();
    testScanLiterals();
    testScanLargeLiteral();
    testScanErrorRecovery();
    testUnterminatedString();
    testUnterminatedComment();
    testInvalidEscapes();
    testCharacterLiteralLength();
    testIncompleteHexLiteral();
    testBom();
    testParserTree();
    testParserPrograms();
    testSyntacticallyValidSemanticErrors();
    testParserRejects();
    testParseErrorPosition();

    if (failures != 0) {
        std::cerr << failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "All tests passed\n";
    return 0;
}
