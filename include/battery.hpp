#ifndef HELIOS_GRID_BATTERY_HPP
#define HELIOS_GRID_BATTERY_HPP

#include <cstdint>

namespace helios {

struct BatterySpec {
    double nominal_capacity_kwh{20.0}; // Total nameplate LiFePO4 storage (kWh)
    double nominal_voltage_v{51.2};    // 16S LiFePO4 pack nominal voltage (V)
    double max_charge_kw{8.0};         // Maximum continuous charge power (kW)
    double max_discharge_kw{10.0};     // Maximum continuous discharge power (kW)
    double roundtrip_efficiency{0.94}; // Charge/discharge electrochemical efficiency
    double peukert_exponent{1.05};     // LiFePO4 Peukert exponent (1.0 = ideal, >1.0 = high-rate loss)
    double min_soc_floor{0.15};        // Hard protective cutoff to prevent deep-cycle damage
    double max_soc_ceiling{0.98};      // Upper charge limit for longevity
};

struct BatteryState {
    double soc{0.65};                  // State of Charge [0.0, 1.0]
    double cell_temp_c{26.0};          // Pack core temperature (Celsius)
    double soh{1.0};                   // State of Health [0.0, 1.0]
    double equivalent_cycles{0.0};     // Cumulative full charge-discharge cycles
    double terminal_voltage_v{51.2};   // Instantaneous terminal voltage under load (V)
};

struct StepPowerResult {
    double actual_power_kw{0.0};       // Positive = charging, Negative = discharging (kW)
    double energy_delta_kwh{0.0};      // Net stored chemical energy change (kWh)
    double thermal_loss_kw{0.0};       // Ohmic I^2*R heat dissipation (kW)
};

class LiFePO4Battery {
public:
    explicit LiFePO4Battery(const BatterySpec& spec = {});

    // Open-circuit voltage curve V_oc(SoC) for 16S LiFePO4 chemistry
    double open_circuit_voltage(double soc) const noexcept;

    // Effective remaining usable energy above min_soc_floor (kWh)
    double usable_energy_kwh(const BatteryState& state) const noexcept;

    // Advances battery electrochemical and thermal state over dt_hours
    // requested_kw > 0 charges battery; requested_kw < 0 discharges battery
    StepPowerResult step(BatteryState& state,
                         double requested_kw,
                         double ambient_temp_c,
                         double dt_hours) const noexcept;

    const BatterySpec& spec() const noexcept { return spec_; }

private:
    BatterySpec spec_;
};

} // namespace helios

#endif // HELIOS_GRID_BATTERY_HPP

