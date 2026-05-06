#include <algorithm>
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
    // ---- weight_ratio_now ----
    {
        pricing_state s{};
        s.initial_weight_ratio = 1'000'000'000'000'000LL;   // 1.0
        s.target_weight_ratio  = 100'000'000'000'000LL;     // 0.1
        s.initial_timestamp    = 1'000;
        s.target_timestamp     = 2'000;

        CHECK(pricing::weight_ratio_now(s, 500)   == s.initial_weight_ratio);
        CHECK(pricing::weight_ratio_now(s, 1'000) == s.initial_weight_ratio);
        CHECK(pricing::weight_ratio_now(s, 2'000) == s.target_weight_ratio);
        CHECK(pricing::weight_ratio_now(s, 5'000) == s.target_weight_ratio);
        int64_t mid_expected = s.initial_weight_ratio +
            (s.target_weight_ratio - s.initial_weight_ratio) / 2;
        CHECK(pricing::weight_ratio_now(s, 1'500) == mid_expected);
    }

    // ---- adjusted_utilization_now ----
    {
        pricing_state s{};
        s.utilization           = 100;
        s.adjusted_utilization  = 200;
        s.utilization_timestamp = 1'000;
        s.decay_secs            = 100;

        // utilization >= adjusted_utilization → returns utilization
        pricing_state s2 = s;
        s2.utilization = 300;
        CHECK(pricing::adjusted_utilization_now(s2, 1'050) == 300);

        // No time elapsed → adjusted_utilization
        CHECK(pricing::adjusted_utilization_now(s, 1'000) == 200);

        // Decay fully elapsed → utilization
        CHECK(pricing::adjusted_utilization_now(s, 1'000 + s.decay_secs * 20) == 100);

        // Half decay → exponential midpoint: 100 + 100 * exp(-0.5)
        int64_t got  = pricing::adjusted_utilization_now(s, 1'050);
        int64_t want = 100 + int64_t((200 - 100) * std::exp(-0.5));
        CHECK(got == want);
    }

    // ---- price_function ----
    // p(u) = min + (max-min) * (u/weight)^(exponent-1)
    {
        pricing_state s{};
        s.weight    = 1'000'000;
        s.min_price = 100;
        s.max_price = 1'000;
        s.exponent  = 2.0;

        // exponent-1 = 1 → linear
        // p(0)        = min  + 0                = 100
        // p(weight/2) = min  + (max-min) * 0.5  = 100 + 450 = 550
        // p(weight)   = min  + (max-min) * 1.0  = 1000
        CHECK(approx_eq(pricing::price_function(s, 0),            double(s.min_price)));
        CHECK(approx_eq(pricing::price_function(s, s.weight / 2), 550.0));
        CHECK(approx_eq(pricing::price_function(s, s.weight),     double(s.max_price)));

        // exponent ≤ 1 → returns max_price (the chain's special-case shortcut).
        pricing_state s_lin = s;
        s_lin.exponent = 1.0;
        CHECK(approx_eq(pricing::price_function(s_lin, 123), double(s_lin.max_price)));
    }

    // ---- price_integral_delta (no asw subtraction) ----
    {
        pricing_state s{};
        s.weight    = 1'000'000;
        s.min_price = 100;
        s.max_price = 1'000;
        s.exponent  = 1.0;

        // For exponent=1: f(u) = min*u + (max-min)*u^1 = u * max  (since min term cancels with itself)
        // ... actually: min * end_u - min * start_u + (max-min)/1 * (end_u^1 - start_u^1)
        //             = (end_u - start_u) * (min + max - min) = (end_u - start_u) * max
        //             = (end_utilization - start_utilization) / weight * max_price
        CHECK(approx_eq(pricing::price_integral_delta(s, 0, 0),            0.0));
        CHECK(approx_eq(pricing::price_integral_delta(s, 0, s.weight),     double(s.max_price)));
        CHECK(approx_eq(pricing::price_integral_delta(s, 0, s.weight / 2), 0.5 * double(s.max_price)));

        // Monotonic in end_utilization
        CHECK(pricing::price_integral_delta(s, 0, s.weight)
            > pricing::price_integral_delta(s, 0, s.weight / 2));

        // No asw subtraction: setting assumed_stake_weight does NOT shift the curve.
        pricing_state s_with_asw = s;
        s_with_asw.assumed_stake_weight = 250'000;
        CHECK(approx_eq(pricing::price_integral_delta(s_with_asw, 0, s.weight / 2),
                        pricing::price_integral_delta(s,          0, s.weight / 2)));

        // Non-linear sanity (exponent=2)
        pricing_state s2 = s;
        s2.exponent  = 2.0;
        // f(0, w) = min*1 + (max-min)/2 * 1 = min + (max-min)/2 = (min+max)/2 = 550
        CHECK(approx_eq(pricing::price_integral_delta(s2, 0, s2.weight), 550.0));
    }

    // ---- calc_powerup_fee (mirrors chain) ----
    {
        pricing_state s{};
        s.weight                = 1'000'000;
        s.utilization           =   100'000;       // start at 10% utilization
        s.adjusted_utilization  =   100'000;       // no premium gap
        s.min_price             = 100;
        s.max_price             = 1'000;
        s.exponent              = 2.0;

        // No premium fires here (utilization == adjusted_utilization).
        // calc_powerup_fee does std::ceil on the float result.
        // amount = 100'000 → start_u = 0.1, end_u = 0.2.
        // f = min*end_u - min*start_u + ((max-min)/2) * (end_u^2 - start_u^2)
        //   = 100*0.1 + 450 * (0.04 - 0.01)
        //   = 10 + 13.5 = 23.5  → ceil = 24
        CHECK(pricing::calc_powerup_fee(s, 100'000) == 24.0);

        // Increase = 0 → fee 0
        CHECK(pricing::calc_powerup_fee(s, 0) == 0.0);

        // With a premium gap: utilization=0, adjusted_utilization=100'000, increase=50'000.
        // start_u (= utilization) < adjusted_utilization → premium fires:
        //   premium_price = price(0.1) = min + (max-min)*0.1 = 100 + 90 = 190
        //   gap = min(50'000, 100'000 - 0) = 50'000
        //   fee += 190 * 50'000 / 1'000'000 = 9.5
        // start_u becomes 100'000, but end (= 0+50'000 = 50'000) ≤ start → integral block skipped.
        // Total before ceil: 9.5 → ceil = 10.
        pricing_state sp = s;
        sp.utilization = 0;
        sp.adjusted_utilization = 100'000;
        CHECK(pricing::calc_powerup_fee(sp, 50'000) == 10.0);
    }

    // ---- find_max_frac: returns frac in RATIO_DENOM (1e15) units ----
    {
        pricing_state s{};
        s.weight                = 1'000'000;
        s.utilization           =       0;
        s.adjusted_utilization  =       0;
        s.min_price             = 100;
        s.max_price             = 1'000;
        s.exponent              = 1.0;             // → fee(amount) = max * amount / weight = 0.001 * amount

        // Budget = 0 → frac = 0
        CHECK(pricing::find_max_frac(s, 0, /*min_fee=*/1, /*now=*/0) == 0);

        // Budget below min_powerup_fee → 0
        CHECK(pricing::find_max_frac(s, 1, /*min_fee=*/1'000'000'000LL, 0) == 0);

        // Budget = 500. fee(amount) = amount * 0.001 → amount ≤ 500'000 fits.
        // Returned frac = amount * 1e15 / weight = 500'000 * 1e15 / 1'000'000 = 5e14.
        int64_t got = pricing::find_max_frac(s, /*budget=*/500, /*min_fee=*/1, 0);
        CHECK(got > 0);

        // Recover amount and verify the chain-compatible properties:
        //   amount = frac * weight / RATIO_DENOM
        //   calc_powerup_fee(amount) ≤ budget
        //   calc_powerup_fee(amount + 1) > budget   (maximality, when amount < weight - utilization)
        int64_t amount = int64_t(__int128(got) * s.weight / RATIO_DENOM);
        CHECK(amount > 0);
        CHECK(pricing::calc_powerup_fee(s, amount) <= 500.0);
        if (amount < s.weight - s.utilization) {
            CHECK(pricing::calc_powerup_fee(s, amount + 1) > 500.0);
        }
    }

    if (failures == 0) std::printf("OK pricing_test\n");
    return failures == 0 ? 0 : 1;
}
