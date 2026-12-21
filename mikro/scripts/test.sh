#!/usr/bin/env bash
# test.sh -- сборка компилятора Decaf и прогон регрессионных тестов.
#
#   bash scripts/test.sh                  # этапы 2, 3 и 4, обычная сборка
#   bash scripts/test.sh --stage 4        # только этап 4 (с оптимизацией)
#   bash scripts/test.sh --asan           # под AddressSanitizer + UBSan
#   bash scripts/test.sh --verbose        # печатать каждый пройденный тест
#   bash scripts/test.sh --keep           # сохранить каталог сборки
#   bash scripts/test.sh --build-dir DIR  # собрать в DIR
#
# Требуется: g++, gcc, python3.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
STAGE="all"
ASAN=0
VERBOSE=0
KEEP=0
BUILD_DIR=""
CC="${CC:-gcc}"
CXX="${CXX:-g++}"

usage() {
    cat <<'EOF'
Использование: bash scripts/test.sh [опции]

  --stage 2|3|4|all какие этапы проверять (по умолчанию all)
  --asan            собрать с AddressSanitizer и UndefinedBehaviorSanitizer
  --verbose, -v     показывать каждый пройденный тест
  --keep            не удалять каталог сборки
  --build-dir DIR   собрать в указанный каталог
  --cc PATH         C-компилятор для сгенерированного кода (по умолчанию gcc)
  -h, --help        эта справка

Требуется: g++, gcc, python3.
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --stage)      STAGE="${2:-}"; shift 2 ;;
        --stage=*)    STAGE="${1#*=}"; shift ;;
        --asan)       ASAN=1; shift ;;
        --verbose|-v) VERBOSE=1; shift ;;
        --keep)       KEEP=1; shift ;;
        --build-dir)  BUILD_DIR="${2:-}"; shift 2 ;;
        --build-dir=*) BUILD_DIR="${1#*=}"; shift ;;
        --cc)         CC="${2:-}"; shift 2 ;;
        -h|--help)    usage; exit 0 ;;
        *)            echo "неизвестный аргумент: $1" >&2; usage >&2; exit 2 ;;
    esac
done

case "$STAGE" in
    2|3|4|all) ;;
    *) echo "неверное значение --stage: '$STAGE' (ожидается 2, 3, 4 или all)" >&2; exit 2 ;;
esac

for tool in "$CXX" "$CC" python3; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "не найден '$tool' -- установите его или запустите скрипт в Linux/WSL" >&2
        exit 2
    fi
done

STAGE2_DIR="$ROOT/stage2-semantic-analysis/decaf"
STAGE3_DIR="$ROOT/stage3-codegen/decaf"
STAGE4_DIR="$ROOT/stage4-optimization/decaf"

FLAGS=(-Wall -Wextra)
if [[ $ASAN -eq 1 ]]; then
    FLAGS=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer "${FLAGS[@]}")
    echo "режим: AddressSanitizer + UndefinedBehaviorSanitizer (медленнее обычного)"
else
    FLAGS=(-O2 "${FLAGS[@]}")
fi

OWN_BUILD_DIR=0
if [[ -z "$BUILD_DIR" ]]; then
    BUILD_DIR="$(mktemp -d "${TMPDIR:-/tmp}/decaf-build-XXXXXX")"
    OWN_BUILD_DIR=1
else
    mkdir -p "$BUILD_DIR"
fi
BUILD_DIR="$(cd "$BUILD_DIR" && pwd)"

cleanup() {
    if [[ $OWN_BUILD_DIR -eq 1 && $KEEP -eq 0 ]]; then
        rm -rf "$BUILD_DIR"
    else
        echo ""
        echo "каталог сборки сохранён: $BUILD_DIR"
    fi
}
trap cleanup EXIT

build() {
    local label="$1" dir="$2" out="$3"
    shift 3
    echo ""
    echo "== Сборка: $label"
    ( cd "$dir" && "$CXX" -std=c++17 "${FLAGS[@]}" -o "$out" "$@" )
    echo "   готово: $out"
}

FAILED=0
run_suite() {
    local label="$1" dir="$2" bin="$3"
    shift 3
    echo ""
    echo "== Тесты: $label"
    local rc=0
    ( cd "$dir" && ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" \
        python3 tests/run_tests.py --compiler "$bin" "$@" ) || rc=$?
    if [[ $rc -eq 0 ]]; then
        echo "   OK"
    else
        echo "   ПРОВАЛ (код $rc)" >&2
        FAILED=1
    fi
}

EXTRA=()
[[ $VERBOSE -eq 1 ]] && EXTRA+=(--verbose)

if [[ "$STAGE" == "2" || "$STAGE" == "all" ]]; then
    if [[ ! -d "$STAGE2_DIR" ]]; then
        echo "нет каталога: $STAGE2_DIR" >&2
        exit 2
    fi
    build "этап 2 (семантика)" "$STAGE2_DIR" "$BUILD_DIR/decaf2" \
        main.cpp lexer.cpp parser.cpp ir.cpp sema.cpp
    run_suite "этап 2 (18 тестов)" "$STAGE2_DIR" "$BUILD_DIR/decaf2" "${EXTRA[@]}"
fi

if [[ "$STAGE" == "3" || "$STAGE" == "all" ]]; then
    if [[ ! -d "$STAGE3_DIR" ]]; then
        echo "нет каталога: $STAGE3_DIR" >&2
        exit 2
    fi
    build "этап 3 (кодогенерация)" "$STAGE3_DIR" "$BUILD_DIR/decaf3" \
        main.cpp lexer.cpp parser.cpp ir.cpp sema.cpp cfg.cpp codegen.cpp
    EXTRA3=("${EXTRA[@]}" --cc "$CC")
    [[ $KEEP -eq 1 ]] && EXTRA3+=(--keep)
    run_suite "этап 3 (33 теста)" "$STAGE3_DIR" "$BUILD_DIR/decaf3" "${EXTRA3[@]}"
fi

if [[ "$STAGE" == "4" || "$STAGE" == "all" ]]; then
    if [[ ! -d "$STAGE4_DIR" ]]; then
        echo "нет каталога: $STAGE4_DIR" >&2
        exit 2
    fi
    build "этап 4 (оптимизация)" "$STAGE4_DIR" "$BUILD_DIR/decaf4" \
        main.cpp lexer.cpp parser.cpp ir.cpp sema.cpp cfg.cpp opt.cpp codegen.cpp
    EXTRA4=("${EXTRA[@]}" --cc "$CC" --optimize)
    [[ $KEEP -eq 1 ]] && EXTRA4+=(--keep)
    run_suite "этап 4 (35 тестов, с -O)" "$STAGE4_DIR" "$BUILD_DIR/decaf4" "${EXTRA4[@]}"
fi

echo ""
if [[ $FAILED -eq 0 ]]; then
    echo "ИТОГО: все тесты пройдены"
else
    echo "ИТОГО: есть падения" >&2
fi
exit $FAILED
