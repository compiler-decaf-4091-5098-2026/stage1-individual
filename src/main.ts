import { readFileSync, writeFileSync } from "node:fs";
import { resolve } from "node:path";
import { formatTree } from "./ast";
import { Lexer } from "./lexer";
import { Parser } from "./parser";
import { formatTokens } from "./token";

function parseArguments(args: string[]) {
    let target = "parse";
    let input = "";
    let output = "";
    let debug = false;

    for (let i = 0; i < args.length; i++) {
        const arg = args[i];
        if (arg === "-t" || arg === "--target") {
            target = args[++i];
            if (target !== "scan" && target !== "parse") {
                throw new Error("Укажите режим scan или parse");
            }
        } else if (arg === "-o" || arg === "--output") {
            output = args[++i];
            if (!output || output.startsWith("-")) throw new Error("Укажите имя выходного файла");
        } else if (arg === "-d" || arg === "--debug") {
            debug = true;
        } else if (arg === "-O" || arg === "--opt") {
            // Оптимизации относятся к следующим этапам. Пропускаем их список, если он задан.
            const next = args[i + 1];
            if (next && !next.startsWith("--") && !["-d", "-t", "-o", "-O"].includes(next)) i++;
        } else if (arg.startsWith("-")) {
            throw new Error(`Неизвестный параметр ${arg}`);
        } else {
            if (input) throw new Error("Разрешён только один входной файл");
            input = arg;
        }
    }

    if (!input) throw new Error("Запуск: ./run.sh [-t scan|parse] [-d] [-o файл] программа.dcf");
    if (output && resolve(input) === resolve(output)) {
        throw new Error("Для вывода укажите другой файл, чтобы сохранить исходную программу");
    }
    return { target, input, output, debug };
}

function main(): void {
    const { target, input, output, debug } = parseArguments(process.argv.slice(2));
    const source = readFileSync(input, "utf8");
    let result = "";

    try {
        const tokens = new Lexer(source).tokenize();
        if (target === "scan") {
            result = formatTokens(tokens);
        } else {
            const tree = new Parser(tokens).parseProgram();
            if (debug) result = formatTree(tree);
        }
    } catch (error) {
        if (error instanceof Error) throw new Error(`${input}:${error.message}`);
        throw error;
    }

    if (output) writeFileSync(output, result);
    else process.stdout.write(result);
}

try {
    main();
} catch (error) {
    console.error(error instanceof Error ? error.message : error);
    process.exitCode = 1;
}
