# System Design

Detailed, as-built design reference for the irrigation stack: what source files
are shared between the controllers, how each controller is implemented, how data,
configuration, event logs and measured-data history are stored, how diagnostics
work, and which protocols and algorithms tie the four MCU roles and the simulator
together.

Read this after `docs/ARCHITECTURE.md` (the shape of the system) and use the
per-symbol reference in `docs/MODULES.md`, the on-media byte layouts in
`docs/STORAGE.md`, the HTTP contract in `docs/API.md`, and the test map in
`docs/TESTING.md`.

> **Source of truth.** The exhaustive file/folder inventory is
> `docs/FILE-INDEX.md`; per-module public APIs are `docs/MODULES.md`; on-media
> byte layouts are `docs/STORAGE.md`; HTTP/JSON/SSE routes are `docs/API.md`.
> This document explains the design and summarises those inventories for
> orientation — when an API, file or format changes, update the canonical
> document first and keep the summaries here consistent.

## 1. Roles and budgets

| Role | MCU | Flash app | SRAM | Responsibility | Build |
| --- | --- | --- | --- | --- | --- |
| WC CCU | RP2350 (Pico 2 W) | 4 MiB XIP | 512 KiB | Coordination, WiFi/lwIP, history, HTTP/SSE | `wc_ccu` |
| WC PSU | STM32G030K6 | 14 KiB | 8 KiB | Rail sequencing, battery policy, local protection | `wc_psu` |
| PC | STM32G030K8 | 46 KiB | 8 KiB | Pump/valve arbiter, hydraulic protections, dose metering | `pc` |
| VC | STM32G030F6 | 14 KiB | 8 KiB | One valve lease, sensor/electrical diagnostics | `vc` |

The host simulator runs the same portable core and the same WC C++ classes, so
the deterministic scenarios exercise real code rather than a mock. Every target
image is RAM/FLASH size-gated (`cmake/size_check.cmake`); see
`docs/resource-budgets.md` and `docs/memory-partitions.md`.

## 2. Layering and dependency direction

```mermaid
flowchart TB
  subgraph RoleLogic["Role application logic"]
    PC["controllers/pc (C11)"]
    VC["controllers/vc (C11)"]
    CCU["controllers/wc/ccu (C++17)"]
    PSU["controllers/wc/psu (C++17)"]
    API["controllers/wc/api (C11)"]
  end
  subgraph Host["Host-only"]
    SIM["sim: engine + world + scenario (C++17)"]
    SIMAPI["sim/api (C++17)"]
    APP["apps: sim_wc_server"]
    NET["hal/host: POSIX socket"]
  end
  SHARED["shared: comm + control + data + net (C11)"]
  HAL["hal: UART/byte-link/clock/media seams"]
  FW["firmware: STM32G0 + RP2350 ELFs"]

  PC --> SHARED
  VC --> SHARED
  CCU --> SHARED
  PSU --> SHARED
  API --> SHARED
  API --> CCU
  SIM --> SHARED
  SIMAPI --> SIM
  SIMAPI --> CCU
  APP --> NET
  APP --> API
  APP --> SIMAPI
  SHARED --> HAL
  PC --> FW
  VC --> FW
  CCU --> FW
  PSU --> FW
```

The dependency direction is one-way: the portable core never depends on an OS, a
C++ runtime or a vendor SDK. C++ target sources compile with
`-fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit`, and the
C↔C++ boundary uses explicit `extern "C"` bridges
(`controllers/wc/ccu/check_run_c_api.{h,cpp}`).

## 3. Source files shared between the controllers

Every role (and the simulator) links the same portable C11 library `irr_shared_c`.
Nothing in `shared/` is reimplemented per role; the controllers differ only in
which primitives they compose. The exhaustive per-file symbol list lives in
`docs/FILE-INDEX.md` and `docs/MODULES.md`; this section explains how the shared
code is composed.

### `shared/comm/` — transport, codec and protocol

| Module | Files | Responsibility |
| --- | --- | --- |
| CRC | `crc24.{h,c}`, `hash.{h,c}` | CRC-24/OpenPGP (`0x21CF02`), CRC-32/IEEE (`0xCBF43926`), streaming hash |
| Codec | `codec.{h,c}`, `codec_json.{h,c}`, `message.h` | Versioned packed binary codec + JSON golden-vector codec + message catalog |
| JSON | `json.{h,c}` | Bounded writer and strict parser, no heap |
| Link | `link.{h,c}` | Framed point-to-point link, sessions, dedup, leases |
| Bus | `transport.{h,c}`, `bus_byte_link.{h,c}` | In-memory virtual bus with corruption injection; byte-link over the bus |
| Stream | `stream_parser.{h,c}` | Incremental byte-stream framer (idle-gap delimiter, resync) |
| Runtime | `node_runtime.{h,c}`, `master_runtime.{h,c}` | Portable node command loop; master encode/queue/decode loop |
| Discovery | `discovery.{h,c}` | Bus discovery + collision-resolving address assignment |
| Bus service | `bus_service.{h,c}`, `pc_status_poll.{h,c}` | Bounded master-side transactions; correlated PC_STATUS polling |
| Identity | `node_identity.{h,c}` | Per-node serial/role/address record in reserved flash |
| Budget | `wire_budget.{h,c}` | Wire byte-budget computation |
| CLI | `cli.h` | Standalone diagnostic CLI contract (header only) |

### `shared/control/` — control primitives

`time` (two clocks), `units` (checked scaled arithmetic), `event` (deterministic
total order), `command` (bounded queue), `zone`/`operation` (stable identity),
`budget` (RAM tank/reservation/rolling cap), `clock_authority` (UTC/offset/
holdover), `journal` (ordered record primitive), `quality` (measurement
provenance/validity), `scheduler` (recurrence + civil↔epoch), `moisture`
(campaign), `standalone` (PC program authority), `maintenance`
(fill/blow-out/refill/counters), `calibration` (validated setpoints),
`provisioning` (WiFi state machine), `local_ui` (fault/ack + LED).

### `shared/data/` — durable storage

`media`, `record`, `config_store`, `config_service`, `layout_manifest`,
`media_region`, `revision`, `append_log`, `operation_store`, `clock_store`,
`storage`, `history`, `query`, `persist`, `update`. See §7–§9.

### `shared/net/` — HTTP

`http.{h,c}`: a bounded fixed-route HTTP/1.1 core with strict line/header/body
limits, mutation-origin/media rejection, `Content-Length` responses, chunked
`text/event-stream` (SSE) output, and a transport-agnostic stream callback. It is
not a full security/I/O stack (GP-26 remains open).

### Reuse matrix (who links what)

| Primitive | PC | VC | PSU | CCU | Sim |
| --- | --- | --- | --- | --- | --- |
| `comm` (codec/link/bus/runtime) | ● | ● | – | ● | ● |
| `control` (time/units/scheduler/…) | ● | ● | ● | ● | ● |
| `data` (media/record/config/history) | ● | ● | – | ● | ● |
| `net` (HTTP/SSE) | – | – | – | ● | ● |

`●` = used; `–` = not linked. When adding a controller capability, prefer a
shared primitive over a role-local copy so the simulator sees the same behaviour.

## 4. Runtime model: deterministic engine vs FreeRTOS

The portable core is nonblocking: a controller initialises state, consumes
timestamped inputs, steps once, and publishes outputs plus a next deadline.

- **Host (deterministic)** — `sim/core/engine.{h,c}` owns a virtual monotonic
  clock and a bounded, totally-ordered event queue (64 events, 256-entry trace).
  Virtual time advances only when an event is consumed; pause/pacing affect
  wall-clock only. A reset bumps a generation and invalidates stale handles; a
  zero-time budget rejects non-progressing loops.
- **Target (FreeRTOS)** — task adapters call the identical shared C functions and
  WC C++ classes. STM32G0 roles use static allocation only
  (`configSUPPORT_DYNAMIC_ALLOCATION=0`, static TCB/stacks in
  `hal/mcu/freertos/static_memory.c`). The CCU keeps the dynamic heap for
  lwIP/cyw43 and runs a four-task set (bus master + HTTP + PSU link + storage).

Because both paths call the same core, a scenario that passes on the host
exercises the same control logic as the target. What differs is the surrounding
I/O and task scheduling, which is why `audit.md` distinguishes host evidence
from target acceptance.

## 5. Protocols

### 5.1 RS-485 framing and the node/master runtime

`stream_parser` delimits frames by an idle gap and resynchronises after a bad
frame; `codec` packs/unpacks the fixed-width message catalog with a CRC-24. A
`node_runtime` (PC/VC) runs `receive → parse → address filter → apply → encode →
send`; a `master_runtime` (CCU) encodes and queues requests and decodes
responses. `link` adds sessions, retries, dedup and leases on top. `discovery`
broadcasts `HELLO` and resolves collisions with serial-based address assignment.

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

### 5.2 Message catalog (`shared/comm/message.h`)

`PING`, `TELEMETRY`, discovery `HELLO`/`HELLO_ACK` (role-aware), VC
`OPEN`/`CLOSE`/`STATUS`/`STATUS_ACK`, PC `PC_START`/`PC_STOP`/`PC_RENEW`/
`PC_STATUS`/`PC_STATUS_ACK`, and `SET_ADDRESS`/`SET_ADDRESS_ACK`. The PC v2
messages carry a durable `operation_id`, relative timeouts and a `renewal_seq`
so a replayed START cannot reset metering and a retransmitted RENEW cannot extend
a permit twice.

### 5.3 HTTP / JSON / SSE

The WC API (`irr_wc_api`) and the simulator API (`irr_sim_api`) expose `/api/v1`
routes over `shared/net/http`. Mutations are `POST`, identifiers ride in the JSON
body or query string, and history export streams from the long-term ring in
bounded chunks. The full route/JSON contract is in `docs/API.md`.

## 6. Controllers in detail

### 6.1 PC — pump controller (`controllers/pc`, C11)

`irr_pc_t` is an explicit context (no heap, no static mutable state). Entry points:
`irr_pc_config_default`, `irr_pc_init`, `irr_pc_start`/`irr_pc_start_op`,
`irr_pc_renew`/`irr_pc_renew_op`, `irr_pc_stop`/`irr_pc_stop_op`, `irr_pc_reset`,
`irr_pc_step`, `irr_pc_measured_dose`.

- **State machine**: `OFF → IDLE → PRIMING → DELIVERING → COASTING → STOPPED`
  (`FAULT` is latched).
- **Protection lattice**: wet enclosure, pressure disagreement (permille of full
  scale), blockage (over-pressure), empty tank (low level), leak/sustained flow,
  stuck-open, stuck-closed, sensor invalid, pump exhausted, isolation
  unavailable. A hazard latches and reset cannot erase it.
- **Reserve pump** is tried at most once, only on a *verified* failure signal —
  never inferred from a low-flow/pressure symptom.
- **Dose metering** credits `ul_per_pulse` per cumulative flow pulse; a terminal
  stop preserves the latched dose and does not double-count across a pump change.
  The lifetime meter is cumulative and never reset.
- **Fenced admission**: `irr_pc_start_op` carries a durable `operation_id`. A
  replayed START of the active operation is idempotent; a different active
  operation is rejected; a strictly newer operation re-arms after a clean
  verified termination. Older/equal IDs are fenced for the power session.
- **Binding**: `pc_node` maps decoded messages (`HELLO`, `PC_START`, `PC_STOP`,
  `PC_RENEW`, `PC_STATUS`) to the controller.

### 6.2 VC — valve controller (`controllers/vc`, C11)

`irr_vc_t` owns exactly one valve and answers only its own address. Entry points:
`irr_vc_config_default`, `irr_vc_init`, `irr_vc_boot`, `irr_vc_reset`,
`irr_vc_command`, `irr_vc_step`, plus the identity persistence API
(`irr_vc_identity_*`).

- **State machine**: `OFF → IDLE → OPENING → OPEN → CLOSING`, with a latched
  `FAULT`.
- **Lease semantics**: OPEN carries a lease; expiry de-energizes the valve. A
  stale or duplicate renewal cannot reactivate it (a fresh OPEN with a valid
  lease is required). Renewal is an absolute extension and expiry wins at the
  exact boundary.
- **Diagnostics**: commanded position is reported separately from sensed
  (mechanical) position; a persistent mismatch is `STUCK`, an electrical failure
  is `COIL`, a missing required sensor is `SENSOR`. An unsupported check is
  reported explicitly, never as a fabricated PASS.
- **Identity**: `[address u32][boot_count u32]` committed through the two-slot
  config store at most once per boot (bounded flash writes).
- **Binding**: `vc_node` maps `HELLO`, `OPEN`, `CLOSE`, `STATUS` to the
  controller.

### 6.3 WC PSU (`controllers/wc/psu`, C++17)

`irr::psu::PsuController` is a static-state C++ class. `reset()`/`step()` drive
rails `Rail12V`, `Rail5V`, `Rail3V3`, `Ccu` with a two-step bring-up
(Off→RailsUp→On), scaled-mV/mA thresholds, a local protection latch, a
CCU-heartbeat grace period, mains/battery source policy, and a shutdown that
preserves the external PC rail. It never depends on the network.

`RailsUp` is the intermediate state where rails are enabled but the CCU boot
enable is not yet asserted; `On` asserts it. When the CCU heartbeat is lost past
`kCcuLossGraceUs`, the indicator goes to `CcuLost`. An update sets
`power_state_for_update` so the rails are preserved across flashing.

### 6.4 WC CCU (`controllers/wc/ccu`, C++17)

The CCU owns the orchestration; all state is bounded, member-owned and explicit
(no heap/exceptions/RTTI).

- **`CommissioningCoordinator`** — device inventory (`kMaxDevices = 40`: up to 32
  VCs, 4 PCs, PSU), serial→destination binding (`kMaxDestinations = 36`: one per
  VC plus one per VC-less line), explicit commissioned identity (`bindZone`),
  serial replacement that preserves history but never live authority, revision
  and arm/disarm per device.
- **`DeviceSupervisor`** — per-link supervision: `noteLink`, `markAckPending`,
  `setLease`, `reachable`, `leaseHolds`, `hasPendingAck`, and a conservative
  `permitAllowed` bound (the confirmed VC lease must exceed the PC permit plus
  stop/clock-drift margins). Reconnection clears link uncertainty only; it never
  resumes a dose.
- **`WateringCoordinator`** — a serialized delivery sequencer that drives the C
  actuator cores through commands only (`VcOpen`, `VcClose`, `VcRenew`,
  `PcStart`, `PcStop`, `PcRenew`). A bounded queue (`kMaxQueue = 4`), durable
  `operation_id`s, and a durable operation store make admission at-most-once:
  an irreversible hydraulic command is preceded by a durable dispatch intent.
  Distinct STOP (operation-scoped) and ABORT_ALL (safety-wide) semantics are
  explicit.
- **`WateringLoop`** — ties schedule/moisture decisions to the coordinator. Up to
  36 plan entries (one per destination, each with a `valve_index` for its owning
  PC's line outlet), each optionally schedule- and/or moisture-driven. A due
  occurrence or dry-soil dose is claimed only *after* the delivery is enqueued
  (at-most-once); `manualDeliver` issues a one-shot.
- **`BootIntegrityCoordinator` / `CheckRunCoordinator`** — dependency-ordered
  boot checks with degraded scopes and deadlines; check runs with run IDs,
  BUSY, cancel + verify-stop, incomplete-on-reboot, and the full planned list
  including skipped/unsupported entries. Bridged to C via `check_run_c_api`.
- **`CcuRuntime`** — the CCU owner that binds the coordinator, supervisor, loop,
  journal/readiness gates and optional durable clock context, and exposes a
  correlated C command/event bridge (`irr_ccu_runtime_tick`, snapshots, reset
  notes).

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

### 6.5 WC / simulator API (`controllers/wc/api`, `sim/api`)

`irr_wc_api` serves the product routes over the real primitives; an optional
`irr_wc_world_source_t` seam lets the simulator project physical/observed state
(tank capacity/fullness, pump, valves, degraded) and forward pump/valve mutations.
`irr_sim_api` serves the simulator ground truth, model edits, fault injection,
execution control and topology, and hosts the live `WateringLoop` runtime stepped
from `irr_sim_api_tick`. Both are registered through `shared/net/http` and the
same route/stream contract documented in `docs/API.md`.

### 6.6 Role entry points and bindings

| Role | Init / step | Main / binding | Drives |
| --- | --- | --- | --- |
| PC | `irr_pc_init` / `irr_pc_step` | `controllers/pc/main.c` → `irr_node_tick` | FreeRTOS task or engine tick |
| VC | `irr_vc_init` / `irr_vc_step` | `controllers/vc/main.c` → `irr_node_tick` | FreeRTOS task or engine tick |
| PSU | `PsuController::reset/step` | `controllers/wc/psu/main.c` | FreeRTOS task |
| CCU | `CcuRuntime` tick | `controllers/wc/ccu/main.c` | four-task FreeRTOS set |

## 7. Data and configuration storage

The persistence stack is layered: `media` at the bottom, `record`/commit
primitives next, high-level services on top. The authoritative byte layouts and
constants are in `docs/STORAGE.md`; this section explains how the services
relate and what each one guarantees.

```mermaid
flowchart TB
  H["history / query / persist / update"]
  C["config_store / config_service / layout_manifest / media_region / revision / append_log"]
  R["record (magic/version/len/CRC24)"]
  M["media (NOR / FRAM / SD / MCU flash + fault injection)"]
  H --> C --> R --> M
```

- **`media`** wraps a backing byte array and models four kinds: `NOR`
  (0xFF erase, clear-bit program), `FRAM` (byte-writable, `erase_size=1`), `SD`
  (block-aligned overwrite), `MCU_FLASH` (page erase + clear-bit program).
  `irr_fault_injector_t` fails a read/write/erase or tears a write after N bytes
  to prove recovery at every boundary.
- **`record`** encodings: `[magic 0x49525244 "IRRD"][version u16][len u16]
  [payload][CRC24 3 BE]`; `IRR_RECORD_MAX_PAYLOAD = 48`.
- **`config_store`** — two 64-byte slots; payload `[commit counter u32][user
  config]`; commit writes the inactive slot and the CRC is the atomic commit
  point; recovery selects the valid slot with the highest counter (max user size
  44 bytes).
- **`config_service`** — the GP-09 bounded typed config owner: required CAS,
  service IDs, disarmed recovery and explicit staging (product routing pending).
- **`layout_manifest`** — GP-10 immutable, versioned, redundant region manifest
  over two 512-byte slots; CRC-valid-but-incompatible is a hard fence; two erased
  slots return EMPTY with explicit provisioning; refresh is CAS-gated; commit
  erase→sync→write→sync→read-back before publishing a generation.
- **`media_region`** — a bounded borrowed view of one verified manifest region
  that pins media identity, generation and verification epoch and preserves the
  parent's storage physics.
- **`revision`** — staged config with an unarmed fallback: stage → commit →
  read-back; any mismatch or media failure leaves the system unarmed (safe).
- **`operation_store` / `clock_store`** — durable operation identity/run guard
  and bounded clock checkpoints; recovery never restores ordinary authority or
  synchronized wall time.
- **`persist`** — 41-byte identity/water/counter snapshot through `config_store`;
  a missing slot returns defaults with `identity_valid=false` (partial history,
  never a fabricated identity).
- **`update`** — a 21-byte durable state blob (`role/version/length/hash/
  received/state`) with image bytes staged to a fixed region; the running CRC32
  resumes from the complement of the stored hash; states IDLE→STAGING→VERIFIED→
  ACTIVE.

## 8. Event-log storage

Two primitives cover ordered logs:

- **`append_log`** — 17-byte entries `[id u32][kind u8][len u8][data 8][CRC24 3]`;
  recovery keeps the leading contiguous valid run and discards a torn tail;
  bounded (no wrap).
- **`journal`** — the ordered record journal primitive with recovery/sync/
  read-back barriers and corruption fences, used for operation and clock
  checkpoints. Operation-store integration is the remaining wiring (see
  `docs/blocked-features.md`).

Event records are also appended to the `history` ring's `EVENT` channel when
they must be queryable from the UI.

## 9. Measured-data (telemetry / history) storage

`history` is a bounded ring of 24-byte entries (see `docs/STORAGE.md` for the
byte layout). Recovery reconstructs the write pointer and oldest retained
sequence from the medium alone, so a reboot or SD removal leaves bounded,
gap-visible partial history. `append` erases+writes the next slot, wraps with
eviction, and heals a corrupted slot; a failed append leaves the slot erased
(retransmit-safe). `gaps` (corrupted/unreadable) and `evicted` (ring-wrap) are
counted separately.

Channels: `TELEMETRY = 0`, `EVENT = 1`, `CHECKRUN = 2`, `WATERING = 3`.

There are two rings:

- **Hot ring** (FRAM / MCU flash) — fast, small, for recent samples.
- **Long-term ring** (SD) — `IRR_WC_API_SD_HISTORY_SLOTS = 144000` 24-byte
  entries ≈ 100 days at 1 sample/min. The host SD substitute is a file-backed
  `IRR_MEDIA_SD` image with byte-addressable erase (a real SD needs a block-aware
  history layer).

`query` provides `irr_query_range` (half-open `[start,end)` over samples with a
trusted epoch, append order, cursor paging) and `irr_query_aggregate`
(exact bucket edges, per-bucket `count/min/max/sum/gaps`; invalid samples count
as gaps and are never averaged; uncertain-time samples are counted separately).
`irr_query_bucket_mean = sum/count`. History export streams from the long-term
ring in bounded chunks with the hot ring as fallback (`docs/API.md`).

## 10. Diagnostics

- **Self-checks** — most portable modules export
  `int <module>_selfcheck(void)` returning `0` on success; target `main.c` files
  call them, so `--gc-sections` retains the module and the linker proves it links.
- **Boot integrity** — `BootIntegrityCoordinator` runs dependency-ordered checks
  with degraded scopes and deadlines; it never runs an automatic hydraulic test.
- **Check runs** — `CheckRunCoordinator` issues run IDs, reports BUSY, supports
  cancel + verify-stop, marks incomplete-on-reboot, and reports the full planned
  list including skipped/unsupported entries.
- **Faults** — `local_ui` latches faults and supports acknowledge; acknowledge
  never clears the underlying condition (SC69). LED priority is fault >
  provisioning > running > ready > off.
- **Measurement quality** — `quality.h` carries `irr_quality_t`,
  `irr_measurement_source_t`, `irr_validity_t`, `irr_measurement_t` and
  `irr_telemetry_t`, so a stale/short/open/unknown reading is reported as such
  and never as a fabricated value.
- **Communication statistics** — RS-485 exchange counters and the discovery
  inventory back the network/diagnostics panels.
- **Standalone CLI** — `shared/comm/cli.h` + `docs/standalone-diagnostic-cli.md`
  define the host diagnostic CLI contract.

The invariant is *no fabricated data*: unsupported checks, unknown measurements,
missing history and unavailable battery/tank estimates are reported as
unknown/degraded, never as a value that looks valid.

## 11. Operational aspects

- **Boot**: outputs off; leases and faults latched; self-checks run; a terminal
  STOP cannot restart without an explicit reset.
- **Commissioning**: discovery → inventory → serial binding → arm; replacement
  preserves history but requires explicit re-arming.
- **Maintenance**: fill (commissioning only), blow-out (no dose accounting),
  refill/reconcile (clears empty-tank via preflight), counters (lifetime
  retained), and ready-for-power-off.
- **Firmware update**: chunked staged transfer + CRC-32; wrong role/version/
  length/hash rejected; an interrupted transfer resumes from `received`.
- **Standalone PC**: an explicit `WC_CONTROLLED` vs `STANDALONE` role; only an
  explicitly enabled, valid standalone program runs without the WC.
- **WiFi provisioning**: NO_WIFI / CONNECTING / CONNECTED / AP_MODE /
  CREDENTIALS_SET; SSID validated 1..32, passphrase empty or 8..64.
- **PSU rails**: two-step bring-up, CCU-loss grace, mains/battery policy,
  update-preserving rails.

## 12. Simulation and test decisions

- **One virtual clock** for deadlines, leases, UART byte timing, physics and
  faults. Calendar time is a separate, possibly-invalid clock that drives
  schedules only and can never extend a lease.
- **Total order** `(time_us, priority, device_id, seq)` so equal timestamps
  resolve deterministically; the engine tags events with a generation so a reset
  invalidates stale handles.
- **Fault injection** is applied as model inputs and never rewrites firmware
  diagnosis flags; a scenario asserts on controller/world observations, not on
  the injected value.
- **Scenario runtime** (`sim/scenario/runtime`) instantiates the real PC/VC/WC
  controllers declared by the fixture, applies `actions` at their `at_ms`
  instant, advances one bounded step per millisecond, and exposes controller/
  world outputs as named observations for assertions. The YAML schema is strict
  (unknown fields, duplicate IDs, invalid units and out-of-range values are
  rejected).
- **Host vs target divergence** — the same core runs on both, but the simulator
  bypasses some real I/O paths (for example bus timing and task scheduling), so
  a green host suite is not product acceptance. `audit.md` tracks the concrete
  divergences.

## 13. Extending the system

When adding functionality:

1. **Add a shared primitive** in `shared/` (C11), with a `*_selfcheck`, fixed-size
   buffers and no heap; add it to `docs/MODULES.md` and `docs/FILE-INDEX.md`.
2. **Compose it in a controller** (`controllers/<role>/`) and expose a narrow
   API; drive it from `step()` so the simulator executes the same code.
3. **Add a Doxygen `@file`/`@brief` comment** and `@param`/`@return` on public
   functions (see `docs/doxygen/`).
4. **Add a unit test** (`tests/unit/test_<module>.c`) and, for behaviour, a
   `scenarios/sc*.yaml` with the structured header described in
   `docs/TESTING.md` §6.
5. **Record the change** in `docs/implementing.md` and update
   `docs/blocked-features.md` if a capability remains unavailable.
