#!/bin/bash
# Integration tests against Jungle4. Drives `eosio.token::transfer` calls (with
# memo "<receiver> <cpu_pct>") via scripts/push.js — cleos can't decode our
# deployed ABI 1.2.
#
# Required env:
#   PRIVATE_KEY        active key for FROM (e.g. bespangle123)
#   CONTRACT_ACCOUNT   the deployed contract (default: pwrupwrapper)
#   RECEIVER           an existing Jungle4 account to receive resources
#
# Optional env:
#   FROM           sender of the EOS transfer (default: bespangle123)
#   CLEOS_URL      RPC endpoint (default: http://jungle4.cryptolions.io)
#   NODE_PATH      where eosjs is installed (default: bespangle's node_modules)
set -e
cd "$(dirname "$0")/../.."

: "${PRIVATE_KEY:?set PRIVATE_KEY (active key for FROM)}"
CONTRACT="${CONTRACT_ACCOUNT:-pwrupwrapper}"
FROM="${FROM:-bespangle123}"
RECEIVER="${RECEIVER:?set RECEIVER}"
CLEOS_URL="${CLEOS_URL:-http://jungle4.cryptolions.io}"
NODE_PATH="${NODE_PATH:-/Users/sachitdabas/smartcontracts/bespangle/node_modules}"
export PRIVATE_KEY CLEOS_URL NODE_PATH

expect_ok() {
  echo "==> push.js $*"
  node scripts/push.js "$@"
}

expect_fail() {
  set +e
  node scripts/push.js "$@" >/dev/null 2>&1
  rc=$?
  set -e
  if [ "$rc" -eq 0 ]; then
    echo "  expected failure but command succeeded: push.js $*"; exit 1
  fi
  echo "  rejected as expected"
}

transfer_data() {
  local quantity="$1" memo="$2"
  printf '{"from":"%s","to":"%s","quantity":"%s","memo":"%s"}' \
    "$FROM" "$CONTRACT" "$quantity" "$memo"
}

# Test 1: 70/30 split (happy path)
echo "--- Test 1: 70/30 split, 0.5 EOS ---"
expect_ok eosio.token transfer "$(transfer_data "0.5000 EOS" "$RECEIVER 70")" "$FROM@active"

# Test 2: CPU only
echo "--- Test 2: CPU only, 0.3 EOS ---"
expect_ok eosio.token transfer "$(transfer_data "0.3000 EOS" "$RECEIVER 100")" "$FROM@active"

# Test 3: NET only
echo "--- Test 3: NET only, 0.3 EOS ---"
expect_ok eosio.token transfer "$(transfer_data "0.3000 EOS" "$RECEIVER 0")" "$FROM@active"

# Test 4: powerups row visible
echo "--- Test 4: powerups row visible ---"
curl -s -X POST "$CLEOS_URL/v1/chain/get_table_rows" \
  -H 'Content-Type: application/json' \
  -d "{\"json\":true,\"code\":\"$CONTRACT\",\"scope\":\"$CONTRACT\",\"table\":\"powerups\",\"lower_bound\":\"$RECEIVER\",\"upper_bound\":\"$RECEIVER\",\"limit\":1}"
echo

# Test 5: cleanup before expiry should be rejected
echo "--- Test 5: cleanup before expiry rejected ---"
expect_fail "$CONTRACT" cleanup "{\"receiver\":\"$RECEIVER\"}" "$FROM@active"

# Test 6: invalid percent
echo "--- Test 6: invalid percent rejected ---"
expect_fail eosio.token transfer "$(transfer_data "0.5000 EOS" "$RECEIVER 101")" "$FROM@active"

# Test 7: per-leg below min_powerup_fee
# min_powerup_fee on Jungle4 is 0.1000 EOS at the time of writing.
# 0.0500 EOS at 50/50 → each leg 0.025 < 0.1, must reject.
echo "--- Test 7: per-leg below min_powerup_fee rejected ---"
expect_fail eosio.token transfer "$(transfer_data "0.0500 EOS" "$RECEIVER 50")" "$FROM@active"

# Test 8: malformed memo (no space)
echo "--- Test 8: malformed memo (no space) rejected ---"
expect_fail eosio.token transfer "$(transfer_data "0.5000 EOS" "$RECEIVER")" "$FROM@active"

# Test 9: non-digit cpu_pct
echo "--- Test 9: non-digit cpu_pct rejected ---"
expect_fail eosio.token transfer "$(transfer_data "0.5000 EOS" "$RECEIVER abc")" "$FROM@active"

# Test 10: unknown receiver
echo "--- Test 10: unknown receiver rejected ---"
expect_fail eosio.token transfer "$(transfer_data "0.5000 EOS" "nooneacctxx 50")" "$FROM@active"

echo
echo "ALL HAPPY-PATH AND NEGATIVE TESTS PASSED"
echo "MANUAL: re-run cleanup after 24h to verify Test 5 succeeds once row is expired."
