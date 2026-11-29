#!/bin/sh
set -eu

root=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
cd "$root"
./build.sh

scratch=$(mktemp -d)
trap 'rm -f "$scratch/stdout" "$scratch/stderr"; rmdir "$scratch"' EXIT

fail() {
    printf 'FAIL: %s\n' "$1" >&2
    exit 1
}

assert_contains() {
    if ! printf '%s\n' "$1" | grep -F -q -- "$2"; then
        fail "expected output to contain $2"
    fi
}

assert_error() {
    status=0
    ./run.sh -t "$1" "Tests/$2" >"$scratch/stdout" 2>"$scratch/stderr" || status=$?
    diagnostic=$(tr -d '\r' <"$scratch/stderr")
    if [ "$status" -ne 1 ] || [ -s "$scratch/stdout" ] || [ "$diagnostic" != "$3" ]; then
        fail "$2: expected exit 1 and '$3' on stderr, got exit $status and '$diagnostic'"
    fi
}

tokens=$(./run.sh -t scan Examples/expressions.decaf)
assert_contains "$tokens" '8:11 LONG_LITERAL 0x2AL'
assert_contains "$tokens" '9:1 RIGHT_BRACE }'
if printf '%s\n' "$tokens" | grep -E -q 'Multiplication|suffix|SLASH'; then
    fail 'scan emitted tokens from comments'
fi

tree=$(./run.sh -t parse Examples/expressions.decaf)
assert_contains "$tree" 'operator=+, right=BinaryExpression[left=IntegerLiteral[lexeme=2], operator=*, right=IntegerLiteral[lexeme=3]]'
assert_contains "$tree" 'LongLiteral[lexeme=0x2AL]'

tree=$(./run.sh -t parse Examples/hello.decaf)
assert_contains "$tree" 'imports=[printf]'
assert_contains "$tree" 'Call[name=printf, arguments=[StringLiteral[lexeme="Hello, Decaf!\n"]]]'

assert_error scan unterminated-string.decaf '2:12: unterminated string literal'
assert_error parse missing-parenthesis.decaf "2:14: expected ')', found '{'"
assert_error parse missing-semicolon.decaf "4:1: expected ';', found '}'"
assert_error parse trailing-token.decaf "1:16: expected end of file, found 'extra'"

printf '%s\n' 'All lexer and parser tests passed.'
