#!/usr/bin/env python3
"""Сохраняет результаты учебного примера по шагам компиляции."""

import argparse
import os
from pathlib import Path
import tempfile

from check import ROOT, RUN, compile_decaf, require, run


SOURCE = ROOT / "tests/tutorial.decaf"
EXPECTED = "Result: 20\n"


def save(folder, name, text):
    (folder / name).write_text(text, encoding="utf-8")


def check_first_two_labs(results, temporary):
    source = SOURCE.relative_to(ROOT)
    text = SOURCE.read_text(encoding="utf-8")
    save(results, "example.decaf", text)

    tokens = compile_decaf(RUN, source, "-t", "scan")
    require(tokens, 0)
    assert "7 IDENTIFIER a\n7 =\n7 INTLITERAL 2\n7 +\n7 INTLITERAL 3\n7 ;\n" in tokens.stdout
    save(results, "01-tokens.txt", tokens.stdout)
    require(compile_decaf(RUN, source, "-t", "parse"), 0, output="")

    syntax_error = temporary / "syntax-error.decaf"
    syntax_error.write_text(text.replace("a = 2 + 3;", "a = 2 + 3", 1), encoding="utf-8")
    rejected = compile_decaf(RUN, syntax_error, "-t", "parse")
    require(rejected, 1, "Expected ';'", "")
    save(results, "01-syntax-error.txt", rejected.stderr)

    typed = compile_decaf(RUN, source, "-t", "inter", "-d")
    require(typed, 0, "AST\n", "")
    save(results, "02-tree.txt", "AST\n" + typed.stderr.split("AST\n", 1)[1])

    semantic_error = temporary / "semantic-error.decaf"
    semantic_error.write_text(text.replace("copy = a;", "copy = unknown;", 1), encoding="utf-8")
    require(compile_decaf(RUN, semantic_error, "-t", "parse"), 0, output="")
    rejected = compile_decaf(RUN, semantic_error, "-t", "inter")
    require(rejected, 1, "Undeclared identifier 'unknown'", "")
    save(results, "02-semantic-error.txt", rejected.stderr)


def run_program(results, temporary, lab, flags):
    asm = temporary / f"{lab}-program.s"
    executable = temporary / f"{lab}-program"
    compiled = compile_decaf(RUN, SOURCE.relative_to(ROOT), "-d", "-O", flags, "-o", str(asm))
    require(compiled, 0, "IR after optimization selection", "")
    ir = compiled.stderr.split("IR after optimization selection\n", 1)[1]
    save(results, f"{lab}-instructions.txt", ir)
    save(results, f"{lab}-program.s", asm.read_text(encoding="utf-8"))
    require(run([os.environ.get("CC", "gcc"), str(asm), "-o", str(executable)]), 0)
    executed = run([str(executable)])
    require(executed, 0, output=EXPECTED)
    save(results, f"{lab}-output.txt", executed.stdout)
    return ir


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("results", type=Path)
    args = parser.parse_args()
    results = args.results.resolve()
    results.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="decaf-tutorial-") as path:
        temporary = Path(path)
        check_first_two_labs(results, temporary)
        baseline = run_program(results, temporary, "03", "-all")
        lab4 = run_program(results, temporary, "04", "copy,cse,dce")
        lab5 = run_program(results, temporary, "05", "all")

    assert baseline.count(" = * ") == 2 and lab4.count(" = * ") == 1
    assert " 100\n" in baseline and " 100\n" not in lab4
    assert "branch " in baseline and "branch " not in lab5
    assert lab5.count("call printf") == 1 and " 20\n" in lab5
    save(results, "00-start-here.txt", """ПРОВЕРКА ПРИМЕРА DECAF ПРОШЛА

example.decaf — исходный текст программы.
Её ожидаемый вывод — Result: 20.

Лабораторная 1
  01-tokens.txt — текст разобран на токены. Найди строку 7 с выражением a = 2 + 3.
  01-syntax-error.txt — без точки с запятой парсер сообщает Expected ';'.

Лабораторная 2
  02-tree.txt — дерево программы с типами и номерами объявлений.
  02-semantic-error.txt — запись copy = unknown; проходит проверку грамматики,
  а проверка смысла останавливается на неизвестном имени unknown.

Лабораторная 3
  03-instructions.txt — базовые блоки и инструкции компилятора.
  03-program.s — ассемблер. Из этого файла собрана исполняемая программа.
  03-output.txt — результат её запуска: Result: 20.

Лабораторная 4
  Сравни 03-instructions.txt и 04-instructions.txt. Знак * был дважды,
  остался один раз. Прибавление 100 исчезло. Вывод в 04-output.txt тот же.

Лабораторная 5
  В 05-instructions.txt остался один вызов printf с готовым числом 20.
  Файлы 03-output.txt, 04-output.txt и 05-output.txt совпадают.
  При запуске через check.cmd файл 05-benchmark.txt показывает замеры скорости
  на отдельной программе с длинным циклом.

test-log.txt — результаты полного набора тестов при запуске через check.cmd.
Первые две цифры в имени файла указывают номер лабораторной работы.
""")
    print("Учебный пример: Result: 20 во всех трёх сборках.")


if __name__ == "__main__":
    main()
