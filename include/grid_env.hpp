#ifndef HELIOS_GRID_ENV_HPP
#define HELIOS_GRID_ENV_HPP

#include <cstdint>

namespace helios {

struct MicrogridConfig {
    double solar_peak_kw{12.0};          // Nameplate PV array capacity (kW)
    double inverter_max_kw{10.0};        // Maximum continuous AC inverter rating (kW)
    double grid_max_import_kw{6.0};      // Maximum utility grid draw when online (kW)
    double tier1_critical_kw{1.6};       // Life/mission-critical base load (clinic/routers/lighting)
    double tier2_essential_kw{2.2};      // Workstations, water pumps, POS terminals
    double tier3_deferrable_kw{3.5};     // Geysers, HVAC, irrigation pumps
    uint32_t weather_seed{2026};         // Deterministic cloud transient seed
};

struct GridTimeStep {
    double time_hours{0.0};
    double hour_of_day{0.0};
    double solar_kw{0.0};
    double ambient_temp_c{24.0};
    bool grid_online{true};
    double tier1_demand_kw{0.0};
    double tier2_demand_kw{0.0};
    double tier3_demand_kw{0.0};
};

class MicrogridEnvironment {
public:
    explicit MicrogridEnvironment(const MicrogridConfig& cfg = {});

    // Samples solar irradiance, ambient temperature, utility grid availability, and 3-tier load demands
    GridTimeStep sample(double time_hours) const noexcept;

    const MicrogridConfig& config() const noexcept { return cfg_; }

private:
    MicrogridConfig cfg_;
};

} // namespace helios

#endif // HELIOS_GRID_ENV_HPP

