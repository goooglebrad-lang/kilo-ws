# Irrigation System (WC / PC / VC) — Architecture & Implementation Plan

## 1. Purpose and Scope

Design and build the software for an **automatic irrigation system** composed of three
embedded controllers — the irrigation controller `WC`, the pump controller `PC`, and the
valve/flower controller `VC` — plus irrigation networks, a water tank, and a Web UI.

The primary, first-class deliverable is a **full PC-host simulation** in which the *same*
portable firmware (protocols, algorithms, state machines, FreeRTOS tasks) that will later run
on the microcontrollers executes on a PC with hardware replaced by simplified models. This
satisfies the requirement (`system.md` §8) that simulation and testing are themselves
functional requirements.

### 1.1 Confirmed decisions (from requirements review)

| Decision | Choice |
| --- | --- |
| Starting point | **Fresh architecture** — borrow only proven concepts (comm framing/CRC, HAL contract, bus model, storage libraries) as reference from the prior git history, not as code. |
| Web UI | **Lightweight embedded UI** — C/C++ HTTP server + server-rendered pages with vanilla JS/HTML/CSS; mirrors the eventual Pico 2 W target. |
| Initial milestone | **Host simulation + target skeleton** — full host sim now, plus ARM-GCC cross-compile and HAL target templates (compile-only validation), no target bring-up. |

### 1.2 Constraints (from `system.md` §8)

- Unified firmware language **C** (gnu11) for `WC` (CCU+PSU), `PC`, `VC`; C++ (c++17) is
  reserved for the host simulation harness and tests. (Uniform C is permitted for `WC` and
  simplifies "port unchanged".)
- **FreeRTOS** on all controllers (`WC`, `PC`, `VC`).
- A single **unified C library** (`comm_lib`) for RS-485/UART data exchange.
- STM32 parts use **LL drivers** (low memory footprint).
- Full world/plant/environment model, simulated automatically.
- A **separate test web UI** for manual control of the model and fault injection.
- A **scenario file** driven automated test runner with **≥ 50 scenarios**, each describing
  external conditions and the expected result.
- Hardware resources (SPI NOR Flash, SD Flash, FRAM) simulated as **files**.
- Watering by **schedule** and by **soil-moisture threshold**, implemented completely.
- Simulated system composition is driven by a **configuration file**.
- All source code comments and accompanying documentation in **English**.

## 2. Domain Summary

| Component | Role | Hardware |
| --- | --- | --- |
| `WC` | Master: manages networks/watering/power, WiFi, web server, RS-485 master; powers `PC`/`VC` via `PWR1`/`PWR2`. | CCU: Raspberry Pi Pico 2 W; PSU: STM32G030K6 |
| `PC` | Water delivery, volume/time control, pressure regulation, pump redundancy. | STM32G030K8 |
| `VC` | Per-plant/group valve + soil moisture sensor; up to 32 units. | STM32G030F6 |

- **Network types:** *Pyramid* (equal watering of power-of-two flowers, volume-based, no `VC`)
  and *Trunk/Magistral* (unlimited flowers, `VC` as valves, pressure-based).
- **Configurations:** *Default* (1×WC + 1×PC + 2×VC, 3×Pyramid + 1×Trunk) and *Minimalist*
  (`PC` only, 4×Pyramid, autonomous with pre-loaded program).
- **PC modes:** `TEST`, `AUTO` (autonomous, power-on default), `SLAVE` (executive).
- **Watering modes (user-facing, `ui_draft.md`):** *Humidity maintenance* — keep soil at a target
  moisture % (moisture-triggered); *Portion-based* — deliver a fixed volume per plant on a
  schedule (schedule-triggered). These map onto the two `system.md` §6 trigger types
  (moisture threshold vs. time), with volume/time limits enforced by `WC`.

## 3. Architecture Overview

A **portable core** (compiled for both host and target) sits on a **HAL contract** with two
backends: a *host* backend (files, virtual UART/ADC/I2C/SPI, real sockets for HTTP) and a
*target* backend (STM32 LL / Pico SDK). On the host, the three controllers run inside a single
FreeRTOS scheduler (POSIX port) alongside the simulation environment.

```mermaid
flowchart TB
  subgraph PORTABLE["Portable core (shared/ + controllers/) — C, target-independent"]
    WC["WC firmware (CCU + PSU)"]
    PC["PC firmware"]
    VC["VC firmware (xN)"]
    COMM["comm_lib (RS-485 protocol)"]
    STOR["log + data-ring + config libs"]
    PROTO["proto (message catalog)"]
  end
  OS["FreeRTOS-Kernel (POSIX port on host / STM32+Pico ports on target)"]
  HAL["HAL contract (hal.h)"]
  subgraph HOST["Host backend"]
    HALH["hal_host (file flash, virt UART/I2C/ADC, sockets)"]
  end
  subgraph TARGET["Target backend (skeleton)"]
    HALT["hal_mcu (STM32 LL / Pico SDK templates)"]
  end
  subgraph SIM["Simulation environment (host-only, C++)"]
    BUS["RS-485 bus model"]
    WORLD["world: soil/plant/tank/pump/flow/pressure/env/battery"]
    FAULT["fault injection engine"]
    RUNNER["scenario runner (YAML)"]
    CLK["simulation clock (accelerated)"]
  end
  WEBUI["Operator Web UI (WC HTTP server)"]
  TESTUI["Test/control Web UI (host)"]

  WC --> COMM --> PROTO
  PC --> COMM
  VC --> COMM
  WC --> STOR
  PC --> STOR
  VC --> STOR
  WC & PC & VC --> OS
  COMM --> HAL
  STOR --> HAL
  OS --> HAL
  HAL --> HALH --> BUS
  HAL --> HALT
  HALH --> WORLD
  BUS <-.-> FAULT
  WORLD <-.-> FAULT
  CLK --> WORLD
  RUNNER --> FAULT
  RUNNER --> WORLD
  WEBUI --> WC
  TESTUI --> RUNNER
  TESTUI --> WORLD
```

**Layering rule:** the portable core calls only `hal_*` and FreeRTOS APIs. All I/O and time
go through the HAL; all concurrency through FreeRTOS. This is what makes the firmware compile
unchanged for host and target.

### 3.1 Firmware contexts and time model

Each physical MCU is modeled as a **firmware context** (`firmware_t`) with its own entry point,
HAL instance, power state, and reset handler. The host runs **one FreeRTOS scheduler** (POSIX
port) holding one task per firmware context plus the world ticker and scenario runner. Contexts:

| Firmware | MCU | Entry point | Target binary |
| --- | --- | --- | --- |
| `WC/CCU` | Pico 2 W | `wc_ccu_main()` | `wc_ccu.elf` |
| `WC/PSU` | STM32G030K6 | `wc_psu_main()` | `wc_psu.elf` |
| `PC` | STM32G030K8 | `pc_main()` | `pc.elf` |
| `VC` ×N | STM32G030F6 | `vc_main(i)` | `vc.elf` |

`CCU` and `PSU` are **separate firmware contexts** (separate MCUs on target) joined by a
point-to-point virtual UART, preserving the CCU↔PSU protocol boundary. This yields four target
binaries, matching the real hardware.

- **Single scheduler** keeps the sim deterministic and simple; concurrency still uses real
  FreeRTOS tasks/queues/semaphores/timers.
- **Power-loss / reboot** are modeled at the HAL boundary, not by killing OS processes: each
  context has `hal_power_state()`; unpowered, its UART/ADC/outputs are dead and it emits no
  frames. A reset re-invokes the context's init path. Fault injection toggles power and issues
  resets.
- **Simulation clock** (`sim_time_ms`, uint64) is decoupled from the FreeRTOS tick and advanced
  by the world ticker by `dt × scale/100`, enabling accelerated runs (one day in seconds).
  Firmware reads time only via `hal_time_ms()` / `hal_rtc_*()`.
- **Determinism:** seeded xorshift64* PRNG; scenarios set external conditions + injected faults;
  replay is by seed + scenario (reproducible, not bit-exact wall-clock).

*Note:* a per-MCU-process variant (one FreeRTOS scheduler per firmware, OS-isolated) is possible
for stronger isolation but adds cross-process IPC and clock-sync complexity; it is not needed for
the first milestone (see Risks).

### 3.2 HAL instance model

The HAL is **per-context**: each `firmware_t` owns an opaque `hal_t` created by `hal_init(&cfg)`
and passed to every `hal_*` call. This replaces a global singleton and lets N `VC` contexts (and
`CCU` vs `PSU`) share one scheduler while keeping independent ADC channels, UART endpoints, and
file-backed media. The same `hal_uart_*` API supports two topologies: multi-drop RS-485 **bus
node** (WC↔PC/VC) and point-to-point **link** (CCU↔PSU).

### 3.3 Simulation execution modes

The scenario runner supports two execution modes:

- **Free-run** — the world ticker advances the sim clock continuously (real-time or accelerated
  via `scale`); used for manual testing (test UI) and soak runs.
- **Stepped (deterministic)** — the runner advances the sim clock in discrete increments and
  applies scheduled faults at exact sim ticks before firmware reacts; used for scenario
  assertion. In this mode, `at_tick` / `after` / `ticks` in scenario files refer to **sim clock
  ticks**, not FreeRTOS ticks.

### 3.4 Watering data flow (closed loop)

```mermaid
sequenceDiagram
    participant WC as WC (master)
    participant PC as PC
    participant VC as VC
    participant W as World model
    WC->>PC: REQ_MODE(SLAVE)
    WC->>PC: REQ_HELLO (broadcast)
    WC->>VC: REQ_HELLO (broadcast)
    PC-->>WC: RSP_HELLO
    VC-->>WC: RSP_HELLO
    loop telemetry poll
        WC->>PC: REQ_TELEMETRY
        WC->>VC: REQ_TELEMETRY
        PC-->>WC: RSP_TELEMETRY (pressure/flow/level)
        VC-->>WC: RSP_TELEMETRY (soil/light/temp)
    end
    Note over WC: soil < threshold, or schedule fires
    WC->>PC: REQ_VALVE(line, open) + REQ_PUMP(main, on)
    WC->>VC: REQ_VALVE(open)
    PC->>W: pump/valve state (HAL outputs)
    VC->>W: valve state (HAL output)
    W-->>PC: pressure/flow (HAL ADC)
    W-->>VC: soil moisture (HAL ADC)
    VC-->>WC: RSP_TELEMETRY (soil rising)
    Note over WC: target reached, or volume/time cap
    WC->>PC: REQ_VALVE(close) + REQ_PUMP(off)
    WC->>VC: REQ_VALVE(close)
```

The loop — firmware sets HAL outputs → world model updates physical state → firmware reads HAL
ADC → firmware reacts over the bus — is the same loop the target firmware executes with real
peripherals.

## 4. Key Architecture Decisions (ADRs)

| ID | Decision | Rationale |
| --- | --- | --- |
| ADR-1 | FreeRTOS-Kernel as a git submodule; controllers use its API directly (no custom `os_*` wrapper) | Faithful "port unchanged" at the OS layer; official POSIX port for host, STM32/Pico ports for target. |
| ADR-2 | Single HAL contract `hal.h`, two backends (`hal/host`, `hal/mcu`) | One portable core; host/target divergence caught by CI compiling both. |
| ADR-3 | `comm_lib` in C: 4 layers (physical/link/transport/application) | Unify WC↔PC, WC↔VC, WC↔PSU (identical protocol per `wc.md` §5.1). |
| ADR-4 | RS-485 bus modeled in-process: all nodes see all frames except sender; address filtering in the port | Faithful bus semantics with deterministic fault injection. |
| ADR-5 | Config/scenario authoring in **YAML**; firmware stores config as compact binary structs | Human-readable (comments) for 50+ scenarios; binary format keeps target RAM/flash low. |
| ADR-6 | Build: **CMake** (host build + CTest + ARM cross-compile targets) | Scales to multi-target; replaces the prior Makefile. |
| ADR-7 | Two web UIs: operator UI served by `WC`, and a separate host-side test UI | Requirement explicitly separates user control from model/fault control. |
| ADR-8 | Storage media file-backed: W25Q16/SD/FRAM each map to files with optional wear tracking | Satisfies §8.9; same read/write path as target flash drivers. |
| ADR-9 | One FreeRTOS scheduler; each MCU is a `firmware_t` context with its own `hal_t` + power/reset gate | Simplicity + determinism; power/reboot modeled at the HAL boundary with observable fidelity. |
| ADR-10 | `WC` split into `CCU` and `PSU` firmware (two MCUs) joined by a point-to-point virtual UART | Mirrors `wc.md`; PSU reuses the PC-style control protocol (`wc.md` §5.1). |

## 5. Component Design

### 5.1 `WC` — irrigation controller (`controllers/wc/ccu/` + `controllers/wc/psu/`)

Two separate firmware builds (two MCUs) joined by a point-to-point virtual UART, preserving the
CCU↔PSU boundary. PSU reuses the PC-style control protocol (`wc.md` §5.1).

- **CCU (`controllers/wc/ccu/`, Pico 2 W):** RS-485 master (UART1 + DE), OLED,
  keyboard/buzzer/debug-LED (I2C PCF8575), `SENS` (I2C), W25Q16 + SD (SPI0), WiFi (host
  sockets; LwIP on target), UART0→PSU, HTTP server.
- **PSU (`controllers/wc/psu/`, STM32G030K6):** `PWR1`/`PWR2` MOSFET + V/I ADC, `PWR CCU`,
  battery `ACC`, `tACC` 1-Wire DS18B20, `Measure` ADC points, `LED RDY/ACC` PWM, UART1→CCU.

Responsibilities: system init/self-diagnostic, WiFi attach + time sync, OLED status, RS-485
polling/discovery of `PC`+`VC`, power control, battery monitoring, watering orchestration
(schedule/moisture), Web UI serving, data storage (`wc.md` §3), LED indication forwarding.

### 5.2 `PC` — pump controller (`controllers/pc/`)

Hydraulics: filter → `SINK` flow sensor → OWVALVE1/2 → PUMP1/PUMP2 → `WATER` main →
VALVE1..4 (normally closed) → LINE1..4; redundant PRESS1/2; `WET`, `Uref`/`Ugnd`, `LEVEL`,
`SENS`, `Imot`/`Umot`; FRAM storage.

Algorithms: PWM pressure regulation; valve control with pressure feedback; leak/clog detection
(pressure-vs-pump-state divergence); pump redundancy (runtime balancing, switch-on-fail,
full-failure flag); blow-out/load operations; modes `TEST`/`AUTO`/`SLAVE`; ADC self-diagnosis;
8-state / 6-pattern LED matrix.

### 5.3 `VC` — valve controller (`controllers/vc/`)

Smart valve switch (MOSFET + voltage sense), `Umot`, `SENS` illuminance, `WET` soil moisture,
`TEMP` 1-Wire DS18B20, LED PWM, RS-485; serial + address in flash. Executes open/close, reports
telemetry, runs the 9-check self-diagnostic table (`vc.md` §2), 6-state LED indication. Address
discovery: `WC` broadcasts `HELLO`; each `VC` answers with its serial; `WC` maintains a
serial→address map and detects duplicate/conflicting addresses, flagging them for reassignment
in the Configuration UI.

### 5.4 Simulation environment (`sim/`, host-only, C++)

| Subsystem | Responsibility |
| --- | --- |
| `core` | sim clock, world ticker, event bus, runner orchestration |
| `bus` | RS-485 physical model: delivery, delays, collisions, corruption, drop; deterministic faults |
| `world` | soil moisture (flow in / evapotranspiration), plant/flower, tank level, pump flow/pressure, pipe geometry, environment (day/night temp+light), battery SoC |
| `fault` | fault registry + injection: ADC drift, sensor open/short/parasitic, solenoid short/open, pump fail, valve stuck, leak/clog, tank empty, flash corruption, power loss (mains/PWR1/PWR2/PWR CCU), bus drop/corrupt, WiFi loss |
| `scenario` | YAML parser + runner (external condition → expected result), step scheduler |
| `config` | YAML system-composition parser → firmware config (controllers, VC count, networks, models) |
| `main` | CLI entry (config path, scenario path, scale, seed, report) |

Power topology is part of the model: `PSU.PWR1` gates `PC` power, `PSU.PWR2` gates all `VC`
power, and `PSU.PWR CCU` gates `CCU` power; battery `ACC` backs `PSU` when mains is absent.
Fault injection can cut any of these to exercise power-loss behavior end-to-end.

### 5.5 Web UIs

- **Operator UI** (`webui/`, served by `WC` HTTP server): Dashboard, Control, Diagnostics,
  Configuration, History per `webui.md`; screens follow `ui_draft.md`. REST/JSON + SSE for
  real-time updates. No password; plain HTTP. A diagnostic/setup "technological mode" inside
  Configuration/Diagnostics lets the user edit tolerance/calibration/setpoint values and timing
  parameters (`system.md` §7).
- **Test UI** (`testui/`, host-only, separate port): view/edit world state (soil, tank,
  environment, battery), toggle/script faults, and observe system reaction live.

## 6. Communication Protocol (`comm_lib`)

Frame (HDLC-style byte stuffing; `SOF=EOF=0x7E`, `ESC=0x7D`, XOR `0x20`):

```
SOF | DST | SRC | TYPE | LEN | SEQ_LO | SEQ_HI | FLAGS | PAYLOAD[0..LEN-3] | CRC_LO | CRC_HI | EOF
```

- CRC-16/CCITT-FALSE (poly `0x1021`, init `0xFFFF`) over `DST..PAYLOAD`.
- Addresses: `BROADCAST=0xFF`, `WC=0x01`, `PC=0x02`, `VC_base=0x10` (VC `i` = `0x10+i`, ≤32).
- Transport flags: `REQ/RSP/ACK/NAK`; sequence numbers + retries/backoff/timeouts.
- Master/slave discipline: one bus master (`WC`, or an external diagnostic computer in the
  Minimalist configuration) initiates all transactions; `PC` and `VC` are slaves. In `AUTO` mode
  `PC` runs its schedule autonomously but remains a slave for diagnostics on the same bus.
- API: `comm_encode`, `comm_decode`, `comm_crc16`, incremental `comm_parser_*`; `comm_port_*`
  (address filtering, thread-safe queues, poll/send).
- Topologies: the same `comm_lib` runs over both a multi-drop RS-485 **bus** (WC↔PC/VC) and a
  point-to-point **UART link** (CCU↔PSU); the link uses fixed addressing and no bus arbitration.

Message catalog (`proto`): `HELLO`, `TELEMETRY`, `VALVE`, `PUMP`, `MODE`, `SELFTEST`,
`CONFIG_GET/SET`, `EVT_ALARM`, `LOG_GET`, `POWER` (WC↔PSU), `WATERING`, `OTA_*` (reserved).
Payload structs (`proto_*_t`) are defined in `shared/proto/proto.h`.

Polling periods, timeouts, and retry delays are **configurable** (defaults in `shared/config`,
editable via the Web UI diagnostic mode per `system.md` §7).

## 7. Data & Storage

Firmware data model (`shared/config`, `shared/log`, `shared/data`):

- **Configuration** — network config, per-VC config (calibration, valve resource, limits),
  controller settings (WiFi, tolerances, setpoints). Binary struct with version + CRC; edited
  via Web UI in diagnostic mode.
- **Event log** (`log.c`) — append-only ring records (time, level, tag, msg); powers watering
  log, debug log, fault journal, chronology.
- **Data registration** (`data.c`) — time-series ring buffers per sensor; > 3 months retention,
  oldest-first eviction.
- **Media mapping:** W25Q16 → NOR file (sectors), SD → block file, FRAM → byte-addressable file;
  optional wear/erase counters.

**Simulation config** (`configs/*.yaml`, host-only) declares system composition; it is translated
into firmware binary config at load:

```yaml
sim:
  seed: 1234
  scale: 1000            # 100 = real-time
controllers:
  wc:  { present: true }
  pc:  { present: true }
  vc:  { count: 4 }
networks:
  - { type: pyramid, line: 1, flowers: 4 }        # power-of-two
  - { type: trunk,    line: 4, vc: [0, 1, 2, 3] }
world:
  tank: { capacity_l: 50 }
  soil: { field_capacity: 60, wilt_point: 20 }
  pump: { flow_ml_min: 750, head_kpa: 300 }
  env:  { day_start: "08:00", day_length_h: 12 }
```

## 8. Self-Test & Failure Matrix

Three-stage maximum self-test (`system.md` §5; the source says "three stages" but the table
lists four check groups — the four groups below are authoritative), plus minimal (WC only) and
medium (all controllers) scenarios; results on Web UI and fault flag on OLED:

1. **Electronics & power** — WC/PSU/battery/PC/all VC; WiFi presence.
2. **Electronics & sensors** — tolerance/validity of all sensors.
3. **Communication** — load test of WC↔PC↔VC.
4. **Hydraulics** — Pyramid: sequential pumps → flow → control-flower moisture; Trunk: pressure
   build → sequential VC valves → pressure drop.

Deliver a **failure-mode matrix** (severity of each component failure vs. core function) as a
document and as a data structure consumed by the scenario runner. Example entries:

| Component | Failure | Effect on core function | Severity |
| --- | --- | --- | --- |
| `PC` PUMP1 | pump fail (no pressure) | reserve pump takes over; watering continues | Warning |
| `PC` PUMP1+PUMP2 | both fail | watering impossible | Critical |
| `VC` WET | soil sensor short | moisture control unavailable for that `VC` | Warning |
| `WC` PSU `PWR1` | power line fail | `PC` unpowered → no watering | Critical |

The full matrix is generated as data (`shared/selftest/failure_mode_matrix.h`) and consumed by
the scenario runner to assert the severity classification of injected faults.

## 9. Directory Layout

```
/
├── CMakeLists.txt
├── cmake/                      # toolchains (arm-none-eabi), helpers
├── docs/                       # English architecture docs
├── input_documents/            # read-only requirements
├── libs/FreeRTOS-Kernel/       # git submodule
├── shared/
│   ├── comm/  proto/  config/  log/  data/  selftest/
├── hal/
│   ├── include/  host/  mcu/
├── controllers/
│   ├── wc/ccu/  wc/psu/  pc/  vc/
├── sim/
│   ├── core/  bus/  world/  fault/  scenario/  config/  main.cpp
├── webui/  (server/ api/ static/)
├── testui/
├── scenarios/                  # >=50 YAML scenarios
├── configs/                    # simulation configuration files
└── tests/                      # CTest unit/integration
```

## 10. Build & CI

- **CMake** targets: `irrigation-sim` (host), `wc_ccu.elf` (Pico SDK), `wc_psu.elf`/`pc.elf`/
  `vc.elf` (ARM GCC + STM32 LL, compile-only), `test` (CTest).
- Compile flags: `-std=c11` for portable core, `-std=c++17` for sim harness; `-Wall -Wextra
  -Wshadow`; ASan/UBSan on host builds; `HAL_HOST` guard selects host backend + web UIs.
- CI matrix: host build + unit tests + scenario suite (fixed seed) + ARM cross-compile smoke.

## 11. Implementation Plan (ordered phases)

**P0 — Foundations.** Scaffold repo + CMake; add FreeRTOS-Kernel submodule with POSIX port; add
`hal.h` contract; sim clock + event bus + main entry; CI skeleton.
*Exit:* two FreeRTOS tasks exchange a framed message over the in-process bus.

**P1 — comm_lib + storage libraries.** Implement `comm_lib` (framing/CRC/stuffing/parser/port),
`proto` catalog, `log`, `data` ring, `config` binary format; unit tests.
*Exit:* CRC known-vectors, round-trip, parser resync, storage wrap/eviction tests pass.

**P2 — HAL host backend + controller skeletons.** `hal_host` (file NOR/SD/FRAM, virt
UART→bus, ADC/outputs, power gate, clock); WC/PC/VC task skeletons with HELLO/TELEMETRY.
*Exit:* WC discovers PC + N VC on the bus.

**P3 — World model + fault injection.** Soil/plant/tank/pump/flow/pressure/environment/battery
models; fault engine (hardware/hydraulic/comm).
*Exit:* watering produces expected volumes/pressures; faults observable.

**P4 — Watering logic + controller behavior.** Schedule + moisture watering; Pyramid/Trunk;
pump redundancy; blow-out/load; PC modes; Minimalist autonomous mode.
*Exit:* Default and Minimalist watering scenarios pass.

**P5 — Self-test + diagnostics.** 3-stage self-test; failure matrix; per-controller diagnostics
(VC 9 checks, PC Uref/Ugnd, PSU battery); comm statistics; LED indication state machines.
*Exit:* min/med/max self-test scenarios pass.

**P6 — Web UIs + HTTP server.** WC HTTP server (REST/JSON + SSE) + operator UI (5 sections);
host test/control UI.
*Exit:* user performs all functions from a browser.

**P7 — Scenario framework + ≥50 scenarios + config file.** YAML DSL + runner; config-file-driven
composition; author ≥50 scenarios; soak test; deterministic replay.
*Exit:* all scenarios green via CTest/runner.

**P8 — Target skeleton + cross-compile.** ARM toolchain files; `hal/mcu` templates (STM32 LL,
Pico SDK); compile-only validation of portable core for each MCU.
*Exit:* `wc_ccu`/`wc_psu`/`pc`/`vc` cross-compile from the unchanged portable core.

**P9 — Documentation.** English docs (domain model, decomposition, ICD, protocol spec, HAL spec,
data architecture, failure matrix, test strategy) + code comments.

## 12. Test Strategy & Scenario Breakdown (≥50)

Levels: unit (comm/storage/config), integration (controllers on bus), scenario (behavioral),
fault-injection (each failure-matrix entry), soak (accelerated multi-day, ring eviction, wear).

| Category | Count |
| --- | --- |
| Communication (framing, CRC, addressing, retries, timeouts, collisions, drop/corrupt) | 10 |
| Discovery/init (missing/duplicate devices, rejoin) | 6 |
| Watering algorithms (schedule, moisture, pyramid/trunk, volume/time limits, safety cap) | 10 |
| Pump/valve (redundancy, switch-on-fail, both-fail, leak/clog, blow-out/load) | 8 |
| Self-test & diagnostics (min/med/max, sensor fail, ADC drift, battery) | 8 |
| Hardware failures (sensor open/short/parasitic, solenoid short/open, flash corruption, power loss) | 8 |
| Config/storage (read/write, ring eviction, wear, retention) | 6 |
| Modes (TEST/AUTO/SLAVE transitions, Minimalist autonomous) | 4 |

Each scenario: YAML with `given` (external conditions + injected faults) and `expect`
(assertions on telemetry, valve/pump states, alarms, logs). Runner executes them sequentially,
reports per-scenario pass/fail with diagnostics.

```yaml
name: "pump main fail -> reserve switch"
given:
  sim: { seed: 1, scale: 1000 }
  faults:
    - { id: FAULT_PUMP1_FAIL, at_tick: 1000 }
  state:
    pc: { mode: SLAVE }
    vc: { 0: { soil_moisture: 30 } }   # below 40% threshold
expect:
  - after: { ticks: 5000 }
    assert:
      - { that: output, of: pc.pump2, equals: ON }
      - { that: alarm, code: PUMP_FAIL, raised: true }
      - { that: log, of: pc, contains: "reserve pump" }
```

Assertion kinds: `output`/`input` state, `telemetry` threshold, `alarm` raised/cleared, `log`
contains, `mode` equals, `comm` statistics (retries/timeouts/corrupt).

## 13. Validation Plan

- `cmake --build` (host) + `ctest` green; scenario suite (≥50) green with fixed seed.
- Manual: operator UI drives watering, config, diagnostics; test UI injects faults and verifies
  system reaction (e.g., pump fail → reserve pump switch; tank empty → `PC` ОТКАЗ state).
- Cross-compile smoke: `arm-none-eabi-gcc` builds WC/PC/VC from the portable core.
- Coverage: unit + scenario coverage reports; deterministic replay reproduces failures.

## 14. Risks & Mitigations

| Risk | Mitigation |
| --- | --- |
| Host/target divergence | Single HAL contract; CI compiles both backends per change. |
| Simulation nondeterminism | Seeded PRNG, fixed sim clock, replayable scenarios. |
| FreeRTOS POSIX fidelity | Official FreeRTOS-Kernel POSIX port; keep task design portable. |
| Hydraulic model fidelity | Simplified, tunable models validated against expected volume/pressure. |
| Scope creep (Web UI) | Reuse `ui_draft.md`/`webui.md`; JSON API + thin server-rendered UI first. |
| YAML parsing dependency | Parse only in host harness; portable core uses binary config structs. |
| Isolation fidelity (single scheduler) | Per-context power/reset gates model observable behavior; multi-process variant documented as fallback. |

## 15. Out of Scope (explicit)

- Target board bring-up/flashing/running (compile-only skeleton in P8).
- `WC`/`PC` redundancy (explicitly not required, `system.md` §7).
- User authentication/authorization (explicitly simplified: no password).
- Full OTA *implementation* — only the mechanism design (protocol + flash layout) is in scope.
