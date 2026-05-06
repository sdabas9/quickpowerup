#!/bin/bash
set -e
cd "$(dirname "$0")/.."
mkdir -p build
cd build
cmake ..
make -j
echo "Built: $(pwd)/powerup.wasm + powerup.abi"
