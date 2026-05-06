#pragma once
#include <types.hpp>
#include <cmath>
#include <algorithm>

namespace powerupwrapper::pricing {

// --- Helpers retained for unit-test parity; not used by find_max_frac. ---

inline int64_t weight_ratio_now(const pricing_state& s, uint32_t now) {
    if (now <= s.initial_timestamp) return s.initial_weight_ratio;
    if (now >= s.target_timestamp)  return s.target_weight_ratio;
    int64_t total   = int64_t(s.target_timestamp) - int64_t(s.initial_timestamp);
    int64_t elapsed = int64_t(now)                - int64_t(s.initial_timestamp);
    return s.initial_weight_ratio +
        (s.target_weight_ratio - s.initial_weight_ratio) * elapsed / total;
}

inline int64_t adjusted_utilization_now(const pricing_state& s, uint32_t now) {
    if (s.utilization >= s.adjusted_utilization) return s.utilization;
    if (now <= s.utilization_timestamp) return s.adjusted_utilization;
    uint32_t elapsed = now - s.utilization_timestamp;
    if (elapsed >= s.decay_secs) return s.utilization;
    int64_t diff = s.adjusted_utilization - s.utilization;
    double factor = std::exp(-double(elapsed) / double(s.decay_secs));
    return s.utilization + int64_t(double(diff) * factor);
}

// --- Mirrors eosio.system/contracts/eosio.system/src/powerup.cpp ---

// Marginal price at given utilization. p(u) = min + (max-min) * (u/weight)^(exponent-1).
inline double price_function(const pricing_state& s, int64_t utilization) {
    double new_exp = s.exponent - 1.0;
    if (new_exp <= 0.0) return double(s.max_price);
    return double(s.min_price)
         + (double(s.max_price) - double(s.min_price))
           * std::pow(double(utilization) / double(s.weight), new_exp);
}

// Integral of p(u) du from start to end (in utilization units), in EOS-raw units.
inline double price_integral_delta(const pricing_state& s,
                                   int64_t start_utilization,
                                   int64_t end_utilization) {
    double coefficient = (double(s.max_price) - double(s.min_price)) / s.exponent;
    double start_u     = double(start_utilization) / double(s.weight);
    double end_u       = double(end_utilization)   / double(s.weight);
    return double(s.min_price) * end_u - double(s.min_price) * start_u
         + coefficient * std::pow(end_u, s.exponent)
         - coefficient * std::pow(start_u, s.exponent);
}

// Fee (after ceil) for an `amount` increase in utilization. Mirrors calc_powerup_fee.
// Premium charge for the [utilization, adjusted_utilization] gap is included for parity
// with the chain even though typical state has utilization > adjusted_utilization.
inline double calc_powerup_fee(const pricing_state& s, int64_t utilization_increase) {
    if (utilization_increase <= 0) return 0.0;
    double fee = 0.0;
    int64_t start_u = s.utilization;
    int64_t end_u   = start_u + utilization_increase;
    if (start_u < s.adjusted_utilization) {
        double premium = price_function(s, s.adjusted_utilization);
        int64_t gap = std::min(utilization_increase, s.adjusted_utilization - start_u);
        fee += premium * double(gap) / double(s.weight);
        start_u = s.adjusted_utilization;
    }
    if (start_u < end_u) {
        fee += price_integral_delta(s, start_u, end_u);
    }
    return std::ceil(fee);
}

// Find the largest frac (in units of RATIO_DENOM = 1e15) such that:
//   calc_powerup_fee(amount) ≤ budget    AND
//   calc_powerup_fee(amount) ≥ min_powerup_fee
// where amount = frac * weight / RATIO_DENOM.
//
// Bisects on `amount` (utilization increase), then converts to frac.
inline int64_t find_max_frac(const pricing_state& s,
                             int64_t budget,
                             int64_t min_powerup_fee,
                             uint32_t /*now*/) {
    if (budget <= 0) return 0;
    int64_t hi_amount = s.weight - s.utilization;
    if (hi_amount <= 0) return 0;

    int64_t lo = 0, hi = hi_amount;
    while (lo < hi) {
        int64_t mid = lo + (hi - lo + 1) / 2;
        double fee  = calc_powerup_fee(s, mid);
        if (fee <= double(budget)) lo = mid;
        else                       hi = mid - 1;
    }
    if (lo == 0) return 0;
    if (calc_powerup_fee(s, lo) < double(min_powerup_fee)) return 0;

    // Convert amount → frac. powerup_frac = RATIO_DENOM = 1e15.
    return int64_t(__int128(lo) * RATIO_DENOM / s.weight);
}

} // namespace powerupwrapper::pricing
