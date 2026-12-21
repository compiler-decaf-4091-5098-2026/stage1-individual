#!/usr/bin/env bash
# demo.sh -- сценарий показа компилятора на защите.
#
#   bash scripts/demo.sh              # с паузами (Enter между шагами)
#   bash scripts/demo.sh --no-pause   # без пауз, подряд
#   bash scripts/demo.sh --no-suite   # без финального прогона всех тестов
#
# Требуется: g++, gcc, python3.

set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
STAGE4_DIR="$ROOT/stage4-optimization/decaf"
BIN="/tmp/decaf-demo"
PAUSE=1
WITH_SUITE=1

for arg in "$@"; do
    case "$arg" in
        --no-pause) PAUSE=0 ;;
        --no-suite) WITH_SUITE=0 ;;
        -h|--help)
            sed -n '2,9p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
            exit 0 ;;
        *) echo "неизвестный аргумент: $arg" >&2; exit 2 ;;
    esac
done

step() {
    echo ""
    echo "──────────────────────────────────────────────────────────────"
    echo "  $1"
    echo "──────────────────────────────────────────────────────────────"
}

pause() {
    if [[ $PAUSE -eq 1 && -t 0 ]]; then
        read -r -p "  Enter — дальше… " _
    fi
}

if [[ ! -d "$STAGE4_DIR" ]]; then
    echo "нет каталога: $STAGE4_DIR" >&2
    exit 2
fi

step "1. Четыре каталога — четыре этапа компилятора"
for d in "$ROOT"/stage*/; do
    echo "  $(basename "$d")"
done
pause

step "2. Сборка компилятора (8 файлов, C++17, без предупреждений)"
if ! ( cd "$STAGE4_DIR" && g++ -std=c++17 -O2 -Wall -Wextra -o "$BIN" \
        main.cpp lexer.cpp parser.cpp ir.cpp sema.cpp cfg.cpp opt.cpp codegen.cpp ); then
    echo "СБОРКА УПАЛА" >&2
    exit 1
fi
echo "  готово: $BIN"
pause

step "3. Сканер: тип, текст и позиция каждой лексемы (-t scan)"
( cd "$STAGE4_DIR" && "$BIN" -t scan tests/valid/08_recursion.decaf | head -n 10 )
pause

step "4. IR: типы, символы, слоты кадра (-t ir)"
( cd "$STAGE4_DIR" && "$BIN" -t ir tests/valid/08_recursion.decaf | head -n 22 )
pause

step "5. CFG: базовые блоки и рёбра (-t cfg)"
( cd "$STAGE4_DIR" && "$BIN" -t cfg tests/valid/08_recursion.decaf | head -n 18 )
pause

step "6. Диагностика: 17 ошибок за один запуск"
( cd "$STAGE4_DIR" && "$BIN" tests/invalid/01_semantic_errors.decaf )
rc=$?
echo "  exit=$rc"
pause

step "7. Генерация ассемблера, сборка gcc, запуск"
( cd "$STAGE4_DIR" && "$BIN" -S tests/valid/08_recursion.decaf -o /tmp/demo-p.s ) || exit 1
gcc -o /tmp/demo-p /tmp/demo-p.s || exit 1
/tmp/demo-p
pause

step "8. Фрагмент сгенерированного кода (fact)"
sed -n '/^_D_Main_fact:/,/\.size _D_Main_fact/p' /tmp/demo-p.s | head -n 20
pause

step "9. Проверка времени выполнения: выход за границу массива"
( cd "$STAGE4_DIR" && "$BIN" -S tests/runtime/01_bounds_write.decaf -o /tmp/demo-b.s ) || exit 1
gcc -o /tmp/demo-b /tmp/demo-b.s || exit 1
/tmp/demo-b
echo "  exit=$?"
pause

step "10. Проверка времени выполнения: конец non-void метода"
( cd "$STAGE4_DIR" && "$BIN" -S tests/runtime/04_falloff.decaf -o /tmp/demo-f.s ) || exit 1
gcc -o /tmp/demo-f /tmp/demo-f.s || exit 1
/tmp/demo-f
echo "  exit=$?"

step "11. Оптимизация: свёртка констант и мёртвый код (-t opt)"
( cd "$STAGE4_DIR" && "$BIN" -t opt tests/optimize/01_folding.decaf | head -n 26 )
pause

if [[ $WITH_SUITE -eq 1 ]]; then
    step "12. Полный набор тестов (35 тестов, с -O)"
    ( cd "$STAGE4_DIR" && python3 tests/run_tests.py --compiler "$BIN" --optimize )
fi

echo ""
echo "Готово."
