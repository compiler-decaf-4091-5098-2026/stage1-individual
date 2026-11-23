#!/bin/sh
set -eu
cd "$(dirname "$0")"

if ! command -v cmake >/dev/null 2>&1; then
    echo "decaf: cmake is required" >&2
    exit 1
fi

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
