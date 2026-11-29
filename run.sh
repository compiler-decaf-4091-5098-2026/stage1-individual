#!/bin/sh
set -eu

root=$(CDPATH= cd "$(dirname "$0")" && pwd)
classes="$root/build/classes"
if [ ! -f "$classes/decaf/Main.class" ]; then
    printf '%s\n' 'Run build.sh first.' >&2
    exit 1
fi

exec "${JAVA_HOME:+$JAVA_HOME/bin/}java" -cp "$classes" decaf.Main "$@"
