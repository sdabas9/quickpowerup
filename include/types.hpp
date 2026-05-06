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
