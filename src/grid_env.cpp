#include "grid_env.hpp"
#include <cmath>
#include <algorithm>

namespace helios {

namespace {
constexpr double PI = 3.14159265358979323846;

// Deterministic hash-based pseudo-noise in [0.0, 1.0] for reproducible cloud cover
double deterministic_noise(uint32_t seed, uint32_t step_idx) noexcept {
    uint32_t x = seed ^ (step_idx * 0x9e3779b9u);
    x ^= x >> 16;
    x *= 0x85ebca6bu;
    x ^= x >> 13;
    x *= 0xc2b2ae35u;
    x ^= x >> 16;
    return static_cast<double>(x & 0xFFFFu) / 65535.0;
}
} // namespace

MicrogridEnvironment::MicrogridEnvironment(const MicrogridConfig& cfg) : cfg_(cfg) {}

GridTimeStep MicrogridEnvironment::sample(double time_hours) const noexcept {
    GridTimeStep s{};
    s.time_hours = std::max(0.0, time_hours);
    s.hour_of_day = std::fmod(s.time_hours, 24.0);
    int day_idx = static_cast<int>(s.time_hours / 24.0);
    uint32_t quarter_idx = static_cast<uint32_t>(s.time_hours * 4.0);

    // 1. Diurnal ambient temperature curve (coolest at 05:00, warmest at 15:00)
    s.ambient_temp_c = 23.0 + 7.5 * std::sin(PI * (s.hour_of_day - 9.0) / 12.0);

    // 2. Solar PV generation curve (06:00 to 18:00) with deterministic cloud-cover transients
    if (s.hour_of_day > 6.0 && s.hour_of_day < 18.0) {
        double sun_elevation = std::sin(PI * (s.hour_of_day - 6.0) / 12.0);
        // Day-to-day weather factor (Day 3 & Day 5 simulate heavy overcast / storm clouds)
        double day_weather = (day_idx == 2 || day_idx == 4) ? 0.52 : 0.94;
        double cloud_jitter = 0.85 + 0.15 * deterministic_noise(cfg_.weather_seed, quarter_idx);
        // PV cell temperature derating (-0.35% per degree above 25 C)
        double panel_temp = s.ambient_temp_c + 18.0 * sun_elevation;
        double temp_derate = 1.0 - std::max(0.0, panel_temp - 25.0) * 0.0035;

        s.solar_kw = cfg_.solar_peak_kw * std::pow(sun_elevation, 1.15) * day_weather * cloud_jitter * temp_derate;
    } else {
        s.solar_kw = 0.0;
    }

    // 3. Severe utility load-shedding schedule (simulating 12-14 hrs/day rotating outages)
    // Outage Block A: 05:00 - 10:30 | Outage Block B: 16:30 - 23:30 (plus extra afternoon cut on Day 3)
    bool morning_cut = (s.hour_of_day >= 5.0 && s.hour_of_day < 10.5);
    bool evening_cut = (s.hour_of_day >= 16.5 && s.hour_of_day < 23.5);
    bool midday_fault = (day_idx == 2 && s.hour_of_day >= 12.0 && s.hour_of_day < 15.0);
    s.grid_online = !(morning_cut || evening_cut || midday_fault);

    // 4. Realistic diurnal load demand across the 3 priority tiers
    double evening_lighting_bump = (s.hour_of_day >= 18.0 || s.hour_of_day < 6.0) ? 1.15 : 0.95;
    s.tier1_demand_kw = cfg_.tier1_critical_kw * evening_lighting_bump;

    // Tier 2 (workstations / pumps) peaks during working hours 08:00 - 18:00
    double work_factor = (s.hour_of_day >= 8.0 && s.hour_of_day <= 18.0) ? 1.10 : 0.35;
    s.tier2_demand_kw = cfg_.tier2_essential_kw * work_factor;

    // Tier 3 (deferrable heavy geysers/HVAC) has morning & evening spikes unless shifted by MPC
    double heavy_factor = ((s.hour_of_day >= 6.5 && s.hour_of_day <= 9.0) ||
                           (s.hour_of_day >= 17.5 && s.hour_of_day <= 21.0)) ? 1.15 : 0.45;
    s.tier3_demand_kw = cfg_.tier3_deferrable_kw * heavy_factor;

    return s;
}

} // namespace helios

