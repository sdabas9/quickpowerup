#!/bin/bash
set -e
cd "$(dirname "$0")/.."

CONTRACT_ACCOUNT="${CONTRACT_ACCOUNT:?set CONTRACT_ACCOUNT}"
CLEOS_URL="${CLEOS_URL:-http://jungle4.cryptolions.io}"
WALLET="${WALLET:-ylin}"
PWD_FILE="${PWD_FILE:-/Users/sachitdabas/smartcontracts/bespangle/kylin.pwd}"

if [ ! -f build/powerup.wasm ] || [ ! -f build/powerup.abi ]; then
  echo "build artifacts missing; run scripts/build.sh first" >&2
  exit 1
fi

cleos wallet unlock -n "$WALLET" --password "$(cat "$PWD_FILE")" 2>/dev/null || true
cleos -u "$CLEOS_URL" set contract "$CONTRACT_ACCOUNT" ./build powerup.wasm powerup.abi -p "$CONTRACT_ACCOUNT@active"
echo "deployed $CONTRACT_ACCOUNT to $CLEOS_URL"
