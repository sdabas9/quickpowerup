# PowerUp Wrapper

A smart contract for legacy EOS / Vaulta chains that wraps the native `powerup` action with a **transfer + memo** interface.

Send the chain's core token (EOS or A) to the contract account with memo `"<receiver> <cpu_pct>"`; the contract splits the transferred amount between CPU and NET, finds the optimal `frac` per leg via bisection of `eosio.system`'s pricing curve, and dispatches the inline `powerup` action paid by the contract itself. Unused funds (the gap between budget and chain-charged fee) accumulate on the contract account.

## Live deployments

| Chain | Account | Token contract | Symbol | RPC |
|---|---|---|---|---|
| Vaulta mainnet | `quickpowerup` | `core.vaulta` | `A,4` | `https://eos.api.eosnation.io` |
| EOS Jungle4 testnet | `pwrupwrapper` | `eosio.token` | `EOS,4` | `http://jungle4.cryptolions.io` |

The same WASM binary runs on both — currency-routed via two `on_notify` handlers (one per token contract).

See `docs/superpowers/specs/2026-05-06-powerup-wrapper-design.md` for the full design.

## Use

Power up `<receiver>` from `<from>`'s wallet, allocating `<cpu_pct>` of the budget to CPU:

**Vaulta mainnet (A):**
```bash
PRIVATE_KEY=<active key of from> \
  CLEOS_URL=https://eos.api.eosnation.io \
  node scripts/push.js core.vaulta transfer \
  '{"from":"<from>","to":"quickpowerup","quantity":"1.0000 A","memo":"<receiver> <cpu_pct>"}' \
  '<from>@active'
```

**EOS Jungle4 testnet (EOS):**
```bash
PRIVATE_KEY=<active key of from> \
  CLEOS_URL=http://jungle4.cryptolions.io \
  node scripts/push.js eosio.token transfer \
  '{"from":"<from>","to":"pwrupwrapper","quantity":"1.0000 EOS","memo":"<receiver> <cpu_pct>"}' \
  '<from>@active'
```

`scripts/push.js` is a thin eosjs wrapper because cleos's ABI 1.2 deserializer can't decode this contract's ABI for action calls. The contract's `cleanup(receiver)` action takes no auth (anyone can erase an expired row).

## Build

    ./scripts/build.sh         # WASM contract → build/powerup.wasm + .abi
    ./scripts/build_tests.sh   # native unit tests for pricing math

## Test

    ./build/pricing_test       # native unit tests for pricing math
    
    # Integration tests against Jungle4
    PRIVATE_KEY=<active key for FROM> \
      CONTRACT_ACCOUNT=pwrupwrapper \
      RECEIVER=<receiver account> \
      ./tests/integration/test_powerup.sh

## Deploy

    CONTRACT_ACCOUNT=<account> ./scripts/deploy.sh

`scripts/deploy.sh` defaults to Jungle4 + the `ylin` wallet. For Vaulta, override `CLEOS_URL`, `WALLET`, and `PWD_FILE`. The contract requires `eosio.code` on its own `active` permission to dispatch inline actions as itself — apply once at first deploy:

    cleos set account permission <account> active --add-code -p <account>@active

## How currency routing works

```
                     ┌────────────────────────────────────────────┐
   eosio.token───►   │ on_eos_transfer  ──────► eosio::powerup    │
   transfer (EOS)    │  (system_contract = "eosio")               │
                     │                                            │
   core.vaulta───►   │ on_vaulta_transfer  ──► core.vaulta::      │
   transfer (A)      │  (system_contract = "core.vaulta")  powerup│
                     └────────────────────────────────────────────┘
                                ▲
                                │ both read shared state at
                                │ eosio::powup.state (scope=0)
                                │ for bisection.
```

`core.vaulta` is a Vaulta-side wrapper that re-exposes the `eosio.system` action surface but transacts in `A`. It shares `eosio::powup.state` and accepts `A` as `max_payment` 1:1 with EOS.

## License

MIT.
