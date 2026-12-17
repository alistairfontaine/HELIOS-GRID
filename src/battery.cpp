#include "battery.hpp"
#include <cmath>
#include <algorithm>

namespace helios {

LiFePO4Battery::LiFePO4Battery(const BatterySpec& spec) : spec_(spec) {}

double LiFePO4Battery::open_circuit_voltage(double soc) const noexcept {
    double s = std::clamp(soc, 0.0, 1.0);
    // 16S LiFePO4 flat-plateau discharge curve (~48.0V empty -> ~52.8V plateau -> ~54.8V full)
    double scale = spec_.nominal_voltage_v / 51.2;
    double v_16s = 48.0 + 4.8 * std::pow(s, 0.35) + 2.0 * std::pow(s, 6.0);
    return v_16s * scale;
}

double LiFePO4Battery::usable_energy_kwh(const BatteryState& state) const noexcept {
    double effective_cap = spec_.nominal_capacity_kwh * std::clamp(state.soh, 0.5, 1.0);
    double avail_soc = std::max(0.0, state.soc - spec_.min_soc_floor);
    return avail_soc * effective_cap;
}

StepPowerResult LiFePO4Battery::step(BatteryState& state,
                                     double requested_kw,
                                     double ambient_temp_c,
                                     double dt_hours) const noexcept {
    StepPowerResult res{};
    if (dt_hours <= 0.0) return res;

    const double effective_cap = spec_.nominal_capacity_kwh * std::clamp(state.soh, 0.5, 1.0);
    const double eta_one_way = std::sqrt(std::clamp(spec_.roundtrip_efficiency, 0.5, 1.0));
    const double v_oc = open_circuit_voltage(state.soc);

    // Internal pack resistance increases slightly at low temperatures (< 15 C)
    double temp_factor = (state.cell_temp_c < 15.0) ? (1.0 + 0.03 * (15.0 - state.cell_temp_c)) : 1.0;
    double r_int_ohm = 0.018 * temp_factor;

    if (requested_kw > 1e-6) {
        // Charging mode
        double max_in_kw = spec_.max_charge_kw;
        // Taper charge rate above 90% SoC (Constant-Voltage absorption phase)
        if (state.soc > 0.90) {
            double taper = std::clamp((spec_.max_soc_ceiling - state.soc) / 0.08, 0.15, 1.0);
            max_in_kw *= taper;
        }

        double headroom_kwh = std::max(0.0, (spec_.max_soc_ceiling - state.soc) * effective_cap);
        double max_grid_kw = (dt_hours > 0.0) ? (headroom_kwh / (dt_hours * eta_one_way)) : 0.0;
        double actual_kw = std::min({requested_kw, max_in_kw, max_grid_kw});

        double stored_kwh = actual_kw * dt_hours * eta_one_way;
        state.soc = std::clamp(state.soc + (stored_kwh / effective_cap), 0.0, 1.0);

        double current_a = (v_oc > 1.0) ? ((actual_kw * 1000.0) / v_oc) : 0.0;
        res.thermal_loss_kw = (current_a * current_a * r_int_ohm) / 1000.0;
        res.actual_power_kw = actual_kw;
        res.energy_delta_kwh = stored_kwh;
        state.terminal_voltage_v = v_oc + (current_a * r_int_ohm);
        state.equivalent_cycles += (stored_kwh / (2.0 * effective_cap));
    } else if (requested_kw < -1e-6) {
        // Discharging mode (requested_kw < 0)
        double demand_kw = -requested_kw;
        double capped_kw = std::min(demand_kw, spec_.max_discharge_kw);

        // Peukert nonlinear capacity penalty under high C-rate discharge
        double c_rate = capped_kw / std::max(1.0, effective_cap);
        double peukert_mult = (c_rate > 0.2) ? std::pow(c_rate / 0.2, spec_.peukert_exponent - 1.0) : 1.0;

        double avail_kwh = std::max(0.0, (state.soc - spec_.min_soc_floor) * effective_cap);
        double max_deliverable_kw = (avail_kwh * eta_one_way) / (dt_hours * peukert_mult);
        double actual_out_kw = std::min(capped_kw, max_deliverable_kw);

        double drawn_chem_kwh = (actual_out_kw * dt_hours * peukert_mult) / eta_one_way;
        state.soc = std::clamp(state.soc - (drawn_chem_kwh / effective_cap), 0.0, 1.0);

        double current_a = (v_oc > 1.0) ? ((actual_out_kw * 1000.0) / v_oc) : 0.0;
        res.thermal_loss_kw = (current_a * current_a * r_int_ohm) / 1000.0;
        res.actual_power_kw = -actual_out_kw;
        res.energy_delta_kwh = -drawn_chem_kwh;
        state.terminal_voltage_v = std::max(44.0, v_oc - (current_a * r_int_ohm));
        state.equivalent_cycles += (drawn_chem_kwh / (2.0 * effective_cap));
    } else {
        state.terminal_voltage_v = v_oc;
    }

    // Lumped thermal RC dynamics + cycle-aging SoH update (4,500 cycles -> 80% SoH)
    double thermal_stress = (state.cell_temp_c > 35.0) ? (1.0 + 0.04 * (state.cell_temp_c - 35.0)) : 1.0;
    state.soh = std::max(0.50, 1.0 - (state.equivalent_cycles * thermal_stress * (0.20 / 4500.0)));

    double heat_gain = res.thermal_loss_kw * 0.45 * dt_hours;
    double cooling = (state.cell_temp_c - ambient_temp_c) * 0.35 * dt_hours;
    state.cell_temp_c += (heat_gain - cooling);

    return res;
}

} // namespace helios

