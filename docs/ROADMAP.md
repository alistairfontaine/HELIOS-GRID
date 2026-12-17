# HELIOS-GRID — Development Roadmap

## Phase 1: LiFePO4 Electrochemical, Peukert & Thermal Battery Model [COMPLETED]
- [x] Project directory architecture (`include/`, `src/`, `tests/`, `bin/`, `telemetry/`, `docs/`)
- [x] 16S LiFePO4 open-circuit voltage curve $V_{oc}(\text{SoC})$, internal resistance $R_{int}(T)$, and constant-voltage absorption taper (`include/battery.hpp`, `src/battery.cpp`)
- [x] Nonlinear Peukert discharge rate penalty, lumped thermal RC dynamics, and State-of-Health (`SoH`) cycle degradation tracking

## Phase 2: Diurnal Solar PV, Load-Shedding Grid & 3-Tier Priority Load Bus [COMPLETED]
- [x] Solar PV irradiance generator with deterministic cloud-cover transients and cell temperature derating (`include/grid_env.hpp`, `src/grid_env.cpp`)
- [x] Severe rotating utility load-shedding scheduler (`12–14 hrs/day` outages)
- [x] 3-tier priority load demand modeling (`Tier 1: Critical`, `Tier 2: Essential`, `Tier 3: Deferrable`)

## Phase 3: 24-Hour Receding-Horizon Model Predictive Control (MPC) Solver [COMPLETED]
- [x] 96-step (`24 hr × 15 min`) lookahead outage deficit integrator (`include/mpc_solver.hpp`, `src/mpc_solver.cpp`)
- [x] Dynamic minimum `SoC` reserve calculation and automatic priority load-shedding controller
- [x] Head-to-head comparison baseline against unintelligent standard inverters (`NAIVE_INVERTER`)

## Phase 4: Live ANSI Microgrid HUD, CSV Telemetry & Verification Suite [COMPLETED]
- [x] 7-day stress-test simulator with live ANSI power-flow dashboard and benchmark summary (`src/main.cpp`)
- [x] Automated Peukert floor, solar schedule, and 0.00-hr Tier-1 blackout test suite (`tests/test_helios.cpp`)
- [x] System architecture specification, operator manual, and MIT license (`README.md`, `docs/`)

