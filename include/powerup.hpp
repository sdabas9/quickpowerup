#pragma once
#include <eosio/eosio.hpp>
#include <eosio/asset.hpp>
#include <eosio/singleton.hpp>
#include <eosio/time.hpp>
#include <types.hpp>

namespace powerupwrapper {

// Mirror of eosio.system's powup_state_resource.
// Field names and order MUST match the on-chain struct so deserialization works.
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

    // Triggered by `eosio.token::transfer` notifications. Memo: "<receiver> <cpu_pct>".
    [[eosio::on_notify("eosio.token::transfer")]]
    void on_eos_transfer(eosio::name from, eosio::name to, eosio::asset amount, std::string memo);

    // Same memo format, fired when funds arrive from `core.vaulta` (e.g., A,4 on Vaulta mainnet).
    [[eosio::on_notify("core.vaulta::transfer")]]
    void on_vaulta_transfer(eosio::name from, eosio::name to, eosio::asset amount, std::string memo);

    [[eosio::action]]
    void cleanup(eosio::name receiver);

private:
    pricing_state to_pricing(const powup_state_resource& r);
    void on_transfer_impl(eosio::name from, eosio::name to, eosio::asset amount,
                          std::string memo, eosio::name system_contract);
    void do_powerup(eosio::name receiver, eosio::asset amount, uint8_t cpu_pct,
                    eosio::name system_contract);
};

} // namespace powerupwrapper
