# Irrigation System Simulator (`sim`)

## 1. Purpose

The simulator is a **host-only** development and test tool. It runs on a normal
Linux/macOS host and never links into a target firmware image. It executes the
*real* controller application code (PC, VC, WC CCU, WC PSU), the shared
transport/discovery stack, and a physical world model together in one process,
so the whole system can be exercised and observed from a browser without any
hardware.

The simulator is the source of truth for the **physical** topology: which WC/PC/
lines/VCs exist, how they are wired, and their measured/simulated quantities.

## 2. Runtime layout

A single executable `sim_wc_server` opens two HTTP listeners:

| Port | Listener | Serves |
| --- | --- | --- |
| 8080 | WC product API | `webui/` (TIS Web FrontEnd) + the `/api/v1` WC routes |
| 8081 | Simulator API | `testui/` (simulator Web UI) + the `/api/v1` simulator routes |

Both listeners share one in-memory state, so a mutation in the simulator UI is
immediately visible through the WC API and vice-versa (see §7). The process is
started with `./start.sh` (and stopped with `./stop.sh`); ports can be overridden
with `--wc-port`/`--sim-port` and the topology fixture with `--fixture`.

Host-only libraries: `irr_sim` (world model, topology, RS-485 network, scenario
runner), `irr_sim_api` (simulator routes), plus the real controller cores
(`irr_pc`, `irr_vc`, `irr_wc_ccu`, `irr_wc_psu`) and the portable C core
(`irr_shared_c`, `irr_host`, `irr_host_net`).

## 3. Device topology model

The topology is a tree: a mandatory `WC`, one `PC` by default (extendable to
more in the future), four irrigation lines per PC, and 0–30 `VC`s per line.

- **WC** — serial, irrigation status, date/time, schedule parameters, tank
  water/capacity, and peripheral fault flags (RS-485, config flash, OLED,
  buzzer).
- **PC** — serial, RS-485 address, pump on/off, pressure setpoint, and fault
  flags (leak, config storage, pump, valve, water meter, RS-485).
- **Line** — id, valve open/closed, hydraulic break fault.
- **VC** — id, serial, light/temperature/moisture readings, derived pressure,
  and fault flags (valve, pressure sensor, temperature sensor, light sensor).

Default seed: one WC, one PC, four lines with 2/1/1/0 VCs. Every VC gets a
unique serial `VC-0001`, `VC-0002`, … (`nextVcSerial` assigns max+1; removals
leave gaps and never reuse a live serial).

The topology is edited through the simulator API (`POST /api/v1/topology/*`) and
persisted to `configs/simui_topology.json` (`/topology/save` / `/topology/load`).

## 4. Physical / hydraulic simulation

- **`HydraulicSystem`** models a closed hydraulic path — tank → pump → valve →
  flow meter → outlet — with mass-balance conservation and continuous flow.
- **`SimEnvironment::propagate`** recomputes the derived per-VC pressure from
  the current actuator/fault state: a VC on a line registers pressure only when
  the physical simulation is enabled, the PC pump is on and healthy, and the
  line valve is open with no line break.
- Each VC reports its own measured pressure (`pressure_pa`) and validity
  (`pressure_valid`), invalidated by a pressure-sensor fault.

This is what makes "hydraulic tests" possible: open a valve / start the pump and
observe the pressure propagate down a line, or inject a break and see the line
VCS drop to zero.

## 5. Fault injection

Two complementary mechanisms:

- **Scoped injection** (`POST /api/v1/faults` with `scope` + `id`): electrical,
  hydraulic, communication and storage fault scopes are applied as *inputs* to
  the physical models (forced-off pump, valve leak, stale sensor, corrupted
  stored value). Firmware diagnosis flags are never rewritten — the controller
  observes the fault through its normal inputs.
- **Per-object fault flags** in the topology: line break, valve failure, sensor
  failures, pump failure, RS-485 failure, etc. These are toggled directly in the
  simulator UI and consumed by the pressure-propagation pass and the controller
  cores.

## 6. RS-485 network (bridge to the WC)

Instead of projecting the topology directly, the simulator runs a **simulated
RS-485 network** (`sim/world/rs485_network.{h,cpp}`):

- One real `irr_vc_t` controller core is instantiated per topology VC and placed
  on a simulated `irr_bus_t` (master `0` + one node per VC).
- The simulator feeds each core its **peripheral inputs** (sensor readings,
  valve position feedback, coil/supply health) and reads its valve output back.
- The WC **discovers** the VCs over the wire: it broadcasts a `HELLO`, each VC
  answers with its serial, and `irr_discovery_assign` assigns unique addresses
  (bit-serial trie search).
- The WC **commands** the VCs over the same bus: OPEN/CLOSE/STATUS travel as
  link frames and drive the real VC valve state machine; the resulting valve
  state is reported back as `open`.

This reuses the shared transport/link/discovery stack (`shared/comm/`) and the
real VC core (`controllers/vc/`), so the WC builds its own network tree and
configuration from what it finds on the bus.

## 7. Sim ↔ WC bridge

The merged server registers the simulator as the WC "world source":

- **Physical fields** (capacity %, pump running/available, the four line valves,
  and the coarse `degraded` flag) are projected from the topology
  (`irr::projectWcView`).
- **VC inventory** is discovery-derived (see §6) and feeds
  `GET /api/v1/config/zones`; `GET /api/v1/config/lanes` derives one lane per
  discovered network.
- WC `POST /control/pump` and `POST /control/valves` forward to the simulator.

## 8. Execution control

The simulator advances time in bounded steps:

- `POST /api/v1/control` with `action` of `pause`, `resume`, `step`, `reset`, or
  `speed` controls the run.
- Each tick advances the hydraulic model, recomputes pressure, and steps the
  real VC cores on the RS-485 network.
- `GET /api/v1/engine` reports virtual time, pause state, generation and step
  count; `GET /api/v1/world` reports tank volume, outflow, pulses and residual.

## 9. Behavioral scenarios

YAML scenarios (`scenarios/sc*.yaml`) run headlessly against the real PC/VC/WC
controller cores and the world model via `sim/scenario/runtime.{h,cpp}`:
timed actions are applied at their `at_ms` instant and controller/world outputs
are recorded as named observations for assertions. Each scenario is registered
as a CTest case and runs under the `scenario` label.

## 10. Web UIs

- **Simulator UI** (`testui/`, port 8081): a two-panel layout — the left panel
  shows the device tree (WC/PC/lines/VCs) with add/remove VC controls; the right
  panel edits the selected object's properties (measured values and fault
  flags). The toolbar offers pause/step/reset/speed, the physical-simulation
  toggle, save/load and scenario run.
- **WC UI** (`webui/`, port 8080): the TIS Web FrontEnd — dashboard, control,
  diagnostics, configuration (watering, schedule, lanes, zones) and history.
