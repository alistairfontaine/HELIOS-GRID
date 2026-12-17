#include "battery.hpp"
#include "grid_env.hpp"
#include "mpc_solver.hpp"
#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <iomanip>
#include <cmath>
#include <algorithm>
#include <thread>
#include <chrono>

using namespace helios;

namespace {

struct SimulationStats {
    double total_hours{0.0};
    double tier1_blackout_hours{0.0};
    double total_demand_kwh{0.0};
    double total_served_kwh{0.0};
    double tier1_served_kwh{0.0};
    double tier1_demand_kwh{0.0};
    double grid_import_kwh{0.0};
    double solar_generated_kwh{0.0};
    double final_soh{1.0};
    double equivalent_cycles{0.0};
    double min_soc_reached{1.0};
};

SimulationStats run_simulation(const LiFePO4Battery& bat,
                               const MicrogridEnvironment& env,
                               DispatchPolicy policy,
                               double total_hours,
                               double dt_hours,
                               bool animate,
                               const std::string& csv_path) {
    BatteryState bstate{};
    MpcDispatchController controller(bat, env, policy);
    SimulationStats stats{};
    stats.total_hours = total_hours;

    std::ofstream csv;
    if (!csv_path.empty()) {
        csv.open(csv_path);
        if (csv) {
            csv << "time_hr,day,hour_of_day,grid_online,solar_kw,served_kw,shed_kw,grid_import_kw,bat_kw,soc_pct,reserve_soc_pct,voltage_v,soh_pct,tier1_blackout\n";
        }
    }

    const std::size_t total_steps = static_cast<std::size_t>(std::round(total_hours / dt_hours));

    for (std::size_t step = 0; step < total_steps; ++step) {
        double t = static_cast<double>(step) * dt_hours;
        GridTimeStep g = env.sample(t);
        DispatchDecision d = controller.decide(g, bstate, dt_hours);
        StepPowerResult bres = bat.step(bstate, d.battery_cmd_kw, g.ambient_temp_c, dt_hours);

        double step_dem = g.tier1_demand_kw + g.tier2_demand_kw + g.tier3_demand_kw;
        stats.total_demand_kwh += step_dem * dt_hours;
        stats.total_served_kwh += d.served_load_kw * dt_hours;
        stats.tier1_demand_kwh += g.tier1_demand_kw * dt_hours;
        if (d.serve_tier1) {
            stats.tier1_served_kwh += g.tier1_demand_kw * dt_hours;
        }
        if (d.tier1_blackout) {
            stats.tier1_blackout_hours += dt_hours;
        }
        stats.grid_import_kwh += d.grid_import_kw * dt_hours;
        stats.solar_generated_kwh += g.solar_kw * dt_hours;
        stats.min_soc_reached = std::min(stats.min_soc_reached, bstate.soc);

        if (csv) {
            int day = static_cast<int>(t / 24.0) + 1;
            csv << std::fixed << std::setprecision(3)
                << t << "," << day << "," << g.hour_of_day << "," << (g.grid_online ? 1 : 0) << ","
                << g.solar_kw << "," << d.served_load_kw << "," << d.shed_load_kw << ","
                << d.grid_import_kw << "," << bres.actual_power_kw << ","
                << (bstate.soc * 100.0) << "," << (d.dynamic_reserve_soc * 100.0) << ","
                << bstate.terminal_voltage_v << "," << (bstate.soh * 100.0) << ","
                << (d.tier1_blackout ? 1 : 0) << "\n";
        }

        if (animate && (step % 8 == 0)) {
            int day = static_cast<int>(t / 24.0) + 1;
            int hr = static_cast<int>(g.hour_of_day);
            int min = static_cast<int>((g.hour_of_day - hr) * 60.0);

            std::cout << "\033[H\033[2J";
            std::cout << "\033[1;33m================================================================================\033[0m\n";
            std::cout << "\033[1;37m  HELIOS-GRID // AUTONOMOUS MICROGRID & LiFePO4 MPC DISPATCH ENGINE (C++20)\033[0m\n";
            std::cout << "\033[1;33m================================================================================\033[0m\n";
            std::cout << "  Clock : Day " << day << " / 7  [" << std::setfill('0') << std::setw(2) << hr
                      << ":" << std::setw(2) << min << std::setfill(' ') << "]"
                      << "   |   Utility Grid : "
                      << (g.grid_online ? "\033[1;32mONLINE\033[0m" : "\033[1;31mLOAD-SHEDDING CUT\033[0m") << "\n\n";

            std::cout << std::fixed << std::setprecision(2);
            std::cout << "  Solar PV Gen   : \033[1;33m" << std::setw(7) << g.solar_kw << " kW\033[0m"
                      << "       |   Battery Power  : \033[1;36m" << std::setw(7) << bres.actual_power_kw << " kW\033[0m\n";
            std::cout << "  Served Load    : \033[1;32m" << std::setw(7) << d.served_load_kw << " kW\033[0m"
                      << "       |   Shed Load      : \033[1;35m" << std::setw(7) << d.shed_load_kw << " kW\033[0m\n";
            std::cout << "  Grid Import    : \033[1;37m" << std::setw(7) << d.grid_import_kw << " kW\033[0m"
                      << "       |   Pack Voltage   : \033[1;37m" << std::setw(7) << bstate.terminal_voltage_v << " V\033[0m\n";
            std::cout << "  Battery SoC    : \033[1;32m" << std::setw(7) << (bstate.soc * 100.0) << " %\033[0m"
                      << "        |   MPC Reserve    : \033[1;33m" << std::setw(7) << (d.dynamic_reserve_soc * 100.0) << " %\033[0m\n";
            std::cout << "  Active Tiers   : "
                      << (d.serve_tier1 ? "\033[1;32m[T1:CRIT]\033[0m " : "\033[1;31m[T1:DEAD]\033[0m ")
                      << (d.serve_tier2 ? "\033[1;32m[T2:WORK]\033[0m " : "\033[1;90m[T2:SHED]\033[0m ")
                      << (d.serve_tier3 ? "\033[1;32m[T3:HEAVY]\033[0m" : "\033[1;90m[T3:SHED]\033[0m")
                      << " |   Tier-1 Outages : \033[1;31m" << stats.tier1_blackout_hours << " hrs\033[0m\n\n";

            int soc_bars = static_cast<int>(std::clamp(bstate.soc, 0.0, 1.0) * 50.0);
            int res_mark = static_cast<int>(std::clamp(d.dynamic_reserve_soc, 0.0, 1.0) * 50.0);
            std::cout << "  BATTERY SoC [";
            for (int i = 0; i < 50; ++i) {
                if (i == res_mark) std::cout << '|';
                else std::cout << (i < soc_bars ? '#' : '.');
            }
            std::cout << "] (| = MPC Reserve)\n";
            std::cout << "\033[1;33m================================================================================\033[0m\n";
            std::cout.flush();
            std::this_thread::sleep_for(std::chrono::milliseconds(18));
        }
    }

    stats.final_soh = bstate.soh;
    stats.equivalent_cycles = bstate.equivalent_cycles;
    return stats;
}

} // namespace

int main(int argc, char** argv) {
    double days = 7.0;
    double battery_kwh = 16.0;
    double solar_kw = 10.0;
    bool headless = false;
    std::string csv_path = "telemetry/dispatch_7day.csv";

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--days" && i + 1 < argc) days = std::stod(argv[++i]);
        else if (arg == "--battery" && i + 1 < argc) battery_kwh = std::stod(argv[++i]);
        else if (arg == "--solar" && i + 1 < argc) solar_kw = std::stod(argv[++i]);
        else if (arg == "--csv" && i + 1 < argc) csv_path = argv[++i];
        else if (arg == "--headless") headless = true;
        else if (arg == "--help" || arg == "-h") {
            std::cout << "HELIOS-GRID — Zero-Dependency C++20 Autonomous Microgrid & Battery MPC Dispatch Engine\n"
                      << "Usage: ./bin/helios-grid [options]\n"
                      << "  --days <num>       Simulation duration in days (default: 7)\n"
                      << "  --battery <kWh>    LiFePO4 battery bank capacity in kWh (default: 16.0)\n"
                      << "  --solar <kW>       Solar PV peak array rating in kW (default: 10.0)\n"
                      << "  --csv <filepath>   CSV dispatch log path (default: telemetry/dispatch_7day.csv)\n"
                      << "  --headless         Skip live terminal HUD animation and print benchmark directly\n";
            return 0;
        }
    }

    BatterySpec bspec{};
    bspec.nominal_capacity_kwh = battery_kwh;
    bspec.max_charge_kw = battery_kwh * 0.45;
    bspec.max_discharge_kw = battery_kwh * 0.60;

    MicrogridConfig cfg{};
    cfg.solar_peak_kw = solar_kw;

    LiFePO4Battery battery(bspec);
    MicrogridEnvironment env(cfg);

    const double total_hours = days * 24.0;
    const double dt_hours = 0.25; // 15-minute control intervals

    // 1. Run baseline Naive Inverter silently for head-to-head comparison
    SimulationStats naive_stats = run_simulation(battery, env, DispatchPolicy::NAIVE_INVERTER,
                                                 total_hours, dt_hours, false, "");

    // 2. Run 24-Hour Receding-Horizon MPC Optimized Controller with live HUD
    SimulationStats mpc_stats = run_simulation(battery, env, DispatchPolicy::MPC_OPTIMIZED,
                                               total_hours, dt_hours, !headless, csv_path);

    double naive_t1_uptime = 100.0 * (1.0 - naive_stats.tier1_blackout_hours / std::max(1.0, total_hours));
    double mpc_t1_uptime = 100.0 * (1.0 - mpc_stats.tier1_blackout_hours / std::max(1.0, total_hours));

    std::cout << "\n================================================================================\n";
    std::cout << "  7-DAY LOAD-SHEDDING STRESS TEST // HEAD-TO-HEAD DISPATCH BENCHMARK\n";
    std::cout << "================================================================================\n";
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "  Metric                         | Standard Inverter | HELIOS-GRID MPC\n";
    std::cout << "  ------------------------------------------------------------------------------\n";
    std::cout << "  Tier-1 Critical Uptime (%)     | " << std::setw(16) << naive_t1_uptime << "% | "
              << "\033[1;32m" << std::setw(15) << mpc_t1_uptime << "%\033[0m\n";
    std::cout << "  Tier-1 Blackout Duration (hrs) | " << std::setw(17) << naive_stats.tier1_blackout_hours << " | "
<< "\033[1;32m" << std::setw(16) << mpc_stats.tier1_blackout_hours << "\033[0m\n";
std::cout << "  Minimum Battery SoC (%)        | " << std::setw(16) << (naive_stats.min_soc_reached * 100.0) << "% | "
<< std::setw(15) << (mpc_stats.min_soc_reached * 100.0) << "%\n";
std::cout << "  Battery Equivalent Cycles      | " << std::setw(17) << naive_stats.equivalent_cycles << " | "
<< std::setw(16) << mpc_stats.equivalent_cycles << "\n";
std::cout << "  Utility Grid Import (kWh)      | " << std::setw(17) << naive_stats.grid_import_kwh << " | "
<< std::setw(16) << mpc_stats.grid_import_kwh << "\n";
std::cout << "================================================================================\n";
std::cout << "  Dispatch Telemetry Exported -> " << csv_path << "\n";
return 0;
}
