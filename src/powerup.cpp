#include <powerup.hpp>
#include <pricing.hpp>
#include <string>

namespace powerupwrapper {

pricing_state powerup_wrapper::to_pricing(const powup_state_resource& r) {
    return pricing_state{
        .weight                = r.weight,
        .weight_ratio          = r.weight_ratio,
        .assumed_stake_weight  = r.assumed_stake_weight,
        .initial_weight_ratio  = r.initial_weight_ratio,
        .target_weight_ratio   = r.target_weight_ratio,
        .initial_timestamp     = r.initial_timestamp.sec_since_epoch(),
        .target_timestamp      = r.target_timestamp.sec_since_epoch(),
        .exponent              = r.exponent,
        .decay_secs            = r.decay_secs,
        .min_price             = r.min_price.amount,
        .max_price             = r.max_price.amount,
        .utilization           = r.utilization,
        .adjusted_utilization  = r.adjusted_utilization,
        .utilization_timestamp = r.utilization_timestamp.sec_since_epoch(),
    };
}

void powerup_wrapper::do_powerup(eosio::name receiver, eosio::asset amount, uint8_t cpu_pct,
                                 eosio::name system_contract) {
    // The actual powup.state singleton always lives at `eosio::powup.state` (Vaulta's
    // `core.vaulta` is a wrapper that re-exposes the same action surface but shares
    // state with eosio). Pricing math therefore always reads from eosio.
    powup_state_t state("eosio"_n, 0);
    eosio::check(state.exists(), "eosio powup.state not found");
    auto s = state.get();
    eosio::check(s.powerup_days == 1, "chain powerup_days != 1");
    // Symbol is implicitly enforced by which on_notify handler fired: eosio.token
    // → EOS, core.vaulta → A. We use amount.symbol verbatim for max_payment;
    // core.vaulta::powerup accepts A 1:1 with EOS for the underlying system call.

    int64_t cpu_budget = amount.amount * int64_t(cpu_pct) / 100;
    int64_t net_budget = amount.amount - cpu_budget;

    int64_t min_fee = s.min_powerup_fee.amount;
    if (cpu_pct > 0 && cpu_pct < 100) {
        eosio::check(cpu_budget >= min_fee, "cpu leg below min_powerup_fee");
        eosio::check(net_budget >= min_fee, "net leg below min_powerup_fee");
    } else if (cpu_pct == 100) {
        eosio::check(cpu_budget >= min_fee, "cpu leg below min_powerup_fee");
    } else { // cpu_pct == 0
        eosio::check(net_budget >= min_fee, "net leg below min_powerup_fee");
    }

    uint32_t now_sec = eosio::current_time_point().sec_since_epoch();
    eosio::name self = get_self();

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
        eosio::asset max_payment(leg_budget, amount.symbol);
        eosio::action(
            { self, "active"_n },
            system_contract,
            "powerup"_n,
            std::make_tuple(self, receiver, uint32_t(1), net_frac, cpu_frac, max_payment)
        ).send();
    };

    dispatch_leg(/*is_cpu=*/true,  cpu_budget);
    dispatch_leg(/*is_cpu=*/false, net_budget);

    powerups_t powerups(self, self.value);
    auto itr = powerups.find(receiver.value);
    eosio::time_point now_tp = eosio::current_time_point();
    eosio::time_point valid_until = now_tp + eosio::seconds(86400);

    if (itr == powerups.end()) {
        powerups.emplace(self, [&](auto& row) {
            row.receiver      = receiver;
            row.payer         = self;
            row.amount        = amount;
            row.cpu_pct       = cpu_pct;
            row.powered_up_at = now_tp;
            row.valid_until   = valid_until;
        });
    } else {
        powerups.modify(itr, self, [&](auto& row) {
            row.payer         = self;
            row.amount        = amount;
            row.cpu_pct       = cpu_pct;
            row.powered_up_at = now_tp;
            row.valid_until   = valid_until;
        });
    }
}

void powerup_wrapper::on_eos_transfer(eosio::name from, eosio::name to,
                                      eosio::asset amount, std::string memo) {
    on_transfer_impl(from, to, amount, memo, "eosio"_n);
}

void powerup_wrapper::on_vaulta_transfer(eosio::name from, eosio::name to,
                                         eosio::asset amount, std::string memo) {
    on_transfer_impl(from, to, amount, memo, "core.vaulta"_n);
}

void powerup_wrapper::on_transfer_impl(eosio::name from, eosio::name to,
                                       eosio::asset amount, std::string memo,
                                       eosio::name system_contract) {
    if (to != get_self()) return;
    if (from == get_self()) return;
    if (from == "eosio.ram"_n || from == "eosio.stake"_n || from == "eosio.rex"_n) return;
    // Internal Vaulta plumbing (A↔EOS swap, etc.) can fire eosio.token notifications
    // alongside the user-facing core.vaulta transfer. Ignore.
    if (from == "core.vaulta"_n) return;

    eosio::check(amount.amount > 0, "amount must be positive");
    // Symbol is checked inside do_powerup against the chain's core symbol
    // (EOS on legacy chains, A on Vaulta), read from powup.state.

    // Memo format: "<receiver> <cpu_pct>"  (single space)
    auto sp = memo.find(' ');
    eosio::check(sp != std::string::npos, "memo must be: <receiver> <cpu_pct>");
    std::string r_str = memo.substr(0, sp);
    std::string p_str = memo.substr(sp + 1);
    eosio::check(!r_str.empty() && !p_str.empty(), "memo must be: <receiver> <cpu_pct>");
    for (char c : p_str) eosio::check(c >= '0' && c <= '9', "cpu_pct must be digits");

    eosio::name receiver(r_str);
    int p_int = std::stoi(p_str);
    eosio::check(p_int >= 0 && p_int <= 100, "cpu_pct must be 0..100");
    eosio::check(eosio::is_account(receiver), "receiver not an account");

    do_powerup(receiver, amount, uint8_t(p_int), system_contract);
}

void powerup_wrapper::cleanup(eosio::name receiver) {
    powerups_t powerups(get_self(), get_self().value);
    auto itr = powerups.find(receiver.value);
    eosio::check(itr != powerups.end(), "no row for receiver");
    eosio::check(eosio::current_time_point() >= itr->valid_until, "powerup still active");
    powerups.erase(itr);
}

} // namespace powerupwrapper
