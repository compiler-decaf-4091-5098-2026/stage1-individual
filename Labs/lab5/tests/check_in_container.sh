#!/bin/sh
set -eu

apk add --no-cache -q g++ python3
mkdir /tmp/decaf
cp -R /source/src /source/tests /source/build.sh /source/run.sh /tmp/decaf/
cd /tmp/decaf

./build.sh
if ! python3 tests/check.py > /results/test-log.txt 2>&1; then
    cat /results/test-log.txt
    exit 1
fi
cat /results/test-log.txt
python3 tests/tutorial.py /results
python3 tests/benchmark.py > /results/05-benchmark.txt
