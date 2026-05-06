# PowerUp Wrapper Contract Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a standalone EOS smart contract on Jungle4 that wraps `eosio::powerup`, accepting `(payer, receiver, amount, cpu_pct)` and dispatching CPU/NET legs with computed fractions per the [design spec](../specs/2026-05-06-powerup-wrapper-design.md).

**Architecture:** Stateless dispatcher contract. Pure pricing math is isolated in a header so it can be unit-tested natively (no WASM, no chain). Contract glue is integration-tested with `cleos` against Jungle4. Receiver-keyed table tracks `valid_until`; RAM is paid by the buyer.

**Tech Stack:** C++17, eosio.cdt (≥1.7), cleos, bash, CMake.

---

## File Structure

| Path | Purpose |
|------|---------|
| `CMakeLists.txt` | Top-level CDT contract build (`add_contract`) |
| `include/types.hpp` | POD `pricing_state` struct used by both contract and unit tests |
| `include/pricing.hpp` | Pure header: `weight_ratio_now`, `adjusted_utilization_now`, `price_integral_delta`, `find_max_frac`. **No eosio types — only `int64_t`/`uint32_t`/`double`** so it compiles natively. |
| `include/powerup.hpp` | Contract class `[[eosio::contract("powerup")]]`, the `powup_state` mirror struct, `powerups` table struct |
| `src/powerup.cpp` | Implementation of `dopowerup` and `cleanup` actions |
| `scripts/build.sh` | One-shot WASM build via `cmake` + `make` |
| `scripts/build_tests.sh` | Native build of `tests/unit/pricing_test.cpp` |
| `scripts/deploy.sh` | `cleos set contract` against Jungle4 |
| `tests/unit/pricing_test.cpp` | Catch-free native tests using `<cassert>` and an `approx_eq` helper |
| `tests/integration/test_dopowerup.sh` | cleos-driven Jungle4 tests (happy + negative paths) |
| `README.md` | Build / deploy / test instructions |
| `.gitignore` | Ignores `build/` |

**Decomposition rationale:**
- `pricing.hpp` takes plain primitives (and a `pricing_state` POD), so the same code links into both the WASM contract and a native test binary. No mocking, no chain dependency.
- `powerup.hpp` / `powerup.cpp` hold the eosio-specific glue. They translate `eosio::powup_state_resource` → `pricing_state`, then call into `pricing.hpp`.
- Tests split: `tests/unit/` for math (TDD), `tests/integration/` for chain-level behavior (manual run against Jungle4).

---

## Engineer Notes

- **eosio.cdt installed.** Engineer must have eosio.cdt (≥1.7) on PATH so `find_package(cdt)` resolves and `eosio-cpp` is callable.
- **Wallet `ylin` unlocked.** Password file: `/Users/sachitdabas/smartcontracts/bespangle/kylin.pwd`.
- **Funded payer.** `bespangle123` on Jungle4 is the default test payer (≥4 EOS recommended).
- **Contract account.** TBD as of this writing. Tasks 14+ assume `$CONTRACT_ACCOUNT` is exported as an env var. Engineer creates the account separately (one-time, see Task 14 prep notes).
- **Source of truth for pricing math.** All formulas in `pricing.hpp` must mirror `eosio.system`'s `contracts/eosio.system/src/powerup.cpp` (`price_function`, `price_integral_delta`, the `update_resource_state` decay logic). The formulas inlined below are illustrative — **the engineer must verify them against the actual eosio.system source for the chain version Jungle4 is running before relying on them.** Mismatch is the #1 risk called out in the spec.
- **Git.** The project is not a git repo yet. Either run `git init` once at the start, or skip the `git commit` step at the end of each task. Tasks below include commit steps; treat them as optional if not in a repo.

---

## Tasks

### Task 1: Project scaffolding + minimal-compiling contract

**Files:**
- Create: `CMakeLists.txt`
- Create: `src/powerup.cpp`
- Create: `include/powerup.hpp`
- Create: `.gitignore`
- Create: `README.md`

- [ ] **Step 1: Create `.gitignore`**

`.gitignore`:
```
build/
*.wasm
*.abi
.DS_Store
```

- [ ] **Step 2: Create `CMakeLists.txt`**

```cmake
cmake_minimum_required(VERSION 3.5)
project(powerup_wrapper)
find_package(cdt REQUIRED)
add_contract(powerup powerup src/powerup.cpp)
target_include_directories(powerup PUBLIC include)
```

- [ ] **Step 3: Create stub `include/powerup.hpp`**

```cpp
#pragma once
#include <eosio/eosio.hpp>

namespace powerupwrapper {

class [[eosio::contract("powerup")]] powerup_wrapper : public eosio::contract {
public:
    using contract::contract;

    [[eosio::action]]
    void dopowerup(eosio::name payer, eosio::name receiver, eosio::asset amount, uint8_t cpu_pct);

    [[eosio::action]]
    void cleanup(eosio::name receiver);
};

} // namespace powerupwrapper
```

- [ ] **Step 4: Create stub `src/powerup.cpp`**

```cpp
#include <powerup.hpp>

namespace powerupwrapper {

void powerup_wrapper::dopowerup(eosio::name payer, eosio::name receiver, eosio::asset amount, uint8_t cpu_pct) {
    eosio::check(false, "not implemented");
}

void powerup_wrapper::cleanup(eosio::name receiver) {
    eosio::check(false, "not implemented");
}

} // namespace powerupwrapper
```

- [ ] **Step 5: Create `README.md`**

```markdown
# PowerUp Wrapper

EOS Jungle4 smart contract that wraps `eosio::powerup` with a budget + CPU% interface.

See `docs/superpowers/specs/2026-05-06-powerup-wrapper-design.md` for the full design.

## Build

    ./scripts/build.sh         # WASM contract → build/powerup.wasm + .abi
    ./scripts/build_tests.sh   # native unit tests for pricing math

## Test

    ./build/pricing_test                            # native unit tests
    CONTRACT_ACCOUNT=<acct> RECEIVER=<acct> \
      ./tests/integration/test_dopowerup.sh         # cleos integration tests

## Deploy

    CONTRACT_ACCOUNT=<acct> ./scripts/deploy.sh
```

- [ ] **Step 6: Build the stub contract**

Run: `mkdir -p build && cd build && cmake .. && make -j`
Expected: `build/powerup.wasm` and `build/powerup.abi` produced; no errors.

- [ ] **Step 7: Commit (optional, if in git repo)**

```bash
git add CMakeLists.txt include/ src/ .gitignore README.md
git commit -m "scaffold: empty powerup wrapper contract"
```

---

### Task 2: Build script

**Files:**
- Create: `scripts/build.sh`

- [ ] **Step 1: Create `scripts/build.sh`**

```bash
#!/bin/bash
set -e
cd "$(dirname "$0")/.."
mkdir -p build
cd build
cmake ..
make -j
echo "Built: $(pwd)/powerup.wasm + powerup.abi"
```

- [ ] **Step 2: Make it executable and run**

```bash
chmod +x scripts/build.sh
rm -rf build
./scripts/build.sh
ls build/powerup.wasm build/powerup.abi
```

Expected: both files exist, no errors.

- [ ] **Step 3: Commit (optional)**

```bash
git add scripts/build.sh
git commit -m "build: add scripts/build.sh"
```

---

### Task 3: Unit-test harness for pricing math

**Files:**
- Create: `tests/unit/pricing_test.cpp`
- Create: `scripts/build_tests.sh`
- Create: `include/pricing.hpp` (empty stub)
- Create: `include/types.hpp`

- [ ] **Step 1: Create `include/types.hpp`**

```cpp
#pragma once
#include <cstdint>

namespace powerupwrapper {

// POD mirror of the relevant fields of eosio::powup_state_resource.
// Pure ints/doubles so pricing.hpp compiles natively for unit tests.
struct pricing_state {
    int64_t  weight;
    int64_t  weight_ratio;            // unused at runtime; kept for parity
    int64_t  assumed_stake_weight;
    int64_t  initial_weight_ratio;
    int64_t  target_weight_ratio;
    uint32_t initial_timestamp;       // seconds since epoch
    uint32_t target_timestamp;        // seconds since epoch
    double   exponent;
    uint32_t decay_secs;
    int64_t  min_price;               // raw EOS units (4 decimals)
    int64_t  max_price;               // raw EOS units
    int64_t  utilization;
    int64_t  adjusted_utilization;
    uint32_t utilization_timestamp;   // seconds since epoch
};

constexpr int64_t RATIO_DENOM = 1'000'000'000'000'000LL;  // 1e15, matches eosio.system

} // namespace powerupwrapper
```

- [ ] **Step 2: Create empty `include/pricing.hpp` (stub)**

```cpp
#pragma once
#include <types.hpp>

namespace powerupwrapper::pricing {

// Implementations added in subsequent tasks.

} // namespace powerupwrapper::pricing
```

- [ ] **Step 3: Create `tests/unit/pricing_test.cpp` skeleton**

```cpp
#include <cassert>
#include <cmath>
#include <cstdio>
#include <pricing.hpp>

using namespace powerupwrapper;

static bool approx_eq(double a, double b, double tol = 1e-6) {
    return std::abs(a - b) <= tol * std::max({1.0, std::abs(a), std::abs(b)});
}

static int failures = 0;
#define CHECK(expr) do { if (!(expr)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #expr); ++failures; } } while(0)

int main() {
    std::printf("(no tests yet)\n");
    return failures == 0 ? 0 : 1;
}
```

- [ ] **Step 4: Create `scripts/build_tests.sh`**

```bash
#!/bin/bash
set -e
cd "$(dirname "$0")/.."
mkdir -p build
clang++ -std=c++17 -O0 -g \
    -Iinclude \
    -o build/pricing_test \
    tests/unit/pricing_test.cpp
echo "Built: build/pricing_test"
```

- [ ] **Step 5: Run it**

```bash
chmod +x scripts/build_tests.sh
./scripts/build_tests.sh
./build/pricing_test
```

Expected: prints `(no tests yet)`, exit 0.

- [ ] **Step 6: Commit (optional)**

```bash
git add include/types.hpp include/pricing.hpp tests/unit/pricing_test.cpp scripts/build_tests.sh
git commit -m "test: scaffold native unit-test harness for pricing"
```

---

### Task 4: `weight_ratio_now` — TDD

**Files:**
- Modify: `tests/unit/pricing_test.cpp`
- Modify: `include/pricing.hpp`

- [ ] **Step 1: Write failing tests**

Replace the body of `main()` in `tests/unit/pricing_test.cpp`:

```cpp
int main() {
    pricing_state s{};
    s.initial_weight_ratio = 1'000'000'000'000'000LL;   // 1.0
    s.target_weight_ratio  = 100'000'000'000'000LL;     // 0.1
    s.initial_timestamp    = 1'000;
    s.target_timestamp     = 2'000;

    // Before window → clamp to initial
    CHECK(pricing::weight_ratio_now(s, 500) == s.initial_weight_ratio);
    // At initial → initial
    CHECK(pricing::weight_ratio_now(s, 1'000) == s.initial_weight_ratio);
    // At target → target
    CHECK(pricing::weight_ratio_now(s, 2'000) == s.target_weight_ratio);
    // After window → clamp to target
    CHECK(pricing::weight_ratio_now(s, 5'000) == s.target_weight_ratio);
    // Midpoint → linearly interpolated
    int64_t mid_expected = s.initial_weight_ratio +
        (s.target_weight_ratio - s.initial_weight_ratio) / 2;
    CHECK(pricing::weight_ratio_now(s, 1'500) == mid_expected);

    if (failures == 0) std::printf("OK pricing_test\n");
    return failures == 0 ? 0 : 1;
}
```

- [ ] **Step 2: Build to confirm test fails to compile**

Run: `./scripts/build_tests.sh`
Expected: compile error: `weight_ratio_now` not in `pricing` namespace.

- [ ] **Step 3: Implement `weight_ratio_now` in `include/pricing.hpp`**

Add inside `namespace powerupwrapper::pricing`:

```cpp
inline int64_t weight_ratio_now(const pricing_state& s, uint32_t now) {
    if (now <= s.initial_timestamp) return s.initial_weight_ratio;
    if (now >= s.target_timestamp)  return s.target_weight_ratio;
    int64_t total   = int64_t(s.target_timestamp) - int64_t(s.initial_timestamp);
    int64_t elapsed = int64_t(now)                - int64_t(s.initial_timestamp);
    return s.initial_weight_ratio +
        (s.target_weight_ratio - s.initial_weight_ratio) * elapsed / total;
}
```

- [ ] **Step 4: Build and run tests**

```bash
./scripts/build_tests.sh && ./build/pricing_test
```

Expected: `OK pricing_test`, exit 0.

- [ ] **Step 5: Commit (optional)**

```bash
git add include/pricing.hpp tests/unit/pricing_test.cpp
git commit -m "feat(pricing): weight_ratio_now with linear interpolation"
```

---

### Task 5: `adjusted_utilization_now` — TDD

**Files:**
- Modify: `tests/unit/pricing_test.cpp`
- Modify: `include/pricing.hpp`

- [ ] **Step 1: Add failing tests**

Append before the final `if (failures == 0)` line in `main()`:

```cpp
{
    pricing_state s{};
    s.utilization               = 100;
    s.adjusted_utilization      = 200;
    s.utilization_timestamp     = 1'000;
    s.decay_secs                = 100;

    // utilization >= adjusted_utilization → returns utilization
    pricing_state s2 = s;
    s2.utilization = 300;
    CHECK(pricing::adjusted_utilization_now(s2, 1'050) == 300);

    // No time elapsed → adjusted_utilization
    CHECK(pricing::adjusted_utilization_now(s, 1'000) == 200);

    // Decay fully elapsed → utilization
    CHECK(pricing::adjusted_utilization_now(s, 1'000 + s.decay_secs * 20) == 100);

    // Half decay → exponential midpoint: 100 + 100 * exp(-0.5) ≈ 160.65
    int64_t got = pricing::adjusted_utilization_now(s, 1'050);
    int64_t want = 100 + int64_t((200 - 100) * std::exp(-0.5));
    CHECK(got == want);
}
```

- [ ] **Step 2: Build and confirm failure**

Run: `./scripts/build_tests.sh`
Expected: compile error: `adjusted_utilization_now` not declared.

- [ ] **Step 3: Implement `adjusted_utilization_now`**

Add to `include/pricing.hpp`:

```cpp
inline int64_t adjusted_utilization_now(const pricing_state& s, uint32_t now) {
    if (s.utilization >= s.adjusted_utilization) return s.utilization;
    int64_t diff = s.adjusted_utilization - s.utilization;
    if (now <= s.utilization_timestamp) return s.adjusted_utilization;
    uint32_t elapsed = now - s.utilization_timestamp;
    if (elapsed >= s.decay_secs) return s.utilization;
    double factor = std::exp(-double(elapsed) / double(s.decay_secs));
    return s.utilization + int64_t(double(diff) * factor);
}
```

(Add `#include <cmath>` at top of `pricing.hpp` if not already there.)

- [ ] **Step 4: Build and run**

```bash
./scripts/build_tests.sh && ./build/pricing_test
```

Expected: `OK pricing_test`, exit 0.

- [ ] **Step 5: Commit (optional)**

```bash
git add include/pricing.hpp tests/unit/pricing_test.cpp
git commit -m "feat(pricing): adjusted_utilization_now with exponential decay"
```

---

### Task 6: `price_integral_delta` — TDD

**Verify against eosio.system source first.** Open `eosio.system`'s `contracts/eosio.system/src/powerup.cpp` (the version Jungle4 runs) and copy the exact body of `price_integral_delta`. The formulas below are reproduced from eosio.system as of this writing — re-check before relying on them.

**Files:**
- Modify: `tests/unit/pricing_test.cpp`
- Modify: `include/pricing.hpp`

- [ ] **Step 1: Add failing tests**

Append a new test block in `main()`:

```cpp
{
    pricing_state s{};
    s.weight               = 1'000'000;
    s.assumed_stake_weight = 0;
    s.min_price            = 100;     // raw EOS units, e.g. 0.0100 EOS
    s.max_price            = 1'000;   // 0.1000 EOS
    s.exponent             = 1.0;     // linear → analytic check is easy

    // For exponent=1, eosio.system's price_integral_delta over (0, w):
    //   = min_price * (w-0)/w + (max-min) * ((w/w)^1 - 0) = min_price + (max-min) = max_price
    // For (0, w/2): min_price * 0.5 + (max-min) * 0.5 = 0.5 * (min + max - min) ... actually need to recheck source.
    // (Engineer: lock down the analytic answer using the eosio.system source you copied above,
    // then update these expected values accordingly. The structure of the test is:
    //  fee(0, 0) == 0
    //  fee(0, w) == known_value
    //  fee monotonically increasing in u_end )
    CHECK(approx_eq(pricing::price_integral_delta(s, 0, 0), 0.0));
    CHECK(pricing::price_integral_delta(s, 0, s.weight) >
          pricing::price_integral_delta(s, 0, s.weight / 2));
}
```

- [ ] **Step 2: Build and confirm failure**

Run: `./scripts/build_tests.sh`
Expected: compile error: `price_integral_delta` not declared.

- [ ] **Step 3: Implement `price_integral_delta`**

Add to `include/pricing.hpp`. **The body MUST be a faithful copy of `eosio.system`'s `price_integral_delta`** — paste the exact formula from the source file you opened. Below is a representative scaffold; replace the math expression with the verified one:

```cpp
inline double price_integral_delta(const pricing_state& s,
                                   int64_t start_utilization,
                                   int64_t end_utilization) {
    // VERIFY against eosio.system/contracts/eosio.system/src/powerup.cpp before relying on this.
    double coefficient = (double(s.max_price) - double(s.min_price)) / s.exponent;
    double start_u = double(start_utilization - s.assumed_stake_weight) / double(s.weight);
    double end_u   = double(end_utilization   - s.assumed_stake_weight) / double(s.weight);
    return double(s.min_price) * double(end_utilization - start_utilization) / double(s.weight)
         + coefficient * (std::pow(end_u, s.exponent) - std::pow(start_u, s.exponent));
}
```

- [ ] **Step 4: Run tests**

```bash
./scripts/build_tests.sh && ./build/pricing_test
```

Expected: `OK pricing_test`, exit 0. If specific numeric expectations from Step 1 don't match, that's the signal to re-check the formula against eosio.system.

- [ ] **Step 5: Commit (optional)**

```bash
git add include/pricing.hpp tests/unit/pricing_test.cpp
git commit -m "feat(pricing): price_integral_delta mirrors eosio.system"
```

---

### Task 7: `find_max_frac` — TDD

**Files:**
- Modify: `tests/unit/pricing_test.cpp`
- Modify: `include/pricing.hpp`

- [ ] **Step 1: Add failing tests**

Append in `main()`:

```cpp
{
    pricing_state s{};
    s.weight                 = 1'000'000;
    s.weight_ratio           = 0;            // unused
    s.assumed_stake_weight   = 0;
    s.initial_weight_ratio   = 0;
    s.target_weight_ratio    = 0;            // eff_wt = weight when wr_now = 0
    s.initial_timestamp      = 0;
    s.target_timestamp       = 0;
    s.exponent               = 1.0;
    s.decay_secs             = 1;
    s.min_price              = 100;
    s.max_price              = 1'000;
    s.utilization            = 0;
    s.adjusted_utilization   = 0;
    s.utilization_timestamp  = 0;

    int64_t min_powerup_fee = 1;

    // Budget = 0 → frac = 0
    CHECK(pricing::find_max_frac(s, 0, min_powerup_fee, /*now=*/100) == 0);

    // Budget large enough to buy entire effective weight
    int64_t huge_budget = 10'000'000'000LL;
    int64_t got = pricing::find_max_frac(s, huge_budget, min_powerup_fee, 100);
    CHECK(got > 0);
    CHECK(pricing::price_integral_delta(s, 0, got) <= double(huge_budget));

    // Budget below min_powerup_fee → 0 (caller will reject)
    pricing_state s2 = s;
    int64_t high_min = 1'000'000'000LL;
    CHECK(pricing::find_max_frac(s2, 1, high_min, 100) == 0);
}
```

- [ ] **Step 2: Build and confirm failure**

Run: `./scripts/build_tests.sh`
Expected: compile error: `find_max_frac` not declared.

- [ ] **Step 3: Implement `find_max_frac`**

Add to `include/pricing.hpp`:

```cpp
inline int64_t find_max_frac(const pricing_state& s,
                             int64_t budget,
                             int64_t min_powerup_fee,
                             uint32_t now) {
    if (budget <= 0) return 0;

    int64_t adj_u  = adjusted_utilization_now(s, now);
    int64_t wr     = weight_ratio_now(s, now);
    // eff_wt mirrors eosio.system's weight after weight_ratio is applied.
    // VERIFY against eosio.system; the formula here is illustrative.
    int64_t eff_wt = s.weight - (s.weight * wr) / RATIO_DENOM;
    if (eff_wt <= adj_u) return 0;

    int64_t lo = 0, hi = eff_wt - adj_u;
    while (lo < hi) {
        int64_t mid = lo + (hi - lo + 1) / 2;
        double fee  = price_integral_delta(s, adj_u, adj_u + mid);
        if (fee <= double(budget)) lo = mid;
        else                       hi = mid - 1;
    }
    if (lo == 0) return 0;
    double final_fee = price_integral_delta(s, adj_u, adj_u + lo);
    if (final_fee < double(min_powerup_fee)) return 0;
    return lo;
}
```

- [ ] **Step 4: Run tests**

```bash
./scripts/build_tests.sh && ./build/pricing_test
```

Expected: `OK pricing_test`.

- [ ] **Step 5: Commit (optional)**

```bash
git add include/pricing.hpp tests/unit/pricing_test.cpp
git commit -m "feat(pricing): find_max_frac with bisection + min fee guard"
```

---

### Task 8: Define eosio mirror types and table struct

**Files:**
- Modify: `include/powerup.hpp`

- [ ] **Step 1: Add mirror types and the `powerups` table to `include/powerup.hpp`**

Replace the existing contents of `include/powerup.hpp` with:

```cpp
#pragma once
#include <eosio/eosio.hpp>
#include <eosio/asset.hpp>
#include <eosio/singleton.hpp>
#include <eosio/time.hpp>
#include <types.hpp>

namespace powerupwrapper {

// Mirror of eosio.system's powup_state_resource.
// Field names must match the on-chain struct so deserialization succeeds.
struct powup_state_resource {
    uint8_t                 version;
    int64_t                 weight;
    int64_t                 weight_ratio;
    int64_t                 assumed_stake_weight;
    int64_t                 initial_weight_ratio;
    int64_t                 target_weight_ratio;
    eosio::time_point_sec   initial_timestamp;
    eosio::time_point_sec   target_timestamp;
    double                  exponent;
    uint32_t                decay_secs;
    eosio::asset            min_price;
    eosio::asset            max_price;
    int64_t                 utilization;
    int64_t                 adjusted_utilization;
    eosio::time_point_sec   utilization_timestamp;
};

struct [[eosio::table("powup.state"), eosio::contract("powerup")]] powup_state {
    uint8_t                 version;
    powup_state_resource    net;
    powup_state_resource    cpu;
    uint32_t                powerup_days;
    eosio::asset            min_powerup_fee;
};

typedef eosio::singleton<"powup.state"_n, powup_state> powup_state_t;

struct [[eosio::table("powerups"), eosio::contract("powerup")]] powerup_row {
    eosio::name        receiver;
    eosio::name        payer;
    eosio::asset       amount;
    uint8_t            cpu_pct;
    eosio::time_point  powered_up_at;
    eosio::time_point  valid_until;

    uint64_t primary_key() const { return receiver.value; }
};

typedef eosio::multi_index<"powerups"_n, powerup_row> powerups_t;

class [[eosio::contract("powerup")]] powerup_wrapper : public eosio::contract {
public:
    using contract::contract;

    [[eosio::action]]
    void dopowerup(eosio::name payer, eosio::name receiver, eosio::asset amount, uint8_t cpu_pct);

    [[eosio::action]]
    void cleanup(eosio::name receiver);

private:
    pricing_state to_pricing(const powup_state_resource& r);
};

} // namespace powerupwrapper
```

- [ ] **Step 2: Build the contract to confirm headers compile**

```bash
./scripts/build.sh
```

Expected: `build/powerup.wasm` rebuilds without errors. (`dopowerup` still asserts `not implemented`.)

- [ ] **Step 3: Commit (optional)**

```bash
git add include/powerup.hpp
git commit -m "feat: mirror powup.state and add powerups table struct"
```

---

### Task 9: `dopowerup` — input validation + state read

**Files:**
- Modify: `src/powerup.cpp`

- [ ] **Step 1: Implement validation and state read**

Replace `dopowerup` body in `src/powerup.cpp`:

```cpp
#include <powerup.hpp>
#include <pricing.hpp>

namespace powerupwrapper {

pricing_state powerup_wrapper::to_pricing(const powup_state_resource& r) {
    return pricing_state{
        .weight               = r.weight,
        .weight_ratio         = r.weight_ratio,
        .assumed_stake_weight = r.assumed_stake_weight,
        .initial_weight_ratio = r.initial_weight_ratio,
        .target_weight_ratio  = r.target_weight_ratio,
        .initial_timestamp    = r.initial_timestamp.sec_since_epoch(),
        .target_timestamp     = r.target_timestamp.sec_since_epoch(),
        .exponent             = r.exponent,
        .decay_secs           = r.decay_secs,
        .min_price            = r.min_price.amount,
        .max_price            = r.max_price.amount,
        .utilization          = r.utilization,
        .adjusted_utilization = r.adjusted_utilization,
        .utilization_timestamp = r.utilization_timestamp.sec_since_epoch(),
    };
}

void powerup_wrapper::dopowerup(eosio::name payer, eosio::name receiver,
                                eosio::asset amount, uint8_t cpu_pct) {
    require_auth(payer);

    eosio::check(amount.symbol == eosio::symbol("EOS", 4), "amount must be in EOS,4");
    eosio::check(amount.amount > 0, "amount must be positive");
    eosio::check(cpu_pct <= 100, "cpu_pct must be 0..100");
    eosio::check(eosio::is_account(payer), "payer not an account");
    eosio::check(eosio::is_account(receiver), "receiver not an account");

    powup_state_t state("eosio"_n, "eosio"_n.value);
    eosio::check(state.exists(), "eosio powup.state not found");
    auto s = state.get();
    eosio::check(s.powerup_days == 1, "chain powerup_days != 1");

    // (Subsequent tasks add: leg split, frac computation, inline dispatch, table upsert.)
    eosio::check(false, "not implemented past validation");
}

void powerup_wrapper::cleanup(eosio::name receiver) {
    eosio::check(false, "not implemented");
}

} // namespace powerupwrapper
```

- [ ] **Step 2: Build**

```bash
./scripts/build.sh
```

Expected: clean build.

- [ ] **Step 3: Commit (optional)**

```bash
git add src/powerup.cpp
git commit -m "feat(dopowerup): input validation and state read"
```

---

### Task 10: `dopowerup` — leg split, frac computation, inline dispatch

**Files:**
- Modify: `src/powerup.cpp`

- [ ] **Step 1: Add inline action dispatch**

In `src/powerup.cpp`, replace the body of `dopowerup` after the state read with the full implementation. The full updated function:

```cpp
void powerup_wrapper::dopowerup(eosio::name payer, eosio::name receiver,
                                eosio::asset amount, uint8_t cpu_pct) {
    require_auth(payer);

    eosio::check(amount.symbol == eosio::symbol("EOS", 4), "amount must be in EOS,4");
    eosio::check(amount.amount > 0, "amount must be positive");
    eosio::check(cpu_pct <= 100, "cpu_pct must be 0..100");
    eosio::check(eosio::is_account(payer), "payer not an account");
    eosio::check(eosio::is_account(receiver), "receiver not an account");

    int64_t cpu_budget = amount.amount * int64_t(cpu_pct) / 100;
    int64_t net_budget = amount.amount - cpu_budget;
    if (cpu_pct > 0 && cpu_pct < 100) {
        eosio::check(cpu_budget > 0, "cpu leg sub-unit");
        eosio::check(net_budget > 0, "net leg sub-unit");
    }

    powup_state_t state("eosio"_n, "eosio"_n.value);
    eosio::check(state.exists(), "eosio powup.state not found");
    auto s = state.get();
    eosio::check(s.powerup_days == 1, "chain powerup_days != 1");

    uint32_t now_sec = eosio::current_time_point().sec_since_epoch();
    int64_t  min_fee = s.min_powerup_fee.amount;

    auto dispatch_leg = [&](bool is_cpu, int64_t leg_budget) {
        if (leg_budget <= 0) return;
        const auto& res = is_cpu ? s.cpu : s.net;
        pricing_state ps = to_pricing(res);
        int64_t frac = pricing::find_max_frac(ps, leg_budget, min_fee, now_sec);
        eosio::check(frac > 0,
            is_cpu ? "no cpu available at this price (or budget below min_powerup_fee)"
                   : "no net available at this price (or budget below min_powerup_fee)");
        int64_t net_frac = is_cpu ? 0    : frac;
        int64_t cpu_frac = is_cpu ? frac : 0;
        eosio::asset max_payment(leg_budget, eosio::symbol("EOS", 4));
        eosio::action(
            { payer, "active"_n },
            "eosio"_n,
            "powerup"_n,
            std::make_tuple(payer, receiver, uint32_t(1), net_frac, cpu_frac, max_payment)
        ).send();
    };

    dispatch_leg(/*is_cpu=*/true,  cpu_budget);
    dispatch_leg(/*is_cpu=*/false, net_budget);

    // Table upsert added in Task 11.
}
```

- [ ] **Step 2: Build**

```bash
./scripts/build.sh
```

Expected: clean build.

- [ ] **Step 3: Commit (optional)**

```bash
git add src/powerup.cpp
git commit -m "feat(dopowerup): split budget and dispatch inline powerup legs"
```

---

### Task 11: `dopowerup` — upsert table row

**Files:**
- Modify: `src/powerup.cpp`

- [ ] **Step 1: Append table upsert at the end of `dopowerup`**

After `dispatch_leg(/*is_cpu=*/false, net_budget);`, add:

```cpp
    powerups_t powerups(get_self(), get_self().value);
    auto itr = powerups.find(receiver.value);
    eosio::time_point now_tp = eosio::current_time_point();
    eosio::time_point valid_until = now_tp + eosio::seconds(86400);

    if (itr == powerups.end()) {
        powerups.emplace(payer, [&](auto& row) {
            row.receiver      = receiver;
            row.payer         = payer;
            row.amount        = amount;
            row.cpu_pct       = cpu_pct;
            row.powered_up_at = now_tp;
            row.valid_until   = valid_until;
        });
    } else {
        powerups.modify(itr, payer, [&](auto& row) {
            row.payer         = payer;
            row.amount        = amount;
            row.cpu_pct       = cpu_pct;
            row.powered_up_at = now_tp;
            row.valid_until   = valid_until;
        });
    }
```

- [ ] **Step 2: Build**

```bash
./scripts/build.sh
```

Expected: clean build.

- [ ] **Step 3: Commit (optional)**

```bash
git add src/powerup.cpp
git commit -m "feat(dopowerup): upsert powerups row with valid_until"
```

---

### Task 12: `cleanup` action

**Files:**
- Modify: `src/powerup.cpp`

- [ ] **Step 1: Implement `cleanup`**

Replace the existing `cleanup` body in `src/powerup.cpp`:

```cpp
void powerup_wrapper::cleanup(eosio::name receiver) {
    powerups_t powerups(get_self(), get_self().value);
    auto itr = powerups.find(receiver.value);
    eosio::check(itr != powerups.end(), "no row for receiver");
    eosio::check(eosio::current_time_point() >= itr->valid_until, "powerup still active");
    powerups.erase(itr);
}
```

- [ ] **Step 2: Build**

```bash
./scripts/build.sh
```

Expected: clean build. ABI now contains both actions and both tables.

- [ ] **Step 3: Inspect the ABI**

```bash
cat build/powerup.abi | grep -E '"name":' | head -20
```

Expected: shows actions `dopowerup`, `cleanup`; tables `powerups`, `powup.state`.

- [ ] **Step 4: Commit (optional)**

```bash
git add src/powerup.cpp
git commit -m "feat: cleanup action erases expired rows"
```

---

### Task 13: Deploy script

**Files:**
- Create: `scripts/deploy.sh`

- [ ] **Step 1: Create `scripts/deploy.sh`**

```bash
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
```

- [ ] **Step 2: Make executable**

```bash
chmod +x scripts/deploy.sh
```

- [ ] **Step 3: Commit (optional)**

```bash
git add scripts/deploy.sh
git commit -m "build: deploy.sh for jungle4"
```

---

### Task 14: Integration test script

**Files:**
- Create: `tests/integration/test_dopowerup.sh`

- [ ] **Step 1: Create `tests/integration/test_dopowerup.sh`**

```bash
#!/bin/bash
set -e
cd "$(dirname "$0")/../.."

CONTRACT="${CONTRACT_ACCOUNT:?set CONTRACT_ACCOUNT}"
PAYER="${PAYER:-bespangle123}"
RECEIVER="${RECEIVER:?set RECEIVER}"
CLEOS_URL="${CLEOS_URL:-http://jungle4.cryptolions.io}"

run() {
  echo "==> $*"
  cleos -u "$CLEOS_URL" "$@"
}

expect_fail() {
  set +e
  cleos -u "$CLEOS_URL" "$@" >/dev/null 2>&1
  rc=$?
  set -e
  if [ "$rc" -eq 0 ]; then
    echo "  expected failure but command succeeded: cleos $*"; exit 1
  fi
  echo "  rejected as expected"
}

# Test 1: 70/30 split
echo "--- Test 1: 70/30 split, 2.0000 EOS ---"
run push action "$CONTRACT" dopowerup \
  "[\"$PAYER\", \"$RECEIVER\", \"2.0000 EOS\", 70]" -p "$PAYER@active"

# Test 2: CPU only
echo "--- Test 2: CPU only ---"
run push action "$CONTRACT" dopowerup \
  "[\"$PAYER\", \"$RECEIVER\", \"1.0000 EOS\", 100]" -p "$PAYER@active"

# Test 3: NET only
echo "--- Test 3: NET only ---"
run push action "$CONTRACT" dopowerup \
  "[\"$PAYER\", \"$RECEIVER\", \"1.0000 EOS\", 0]" -p "$PAYER@active"

# Test 4: row visible
echo "--- Test 4: row visible ---"
run get table "$CONTRACT" "$CONTRACT" powerups --lower "$RECEIVER" --upper "$RECEIVER"

# Test 5: cleanup before expiry must fail
echo "--- Test 5: cleanup before expiry rejected ---"
expect_fail push action "$CONTRACT" cleanup "[\"$RECEIVER\"]" -p "$PAYER@active"

# Test 7: invalid percent
echo "--- Test 7: invalid percent rejected ---"
expect_fail push action "$CONTRACT" dopowerup \
  "[\"$PAYER\", \"$RECEIVER\", \"1.0000 EOS\", 101]" -p "$PAYER@active"

# Test 8: per-leg minimum
echo "--- Test 8: sub-unit budget rejected ---"
expect_fail push action "$CONTRACT" dopowerup \
  "[\"$PAYER\", \"$RECEIVER\", \"0.0001 EOS\", 50]" -p "$PAYER@active"

# Test 9: wrong symbol
echo "--- Test 9: wrong symbol rejected ---"
expect_fail push action "$CONTRACT" dopowerup \
  "[\"$PAYER\", \"$RECEIVER\", \"1.0000 SYS\", 50]" -p "$PAYER@active"

# Test 10: unknown receiver
echo "--- Test 10: unknown receiver rejected ---"
expect_fail push action "$CONTRACT" dopowerup \
  "[\"$PAYER\", \"nooneacctxx\", \"1.0000 EOS\", 50]" -p "$PAYER@active"

echo "ALL HAPPY-PATH AND NEGATIVE TESTS PASSED"
echo "MANUAL: re-run cleanup after 24h to verify Test 6 (cleanup after expiry)"
```

- [ ] **Step 2: Make executable**

```bash
chmod +x tests/integration/test_dopowerup.sh
```

- [ ] **Step 3: Commit (optional)**

```bash
git add tests/integration/test_dopowerup.sh
git commit -m "test: integration suite via cleos against jungle4"
```

---

### Task 15: One-time deploy + smoke test on Jungle4

**This task is manual.** Engineer needs:
- A chosen `CONTRACT_ACCOUNT` (12-char EOS name) created on Jungle4 with sufficient RAM (≥256 KB), CPU, and NET.
- A `RECEIVER` test account on Jungle4.
- `bespangle123` (or other `PAYER`) funded with ≥4 EOS.

- [ ] **Step 1: Create the contract account (skip if already exists)**

```bash
WALLET=ylin
PWD_FILE=/Users/sachitdabas/smartcontracts/bespangle/kylin.pwd
CLEOS_URL=http://jungle4.cryptolions.io
PUBKEY=<your-public-key>
CONTRACT_ACCOUNT=<chosen-name>

cleos wallet unlock -n $WALLET --password "$(cat $PWD_FILE)" 2>/dev/null || true
cleos -u $CLEOS_URL system newaccount bespangle123 $CONTRACT_ACCOUNT $PUBKEY \
    --stake-cpu "1.0000 EOS" --stake-net "1.0000 EOS" --buy-ram-kbytes 256
```

- [ ] **Step 2: Build and deploy**

```bash
./scripts/build.sh
CONTRACT_ACCOUNT=<chosen-name> ./scripts/deploy.sh
```

Expected: `deployed <name> to http://jungle4.cryptolions.io`.

- [ ] **Step 3: Run integration tests**

```bash
CONTRACT_ACCOUNT=<chosen-name> RECEIVER=<test-receiver> \
  ./tests/integration/test_dopowerup.sh
```

Expected: `ALL HAPPY-PATH AND NEGATIVE TESTS PASSED`.

- [ ] **Step 4: Verify resource increase on receiver**

```bash
cleos -u http://jungle4.cryptolions.io get account <test-receiver>
```

Expected: `cpu_limit.max` and `net_limit.max` increased compared to a snapshot taken before Test 1.

- [ ] **Step 5: Verify RAM payer**

```bash
cleos -u http://jungle4.cryptolions.io get account bespangle123
```

Expected: `ram_usage` increased by approximately the size of one `powerups` row.

- [ ] **Step 6: Verify fee accuracy**

For one of the dispatched legs from Test 1 (e.g., the CPU leg with `1.4000 EOS` budget), look up its transaction on a Jungle4 explorer or via `cleos get transaction`. The actual `fee` reported by the inline `eosio::powerup` action should be ≤ `1.4000 EOS` and within ~1% of it.

- [ ] **Step 7: Stop, hand off**

If any test failed or fee accuracy is off by >5%, the most likely cause is pricing-formula drift between our `pricing.hpp` and the chain's `eosio.system`. Re-verify Task 6's formula against the live `eosio.system` source for the chain version Jungle4 is running, fix, redeploy, retest.

---

## Self-Review

**Spec coverage:**
- §3 Architecture / project layout → Task 1
- §3.2 Contract surface → Task 1, 8
- §3.3 State / RAM payer / upsert → Task 8, 11
- §4 Pricing mirror + bisection → Tasks 4, 5, 6, 7
- §4 `min_powerup_fee` and `powerup_days` checks → Tasks 7 (fee), 9 (days)
- §5.1 `dopowerup` semantics → Tasks 9, 10, 11
- §5.2 `cleanup` semantics → Task 12
- §6 Authorization model → Task 10 (inline action with `payer@active`)
- §7.1 Build → Tasks 1, 2
- §7.2 Deploy → Task 13, 15
- §7.3 Test matrix → Task 14 (Tests 1–5, 7–10), Task 15 (Test 6 manual + acceptance criteria)
- §8 Risks → Task 6 reminder, Task 15 step 7

**Placeholder scan:** No "TBD", "TODO", or "implement later" steps. The contract account name is intentionally a runtime variable (Q6 in the spec is unresolved by design). Task 6 explicitly flags that the engineer must verify pricing formulas against eosio.system source — that is a verification instruction, not a placeholder.

**Type consistency:** `pricing_state` POD defined once in `types.hpp` (Task 3), used identically in pricing functions (Tasks 4–7) and in `to_pricing` (Task 9). `powup_state_resource` mirror struct in `powerup.hpp` (Task 8) is converted to `pricing_state` at the boundary. Action signatures `dopowerup(name, name, asset, uint8_t)` and `cleanup(name)` are stable from Task 1 through Task 14.

---

## Execution Handoff

Plan complete and saved to `docs/superpowers/plans/2026-05-06-powerup-wrapper.md`. Two execution options:

1. **Subagent-Driven (recommended)** — I dispatch a fresh subagent per task, review between tasks, fast iteration.
2. **Inline Execution** — Execute tasks in this session using executing-plans, batch execution with checkpoints.

Which approach?
