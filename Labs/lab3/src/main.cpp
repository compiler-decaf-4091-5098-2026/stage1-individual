#include "Lexer.h"
#include "Parser.h"
#include "X64.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

// Настройки запуска.
struct Options {
    std::string inputFile;
    std::string outputFile;
    std::string target = "assembly";
    bool debug = false;
    bool help = false;
};

// Чтение обязательного значения после -t/--target или -o/--output.
std::string readOptionValue(int argc, char* argv[], int& index) {
    const std::string option = argv[index];
    if (index + 1 >= argc || std::string(argv[index + 1]).empty() ||
        argv[index + 1][0] == '-') {
        throw std::runtime_error("Missing value for " + option);
    }
    return argv[++index];
}

void validateOptimizations(const std::string& list) {
    size_t start = 0;
    while (true) {
        const size_t end = list.find(',', start);
        const std::string name = list.substr(start, end - start);
        if (name != "all" && name != "-all") {
            throw std::runtime_error("Unknown optimization: " + name);
        }
        if (end == std::string::npos) {
            return;
        }
        start = end + 1;
    }
}

bool isCommandOption(const std::string& argument) {
    return argument == "-t" || argument == "--target" || argument == "-o" ||
           argument == "--output" || argument == "-d" || argument == "--debug" ||
           argument == "-O" || argument == "--opt" || argument == "-h" || argument == "--help";
}

// Проходимся по всем аргументам командной строки
Options parseOptions(int argc, char* argv[]) {
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        if (argument == "-h" || argument == "--help") {
            options.help = true;
        } else if (argument == "-t" || argument == "--target") {
            options.target = readOptionValue(argc, argv, index);
            if (options.target != "scan" && options.target != "parse" &&
                options.target != "inter" && options.target != "assembly") {
                throw std::runtime_error("Unknown target: " + options.target);
            }
        } else if (argument == "-o" || argument == "--output") {
            options.outputFile = readOptionValue(argc, argv, index);
        } else if (argument == "-d" || argument == "--debug") {
            options.debug = true;
        } else if (argument == "-O" || argument == "--opt") {
            // Список необязателен. Имя входного файла указывают перед -O.
            const bool hasList = index + 1 < argc && !isCommandOption(argv[index + 1]);
            if (hasList) validateOptimizations(argv[++index]);
        } else if (argument.empty() || argument[0] == '-') {
            throw std::runtime_error("Unknown option: " + argument);
        } else if (!options.inputFile.empty()) {
            throw std::runtime_error("Expected exactly one input file");
        } else {
            options.inputFile = argument;
        }
    }
    if (options.inputFile.empty() && !options.help) {
        throw std::runtime_error("Input file is required");
    }
    return options;
}

void printUsage(std::ostream& output) {
    output << "Usage: decaf <file> [options]\n"
           << "  -t, --target scan|parse|inter|assembly (default: assembly)\n"
           << "  -o, --output <file>      Write the result to a file\n"
           << "  -d, --debug              Print diagnostics to stderr\n"
           << "  -O, --opt [all,-all]     No optimization passes at this stage\n"
           << "  -h, --help               Show this help\n";
}

// Чтение исходного текста. Бинарный режим сохраняет исходные переводы строк.
std::string readSource(const std::string& filename) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) {
        throw std::runtime_error("Cannot open input file: " + filename);
    }

    const std::string source((std::istreambuf_iterator<char>(file)),
                             std::istreambuf_iterator<char>());
    if (file.bad()) {
        throw std::runtime_error("Cannot read input file: " + filename);
    }
    return source;
}

// Формат вывода токенов и лексических ошибок.
const char* tokenTypeName(TokenType type) {
    switch (type) {
        case TokenType::Identifier:     return "IDENTIFIER ";
        case TokenType::IntLiteral:     return "INTLITERAL ";
        case TokenType::LongLiteral:    return "LONGLITERAL ";
        case TokenType::BooleanLiteral: return "BOOLEANLITERAL ";
        case TokenType::StringLiteral:  return "STRINGLITERAL ";
        case TokenType::CharLiteral:    return "CHARLITERAL ";
        default:                       return "";
    }
}

void printLexicalError(const std::string& filename, const LexicalError& error) {
    std::cerr << filename << ":" << error.line << ":" << error.column
              << ": error: " << error.message << '\n';
}

void printScanResult(std::ostream& output, const std::string& filename,
                     const std::vector<Token>& tokens,
                     const std::vector<LexicalError>& errors) {
    size_t errorIndex = 0;

    // Ошибки выводятся перед следующим токеном по позиции в исходнике.
    for (const Token& token : tokens) {
        while (errorIndex < errors.size() &&
               (errors[errorIndex].line < token.line ||
                (errors[errorIndex].line == token.line &&
                 errors[errorIndex].column <= token.column))) {
            output.flush();
            printLexicalError(filename, errors[errorIndex++]);
        }

        if (token.type != TokenType::EndOfFile) {
            output << token.line << ' ' << tokenTypeName(token.type)
                   << token.lexeme << '\n';
        }
    }

    while (errorIndex < errors.size()) {
        output.flush();
        printLexicalError(filename, errors[errorIndex++]);
    }
}

// Последовательность этапов: чтение -> сканирование -> выбранный результат.
int runCompiler(const Options& options) {
    const std::string source = readSource(options.inputFile);

    std::ofstream outputFile;
    if (!options.outputFile.empty()) {
        outputFile.open(options.outputFile);
        if (!outputFile.is_open()) {
            throw std::runtime_error("Cannot open output file: " + options.outputFile);
        }
    }
    std::ostream& output = outputFile.is_open() ? outputFile : std::cout;

    if (options.debug) {
        std::cerr << "Scanning " << options.inputFile << '\n';
    }
    Lexer lexer(source);
    const std::vector<Token> tokens = lexer.tokenize();
    const auto& errors = lexer.getErrors();

    if (options.target == "scan") {
        printScanResult(output, options.inputFile, tokens, errors);
        output.flush();
        if (!output) {
            throw std::runtime_error("Cannot write scan result");
        }
        return errors.empty() ? 0 : 1;
    }

    for (const LexicalError& error : errors) {
        printLexicalError(options.inputFile, error);
    }
    if (!errors.empty()) {
        return 1;
    }

    if (options.debug) {
        std::cerr << "Parsing " << options.inputFile << '\n';
    }
    Program program;
    try {
        Parser parser(tokens);
        program = parser.parse();
    } catch (const std::exception& error) {
        std::cerr << options.inputFile << ":" << error.what() << '\n';
        return 1;
    }
    if (options.target == "parse") return 0;

    // Лаб. 2. Проверяем дерево и связываем обращения с таблицей символов.
    auto semantic = analyze(program);
    for (const auto& error : semantic.errors) {
        std::cerr << options.inputFile << ':' << error.token.line << ':' << error.token.column
                  << ": error: " << error.message << '\n';
    }
    if (!semantic.errors.empty()) return 1;
    if (options.debug) printAst(std::cerr, program);
    if (options.target == "inter") return 0;

    // Лаб. 3. Строим CFG и печатаем ассемблер.
    auto module = lower(program, std::move(semantic.symbols));
    if (options.debug) printIr(std::cerr, module);
    emitX64(output, module);
    output.flush();
    if (!output) throw std::runtime_error("Cannot write assembly");
    return 0;
}

} // namespace

// Точка входа связывает разбор аргументов и выполнение компилятора.
int main(int argc, char* argv[]) {
    try {
        const Options options = parseOptions(argc, argv);
        if (options.help) {
            printUsage(std::cout);
            return 0;
        }
        return runCompiler(options);
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
}
