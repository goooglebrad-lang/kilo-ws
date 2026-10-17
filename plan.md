# System Design Plan — Irrigation System Simulation (`WC` / `PC` / `VC`)

## 1. Purpose and Scope

This document is the system design plan for a **host (PC) simulation platform** of the automatic
irrigation system described in `input_documents/`. The platform models three embedded controllers —
the irrigation controller `WC`, the pump controller `PC`, and the valve (flower) controller `VC` —
together with the irrigation networks, water tank, sensors, and the Web user interface.

The plan is derived from the following inputs:

| Source | Content |
| --- | --- |
| `system.md` | System architecture, network types, configurations, startup/self-test, watering, simulation & testing requirements |
| `wc.md` | `WC` hardware (`CCU` + `PSU`), GPIO/peripherals, data, indication |
| `pc.md` | `PC` hardware, hydraulics, operating modes, FRAM data, indication |
| `vc.md` | `VC` hardware, self-diagnostics, indication |
| `webui.md` | Web UI sections and requirements |
| `ui_draft.md` | UI draft screens, data model, interactions |
| `architecture_verification.yaml` | Required architecture artifacts and their verification criteria |

### 1.1 Goal

Build a **portable software model** where the *same* C/C++ firmware (protocols, algorithms, state
machines, FreeRTOS tasks) that will later run on the target microcontrollers is executed on a PC,
with hardware resources replaced by simplified simulated models. The model must allow full testing
of a network of **one `WC`, one `PC`, and several `VC`**, simulating several flowers and irrigation
networks with measurable soil moisture, illuminance, temperature, pressure, flow, etc.

### 1.2 Success Criteria (from `system.md` §8)

- A developed application that lets the user perform **all irrigation system functions**.
- Stakeholder is a single person (developer == user).
- The simulation is itself a **functional requirement** and a first-class deliverable, not an afterthought.
- Core algorithms and protocols are implemented in **C** (optionally C++ for `WC`), run on
  **FreeRTOS**, and use a **single unified C library** for RS-485/UART data exchange.
- Storage (SPI NOR Flash, SD Flash, FRAM) is exercised through **file-backed** implementations.

---

## 2. System Overview (Domain Summary)

Six components: `WC`, `PC`, `VC`, irrigation network, water tank, Web UI.

| Component | Role | HW basis |
| --- | --- | --- |
| `WC` | Master: manages networks, watering process, power, WiFi, web server; powers `PC`/`VC` via `PWR1`/`PWR2`. | CCU: Raspberry Pi Pico 2 W; PSU: STM32G030K6 |
| `PC` | Water delivery, volume/time control, pressure regulation, pump redundancy. | STM32G030K8 |
| `VC` | Per-plant/group valve + soil moisture sensor. Up to 32 units. | STM32G030F6 |

Two irrigation network types:

- **Pyramid** — equal watering of a power-of-two number of flowers; volume-based control; symmetric
  pipe splits; no `VC` needed.
- **Trunk (Magistral)** — unlimited flowers; requires `VC` as valves; pressure-based control.

Two configurations:

- **Default** — 1×`WC`, 1×`PC`, 2×`VC`; `PC` on `PWR1`, `VC` on `PWR2`; 3×Pyramid + 1×Trunk.
- **Minimalist** — only `PC` in autonomous mode (pre-loaded program), 4×Pyramid, external power.

`PC` operating modes: `TEST`, `AUTO` (autonomous), `SLAVE` (executive). After power-on `PC` enters
`AUTO`.

---

## 3. Requirements Analysis

### 3.1 Functional Requirements

| ID | Requirement | Source |
| --- | --- | --- |
| FR-1 | Simulate `WC` (CCU + PSU), `PC`, `VC` controllers as executable firmware models | sys §8 |
| FR-2 | Simulate a network: 1×`WC` + 1×`PC` + N×`VC` (N ≤ 32) over a single RS-485 bus | sys §8 |
| FR-3 | Simulate RS-485/UART channels in simplified form (framing, addressing, errors, collisions, delays) | sys §8 |
| FR-4 | Execute all firmware on FreeRTOS; unify the RS-485 protocol in one C library | sys §8 |
| FR-5 | Simulate SPI NOR Flash (W25Q16), SD Flash, FRAM via file read/write | sys §8 |
| FR-6 | Provide test packages: algorithms, protocols, communication, error/non-standard situations, hardware and hydraulic failures | sys §8 |
| FR-7 | Simulate watering by schedule and by soil-moisture threshold; volume and time control | sys §6 |
| FR-8 | Implement pump redundancy (main/reserve, runtime balancing, switch-on-fail) | pc §3 |
| FR-9 | Implement pressure regulation and valve control via pump PWM | pc §3 |
| FR-10 | Implement blow-out (`продувка`) and load (`загрузка`) operations | pc §3 |
| FR-11 | Implement `PC` modes `TEST`/`AUTO`/`SLAVE` with RS-485 mode switching | pc §4 |
| FR-12 | Implement 3-stage self-test (electronics/power, sensors, communication, hydraulics) | sys §5 |
| FR-13 | Collect communication statistics, store diagnostics/self-test logs | sys §5 |
| FR-14 | Failure-matrix: severity of individual component failures vs. core function | sys §5 |
| FR-15 | Serve Web UI from `WC` (HTTP, no password); dashboard/control/diagnostics/config/history | webui, ui_draft |
| FR-16 | Support OTA software update mechanism design for `WC`/`PC`/`VC` | sys §7 |
| FR-17 | Support Default and Minimalist configurations | sys §3 |
| FR-18 | Simulate environmental & plant model: soil moisture, illuminance, temperature, tank level, flow, pressure | sys §8 |

### 3.2 Non-Functional Requirements

| ID | Requirement | Source |
| --- | --- | --- |
| NFR-1 | Portable core (C/C++), target-independent algorithms | sys §8 |
| NFR-2 | Fast, repeatable, deterministic simulation with virtual time acceleration | sys §8 |
| NFR-3 | Fault/error injection as first-class capability | sys §8 |
| NFR-4 | Real-time Web UI updates, responsive desktop/mobile | webui |
| NFR-5 | Low memory footprint on target via LL drivers; host model is not constrained | wc/pc/vc |
| NFR-6 | Data retention: ring buffer for > 3 months of sensor history on `WC` | wc §3 |

---

## 4. Architecture Overview

The platform is split into a **portable core** (identical to target firmware) and a **host
simulation environment** (replaces hardware with models).

```mermaid
flowchart TB
  subgraph HOST["Host (PC) Simulation Environment"]
    subgraph WC_PROC["WC process"]
      WC_APP["WC firmware<br/>CCU + PSU tasks<br/>(FreeRTOS POSIX)"]
      HAL_WC["HAL host backend<br/>(file flash, virt GPIO/UART/ADC)"]
    end
    subgraph PC_PROC["PC process"]
      PC_APP["PC firmware<br/>(FreeRTOS POSIX)"]
      HAL_PC["HAL host backend"]
    end
    subgraph VC_PROCS["VC processes (N)"]
      VC_APP["VC firmware<br/>(FreeRTOS POSIX)"]
      HAL_VC["HAL host backend"]
    end
    BUS["RS-485 Bus Simulator<br/>(shared bus daemon: addressing,<br/>delays, collisions, error injection)"]
    WEBUI["Web UI<br/>(browser)"]
    HTTP["WC HTTP server<br/>(host sockets)"]
    SIMCORE["Simulation Core<br/>virtual time · scheduler ·<br/>plant/hydraulic/sensor models ·<br/>fault injection"]
  end
  WC_APP <-->|comm_lib| HAL_WC <--> BUS
  PC_APP <-->|comm_lib| HAL_PC <--> BUS
  VC_APP <-->|comm_lib| HAL_VC <--> BUS
  SIMCORE <--> HAL_WC & HAL_PC & HAL_VC
  WEBUI <--> HTTP <--> WC_APP
```

### 4.1 Key Architectural Decision — Multi-Process, Shared Portable Core

Each controller runs as a **separate OS process** executing its own FreeRTOS application (FreeRTOS
Kernel POSIX/simulator port). This decision:

- Mirrors real hardware isolation (kill a process == power loss; drop bus packets == comm fault).
- Keeps each firmware binary a faithful copy of the target firmware.
- Enables clean fault injection at process and I/O boundaries.
- Reuses the target's per-controller build with only the HAL backend swapped.

```mermaid
flowchart LR
  subgraph PortableCore["Portable Core (compiled for BOTH host & target)"]
    A["Protocols / Algorithms<br/>(C, comm_lib)"] 
    B["FreeRTOS tasks & state machines"]
    C["Data model / config / logs"]
  end
  HAL_IF["HAL Interface (C ABI)"]
  HAL_T["HAL target<br/>STM32 LL / Pico SDK"]
  HAL_H["HAL host<br/>files · sockets · virt I/O"]
  PortableCore --> HAL_IF
  HAL_IF --> HAL_T
  HAL_IF --> HAL_H
```

---

## 5. Component Design

### 5.1 `WC` — Irrigation Controller

Two sub-modules modeled as tasks within one `WC` FreeRTOS application (or two processes joined by a
virtual UART, preserving the CCU↔PSU UART boundary):

| Sub-module | Modeled hardware | Notes |
| --- | --- | --- |
| `CCU` | Pico 2 W, RS-485 driver (UART1 + DE), OLED (SPI PIO), keyboard + buzzer + debug LEDs (I2C PCF8575), `SENS` (I2C), W25Q16 + SD (SPI0), WiFi (LwIP→host sockets), UART0→PSU | Web server, master of RS-485 bus |
| `PSU` | STM32G030K6, `PWR1`/`PWR2` MOSFET + current/voltage ADC, `PWR CCU`, ACC battery, `tACC` 1-Wire DS18B20, `Measure` ADC points, `LED` RDY/ACC (PWM), UART1→CCU | Power switching & telemetry |

`WC` responsibilities in the model:

- System init, self-diagnostic, WiFi attach, time sync, OLED status + QR/link display.
- RS-485 **master**: polling/discovery of `PC` and all `VC`.
- Power control of `PWR1`/`PWR2`; battery monitoring and indication codes.
- Watering orchestration: schedule- or moisture-triggered; issue pump/valve commands to `PC`/`VC`;
  track delivered volume via `PC` flow counter.
- Web server: serve Web UI, JSON REST/WS API for status, control, diagnostics, config, history.
- Data storage (`wc.md` §3): network config, `VC` config (per serial: calib, valve resource, limits),
  watering log, debug log, active faults, ring sensor history (>3 months), controller settings.
- Indication logic (LED RDY/ACC states) forwarded to `PSU`.

### 5.2 `PC` — Pump Controller

Modeled hardware (`pc.md` §1–2):

- Hydraulics: input filter → flow sensor `SINK` (hall pulses) → OWVALVE1/2 → PUMP1/PUMP2 → common
  `WATER` main → VALVE1..4 (normally closed) → LINE1..4; pressure sensors PRESS1/2 (redundant).
- Sensing: current `Imot`, voltage `Umot`, atmosphere `SENS` (I2C), `PRESS` (I2C), `SINK` (GPIO
  counter), `LEVEL` (ultrasonic), `WET` leak sensor, `Uref`/`Ugnd` ADC diagnostics.
- Storage: 1 Mbit FRAM (file-backed).

`PC` responsibilities/algortihms in the model:

- Pressure regulation via pump PWM; valve control with pressure feedback.
- Leak/clog detection from pressure-vs-pump-state divergence.
- Pump redundancy: per-pump flow/pressure monitoring, runtime balancing, switch to reserve on fail,
  full-failure flag; runtime & activation counters in FRAM.
- Blow-out and load operations (sequential valve open + pump, pressure/flow telemetry).
- Modes `TEST`/`AUTO`/`SLAVE` with RS-485 mode switching; power-on → `AUTO`.
- ADC self-diagnosis via `Uref`/`Ugnd` tolerances.
- Indication matrix (LED1 red / LED2 green) with 6 flash patterns and 8 states.

### 5.3 `VC` — Valve (Flower) Controller

Modeled hardware (`vc.md`):

- STM32G030F6; smart valve switch (MOSFET, voltage sense), `Umot` (12V divider), `SENS` illuminance
  (analog), `WET` soil moisture (analog), `TEMP` 1-Wire DS18B20, LED (PWM), RS-485.
- Serial number & RS-485 address stored in flash.

`VC` responsibilities in the model:

- Execute valve open/close commands; report sensor telemetry & diagnostics.
- Self-diagnostic table (9 checks with polling/test frequencies) including solenoid short/open,
  soil-moisture sensor short/parasitic, illuminance/temperature failures, voltage thresholds.
- 6-state LED indication via PWM.

---

## 6. Communication Design

### 6.1 Unified Communication Library (`comm_lib`)

A single C library implements the RS-485/UART protocol and is reused by `WC`↔`PC`, `WC`↔`VC`, and
`WC`↔`PSU` (identical protocol per `wc.md` §5.1). Layers:

```mermaid
flowchart TB
  APP["Application messages<br/>(discovery, diagnostics, control,<br/>config, telemetry, OTA)"]
  TRANS["Transport: request/response,<br/>broadcast, retries, timeouts,<br/>sequence numbers"]
  LINK["Link: framing, addressing,<br/>CRC, ACK/NAK, collision detection"]
  PHY["Physical: UART + DE control,<br/>baud, byte timing"]
  APP --> TRANS --> LINK --> PHY
```

| Layer | Responsibilities |
| --- | --- |
| Physical | UART TX/RX, DE (driver-enable) timing, baud rate, byte-level timing |
| Link | Frame (SOF, dst addr, src addr, type, len, payload, CRC, EOF), addressing, CRC check, ACK/NAK, bus idle/arbitration |
| Transport | Request/response correlation, retries with backoff, timeouts, broadcasts, sequence numbers |
| Application | Typed messages: discovery/init, self-test commands, sensor telemetry, valve/pump control, mode switch, config read/write, OTA |

### 6.2 RS-485 Bus Simulator

A shared bus daemon (or in-process shared memory bus) models the physical medium:

- Master-slave polling discipline (`WC` is master; `PC` supports autonomous `AUTO` with optional
  diagnostic computer on the bus).
- Address space: `PC` + up to 32 `VC`.
- Modeled effects: propagation delay, bit/byte timing, bus turnaround, collisions, garbled frames,
  CRC errors, device absence, timeout, duplicated/dropped frames.
- Deterministic pseudo-random fault injection with reproducible seeds.

---

## 7. Hardware Abstraction Layer (HAL)

A single HAL interface (C ABI) abstracts all hardware; two backends implement it.

| Interface | Host backend | Target backend |
| --- | --- | --- |
| GPIO | in-memory pins, scriptable | STM32 LL / Pico SDK |
| UART / USART | localhost socket or pipe to bus daemon | UART + DMA |
| I2C | virtual devices (PCF8575, DS18B20, sensors, FRAM) | I2C peripheral |
| SPI | virtual W25Q16, SD (file-backed), OLED | SPI peripheral |
| ADC | virtual ADC with noise/injection | ADC + calibration |
| PWM / Timer | virtual timers, pulse counters (`SINK`) | TIM PWM/input-capture |
| 1-Wire | virtual DS18B20 network | bit-bang / UART |
| RTC | virtual clock (synchronized to sim time) | RTC/LSE |
| Flash (NOR/SD/FRAM) | file-backed with wear model | SPI NOR / SD / FRAM drivers |
| WiFi / sockets | real host sockets (HTTP server) | LwIP |

The HAL interface is the **contract** that must be identical for host and target so the portable
core compiles unchanged (see `architecture_verification.yaml` `hal_spec.md`).

---

## 8. Simulation Environment

### 8.1 Simulation Core

- **Virtual time**: monotonic, runnable in real-time or accelerated (e.g., 1 day in seconds).
- **Scheduler**: drives FreeRTOS tick interrupts and peripheral event timers.
- **Event bus**: distributes I/O events among processes.
- **Scenario runner**: scripts startup, configuration, schedules, and fault sequences.

### 8.2 Plant & Hydraulic Models

| Model | State | Drivers |
| --- | --- | --- |
| Soil moisture | volumetric water content | watering (flow in), evapotranspiration (temp/light) |
| Plant/flower | per-flower identity, group | tied to `VC`/pyramid leaf |
| Water tank | level/volume | inflow (refill), outflow (flow meter) |
| Pump | on/off, flow, pressure, runtime, wear | PWM, electrical power |
| Pressure | common main + lines | pump state, valve states, leak/clog faults |
| Flow | integrated volume | pump + valve + pipe geometry |
| Battery | SoC | charge/discharge, external power |
| Environment | temp, illuminance | day/night cycle, configurable |

### 8.3 Fault / Error Injection

An injection framework applies faults to any HAL boundary or model:

- Hardware: ADC failure (`Uref`/`Ugnd` drift), sensor short/open/parasitic, solenoid short/open,
  pump failure, valve mechanical failure, FRAM/flash corruption, power loss, battery discharge.
- Hydraulic: pipe leak, clog, empty tank, filter removal.
- Communication: frame loss/corruption, collision, no-ACK, bus contention, WiFi loss.

Each injection is scriptable, seeded, and recorded for reproducibility.

---

## 9. Data & Storage Simulation

File-backed storage implements the three storage media and the event/registration libraries:

| Media | Model | File mapping | Notes |
| --- | --- | --- | --- |
| SPI NOR (W25Q16) | 2 MB, sectors | one file | `WC` config, logs |
| SD Flash (16 GB) | block device | one file / directory | ring sensor history, debug logs |
| FRAM (1 Mbit) | byte-addressable | one file | `PC` config, statistics, fault journal |

Libraries to develop in C:

- **Event log library** — append-only ring log with timestamp, level, source; powers watering log,
  debug log, fault journal, chronology log.
- **Data registration library** — time-series ring buffer for sensor values (source: all `PC`/`VC`
  + `WC`), > 3 months retention, oldest-first eviction.
- **Wear/endurance model** — optional tracking of write/erase cycles (esp. NOR flash) for testing.

---

## 10. Web UI

- Served by the `WC` HTTP server (host sockets stand-in for LwIP; simple HTTP, no password).
- Sections per `webui.md`: **Dashboard, Control, Diagnostics, Configuration, History**.
- Screens follow `ui_draft.md`: main dashboard (status card, debug panel, log list) and watering
  configuration (mode selector, schedule, lane cards).
- Real-time updates via WebSocket/SSE; responsive desktop/mobile; component-based frontend
  (React/Vue/Svelte per `ui_draft.md` §Implementation).
- JSON state model as specified in `ui_draft.md` §Data Model.

---

## 11. Self-Test & Diagnostics

Model the 3-stage maximum self-test (`system.md` §5), plus minimal (WC only) and medium (all
controllers) scenarios, with results on Web UI and fault flag on OLED:

| Stage | Checks |
| --- | --- |
| Electronics & power | `WC`, PSU, battery, `PC`, all `VC`; WiFi presence |
| Electronics & sensors | tolerances/validity of all sensors across `WC`/`PC`/`VC` |
| Communication | load test of WC↔PC↔VC channels |
| Hydraulics | Pyramid: sequential pumps → flow → control-flower moisture; Trunk: pressure build → sequential `VC` valves → pressure drop |

Produce a **failure-mode matrix** (severity of each component failure vs. core function) as a
verifiable artifact (`failure_mode_matrix.md`).

---

## 12. Test Strategy

| Level | Scope | Automation |
| --- | --- | --- |
| Unit | `comm_lib` framing/CRC/retries, algorithms, state machines, log/registration libs | CTest |
| Integration | controller on simulated bus; discovery, telemetry, control, mode switch | CTest + sim |
| Scenario | startup, self-test (min/med/max), watering schedules, blow-out/load, Minimalist `AUTO` | sim runner |
| Fault injection | each entry in failure-mode matrix; comm faults; storage corruption | sim runner (seeded) |
| Soak | long-run (accelerated) multi-day history, ring eviction, wear | sim runner |

Metrics: coverage, deterministic replay, per-scenario pass/fail with logged diagnostics.

---

## 13. Repository & Build Structure

```
/
├── plan.md
├── input_documents/                # source requirements (read-only reference)
├── docs/                           # architecture artifacts (see §16)
├── CMakeLists.txt
├── shared/
│   ├── comm/                       # comm_lib (C): framing, transport, addressing, CRC
│   ├── proto/                      # message IDL + codegen (C)
│   ├── log/                        # event log library (C)
│   ├── data/                       # registration / ring-buffer library (C)
│   └── config/                     # config data model (C)
├── hal/
│   ├── include/                    # HAL interface headers
│   ├── host/                       # simulated HAL backend
│   └── mcu/                        # target HAL (STM32 LL / Pico SDK)
├── controllers/
│   ├── wc/                         # CCU + PSU firmware
│   ├── pc/
│   └── vc/
├── sim/
│   ├── core/                       # virtual time, scheduler, event bus, scenario runner
│   ├── bus/                        # RS-485 bus model
│   ├── sensors/                    # virtual sensor models
│   ├── plant/                      # plant/hydraulic/environment models
│   └── fault/                      # fault/error injection
├── webui/                          # frontend + WC embedded server integration
├── tests/                          # unit / integration / scenario / fault
└── tools/                          # codegen, scenario DSL, seed replay
```

**Build**: CMake. C (gnu11) for portable core & `comm_lib`; C++ (c++17) for sim harness/tests/Web
UI backend. FreeRTOS-Kernel added as a submodule with the POSIX port for host builds.

---

## 14. CI/CD

- Build matrix: host (Linux/macOS) simulation + target cross-compile (ARM GCC) for `WC`/`PC`/`VC`.
- CTest for unit/integration; scenario suites run in CI with fixed seeds.
- Static analysis & sanitizers (ASan/UBSan) on host builds; coverage reports.
- Artifacts: per-controller firmware images + host simulation binary + test reports.

---

## 15. Documentation Deliverables

Aligned with `architecture_verification.yaml` (under `docs/02_architecture/`):

`domain_model.md`, `system_decomposition.md` (diagram), `deployment_model.md` (diagram),
`icd.md` (diagram + table, **blocking contract**), `protocol_spec.md` (diagram + table,
**blocking contract**), `embedded_architecture.md` (diagram), `hal_spec.md`,
`data_architecture.md` (diagram), `fault_tolerance_architecture.md`, `failure_mode_matrix.md`
(table), `security_architecture.md`, `threat_model.md` (diagram), `simulation_architecture.md`
(diagram), `test_strategy.md`, `ci_cd_plan.md`, `shared_code_architecture.md`,
`repository_architecture.md`, `architecture_decisions.md`.

---

## 16. Roadmap & Phases

| Phase | Deliverable | Exit criteria |
| --- | --- | --- |
| P0 Foundations | repo, CMake, FreeRTOS POSIX port, HAL interface, `comm_lib`, virtual time + bus | two processes exchange framed frames |
| P1 Controllers | `WC`/`PC`/`VC` firmware cores with host HAL; discovery + telemetry | WC discovers PC + N VC on bus |
| P2 Hydraulics & plants | pump/valve/pressure/flow models, plant/soil/tank/env models | pyramid & trunk watering simulate volumes |
| P3 Watering logic | schedules, moisture-triggered watering, pump redundancy, blow-out/load, PC modes | full Default & Minimalist scenarios pass |
| P4 Self-test | 3-stage self-test + failure matrix + logs/statistics | min/med/max self-test scenarios pass |
| P5 Web UI | HTTP server + frontend, real-time updates | user performs all functions from browser |
| P6 Testing | unit/integration/scenario/fault/soak suites + CI | coverage & deterministic replay targets met |
| P7 Docs | `docs/02_architecture/*` artifacts per verification file | all `blocking_contract` artifacts resolved |
| P8 Porting | cross-compile `WC`/`PC`/`VC` to target HAL | same core compiles for STM32/Pico |

---

## 17. Risks & Mitigations

| Risk | Mitigation |
| --- | --- |
| Host/target divergence | single HAL contract; CI compiles both backends for every change |
| Simulation determinism | seeded PRNG, fixed virtual time, replayable scenario logs |
| FreeRTOS POSIX port fidelity | use official FreeRTOS-Kernel simulator port; keep task design portable |
| Hydraulic model fidelity | keep models simplified & tunable; validate against expected volumes/pressures |
| Scope creep (Web UI) | reuse `ui_draft.md` screens; start with JSON API + thin frontend |
