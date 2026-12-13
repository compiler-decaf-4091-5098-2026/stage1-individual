#!/bin/sh
set -eu
exec node "$(dirname "$0")/dist/main.js" "$@"
