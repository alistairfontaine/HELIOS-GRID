#include "battery.hpp"
#include "grid_env.hpp"
#include "mpc_solver.hpp"
#include <iostream>
#include <cassert>
#include <cmath>

using namespace helios;

int main() {
    std::cout << "Running HELIOS-GRID Microgrid Physics & MPC Optimization Test Suite...\n";

    // Test 1: LiFePO4 Voltage Curve, Peukert Discharge & Min-SoC Protective Floor
    {
        BatterySpec spec{};
        spec.nominal_capacity_kwh = 10.0;
        spec.min_soc_floor = 0.15;
        LiFePO4Battery bat(spec);

        BatteryState st{};
        st.soc = 0.50;
        double v_mid = bat.open_circuit_voltage(st.soc);
        assert(v_mid > 50.0 && v_mid < 54.0);

        // Attempt massive 20-hour discharge at 5 kW -> must clamp cleanly at 15% min_soc_floor
        for (int i = 0; i < 80; ++i) {
            bat.step(st, -5.0, 25.0, 0.25);
        }
        assert(st.soc >= 0.1499 && st.soc <= 0.1501);
        assert(st.soh < 1.0 && st.soh > 0.99);
        std::cout << "  [PASS] LiFePO4 voltage curve, Peukert penalty & 15% SoC floor protection\n";
    }

    // Test 2: Solar Irradiance & Severe Load-Shedding Environment Schedule
    {
        MicrogridConfig cfg{};
        cfg.solar_peak_kw = 10.0;
        MicrogridEnvironment env(cfg);

        GridTimeStep midnight = env.sample(1.0);
        assert(midnight.solar_kw == 0.0);
        assert(midnight.grid_online);

        GridTimeStep morning_outage = env.sample(7.5);
        assert(!morning_outage.grid_online);
        assert(morning_outage.solar_kw > 0.0);

        GridTimeStep noon = env.sample(12.5);
        assert(noon.solar_kw > 6.5);
        std::cout << "  [PASS] Diurnal solar irradiance curve & rotating load-shedding schedule\n";
    }

    // Test 3: 24-Hour Lookahead MPC Zero-Blackout Guarantee vs. Naive Inverter
    {
        BatterySpec bspec{};
        bspec.nominal_capacity_kwh = 16.0;
        MicrogridConfig cfg{};
        cfg.solar_peak_kw = 10.0;

        LiFePO4Battery bat(bspec);
        MicrogridEnvironment env(cfg);
        MpcDispatchController mpc(bat, env, DispatchPolicy::MPC_OPTIMIZED);
        MpcDispatchController naive(bat, env, DispatchPolicy::NAIVE_INVERTER);

        BatteryState mpc_st{}, naive_st{};
        double mpc_blackout_hrs = 0.0;
        double naive_blackout_hrs = 0.0;
        const double dt = 0.25;

        // Simulate 7 full days (168 hours = 672 steps)
        for (int step = 0; step < 672; ++step) {
            double t = step * dt;
            GridTimeStep g = env.sample(t);

            DispatchDecision d_mpc = mpc.decide(g, mpc_st, dt);
            bat.step(mpc_st, d_mpc.battery_cmd_kw, g.ambient_temp_c, dt);
            if (d_mpc.tier1_blackout) mpc_blackout_hrs += dt;

            DispatchDecision d_naive = naive.decide(g, naive_st, dt);
            bat.step(naive_st, d_naive.battery_cmd_kw, g.ambient_temp_c, dt);
            if (d_naive.tier1_blackout) naive_blackout_hrs += dt;
        }

        assert(mpc_blackout_hrs == 0.0);
        assert(naive_blackout_hrs > 10.0);
        std::cout << "  [PASS] 7-day stress test: MPC achieved 0.00 hrs Tier-1 blackouts (vs "
                  << naive_blackout_hrs << " hrs naive)\n";
    }

    std::cout << "[ALL HELIOS-GRID TESTS PASSED]\n";
    return 0;
}
