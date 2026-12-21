#!/bin/sh
set -eu

project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
mkdir -p "$project_dir/build"

"${CXX:-g++}" -std=c++17 -Wall -Wextra -Wpedantic \
    "$project_dir"/src/*.cpp \
    -o "$project_dir/build/decaf"
