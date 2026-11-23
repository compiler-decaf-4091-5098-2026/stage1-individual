#!/bin/sh
set -eu
cd "$(dirname "$0")"

if [ -f build/bin/decaf.exe ]; then
    exec ./build/bin/decaf.exe "$@"
fi

if [ -f build/bin/decaf ]; then
    exec ./build/bin/decaf "$@"
fi

echo "decaf: executable not found; run ./build.sh first" >&2
exit 1
