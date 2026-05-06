#!/bin/bash
set -e
cd "$(dirname "$0")/.."
mkdir -p build
clang++ -std=c++17 -O0 -g \
    -Iinclude \
    -o build/pricing_test \
    tests/unit/pricing_test.cpp
echo "Built: build/pricing_test"
