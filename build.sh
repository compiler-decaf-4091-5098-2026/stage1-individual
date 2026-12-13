#!/bin/sh
set -eu
cd "$(dirname "$0")"

if [ ! -x node_modules/.bin/tsc ]; then
    npm ci --include=dev --prefer-offline --ignore-scripts --no-audit --no-fund >&2
fi
exec ./node_modules/.bin/tsc
