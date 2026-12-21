# Decaf · Лабораторная работа 3

## Генерация кода x86-64

Режим scan печатает токены. Режим parse проверяет грамматику и при успехе возвращает код 0.

Режим inter проверяет объявления, области видимости и типы. С ключом -d он показывает дерево программы.

Режим assembly строит граф потока управления и генерирует ассемблер GNU для Linux x86-64 с System V ABI.

Без -t компилятор выбирает режим assembly. Ошибки и сведения отладки направляются в stderr.

## Проверка на Windows

Запусти Docker Desktop в режиме Linux-контейнеров и дважды щёлкни по check.cmd.
Для загрузки инструментов нужен интернет. После успешной проверки откроется
build/verification/00-start-here.txt. Все файлы результата находятся в этой же папке.

В 03-instructions.txt лежат промежуточные инструкции, в 03-program.s — ассемблер. В 03-output.txt ожидается Result: 20.

## Сборка и проверка в Linux

Понадобятся sh, g++ с поддержкой C++17 и Python 3 для тестов. Для запуска сгенерированных программ нужны Linux x86-64 и gcc с библиотекой C.

    ./build.sh
    ./run.sh tests/tutorial.decaf -t scan
    ./run.sh tests/tutorial.decaf -t parse
    ./run.sh tests/tutorial.decaf -t inter -d
    ./run.sh tests/tutorial.decaf -o build/example.s
    gcc build/example.s -o build/example
    ./build/example
    python3 tests/check.py
    python3 tests/tutorial.py build/verification
