# Architecture

This document is the **as-built architecture reference** for the irrigation
system. It supplements [`plans/irrigation-system-plan.md`](../plans/irrigation-system-plan.md)
and describes the system top-down: what it is, how the code is layered, what each
controller does, how the controllers communicate over RS-485, how data is
stored, and how the simulator models the world. It is written so a developer new
to the project can find their bearings, then drill into the canonical references.

Companion documents (authoritative for details this document only summarizes):

- [`docs/MODULES.md`](MODULES.md) — per-module public API reference.
- [`docs/STORAGE.md`](STORAGE.md) — authoritative on-media byte layouts.
- [`docs/API.md`](API.md) — HTTP/JSON/SSE route contract.
- [`docs/FILE-INDEX.md`](FILE-INDEX.md) — file/folder navigation.
- [`docs/SYSTEM-DESIGN.md`](SYSTEM-DESIGN.md) — internals: shared-source composition, persistence service guarantees, diagnostics, operations, extending.
- [`docs/BUILD.md`](BUILD.md), [`README.md`](../README.md) — build commands.

> Where a statement here disagrees with a plan document, the code and this
> as-built reference win — several plan drafts were superseded during
> implementation.

This document is the top-down shape; its internals companion is
[`docs/SYSTEM-DESIGN.md`](SYSTEM-DESIGN.md), which owns the shared-source module
inventory and reuse matrix, per-service persistence guarantees, diagnostics,
operational aspects and the extension procedure.

## 1. System overview

The system is an **irrigation controller**. One **WC** (water cabinet) box holds
a **CCU** (central control unit, a Raspberry Pi Pico 2 W) and a **PSU** (power
supply unit). The CCU is the bus **master** that talks over one half-duplex
**RS-485** bus to a **PC** (pump controller — drives the pump and four manifold
outlets) and up to 32 **VCs** (valve controllers — one valve each). The CCU
schedules watering; the PC and VC do the physical work while independently
enforcing their own safety limits.

The four firmware roles are summarized in §4 (hardware and deployment) and
described in detail in §8 (software). Everything else follows from one idea:
**the same `step()` code runs on both host and target**, so the simulator
exercises real controller logic rather than a mock (§9, §13).

## 2. Layering and dependency direction

Code is layered so the portable core never depends on an OS, a C++ runtime or a
vendor SDK. The dependency direction is strictly one-way:

```mermaid
flowchart TB
  CTRL["controllers: pc / vc / wc-ccu / wc-psu / wc-api<br/>(role logic)"]
  SIM["sim: engine + world + scenario + api<br/>(host-only)"]
  APPS["apps: sim_wc_server<br/>(host executables)"]
  SHARED["shared: comm + control + data + net<br/>(portable C11)"]
  HAL["hal: byte_link / uart_driver / clock / media seams"]
  FW["firmware: STM32G0 + RP2350 ELFs"]

  CTRL --> SHARED
  SIM --> SHARED
  SIM --> CTRL
  APPS --> CTRL
  APPS --> SIM
  SHARED --> HAL
  CTRL --> FW
```

- **`shared/`** — the portable C11 core, library `irr_shared_c`, four
  sub-libraries:
  - `comm` — transport, codec, link, node/master runtime, discovery, bus service.
  - `control` — time, units, event, command, scheduler, moisture, maintenance,
    calibration, quality, zone/operation identity, local UI.
  - `data` — media, record, config_store, history, query, persist, update,
    operation_store, clock_store.
  - `net` — the bounded HTTP/1.1 + SSE server core (route contract in
    [`docs/API.md`](API.md)).
- **`hal/`** — the seams the portable core calls: `byte_link.h` (UART/RS-485 vs
  virtual-bus transport), `uart_driver.h` (UART/DE driver), `hal.h` (clock).
  Concrete implementations live in `hal/host` (POSIX socket, file-backed media)
  and `hal/mcu` (STM32G0 LL UART, Pico SDK UART, FreeRTOS static memory).
- **`controllers/`** — role application logic. PC/VC are C11; WC CCU/PSU are
  C++17 classes with `extern "C"` bridges; the WC API is C11.
- **`sim/`** — host-only C++17 simulator. Library `irr_host` (the deterministic
  engine), `irr_sim` (world model + YAML scenario runner) and `irr_sim_api`
  (routes + bridge).
- **`apps/`** — the merged `sim_wc_server` host process; `irr_host_net` is its
  POSIX TCP adapter (`hal/host/socket.c`).

The per-module inventory and the "who links what" reuse matrix are in
[`docs/SYSTEM-DESIGN.md`](SYSTEM-DESIGN.md) §1.

The C↔C++ boundary is explicit: C++ targets compile with
`-fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit`, and the
bridge is an `extern "C"` wrapper around a single static C++ instance (see
`check_run_c_api.{h,cpp}` and `ccu_runtime.h`).

## 3. Language split (fixed requirement)

| Component | Language | Rationale |
| --- | --- | --- |
| PC application logic | C11 | no C++ runtime on the small PC target |
| VC application logic | C11 | same |
| WC CCU application logic | C++17 classes | coordinator/supervisor state machines |
| WC PSU application logic | C++17 classes | rail sequencing + battery policy |
| Shared portable core | C11 | used by every role and the simulator |
| Simulator (host only) | C++17 | yaml-cpp, world model, host tooling |

The split is a fixed decision, not an implementation convenience: WC-specific
orchestration is expressed as C++ classes, everything shared across roles (wire
framing, storage, control primitives) stays C11. The language boundary is
described in §2.

## 4. The four MCU roles

| Role | MCU | Flash app | SRAM | Responsibility | Build |
| --- | --- | --- | --- | --- | --- |
| WC CCU | RP2350 (Pico 2 W) | 4 MiB XIP | 512 KiB | coordination, WiFi/lwIP, history, HTTP | `wc_ccu` |
| WC PSU | STM32G030K6 | 14 KiB | 8 KiB | rail sequencing, battery policy | `wc_psu` |
| PC | STM32G030K8 | 46 KiB | 8 KiB | pump/valve arbiter, hydraulics protections | `pc` |
| VC | STM32G030F6 | 14 KiB | 8 KiB | valve lease, sensor diagnostics | `vc` |

Every target image is RAM/FLASH size-gated (`cmake/size_check.cmake`); each gate
report carries the hash of its image inputs, and `cmake/size_summary.cmake`
re-measures the current ELFs and rejects stale or missing reports. Budgets are
tracked in [`docs/resource-budgets.md`](resource-budgets.md) and
[`docs/memory-partitions.md`](memory-partitions.md).

The CCU links FreeRTOS (RP2350/SMP port), cyw43/lwIP and the Pico UART driver,
and runs a four-task set (bus master + HTTP + PSU link + storage). The other
three roles link FreeRTOS (CM0 port) with the application core called from a
single task. Task detail is in §9; the placeholder status of the not-yet-wired
CCU tasks is in §15 (R1).

### 4.1 Deployment topology

```mermaid
flowchart TB
  WC["WC"]
  subgraph WCbox["WC enclosure"]
    CCU["CCU: RP2350 / Pico 2 W"]
    PSU["PSU: STM32G030K6"]
    CCU <-->|"CCU-PSU link"| PSU
  end
  PC["PC: STM32G030K8<br/>pump + 4 outlets"]
  VCs["VCs: STM32G030F6<br/>up to 32, one valve each"]
  TANK["Tank"]
  PUMP["Main / reserve pump"]
  WC --> WCbox
  CCU <-->|"RS-485 bus"| PC
  CCU <-->|"RS-485 bus"| VCs
  PSU -->|"12V / 5V / 3V3 rails"| PC
  PSU -->|"rails"| VCs
  PC --> PUMP
  PC -->|"4 manifold outlets"| VCs
  PUMP --> TANK
```

### 4.2 End-to-end discovery and watering sequence

This sequence shows the bus conversations that realize one watering delivery; the
wire format is specified in §10 and the processing pipeline in §11.

```mermaid
sequenceDiagram
  participant WC as WC CCU (master)
  participant Bus as RS-485 bus
  participant PC as PC (node)
  participant VC as VC (node)
  WC->>Bus: HELLO (broadcast)
  Bus->>PC: HELLO
  Bus->>VC: HELLO
  PC-->>WC: HELLO_ACK (serial, role=PC)
  VC-->>WC: HELLO_ACK (serial, role=VC)
  WC->>VC: OPEN (lease)
  VC-->>WC: STATUS_ACK (open)
  WC->>PC: PC_START (op id, volume, permit)
  PC-->>WC: PC_STATUS_ACK (state, dose)
  WC->>PC: PC_STOP (op id)
  PC-->>WC: PC_STATUS_ACK (STOPPED, verified)
  WC->>VC: CLOSE
  VC-->>WC: STATUS_ACK (closed)
```

The delivery state machine, lease/permit margins and the durable operation
identity are described in §8.4 below.

## 5. Time model

Two clocks are never conflated (`shared/control/time.h`):

- **Monotonic microseconds** (`irr_time_us`) — virtual monotonic time for
  leases, deadlines, event ordering and actuator safety. Never jumps, never
  derived from wall-clock.
- **Calendar time** (`irr_calendar_t`) — UTC wall-clock with a `valid` flag and
  a local offset. Drives schedules only; it cannot extend an actuator lease.

All saturating arithmetic clamps to `IRR_TIME_NEVER` so a computed deadline can
never wrap negative. The deterministic engine (`sim/core/engine.h`) advances
virtual time only when an event is consumed; pause/pacing affect wall-clock only.

## 6. Determinism and at-most-once

- Events are totally ordered by `(time_us, priority, device_id, seq)` — equal
  timestamps resolve deterministically.
- The engine tags every scheduled event with a generation; a reset invalidates
  stale handles.
- Scheduling is at-most-once: a durable claim is persisted *before* starting a
  scheduled operation; an in-progress claim surviving reset is treated as
  uncertain/aborted, never redelivered.

## 7. Key invariants

- **Safe outputs on reset**: every controller powers up with outputs off; leases
  and faults are latched; a terminal STOP cannot be restarted except by an
  explicit reset (SYS-T-001).
- **No fabricated data**: unsupported checks, unknown measurements, missing
  history and unavailable battery/tank estimates are reported as unknown/degraded,
  never as fabricated values (SYS-T-007).
- **Bounded everything**: no heap in the portable core; all buffers are fixed-size
  and overflow is flagged, not corrupted (SYS-T-013).
- **Storage is torn-safe**: the CRC of a committed record is the atomic commit
  point; a torn write leaves the previous generation valid (SYS-T-009).

## 8. Controllers in detail

### 8.1 PC — pump controller (`controllers/pc`, C11)

- **Target:** STM32G030K8 (46 KiB app flash / 8 KiB SRAM).
- **Core:** `irr_pc_t`, an explicit context with **no heap and no static mutable
  state**. Public entry points are `irr_pc_config_default`, `irr_pc_init`,
  `irr_pc_start`/`irr_pc_start_op`, `irr_pc_renew`/`irr_pc_renew_op`,
  `irr_pc_stop`/`irr_pc_stop_op`, `irr_pc_reset`, `irr_pc_step`,
  `irr_pc_measured_dose`.
- **State machine:** `OFF → IDLE → PRIMING → DELIVERING → COASTING → STOPPED`,
  plus a latched `FAULT` that reset cannot erase.
- **Protection lattice:** wet enclosure, pressure disagreement between the two
  pressure sensors, blockage (over-pressure), empty tank, leak/sustained flow,
  stuck-open / stuck-closed valve, invalid sensor, pump exhausted, isolation
  unavailable. A hazard latches (PC-T-004).
- **Dose metering:** counts cumulative flow pulses and credits `ul_per_pulse`
  each. A terminal stop preserves the latched dose and never double-counts across
  a pump change; the lifetime meter is never reset.
- **Fenced admission:** `irr_pc_start_op` carries a durable `operation_id`. A
  replayed START of the active operation is idempotent; a different active
  operation is rejected; a strictly newer operation re-arms only after a clean
  verified termination. Older/equal IDs stay fenced for the power session
  (PC-T-005).
- **Reserve pump:** tried at most once per operation, only on a *verified*
  failure signal — never inferred from a low-flow/pressure symptom.
- **Wire binding:** `controllers/pc/pc_node.c` maps decoded messages (`HELLO`,
  `PC_START`, `PC_STOP`, `PC_RENEW`, `PC_STATUS`, `TELEMETRY`) to the core via
  `irr_pc_node_apply`.
- **Firmware:** `controllers/pc/main.c` creates one **static** FreeRTOS task
  (`configSUPPORT_DYNAMIC_ALLOCATION = 0`), runs the self-checks, then every
  1 ms calls `irr_node_tick()` (drain bus RX) and `irr_pc_step()` (advance the
  core). The real UART driver arrives through the weak
  `irr_platform_uart_driver()` seam (returns `NULL` until hardware bring-up), so
  with no driver the task idles with all outputs de-energized.

### 8.2 VC — valve controller (`controllers/vc`, C11)

- **Target:** STM32G030F6 (14 KiB / 8 KiB) — the most constrained image.
- **Core:** `irr_vc_t`, owning exactly one valve and answering only its own bus
  address (VC-T-002). Entry points: `irr_vc_config_default`, `irr_vc_init`, `irr_vc_boot`,
  `irr_vc_reset`, `irr_vc_command`, `irr_vc_step`, plus the identity API
  (`irr_vc_identity_*`).
- **State machine:** `OFF → IDLE → OPENING → OPEN → CLOSING`, plus a latched
  `FAULT`.
- **Lease semantics:** an `OPEN` carries a lease; expiry de-energizes the valve.
  A stale or duplicate renewal cannot reactivate it — a fresh `OPEN` with a valid
  lease is required. Renewal is an *absolute* extension and expiry wins at the
  exact boundary (VC-T-001).
- **Diagnostics:** commanded position is reported separately from sensed
  (mechanical) position. A persistent mismatch is `STUCK`, an electrical failure
  is `COIL`, a missing required sensor is `SENSOR`. Unsupported checks are
  reported as unsupported, never as a fabricated PASS.
- **Identity:** `[address u32][boot_count u32]` committed through the two-slot
  config store at most once per boot (bounded flash writes).
- **Wire binding:** `controllers/vc/vc_node.c` maps `HELLO`, `OPEN`, `CLOSE`,
  `STATUS`, `TELEMETRY` via `irr_vc_node_apply`.
- **Firmware:** same one-static-task, 1 ms loop shape as the PC.

### 8.3 WC PSU — power supply unit (`controllers/wc/psu`, C++17)

- **Target:** STM32G030K6 (14 KiB / 8 KiB).
- **Core:** `irr::psu::PsuController`, a static-state C++ class. `reset()` /
  `step()` drive the rails `Rail12V`, `Rail5V`, `Rail3V3`, `Ccu`.
- **Bring-up:** two-step `Off → RailsUp → On`. `RailsUp` enables rails but not
  the CCU boot enable; `On` asserts it.
- **Protection:** local protection latch, a CCU-heartbeat grace period (`CcuLost`
  after `kCcuLossGraceUs`), mains/battery source policy, a shutdown that
  preserves the external PC rail, and update-preserving rails (WC-T-005).
- **Independence:** the PSU never depends on the network. It is a separate binary
  from the CCU, bridged by `psu_runtime.h` (`irr_psu_runtime_step`).
- **Firmware:** one static FreeRTOS task; ADC/rail drivers are stubbed until
  hardware bring-up.

### 8.4 WC CCU — central control unit (`controllers/wc/ccu`, C++17 + C bridge)

- **Target:** RP2350 / Pico 2 W (4 MiB XIP / 512 KiB SRAM), links FreeRTOS
  (RP2350/SMP port), cyw43/lwIP and the Pico UART driver.
- **Owner:** `irr::wc::CcuRuntime` binds the coordinating classes and exposes a
  single `step()` advanced on a periodic beat. All state is bounded and
  member-owned (no heap/exceptions/RTTI in the logic classes).
- The CCU-specific orchestration is a small set of C++ classes:
  - **`CommissioningCoordinator`** — the device inventory (`kMaxDevices = 40`:
    up to 32 VCs, 4 PCs, PSU), serial→destination binding
    (`kMaxDestinations = 36`), explicit commissioned identity (`bindZone`),
    serial replacement that preserves history but never live authority, and
    per-device arm/disarm + revision (WC-T-007).
  - **`DeviceSupervisor`** — per-link supervision (`noteLink`, `markAckPending`,
    `setLease`, `reachable`, `leaseHolds`, `hasPendingAck`) and a conservative
    `permitAllowed` bound (the confirmed VC lease must exceed the PC permit plus
    stop/clock-drift margins).
  - **`WateringCoordinator`** — a serialized delivery sequencer that drives the
    C actuator cores through **commands only** (`VcOpen`, `VcClose`, `VcRenew`,
    `PcStart`, `PcStop`, `PcRenew`). A bounded queue (`kMaxQueue = 4`), durable
    `operation_id`s and a durable operation store make admission at-most-once.
    Distinct operation-scoped STOP and safety-wide ABORT_ALL are explicit.
    Phase machine: `Idle → PrepareVc → AwaitVcAck → StartPc → Delivering →
    StopRequested → Isolating → Done` with an `Aborting → Aborted` side path
    (WC-T-008).
  - **`WateringLoop`** — ties schedule/moisture decisions to the coordinator.
    The plan is **per VC** (one destination per VC, plus one per VC-less line,
    up to 36 entries); each entry carries a `valve_index` for its owning PC's
    outlet, **decoupled from the destination index**. A delivery opens the VC
    valve plus its owning PC's line outlet. Each entry may be schedule- and/or
    moisture-driven; a due occurrence or dry-soil dose is claimed **only after**
    the delivery is enqueued (at-most-once), and `manualDeliver` issues a
    one-shot. Watering is **autonomous** — the loop runs from the controller tick
    (CCU `main.c` / sim tick), never from a web client.
  - **`BootIntegrityCoordinator` / `CheckRunCoordinator`** — dependency-ordered
    boot checks with degraded scopes and deadlines, and check runs with run IDs,
    BUSY, cancel + verify-stop, incomplete-on-reboot. Bridged to C via
    `check_run_c_api` (WC-T-009).
- **C bridge:** `ccu_runtime.h` exposes the single static runtime to C
  (`irr_ccu_runtime_tick`, `irr_ccu_runtime_add_device`, `..._note_link`,
  `..._boot_ready`, `..._configure_operation_store`, etc.).
- **Firmware tasks:** `controllers/wc/ccu/main.c` runs a **four-task set**: the
  **bus master** task is real (discovery → inventory → watering tick loop); the
  **HTTP**, **PSU** and **storage** tasks are compile-level placeholders that
  stay "not wired" and never advertise readiness until their hardware gates
  (WiFi credentials, PSU UART pins, flash/SD media) are confirmed.

**Ownership and collaboration.** The CCU classes are wired by direct C++
references, not messages, and share one inventory:

```mermaid
flowchart TB
  RT["CcuRuntime"]
  CC["CommissioningCoordinator<br/>owns DeviceRecord[40] + zone bindings"]
  SUP["DeviceSupervisor<br/>reference to the inventory"]
  WC["WateringCoordinator<br/>references inventory + supervisor"]
  LOOP["WateringLoop<br/>schedule / moisture decisions"]
  RT --> CC
  RT --> SUP
  RT --> WC
  RT --> LOOP
  SUP -->|"reads/writes link, lease, ack fields"| CC
  WC -->|"zone / serial lookup"| CC
  WC -->|"reachable / permitAllowed / leaseHolds"| SUP
  LOOP -->|"enqueue / step"| WC
```

- `CcuRuntime` constructs the chain in declaration order — `sup_(cc_)`,
  `wc_(cc_, sup_)`, `loop_(cc_, sup_, wc_)` — so every reference outlives its
  user.
- `DeviceSupervisor` is a stateless façade over the inventory: it holds only a
  `CommissioningCoordinator &` and mutates the runtime supervision fields of the
  matching `DeviceRecord` (`link_up`, `awaiting_ack`, `last_heard_us`,
  `lease_expiry_us`). It never owns records.
- `WateringCoordinator` resolves identity through the inventory
  (`zoneForDestination`, `find`) and gates every step on the supervisor
  (`reachable`, `permitAllowed`, `leaseHolds`).
- The C bridge (`irr_ccu_runtime_add_device`, `..._bind_destination`, `..._arm`,
  `..._note_link`) lets `main.c` and the bus master feed discovery and link
  state into the same objects.

The per-class API contract is listed in
[`docs/MODULES.md`](MODULES.md) (§WC coordinator); the authoritative method
documentation is the Doxygen in `controllers/wc/ccu/wc_coordinator.h`.

The delivery sequencer phase machine:

```mermaid
stateDiagram-v2
  [*] --> Idle
  Idle --> PrepareVc: enqueue (admitted)
  PrepareVc --> AwaitVcAck: VcOpen sent
  AwaitVcAck --> StartPc: vc_open_ack
  StartPc --> Delivering: PcStart sent
  Delivering --> StopRequested: dose complete
  StopRequested --> Isolating: PC stop ordered
  Isolating --> Done: VC closed, isolation confirmed
  Delivering --> Aborting: abort / fault
  StopRequested --> Aborting: abort / fault
  Isolating --> Aborted: isolation uncertain (inhibit)
  Aborting --> Aborted: PC stopped + VC closed
  Done --> Idle
  Aborted --> Idle: explicit reset/re-arm
```

`kPcTerminalTimeoutUs` and `kVcCloseTimeoutUs` bound the wait for terminal
evidence; on timeout (or a lost link) isolation proceeds and the outcome stays
uncertain, and the affected destination (and, for a shared hydraulic hazard, all
destinations on the same PC) is inhibited.

### 8.5 API layers (route handlers, not controllers)

- **`irr_wc_api`** (`controllers/wc/api`, C11) — the product `/api/v1` route
  handlers over the real primitives (status, devices, network, telemetry,
  control, config, watering, maintenance, check-runs, history, updates, SSE)
  (WC-T-011). It exposes an optional `irr_wc_world_source_t` seam so the simulator can
  project physical/observed state and forward pump/valve mutations.
- **`irr_sim_api`** (`sim/api`, C++17 host-only) — the simulator `/api/v1`
  routes (world ground truth, topology edits, fault injection, execution
  control, scenario runs) plus the sim↔WC bridge and the live `WateringLoop`
  runtime stepped from `irr_sim_api_tick`.

### 8.6 Role entry points and bindings

| Role | Init / step | Main / binding | Drives |
| --- | --- | --- | --- |
| PC | `irr_pc_init` / `irr_pc_step` | `controllers/pc/main.c` → `irr_node_tick` | FreeRTOS task or engine tick |
| VC | `irr_vc_init` / `irr_vc_step` | `controllers/vc/main.c` → `irr_node_tick` | FreeRTOS task or engine tick |
| PSU | `PsuController::reset/step` | `controllers/wc/psu/main.c` | FreeRTOS task |
| CCU | `CcuRuntime` tick | `controllers/wc/ccu/main.c` | four-task FreeRTOS set |

## 9. Runtime model: tasks and threads

| Environment | Concurrency | Shape |
| --- | --- | --- |
| PC / VC / PSU target | FreeRTOS (CM0 port), static allocation only | one app task, 1 ms beat |
| CCU target | FreeRTOS (RP2350/SMP port) + lwIP/cyw43 | four tasks: bus master (real) + HTTP/PSU/storage (placeholders) |
| Host server | single-threaded POSIX | `select()` loop, 10 ms tick, handles HTTP + sim on one thread |
| Host scenario | single-threaded deterministic | event engine consumes events in total order |

The central idea is that **the same `step()` code runs on both host and target.**
A controller initializes state, consumes timestamped inputs, steps once, and
publishes outputs plus a next deadline. The only difference between host and
target is *what drives the step*:

- **Target** — a FreeRTOS task calls the identical shared C function / WC class
  every 1 ms. STM32G0 roles use static allocation only
  (`configSUPPORT_DYNAMIC_ALLOCATION=0`); the static TCB/stacks live in
  `hal/mcu/freertos/static_memory.c`.
- **Host deterministic** — `sim/core/engine.{h,c}` owns a virtual monotonic
  clock and a bounded, totally-ordered event queue (64 events, 256-entry trace).
  Virtual time advances only when an event is consumed.

Because both paths call the same core, a scenario that passes on the host
exercises the same control logic as the target; what differs is the surrounding
I/O and task scheduling (tracked in [`audit.md`](../audit.md)).

## 10. RS-485 wire protocol

The protocol is layered: physical → link frame → message codec.

### 10.1 Physical layer

- Half-duplex RS-485, single master (the CCU), many slaves. Only the master
  initiates; alarms are retrieved by polling.
- Default **115200 baud 8N1** (configurable).
- **DE turnaround** is a hardware requirement: the driver-enable pin is released
  on UART transmission-complete, not merely on DMA-buffer completion (COM-T-004).
- Addressing: master `0x00`, broadcast `0xFF`, downstream nodes `1..33` (1 PC +
  up to 32 VCs).

> **Plan vs as-built.** The original plan §6 proposed a `0x7E`-delimited,
> `0x7D`-escaped frame with a CRC-16 trailer and a 143-byte body. The as-built
> implementation instead uses **idle-gap framing with a CRC-24 link header and a
> version-2 codec**. When in doubt, trust `link.h` and `codec.h`, not the plan.

### 10.2 Link frame (COM-T-005)

`shared/comm/link.h` (little-endian except the CRC, which is big-endian):

```
[0]     dst   u8    destination address (0x00 master, 0xFF broadcast)
[1]     src   u8    source address
[2..3]  session u16 (LE)  link session
[4..5]  seq     u16 (LE)  sequence within the session
[6..N]  payload        a packed irr_msg_t (the codec frame)
[N+1..] CRC-24 over [0..N], 3 bytes big-endian
```

`IRR_LINK_FRAME_MAX = 6 (header) + 32 (codec) + 3 (CRC) = 41` bytes.

### 10.3 Message codec (COM-T-006)

`shared/comm/codec.h`, version `IRR_CODEC_VERSION = 2`:

```
[0]     version u8
[1]     type    u8
[2..N]  payload (type-specific, fixed size)
[N+1..] CRC-24 over [0..N], 3 bytes big-endian
```

Decode is strict: it rejects unknown version/type, short/trailing bytes, CRC
mismatch and over-budget buffers. The payload CRC is the same CRC-24/OpenPGP
polynomial (`0x21CF02`) used by the link layer; the codec CRC protects the
message, the link CRC protects the addressing/session/sequence header.

### 10.4 Message catalog (`shared/comm/message.h`)

| Type | Direction | Payload |
| --- | --- | --- |
| `PING` | master→node | `seq u32` |
| `TELEMETRY` | either | `device_id u32`, `value i32`, `scale i32`, `timestamp_us i64`, `quality u8` |
| `HELLO` | master→broadcast | none |
| `HELLO_ACK` | node→master | `serial u32`, `role u8` (VC/PC) |
| `OPEN` | master→VC | none (lease is applied by the binding) |
| `CLOSE` | master→VC | none |
| `STATUS` | master→VC | none |
| `STATUS_ACK` | VC→master | `open bool` |
| `PC_START` | master→PC | `operation_id u64`, `valve_index u8`, `volume_ul u64`, `timeout_ms u32`, `permit_ms u32` |
| `PC_STOP` | master→PC | `operation_id u64` |
| `PC_RENEW` | master→PC | `operation_id u64`, `renewal_seq u32`, `permit_ms u32` |
| `PC_STATUS` | master→PC | none |
| `PC_STATUS_ACK` | PC→master | `operation_id u64`, `state u8`, `fault u8`, `dose_complete u8`, `dose_ul u64`, `dose_validity u8` |
| `SET_ADDRESS` / `SET_ADDRESS_ACK` | master↔node | `address u8` |

The PC v2 messages carry a durable `operation_id`, **relative** timeouts and a
`renewal_seq`, so a replayed START cannot reset metering and a retransmitted
RENEW cannot extend a permit twice. The node derives absolute deadlines from its
receipt instant.

### 10.5 Sessions, retries and safety (COM-T-005)

- A new session starts after a reset; old-session traffic is rejected.
- Retries reuse the same `session`/`seq` token; duplicate responses are cached
  and suppressed (one effect).
- ACK means *acceptance*, not *completion*. Terminal commands fence the link.
- Lease renewal is idempotent: a duplicate `lease_id` is a no-op.

## 11. RS-485 command processing

The command pipeline is identical on firmware and in the simulator; only the
byte transport differs (a real UART + DE pin on target, a virtual bus in the
sim). It is implemented in `shared/comm/node_runtime.{h,c}` and
`master_runtime.{h,c}`.

### 11.1 Node (slave) side — PC and VC

```mermaid
flowchart TB
  RX["UART RX<br/>(ISR ring)"] --> P["stream_parser<br/>(idle-gap framing)"]
  P --> L["link frame unpack<br/>(dst/src/session/seq + CRC24)"]
  L --> A["address filter<br/>irr_link_frame_is_for"]
  A --> C["codec unpack<br/>irr_msg_unpack (v2)"]
  C --> AP["apply callback<br/>vc_node / pc_node"]
  AP --> CORE["core step<br/>irr_vc_step / irr_pc_step"]
  CORE --> ENC["codec + link pack"]
  ENC --> TX["TX when wire idle"]
```

`irr_node_tick()` does, per beat:

1. Drain RX: `while (link->rx_available())` read a byte and feed the
   `stream_parser`.
2. When the parser emits a complete frame, `dispatch()`:
   - drop frames not addressed to this node (`irr_link_frame_is_for`);
   - unpack the payload (`irr_msg_unpack`), counting `rx_errors` on failure;
   - handle `SET_ADDRESS` generically (rebind the address, answer
     `SET_ADDRESS_ACK`);
   - otherwise call the `apply` callback (the role binding), which mutates the
     core and optionally fills a response message.
3. If the callback returned a response, `send_response()` packs it onto the
   **request's session/sequence** and queues it.
4. When the wire is idle, transmit the queued response.

Key property: **responses echo the request's `session`/`seq`**, which is how the
master correlates a reply to the exact transaction it sent.

### 11.2 Master side — CCU

`irr_master_t` mirrors this: `irr_master_send()` / `irr_master_send_msg()`
encode and queue a command frame with the master's session/sequence, and
`irr_master_receive*()` drain RX through a stream parser and decode responses.
Retries reuse the same `session`/`seq` token (`irr_master_send_msg_token_exact`),
so a retransmission is byte-identical at the link header and the node can
deduplicate it.

### 11.3 Framing and resynchronization

`shared/comm/stream_parser.{h,c}` is an incremental byte-stream framer. Link
frames carry **no length field**, so the inter-frame **idle gap is the
delimiter**: the parser accumulates bytes; when the wire has been idle for
`idle_limit` consecutive ticks (`IRR_NODE_IDLE_GAP = 1`), the buffered bytes are
finalized into a link frame (unpack + CRC) and emitted, or reported as an error
and discarded (resync). A byte arriving after the gap starts a fresh frame.

### 11.4 The master transaction service

`shared/comm/bus_service.{h,c}` adds a bounded master-side transaction layer on
top of the runtime: **one outstanding unicast transaction** with priority
classes (`SAFETY < CONTROL < POLL`, lower preempts), bounded waits and pre-send
retries, post-transmit turnaround, and exact
destination/source/session/sequence/type correlation. SAFETY requests preempt
lower-class work (a cancellation notifier is mandatory so work is never silently
lost); a full queue is reported, never dropped. A partial transmit is terminal
(`SEND_UNCERTAIN`) — only failures that provably accepted zero bytes may be
retried.

### 11.5 The link supervisor

`shared/comm/link.{h,c}` is the per-link state machine used on the node side:
sessions (bumped on reset/rekey), bounded retries, a bounded response cache
(dedup), a **terminal-command fence** (a STOP fences further traffic until it
resolves), and idempotent lease renewal. `irr_link_accept` classifies a response
as ACCEPTED, STALE (old session) or DUPLICATE (already seen — one effect, no
re-delivery).

### 11.6 Discovery

The CCU broadcasts `HELLO`; each node answers `HELLO_ACK` with its serial and
role (`irr_dev_role_t`). The CCU feeds the collected serials to
`irr_discovery_assign` (`shared/comm/discovery.{h,c}`), which uses a bit-serial
trie search (the 1-Wire ROM-search scheme) to assign unique, deterministic bus
addresses; duplicate serials and over-capacity are reported as bounded faults,
never ambiguous bindings. Discovery only learns the inventory — arming for
actuation is a separate explicit commissioning action.

## 12. Data and configuration storage

The persistence stack is layered — `media` at the bottom, encoding and commit
primitives next, high-level services on top:

```mermaid
flowchart TB
  H["history / query / persist / update<br/>(high-level services)"]
  C["config_store / config_service / layout_manifest<br/>media_region / revision / append_log / operation_store / clock_store"]
  R["record (magic 'IRRD' / version / len / CRC24)"]
  M["media (NOR / FRAM / SD / MCU flash + fault injection)"]
  H --> C --> R --> M
```

- **`media`** — four physical media kinds (NOR / FRAM / SD / MCU flash) plus
  fault injection (FLS-T-001).
- **`record`** — explicit magic/version/length/CRC-24 encoding (FLS-T-002).
- **Commit and service layer** — `config_store`, `config_service`,
  `layout_manifest`, `media_region`, `revision`, `append_log`, `operation_store`,
  `clock_store` (FLS-T-009, FLS-T-010).
- **High-level services** — `history`, `query`, `persist`, `update`
  (FLS-T-008, FLS-T-011).

Per-service guarantees and recovery semantics are in
[`docs/SYSTEM-DESIGN.md`](SYSTEM-DESIGN.md) §2; authoritative on-media byte
layouts and constants are in [`docs/STORAGE.md`](STORAGE.md). The governing
invariant is in §7: the CRC of a committed record is the atomic commit point, so
a torn write leaves the previous generation valid.

## 13. Simulation architecture

The simulator runs the **real** controller code against a world model, so a
passing scenario exercises actual behavior rather than a mock. There are two host
execution modes, plus one in-memory world model shared by the interactive server.

### 13.1 The deterministic engine (SIM-T-005)

`sim/core/engine.{h,c}` owns a virtual monotonic clock and a bounded,
totally-ordered event queue (64 events, 256-entry trace). Events are ordered by
`(time_us, priority, device_id, seq)`; virtual time advances only when an event
is consumed. Pause/pacing affect wall-clock only. Every scheduled event carries
a generation tag, so a reset invalidates stale handles; a zero-time budget
rejects non-progressing loops.

### 13.2 The world model (`sim/world`) (SIM-T-006)

- **`SimTopology`** — the configurable device tree: one WC, up to 4 PCs, each
  with 4 lines, each line with 0..30 VCs. Per-object named faults are plain
  booleans. `makeDefaultTopology()` seeds WC + 1 PC + 4 lines.
- **`HydraulicSystem`** — a closed mass-balance path
  `tank → pump → valve → flow meter → outlet`, for conservation checks. Water
  drawn equals water metered, so the residual stays zero regardless of pump
  transients or pulse quantization.
- Sub-models: `tank`, `pump`, `valve`, `flow_meter`, `soil`, `sensors`, `pipe`.
- **`FaultInjector`** — scoped faults applied as *model inputs* (forced-off pump,
  valve leak). Faults never rewrite firmware diagnosis flags (FLT-T-002).
- **`SimEnvironment::propagate`** — the hydraulic pressure-propagation pass.
- **`Rs485Network`** — the crucial piece (§13.3).
- **`wc_projection`** — a pure function projecting `SimTopology` into the WC
  host model's physical/observed view (capacity %, pump, valves, degraded).

### 13.3 The simulated RS-485 network (SIM-T-007)

`sim/world/rs485_network.{h,cpp}` builds one **real `irr_vc_t` / `irr_pc_t`
core** per topology VC/PC, all wired onto a single virtual `irr_bus_t` through
the `bus_byte_link` adapter, with the WC as master via `irr_master_t`.

- `resync(topology)` rebuilds the bus and cores to match the topology, then runs
  **discovery** (broadcast `HELLO` → `HELLO_ACK` serial + role → address
  assignment).
- `step(topology, now_us)` feeds each core its peripheral inputs from the
  topology (sensors, coil/supply, fault flags) and advances it one step.
- Commands travel over the bus as real link frames: `applyOpen`/`applyClose`
  (VC OPEN/CLOSE), `applyPcStart`/`applyPcStop`/`applyPcRenew` (PC delivery),
  and telemetry reads (`readPcLevel`, `vcMoisturePct`). PCs are modeled as
  discoverable bus nodes but their pump/valve behavior stays in the hydraulic
  sim.
- Driver-level fault injection (overrun, DE turnaround, ADC latency, teardrop)
  is host-only (`DriverFaults`) (FLT-T-003).

This means the WC genuinely *discovers* the VC inventory over the wire and
commands VC valves through link frames — not by a direct projection — and the
inventory snapshot is derived only from the discovery result.

### 13.4 Two ways controllers and the world interact

**(a) Headless scenarios** — `sim/scenario/runtime.{h,cpp}` (`ScenarioRuntime`)
instantiates the real PC/VC/WC controllers declared by a YAML fixture, feeds them
the world state (tank, flow pulses) plus explicit input-signal overrides, applies
`actions` at their `at_ms` instant, advances one bounded step per millisecond,
and exposes controller/world outputs as named observations for assertions. The
YAML schema is strict (unknown fields, duplicate IDs, invalid units are
rejected).

**(b) Interactive server** — `apps/sim_wc_server.cpp` is a single-threaded
`select()` loop that, every 10 ms, calls `irr_sim_api_tick()`, which:

```mermaid
flowchart TB
  TICK["irr_sim_api_tick (10 ms)"] --> FAULT["hydraulic.apply(faults)"]
  FAULT --> PHYS["hydraulic.step(dt)"]
  PHYS --> PROP["SimEnvironment::propagate(topology)"]
  PROP --> NET["rs485_network.step(topology, now)"]
  NET --> SAMPLE["sample sensors once / second"]
  SAMPLE --> SYNC["syncWatering (rebuild loop if config changed)"]
  SYNC --> STEP["stepWatering: collect feedback → loop.step → apply WcCommand"]
  STEP --> NET2["applyOpen/Close/PcStart/PcStop/PcRenew on the bus"]
```

The interactive loop (`stepWatering` in `sim_api.cpp`) collects coordinator
feedback from the network (VC open/closed from the discovery snapshot, PC
delivery state via `pcFeedback`), steps the real `WateringLoop`, and maps the
returned `WcCommand` back onto the bus.

### 13.5 The sim↔WC bridge (SIM-T-008)

The merged server registers `irr_sim_api_world_read/set_pump/set_valve/
read_topology/...` as the WC's `irr_wc_world_source_t` seam. The two listeners
therefore share one in-memory model: the WC's `/devices`, `/network`,
`/config/zones`, `/telemetry`, `/control/pump` and `/control/valves` all read
from — and forward mutations to — the simulator. The bridge adds no new HTTP
routes; WC `POST` mutations forward to the simulator. This is why the WC product
UI and the simulator test UI (ports 8080 and 8081) stay consistent with each
other.

### 13.6 Guidance for developers

- **Edit shared code once.** PC/VC behavior, the codec, storage and the
  coordinator classes run on both host and target. Fix a bug in `shared/` or
  `controllers/`, and both the scenarios and the firmware change.
- **Fault injection is a model input.** The simulator never reaches into firmware
  to flip a diagnosis flag; it corrupts the *inputs* the controller observes,
  then asserts on the controller's reaction.
- **Host green ≠ target acceptance.** The simulator bypasses some real I/O (bus
  timing, task scheduling, ADC latency), so [`audit.md`](../audit.md) tracks the
  concrete divergences and [`docs/blocked-features.md`](blocked-features.md) lists
  what remains not wired.

## 14. Build model

The top-level `CMakeLists.txt` early-returns into `firmware/` when
`CMAKE_TOOLCHAIN_FILE` is set; otherwise it builds the host stack and tests. See
[`docs/BUILD.md`](BUILD.md) and [`README.md`](../README.md) for exact commands.

## 15. Requirements (S39)

The following requirements were recorded at implementation step **S39** and
remain in force. Each is tagged with its source step.

- **R1 (S39).** STM32G0 firmware uses FreeRTOS static allocation only
  (`configSUPPORT_DYNAMIC_ALLOCATION = 0`); the CCU keeps the dynamic heap for
  lwIP/cyw43 and runs a four-task set (bus master + HTTP/PSU/storage
  placeholders until hardware bring-up). See §4 and §9.
- **R2 (S39).** Durable WC state now includes per-zone records and WiFi
  credentials, and a separate long-term SD history ring feeds streaming exports.
  The SD host substitute is documented as byte-addressable. See §12 and
  [`docs/SYSTEM-DESIGN.md`](SYSTEM-DESIGN.md) §2.4.
