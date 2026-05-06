# PowerUp Wrapper Contract — Design

**Date:** 2026-05-06 (revised after on-chain bring-up on both chains)
**Status:** Implemented and live.
**Deployments:**
- **Vaulta mainnet** — account `quickpowerup`, accepts `A` via `core.vaulta::transfer`, dispatches `core.vaulta::powerup`
- **EOS Jungle4 testnet** — account `pwrupwrapper`, accepts `EOS` via `eosio.token::transfer`, dispatches `eosio::powerup`

The same WASM binary runs on both chains — dispatch is routed by which `on_notify` handler fires.

## 1. Goal

A standalone smart contract that wraps the native `powerup` action on legacy EOS / Vaulta chains so callers can express their intent as a **budget + CPU percentage** instead of raw `cpu_frac` / `net_frac` / `max_payment` parameters. The contract:

- Receives a transfer to itself with memo `"<receiver> <cpu_pct>"`. Two notification handlers:
  - `eosio.token::transfer` (legacy EOS path — input symbol typically `EOS,4`)
  - `core.vaulta::transfer` (Vaulta path — input symbol typically `A,4`)
- Splits the transferred amount into a CPU leg (`cpu_pct%`) and a NET leg (`100 − cpu_pct%`).
- For each non-zero leg, computes the **largest fraction** of the resource the leg's budget can buy (by reading `eosio::powup.state` — shared between the legacy and Vaulta paths since `core.vaulta` is a wrapper — and inverting the price curve via bisection).
- Dispatches one inline `<system>::powerup` per non-zero leg, where `<system>` is `eosio` for the EOS path and `core.vaulta` for the A path. Paid by the contract account itself (`payer = get_self()`); `max_payment` is sent in the original transfer's symbol.
- Records a row keyed by `receiver` with `valid_until = now + 86400s` (RAM paid by the contract).
- Exposes a `cleanup(receiver)` action anyone can call once the row is expired.
- Any input that the chain doesn't charge (i.e., the gap between the leg budget and the chain-computed fee) accumulates on the contract account. There is no refund or withdrawal flow.

## 2. Non-Goals (YAGNI)

- Per-sender unused-balance tracking. Unused EOS is held by the contract account globally; no per-user accounting.
- Refund / withdrawal action.
- Batch / multi-receiver in a single transfer (one transfer = one receiver).
- Configurable `days` (hardcoded to 1, matching the chain's `state.powerup_days`).
- Off-chain client / UI beyond build / deploy / test scripts.
- Auto-cleanup of expired rows on a schedule.
- Action-based entry point (`dopowerup`). The original design exposed an action; pivot to transfer-notification removed it during bring-up because the action-based flow required every payer to pre-link `pwrupwrapper@eosio.code` into their own active permission.

## 3. Architecture

### 3.1 Project layout

```
/Users/sachitdabas/powerup/
├── CMakeLists.txt           # custom rule wrapping eosio-cpp directly (find_package(cdt) is flaky on macOS)
├── README.md
├── include/
│   ├── types.hpp            # POD pricing_state struct + RATIO_DENOM constant
│   ├── pricing.hpp          # pure pricing math; mirror of eosio.system::calc_powerup_fee
│   └── powerup.hpp          # contract class, mirror types, table struct
├── src/
│   └── powerup.cpp          # contract implementation
├── scripts/
│   ├── build.sh             # invokes cmake + make → build/powerup.{wasm,abi}
│   ├── build_tests.sh       # native build of pricing unit tests
│   ├── deploy.sh            # cleos set contract against Jungle4
│   └── push.js              # eosjs-based action pusher (cleos can't decode the deployed ABI 1.2)
├── tests/
│   ├── unit/pricing_test.cpp        # native C++ tests for pure math
│   └── integration/test_powerup.sh  # transfer-driven integration tests against Jungle4
└── docs/superpowers/specs/2026-05-06-powerup-wrapper-design.md
```

### 3.2 Contract surface

```cpp
[[eosio::contract("powerup")]]
class powerup_wrapper : public eosio::contract {
public:
    using contract::contract;

    [[eosio::on_notify("eosio.token::transfer")]]
    void on_eos_transfer(eosio::name from, eosio::name to,
                         eosio::asset amount, std::string memo);

    [[eosio::on_notify("core.vaulta::transfer")]]
    void on_vaulta_transfer(eosio::name from, eosio::name to,
                            eosio::asset amount, std::string memo);

    [[eosio::action]]
    void cleanup(eosio::name receiver);

private:
    pricing_state to_pricing(const powup_state_resource& r);
    void on_transfer_impl(eosio::name from, eosio::name to,
                          eosio::asset amount, std::string memo,
                          eosio::name system_contract);
    void do_powerup(eosio::name receiver, eosio::asset amount, uint8_t cpu_pct,
                    eosio::name system_contract);
};
```

There is **no `dopowerup` action**. The transfer-notification handlers are the only entry points for powering up. Each handler delegates to a common `on_transfer_impl`, passing the matching `system_contract` (`eosio` or `core.vaulta`); that `system_contract` becomes both (a) the inline-action target and (b) part of routing decisions in `do_powerup`.

### 3.3 State

```cpp
struct [[eosio::table("powerups"), eosio::contract("powerup")]] powerup_row {
    eosio::name        receiver;        // primary key
    eosio::name        payer;           // always == get_self() in the current design
    eosio::asset       amount;          // total transferred budget
    uint8_t            cpu_pct;
    eosio::time_point  powered_up_at;
    eosio::time_point  valid_until;     // powered_up_at + 86400s

    uint64_t primary_key() const { return receiver.value; }
};
typedef eosio::multi_index<"powerups"_n, powerup_row> powerups_t;  // scope = get_self()
```

- **RAM payer:** `get_self()` (the contract). One row per `receiver`. Upsert via `emplace` / `modify`.
- The `payer` field is retained in the row for forwards-compatibility but is always set to the contract account in this design.

## 4. Pricing — Mirror of `eosio.system`

**Source of truth:** `eosio.contracts/contracts/eosio.system/src/powerup.cpp` (the `calc_powerup_fee`, `price_function`, and `price_integral_delta` functions). Implementation in `include/pricing.hpp` mirrors them.

### 4.1 Reading `powup.state`

The on-chain singleton lives at `code = "eosio"_n, scope = 0` (an integer 0, **not** the eosio name). On Vaulta the `core.vaulta::powerup` action is a wrapper that re-uses the same `eosio::powup.state` — there's no separate Vaulta state singleton — so we always read from `eosio` regardless of which `on_notify` handler fired.

```cpp
typedef eosio::singleton<"powup.state"_n, powup_state> powup_state_t;
powup_state_t state("eosio"_n, 0);
auto s = state.get();
```

### 4.2 Pricing math

The chain's `calc_powerup_fee` takes a `utilization_increase` (an integer "amount" of resource), and returns `ceil(fee)` in EOS-raw units. The fee composition:

1. If `state.utilization < state.adjusted_utilization`, charge a **premium** at `price_function(adjusted_utilization)` for the gap `[utilization, min(end, adjusted_utilization)]`. (Doesn't fire for our typical state, which has utilization > adjusted_utilization.)
2. Then add `price_integral_delta(start_after_premium, end)`.

The integral itself:

```
fee = min_price * end_u - min_price * start_u
    + coefficient * (end_u^exponent - start_u^exponent)

where:
    coefficient = (max_price - min_price) / exponent
    start_u     = start_utilization / weight        ← NO `assumed_stake_weight` subtraction
    end_u       = end_utilization   / weight
```

(An earlier draft of this spec subtracted `assumed_stake_weight` from `start_utilization` and `end_utilization` — that was incorrect and caused the bring-up failure on Jungle4. The chain does not subtract it.)

### 4.3 Bisection (`find_max_frac`)

`eosio::powerup` takes a `frac` parameter in units of `powerup_frac = 1e15`. The chain converts it to an amount via `amount = frac * weight / 1e15`. So we must:

1. Bisect on `amount` (utilization increase) over `[0, weight - utilization]`.
2. For each `mid`, compute `fee = calc_powerup_fee(state, mid)`.
3. Find the largest `mid` whose fee `≤ budget`.
4. Verify `fee ≥ min_powerup_fee` (else return 0; caller aborts).
5. Convert back: `frac = mid * 1e15 / weight` (using `__int128` to avoid overflow).

(An earlier draft confused frac and amount — bisecting on amount but returning the iteration variable as frac. That returned a frac roughly 99× too small for Jungle4's parameters, causing "calculated fee is below minimum" rejections. Fixed during bring-up.)

## 5. Action / Notification Semantics

### 5.1 Transfer notifications

Two `on_notify` handlers — `on_eos_transfer` and `on_vaulta_transfer` — both delegate to a common `on_transfer_impl(from, to, amount, memo, system_contract)`, where `system_contract` is `eosio` or `core.vaulta` respectively.

`on_transfer_impl` does:

1. **Filter:** Return early (no-op) if `to != get_self()`, or if `from == get_self()`, or if `from` is `eosio.ram` / `eosio.stake` / `eosio.rex` (system bookkeeping refunds), or if `from == core.vaulta` (Vaulta's internal A↔EOS swap traffic also fires `eosio.token::transfer` notifications; we must ignore those).
2. **Validate amount:** `amount.amount > 0`. The symbol is implicitly enforced by which handler fired (`eosio.token` only issues EOS, `core.vaulta` only issues A), so no explicit symbol check is performed in the handler. The chain-side guard against malformed `max_payment` is the inline `powerup` action itself.
3. **Parse memo:** Split on the first space. Both sides must be non-empty. Right side must be all digits and parse to `0..100` inclusive. Reject otherwise — this aborts the inline notification, which atomically reverts the user's transfer.
4. **Validate receiver:** `eosio::is_account(receiver)`.
5. **Delegate to `do_powerup(receiver, amount, cpu_pct, system_contract)`** (private helper).

### 5.2 `do_powerup(receiver, amount, cpu_pct, system_contract)` (private)

1. Read `eosio::powup.state` (always from `eosio`, regardless of `system_contract`). Assert `state.powerup_days == 1`.
2. Compute `cpu_budget = amount.amount * cpu_pct / 100`; `net_budget = amount.amount - cpu_budget`.
3. **Per-leg minimum guard:** Each non-zero leg's budget must be `>= state.min_powerup_fee.amount`. The min fee is denominated in EOS but A is treated 1:1 with EOS by `core.vaulta::powerup`, so the same numeric threshold works for both paths.
4. For each non-zero leg, run `find_max_frac` to compute the optimal `frac`. If the chain has no available resources at this price (frac = 0), abort.
5. Dispatch inline `<system_contract>::powerup` per leg with `permission_level{get_self(), "active"}`, parameters `(get_self(), receiver, days=1, net_frac, cpu_frac, max_payment)`. `max_payment` is constructed with `amount.symbol` — so EOS for the eosio path, A for the core.vaulta path.
6. Upsert `powerups` row with `valid_until = current_time_point() + seconds(86400)`. RAM paid by `get_self()`. The row's `amount` field carries whichever symbol the user funded with.

### 5.3 `cleanup(receiver)` action

1. **No `require_auth`** — anyone may call. The row's RAM is held by `get_self()`, so erasing simply frees contract RAM; benign.
2. Find row by `receiver`; assert exists.
3. Assert `current_time_point() >= row.valid_until` (`"powerup still active"`).
4. Erase.

### 5.4 Error handling

All validation via `eosio::check(...)`. Failures abort the transaction; if triggered from `on_transfer`, the user's `eosio.token::transfer` reverts atomically — user's EOS stays with them.

## 6. Authorization Model

- The contract sends inline actions with `permission_level{get_self(), "active"}`. To make this work, `pwrupwrapper@active` was extended (one-time) with the contract's own `eosio.code` permission:
  ```
  cleos set account permission pwrupwrapper active --add-code -p pwrupwrapper@active
  ```
- No payer-side permission setup is required. Anyone can transfer EOS to the contract; the contract acts on its own behalf for the inline `eosio::powerup`.

## 7. Build, Deploy, Test

### 7.1 Build

`scripts/build.sh` runs `cmake .. && make -j` from `build/`. `CMakeLists.txt` invokes `eosio-cpp` via a custom rule rather than `find_package(cdt) + add_contract` because the standard CDT macros fail on macOS Apple Clang. Outputs: `build/powerup.wasm`, `build/powerup.abi`.

### 7.2 Deploy

`CONTRACT_ACCOUNT=pwrupwrapper ./scripts/deploy.sh`. Pre-deploy account creation was done with `bespangle123` as creator, ~556 KiB RAM total (53 EOS for 256 KiB initial + 60 EOS for an additional 296 KiB once the wasm + tables exceeded 263 KiB), 1 EOS each staked for CPU/NET, and one PowerUp boost (0.80 EOS via `bespangle/v3powerup.sh`) to cover the deploy transaction's NET bandwidth.

### 7.3 Tests

- **Unit (`scripts/build_tests.sh && ./build/pricing_test`):** native C++ tests for pure pricing math (`weight_ratio_now`, `adjusted_utilization_now`, `price_function`, `price_integral_delta`, `calc_powerup_fee`, `find_max_frac`).
- **Integration (`tests/integration/test_powerup.sh`):** drives `eosio.token::transfer` calls via `scripts/push.js` (eosjs) instead of cleos — cleos's ABI 1.2 deserializer can't unpack our deployed binary ABI.

### 7.4 Acceptance

- Native unit tests pass green.
- **Jungle4 smoke test** (`pwrupwrapper`): `0.5 EOS, 70% CPU` for `bespangle123` succeeded; two inline `eosio::powerup` legs; bisection used 99.86–99.97% of the budget across multiple runs.
- **Vaulta mainnet smoke test** (`quickpowerup`): `0.5 A, 70% CPU` for `rep` succeeded (tx `5ff4a9ee…`); two inline `core.vaulta::powerup` legs; bisection consumed 100% of the budget; `rep` gained 11.65 GiB NET and 2.52 sec CPU.
- Proportional verification: powering up two distinct accounts on Jungle4 with 1 EOS each at 10/90 vs 50/50 splits showed CPU resources scaled at the requested 5× ratio and NET at 1.92× (~1.8× expected from 90/50), confirming the bisection allocates proportionally.

## 8. Risks & Open Questions

### 8.1 Risks

- **Math drift.** If governance changes `eosio.system`'s pricing formula or the `powup.state` struct layout, our mirror code goes stale. Symptom: transfers either reject (`max_payment` exceeded) or under-spend (frac too small to clear `min_powerup_fee`). Fix: redeploy with updated mirror code.
- **`powerup_days` change.** Hardcoded `1`. We assert `state.powerup_days == 1` to fail loudly if the chain reconfigures.
- **Floating-point determinism.** `std::pow` / `std::exp` on eosio.cdt's WASM math runtime are deterministic; same approach `eosio.system` uses.
- **Contract bandwidth.** The contract account itself consumes CPU/NET when handling each transfer (for the table write and inline action dispatch). Sustained operation requires periodic top-ups via `eosio::powerup` for the contract account itself. Out of scope here.
- **Unused-balance accumulation.** Without a withdrawal action, every powerup leaves a small residue on the contract. Eventually this accrues to a non-trivial pool with no consumer. Acceptable for now; a withdrawal-by-owner action could be added later.

### 8.2 Open questions

- Should the contract emit a CPU/NET-only short-form (e.g., memo `"<receiver>"` defaults to 50/50)? Currently rejects. Add later if needed.
- Per-sender accounting of unused balances? Currently no. Add later if user demand emerges.

## 9. Decisions Log

| # | Decision | Choice |
|---|----------|--------|
| Q1 | Wrapper form | **Pivoted from C → B-ish.** Original C ("use caller's auth") failed because EOS doesn't auto-inherit signer auth into inline actions across contracts. Switched to transfer-notification + contract-as-payer. |
| Q2 | Receiver vs payer | The "payer" concept is gone in the new design — the contract is always the on-chain payer. The transfer's `from` is the funding source; the memo names the receiver. |
| Q3 | `cpu_pct` edge cases | Allow 0 and 100 (skip zero-side leg). |
| Q4 | `days` parameter | Hardcoded to 1. |
| Q5 | Project layout | Standalone in `/Users/sachitdabas/powerup/`. |
| Q6 | Contract account name | `pwrupwrapper` |
| Q7 | Action name | Replaced by `on_notify("eosio.token::transfer")`. `dopowerup` action removed. |
| Q8a | Table key | One row per `receiver` (replace on new powerup). |
| Q8b | Cleanup of expired rows | `cleanup(receiver)` action, no auth. |
| Q9 | Pricing approach | Bisection over the eosio.system price curve. |
| Q10 | Currency / chain routing | Two `on_notify` handlers (`eosio.token::transfer` and `core.vaulta::transfer`) route to inline `eosio::powerup` and `core.vaulta::powerup` respectively. State always read from `eosio::powup.state`. `core.vaulta` filtered out of `from` to ignore Vaulta-internal swap traffic. |
| Setup | `--add-code` permission | Required on each deployment for the contract to dispatch inline actions as itself. Applied to `pwrupwrapper@active` on Jungle4 and `quickpowerup@active` on Vaulta. |
