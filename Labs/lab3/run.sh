#!/bin/sh
set -eu

project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
program="$project_dir/build/decaf"

case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        if [ -f "$program.exe" ]; then
            program="$program.exe"
        fi
        ;;
esac
if [ ! -x "$program" ]; then
    echo "Compiler is not built. Run build.sh first." >&2
    exit 1
fi

exec "$program" "$@"
