# HELIOS-GRID — System Architecture Specification

## 1. LiFePO4 Electrochemical & Peukert Battery Model
`LiFePO4Battery` models a 16-cell ($51.2\text{ V}$ nominal) lithium iron phosphate pack:
- **Open-Circuit Voltage & Ohmic Drop:** Evaluates the flat LiFePO4 discharge plateau $V_{oc}(\text{SoC})$ and updates terminal voltage $V_{\text{term}} = V_{oc} + I \cdot R_{\text{int}}(T)$ with temperature-dependent internal resistance.
- **Peukert Nonlinear Discharge Loss:** Under heavy C-rate loads ($C > 0.2\text{C}$), effective chemical draw scales by $(C / 0.2)^{k - 1}$ ($k = 1.05$), capturing real high-current capacity losses while enforcing a protective $15\%$ `min_soc_floor`.
- **Thermal & Cycle Aging:** Tracks cumulative Equivalent Full Cycles (`EFC`) weighted by thermal stress above $35^\circ\text{C}$ to update pack State of Health (`SoH`).

## 2. Three-Tier Priority Load Architecture
To protect life-critical infrastructure on unstable grids without requiring oversized battery banks:
1. **Tier 1 (Life / Mission-Critical):** Medical refrigeration, clinical monitors, network routers, and emergency lighting (`0.00%` blackout tolerance).
2. **Tier 2 (Essential Operations):** Workstations, water pumps, and point-of-sale terminals.
3. **Tier 3 (Deferrable Heavy Loads):** Water heaters/geysers, HVAC, and irrigation pumps—automatically shed during outages and shifted into midday solar surplus.

## 3. Receding-Horizon Model Predictive Control (MPC)
At every 15-minute control interval ($\Delta t = 0.25\text{ hr}$), `MpcDispatchController` integrates net Tier-1 energy deficits across a 24-hour lookahead window ($N = 96$ steps):
$$\text{SoC}_{\text{reserve}}(t) = \text{SoC}_{\min} + \frac{\max_{k \in} E_{\text{deficit}}(t + k\Delta t) + E_{\text{margin}}}{C_{\text{eff}}}$$
Discretionary Tier 2 and Tier 3 loads are permitted only when available solar power and battery energy **above** $\text{SoC}_{\text{reserve}}(t)$ cover demand, guaranteeing uninterrupted Tier-1 operation through prolonged grid blackouts.

