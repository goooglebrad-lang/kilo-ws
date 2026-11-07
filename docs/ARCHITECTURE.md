# Architecture

This document supplements `plans/irrigation-system-plan.md`. It describes the
as-built system: layering, language split, the module map, the time model and the
key invariants. Use it with `docs/MODULES.md` (per-module reference),
`docs/STORAGE.md` (persistence), `docs/API.md` (HTTP contract) and
`docs/FILE-INDEX.md` (navigation).

## 1. Layering

Code is layered so the portable core never depends on an OS, a C++ runtime or a
vendor SDK. The dependency direction is one-way:

```mermaid
flowchart TB
  CTRL["controllers (role logic)"]
  APPS["apps (host executables)"]
  SIMAPI["sim/api (host-only)"]
  IRSIM["irr_sim (C++ world + scenario)"]
  HOSTNET["irr_host_net (POSIX sockets, host-only)"]
  HOST["irr_host (deterministic engine)"]
  SHARED["irr_shared_c (comm + data + control + net)"]

  CTRL --> SIMAPI
  APPS --> SIMAPI
  SIMAPI --> IRSIM
  SIMAPI --> HOSTNET
  IRSIM --> HOST
  HOSTNET --> SHARED
  HOST --> SHARED
  CTRL --> SHARED
```

- **`irr_shared_c`** — the portable C11 core (`shared/`). Everything below.
- **`irr_host`** — the deterministic event engine (`sim/core/engine.c`).
- **`irr_sim`** — host-only C++17 world model + YAML scenario runner.
- **`irr_host_net`** — host-only POSIX TCP adapter (`hal/host/socket.c`).
- **Controllers** — PC/VC (C11) and WC CCU/PSU (C++17) application logic.
- **`irr_wc_api` / `irr_sim_api`** — C11/C++ route handlers over the real primitives.
- **`irr_wc_api` world source** — an optional host-only seam filled by the simulator to project physical/observed state (tank capacity/fullness, pump, valves, degraded), run RS-485 discovery over **one** bus (all PCs + VCs, role-aware, with per-VC `open` driven by OPEN/CLOSE), expose per-device sensors, and forward pump/valve mutations. A host-only `WateringLoop` in `irr_sim_api` steps the schedule-driven deliveries over that bus. Each VC is a flower-watering valve on its own line: the plan is **per VC** (one destination per VC, plus one per VC-less line), and a delivery opens the VC valve plus its owning PC's line outlet (`valve_index`), decoupled from the destination index. Watering is autonomous — the loop runs from the controller tick (CCU `main.c` / sim tick), never from a web client.
- **`apps/`** — host executable (`sim_wc_server`, both listeners in one process).

## 2. Language split (fixed requirement)

| Component | Language | Rationale |
| --- | --- | --- |
| PC application logic | C11 | no C++ runtime on the small PC target |
| VC application logic | C11 | same |
| WC CCU application logic | C++17 classes | coordinator/supervisor state machines |
| WC PSU application logic | C++17 classes | rail sequencing + battery policy |
| Shared portable core | C11 | used by every role and the simulator |
| Simulator (host only) | C++17 | yaml-cpp, world model, host tooling |

C++ target sources compile with `-fno-exceptions -fno-rtti -fno-threadsafe-statics
-fno-use-cxa-atexit`. The C↔C++ boundary uses explicit `extern "C"` bridges (see
`controllers/wc/ccu/check_run_c_api.{h,cpp}`).

## 3. Time model

Two clocks are never conflated (`shared/control/time.h`):

- **Monotonic microseconds** (`irr_time_us`): virtual monotonic time for leases,
  deadlines, event ordering and actuator safety. Never jumps, never derived from
  wall-clock.
- **Calendar time** (`irr_calendar_t`): UTC wall-clock with a `valid` flag and a
  local offset. Drives schedules only; cannot extend an actuator lease.

All saturating arithmetic clamps to `IRR_TIME_NEVER` so a computed deadline can
never wrap negative. The deterministic engine (`sim/core/engine.h`) advances
virtual time only when an event is consumed; pause/pacing affect wall-clock only.

## 4. Determinism and at-most-once

- Events are totally ordered by `(time_us, priority, device_id, seq)` — equal
  timestamps resolve deterministically.
- The engine tags every scheduled event with a generation; a reset invalidates
  stale handles.
- Scheduling is at-most-once: a durable claim is persisted *before* starting a
  scheduled operation; an in-progress claim surviving reset is treated as
  uncertain/aborted, never redelivered.

## 5. Key invariants

- **Safe outputs on reset**: every controller powers up with outputs off; leases
  and faults are latched; a terminal STOP cannot be restarted except by an
  explicit reset.
- **No fabricated data**: unsupported checks, unknown measurements, missing
  history and unavailable battery/tank estimates are reported as unknown/degraded,
  never as fabricated values.
- **Bounded everything**: no heap in the portable core; all buffers are fixed-size
  and overflow is flagged, not corrupted.
- **Storage is torn-safe**: the CRC of a committed record is the atomic commit
  point; a torn write leaves the previous generation valid.

## 6. The four MCU roles

| Role | MCU | Flash app | SRAM | Responsibility |
| --- | --- | --- | --- | --- |
| WC CCU | RP2350 (Pico 2 W) | 4 MiB XIP | 512 KiB | coordination, WiFi/lwIP, history, HTTP |
| WC PSU | STM32G030K6 | 14 KiB | 8 KiB | rail sequencing, battery policy |
| PC | STM32G030K8 | 46 KiB | 8 KiB | pump/valve arbiter, hydraulics protections |
| VC | STM32G030F6 | 14 KiB | 8 KiB | valve lease, sensor diagnostics |

`wc_ccu` links FreeRTOS (RP2350/SMP port), cyw43/lwIP and the real Pico UART
driver and runs a four-task set (bus master + HTTP + PSU link + storage); the
HTTP/SSE/PSU/storage tasks are explicit "not wired" placeholders until the
confirmed pins, media and credentials are brought up (see `docs/blocked-features.md`).
The other three roles link FreeRTOS (CM0 port) with the application core called
from a task.

### 6.1 Deployment topology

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

### 6.2 RS-485 discovery and watering sequence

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
identity are described in `docs/SYSTEM-DESIGN.md` §6.4.

## 7. Build model

The top-level `CMakeLists.txt` early-returns into `firmware/` when
`CMAKE_TOOLCHAIN_FILE` is set; otherwise it builds the host stack and tests. See
`docs/BUILD.md` and `README.md` for exact commands.


## S39 notes

- STM32G0 firmware uses FreeRTOS static allocation only; the CCU keeps the
  dynamic heap for lwIP/cyw43 and runs a four-task set (bus master + HTTP/PSU/
  storage placeholders until hardware bring-up).
- Durable WC state now also includes per-zone records and WiFi credentials, and
  a separate long-term SD history ring feeds streaming exports. The SD host
  substitute is documented as byte-addressable.
