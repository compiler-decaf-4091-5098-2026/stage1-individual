#!/bin/sh
set -eu

root=$(CDPATH= cd "$(dirname "$0")" && pwd)
classes="$root/build/classes"
mkdir -p "$classes"

exec "${JAVA_HOME:+$JAVA_HOME/bin/}javac" --release 17 -encoding UTF-8 \
    -d "$classes" "$root"/src/decaf/*.java
