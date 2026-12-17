# HELIOS-GRID — Operator & CLI Manual

## Building & Testing
Requires a C++20 compiler (`g++` 11+ or `clang++` 14+) and GNU `make`. Zero external libraries are required.

```bash
make          # Compiles optimized microgrid dispatch binary to bin/helios-grid
make test     # Executes LiFePO4 Peukert, solar, and 7-day zero-blackout tests
make clean    # Removes compiled objects and telemetry CSV logs
```

## Command-Line Flags

| Flag | Default | Description |
| :--- | :--- | :--- |
| `--days <num>` | `7` | Simulation duration in days (`1` to `30`). |
| `--battery <kWh>` | `16.0` | Nameplate LiFePO4 battery bank capacity in kWh. |
| `--solar <kW>` | `10.0` | Peak solar PV array rating in kW. |
| `--csv <filepath>` | `telemetry/dispatch_7day.csv` | Output path for 15-minute resolution CSV dispatch telemetry. |
| `--headless` | `off` | Runs simulation at full CPU speed without live ANSI terminal HUD animation. |

## Example Usage
```bash
# Run 7-day severe load-shedding benchmark with live ANSI power-flow HUD
./bin/helios-grid --days 7 --battery 16.0 --solar 10.0

# Fast headless stress test with smaller 12 kWh battery bank
./bin/helios-grid --days 14 --battery 12.0 --solar 8.5 --headless
```

