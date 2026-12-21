# Decaf · Лабораторная работа 4

## Анализ потока данных и оптимизации

Режим scan печатает токены. Режим parse проверяет грамматику и при успехе возвращает код 0.

Режим inter проверяет объявления, области видимости и типы. С ключом -d он показывает дерево программы.

Режим assembly строит граф потока управления и генерирует ассемблер GNU для Linux x86-64 с System V ABI.

Проходы copy, cse и dce распространяют копии, устраняют повторные вычисления и удаляют мёртвый код.

Без -t компилятор выбирает режим assembly. Ошибки и сведения отладки направляются в stderr.

По умолчанию оптимизации выключены. Ключ -O all включает все доступные проходы. Список -O all,-copy выключает распространение копий. Указывай -O после имени файла.

## Проверка на Windows

Запусти Docker Desktop в режиме Linux-контейнеров и дважды щёлкни по check.cmd.
Для загрузки инструментов нужен интернет. После успешной проверки откроется
build/verification/00-start-here.txt. Все файлы результата находятся в этой же папке.

Сравни 03-instructions.txt с 04-instructions.txt. После оптимизации вместо двух умножений осталось одно. В 04-output.txt по-прежнему Result: 20.

## Сборка и проверка в Linux

Понадобятся sh, g++ с поддержкой C++17 и Python 3 для тестов. Для запуска сгенерированных программ нужны Linux x86-64 и gcc с библиотекой C.

    ./build.sh
    ./run.sh tests/tutorial.decaf -t scan
    ./run.sh tests/tutorial.decaf -t parse
    ./run.sh tests/tutorial.decaf -t inter -d
    ./run.sh tests/tutorial.decaf -O all -o build/example.s
    gcc build/example.s -o build/example
    ./build/example
    python3 tests/check.py
    python3 tests/tutorial.py build/verification
