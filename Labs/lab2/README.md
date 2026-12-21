# Decaf · Лабораторная работа 2

## Семантический анализ и дерево программы

Режим scan печатает токены. Режим parse проверяет грамматику и при успехе возвращает код 0.

Режим inter проверяет объявления, области видимости и типы. С ключом -d он показывает дерево программы.

Без -t компилятор выбирает режим inter. Ошибки и сведения отладки направляются в stderr.

## Проверка на Windows

Запусти Docker Desktop в режиме Linux-контейнеров и дважды щёлкни по check.cmd.
Для загрузки инструментов нужен интернет. После успешной проверки откроется
build/verification/00-start-here.txt. Все файлы результата находятся в этой же папке.

В 02-tree.txt показано дерево с типами. В 02-semantic-error.txt видно, как проверка обнаружила необъявленное имя unknown в копии примера.

## Сборка и проверка в Linux

Понадобятся sh, g++ с поддержкой C++17 и Python 3 для тестов.

    ./build.sh
    ./run.sh tests/tutorial.decaf -t scan
    ./run.sh tests/tutorial.decaf -t parse
    ./run.sh tests/tutorial.decaf -t inter -d
    python3 tests/check.py
    python3 tests/tutorial.py build/verification
