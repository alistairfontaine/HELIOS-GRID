#include "mpc_solver.hpp"
#include <cmath>
#include <algorithm>

namespace helios {

MpcDispatchController::MpcDispatchController(const LiFePO4Battery& battery,
                                             const MicrogridEnvironment& env,
                                             DispatchPolicy policy)
    : battery_(battery), env_(env), policy_(policy) {}

double MpcDispatchController::compute_required_reserve_soc(double current_time_hours,
                                                           const BatteryState& bat_state) const noexcept {
    const double horizon_dt = 0.25; // 15-minute lookahead resolution
    const int horizon_steps = 96;   // 24-hour receding horizon
    const double eta_one_way = std::sqrt(battery_.spec().roundtrip_efficiency);
    const double effective_cap = battery_.spec().nominal_capacity_kwh * std::clamp(bat_state.soh, 0.5, 1.0);

    // Track worst-case cumulative Tier 1 energy deficit during upcoming grid outages
    double cumulative_deficit_kwh = 0.0;
    double peak_outage_deficit_kwh = 0.0;

    for (int k = 0; k < horizon_steps; ++k) {
        double t_future = current_time_hours + k * horizon_dt;
        GridTimeStep fut = env_.sample(t_future);

        if (!fut.grid_online) {
            double net_tier1_deficit_kw = std::max(0.0, fut.tier1_demand_kw - fut.solar_kw);
            cumulative_deficit_kwh += (net_tier1_deficit_kw * horizon_dt) / eta_one_way;
            peak_outage_deficit_kwh = std::max(peak_outage_deficit_kwh, cumulative_deficit_kwh);
        } else {
            // Grid online allows recharging before the next outage window
            double recharge_kw = std::min(battery_.spec().max_charge_kw,
                                          env_.config().grid_max_import_kw + fut.solar_kw);
            cumulative_deficit_kwh = std::max(0.0, cumulative_deficit_kwh - recharge_kw * horizon_dt * eta_one_way);
        }
    }

    // Add 10% safety margin above hard battery minimum floor
    double safety_margin_kwh = 0.10 * effective_cap;
    double required_kwh = peak_outage_deficit_kwh + safety_margin_kwh;
    double reserve_soc = battery_.spec().min_soc_floor + (required_kwh / std::max(1.0, effective_cap));

    return std::clamp(reserve_soc, battery_.spec().min_soc_floor, 0.88);
}

DispatchDecision MpcDispatchController::decide(const GridTimeStep& step,
                                               const BatteryState& bat_state,
                                               double dt_hours) const noexcept {
    DispatchDecision d{};
    const auto& cfg = env_.config();
    const auto& bspec = battery_.spec();

    const double total_demand = step.tier1_demand_kw + step.tier2_demand_kw + step.tier3_demand_kw;
    const double usable_bat_kwh = battery_.usable_energy_kwh(bat_state);
    const double max_bat_out_kw = std::min(bspec.max_discharge_kw,
                                           (dt_hours > 0.0) ? (usable_bat_kwh * 0.95 / dt_hours) : 0.0);

    if (policy_ == DispatchPolicy::NAIVE_INVERTER) {
        // Naive policy: tries to power all tiers blindly until battery hits hard cutoff
        d.dynamic_reserve_soc = bspec.min_soc_floor;
        double available_power = step.solar_kw + max_bat_out_kw + (step.grid_online ? cfg.grid_max_import_kw : 0.0);
        available_power = std::min(available_power, cfg.inverter_max_kw + (step.grid_online ? cfg.grid_max_import_kw : 0.0));

        if (available_power + 1e-4 >= total_demand) {
            d.serve_tier1 = d.serve_tier2 = d.serve_tier3 = true;
            d.served_load_kw = total_demand;
        } else {
            // Sudden brownout / inverter trip when overloaded or battery exhausted
            d.serve_tier1 = (available_power >= step.tier1_demand_kw);
            d.serve_tier2 = false;
            d.serve_tier3 = false;
            d.served_load_kw = d.serve_tier1 ? step.tier1_demand_kw : 0.0;
            d.tier1_blackout = !d.serve_tier1;
        }
        d.shed_load_kw = std::max(0.0, total_demand - d.served_load_kw);

        double net_from_solar = std::min(step.solar_kw, d.served_load_kw);
        double remaining_load = d.served_load_kw - net_from_solar;

        if (step.grid_online) {
            d.grid_import_kw = std::min(cfg.grid_max_import_kw, remaining_load);
            remaining_load -= d.grid_import_kw;
        }

        if (remaining_load > 0.0) {
            d.battery_cmd_kw = -std::min(max_bat_out_kw, remaining_load);
        } else {
            double solar_surplus = step.solar_kw - net_from_solar;
            double grid_charge = step.grid_online ? std::max(0.0, (cfg.grid_max_import_kw - d.grid_import_kw) * 0.5) : 0.0;
            d.battery_cmd_kw = std::min(bspec.max_charge_kw, solar_surplus + grid_charge);
            d.solar_curtailed_kw = std::max(0.0, solar_surplus - d.battery_cmd_kw);
        }
        return d;
    }

    // =========================================================================
    // MPC_OPTIMIZED POLICY: 24-Hour Lookahead Reserve & Priority Load Shedding
    // =========================================================================
    d.dynamic_reserve_soc = compute_required_reserve_soc(step.time_hours, bat_state);

    double effective_cap = bspec.nominal_capacity_kwh * std::clamp(bat_state.soh, 0.5, 1.0);
    double above_reserve_kwh = std::max(0.0, (bat_state.soc - d.dynamic_reserve_soc) * effective_cap);
    double discretionary_bat_kw = std::min(bspec.max_discharge_kw,
                                           (dt_hours > 0.0) ? (above_reserve_kwh * 0.95 / dt_hours) : 0.0);

    // Budget available for discretionary (Tier 2 & Tier 3) loads without touching Tier 1 reserve
    double discretionary_supply_kw = step.solar_kw + discretionary_bat_kw + (step.grid_online ? cfg.grid_max_import_kw : 0.0);
    double total_supply_including_reserve = step.solar_kw + max_bat_out_kw + (step.grid_online ? cfg.grid_max_import_kw : 0.0);

    // Tier 1 (Life-Critical) has absolute priority over entire battery + solar + grid capacity
    if (total_supply_including_reserve + 1e-4 >= step.tier1_demand_kw) {
        d.serve_tier1 = true;
    } else {
        d.serve_tier1 = false;
        d.tier1_blackout = true;
    }

    double rem_discretionary = std::max(0.0, discretionary_supply_kw - (d.serve_tier1 ? step.tier1_demand_kw : 0.0));

    // Tier 2 (Essential Workstations/Pumps) served if discretionary budget covers it
    if (d.serve_tier1 && rem_discretionary + 1e-4 >= step.tier2_demand_kw) {
        d.serve_tier2 = true;
        rem_discretionary -= step.tier2_demand_kw;
    } else {
        d.serve_tier2 = false;
    }

    // Tier 3 (Deferrable Heavy Loads) served during grid online or strong solar surplus
    if (d.serve_tier2 && rem_discretionary + 1e-4 >= step.tier3_demand_kw &&
        (step.grid_online || step.solar_kw >= (step.tier1_demand_kw + step.tier2_demand_kw + step.tier3_demand_kw * 0.7))) {
        d.serve_tier3 = true;
    } else {
        d.serve_tier3 = false;
    }

    d.served_load_kw = (d.serve_tier1 ? step.tier1_demand_kw : 0.0) +
                       (d.serve_tier2 ? step.tier2_demand_kw : 0.0) +
                       (d.serve_tier3 ? step.tier3_demand_kw : 0.0);
    d.shed_load_kw = std::max(0.0, total_demand - d.served_load_kw);

    // Allocate power sources cleanly: Solar first -> Grid second -> Battery third
    double solar_used = std::min(step.solar_kw, d.served_load_kw);
    double unmet_load = d.served_load_kw - solar_used;

    if (step.grid_online && unmet_load > 0.0) {
        d.grid_import_kw = std::min(cfg.grid_max_import_kw, unmet_load);
        unmet_load -= d.grid_import_kw;
    }

    if (unmet_load > 0.0) {
        d.battery_cmd_kw = -std::min(max_bat_out_kw, unmet_load);
    } else {
        double solar_surplus = step.solar_kw - solar_used;
        // Pre-charge from utility grid only if current SoC is below the upcoming outage reserve
        double grid_precharge_kw = 0.0;
        if (step.grid_online && bat_state.soc < d.dynamic_reserve_soc) {
            double deficit_kwh = (d.dynamic_reserve_soc - bat_state.soc) * effective_cap;
            double needed_kw = (dt_hours > 0.0) ? (deficit_kwh / dt_hours) : 0.0;
            grid_precharge_kw = std::min({cfg.grid_max_import_kw - d.grid_import_kw, bspec.max_charge_kw, needed_kw});
            d.grid_import_kw += grid_precharge_kw;
        }
        d.battery_cmd_kw = std::min(bspec.max_charge_kw, solar_surplus + grid_precharge_kw);
        d.solar_curtailed_kw = std::max(0.0, solar_surplus - std::max(0.0, d.battery_cmd_kw - grid_precharge_kw));
    }

    return d;
}

} // namespace helios

