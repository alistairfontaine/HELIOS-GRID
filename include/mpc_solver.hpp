#ifndef HELIOS_GRID_MPC_SOLVER_HPP
#define HELIOS_GRID_MPC_SOLVER_HPP

#include "battery.hpp"
#include "grid_env.hpp"
#include <cstdint>

namespace helios {

enum class DispatchPolicy {
    NAIVE_INVERTER, // Standard unintelligent inverter: serves all loads until battery dies
    MPC_OPTIMIZED   // 24-hour lookahead reserve optimizer + priority load shedding
};

struct DispatchDecision {
    bool serve_tier1{true};
    bool serve_tier2{true};
    bool serve_tier3{true};
    double served_load_kw{0.0};
    double shed_load_kw{0.0};
    double grid_import_kw{0.0};
    double solar_curtailed_kw{0.0};
    double battery_cmd_kw{0.0};    // Positive = charge, Negative = discharge
    double dynamic_reserve_soc{0.15};
    bool tier1_blackout{false};
};

class MpcDispatchController {
public:
    MpcDispatchController(const LiFePO4Battery& battery,
                          const MicrogridEnvironment& env,
                          DispatchPolicy policy = DispatchPolicy::MPC_OPTIMIZED);

    // Computes optimal dispatch decision at current time_hours over step dt_hours
    DispatchDecision decide(const GridTimeStep& step,
                            const BatteryState& bat_state,
                            double dt_hours) const noexcept;

    // Looks ahead 24 hours (96 x 15-min steps) to compute minimum SoC needed for upcoming outages
    double compute_required_reserve_soc(double current_time_hours,
                                        const BatteryState& bat_state) const noexcept;

    DispatchPolicy policy() const noexcept { return policy_; }

private:
    LiFePO4Battery battery_;
    MicrogridEnvironment env_;
    DispatchPolicy policy_;
};

} // namespace helios

#endif // HELIOS_GRID_MPC_SOLVER_HPP

