# Implementing Log

Each step records its goal and results as it is completed.

---

## S01 — Reproducible Build and Test Foundation

### Goal

Establish a working CMake/CTest skeleton that compiles project code with warnings,
runs a real unit test, and fails correctly: a deliberately wrong expectation must
fail, and an empty test run must not pass. Also create the target separation (shared
C11, PC/VC C11, WC C++17, host-only C++17, per-MCU adapters), pin Unity, add a first
useful units/range-validation primitive with a test, and document host and sanitizer
build commands.

### Results

- Directory layout created per the plan proposal:
  `shared/{comm,proto,config,log,data,control}`, `controllers/{wc/ccu,wc/psu,pc,vc}`,
  `hal/{include,host,mcu}`, `sim/{core,world,bus,fault,scenario}`, `webui`, `testui`,
  `configs`, `scenarios`, `tests`, `cmake`, `docs`.
- CMake targets: `irr_shared_c` (real STATIC lib), `irr_pc`/`irr_vc` (C11 INTERFACE),
  `irr_wc_ccu`/`irr_wc_psu` (C++17 INTERFACE), `irr_hal_host`/`irr_hal_mcu`, `irr_host`.
- Unity pinned at `v2.6.1` via FetchContent; CTest labels `unit`, `integration`,
  `scenario`, `rtos`.
- First primitive implemented: `shared/control/units.{h,c}` — checked 64-bit scaled-unit
  multiply/divide, saturating add/sub, range validation and clamping.
- First unit test: `tests/unit/test_units.c` (17 cases, boundary coverage).
- Warning policy split: project core gets `-Wall -Wextra -Wpedantic -Wconversion
  -Wshadow -Wundef -Wformat=2 -Wnull-dereference`; test executables get the base set;
  vendor (Unity) gets its own flags.
- CI workflow `.github/workflows/ci.yml`; docs in `docs/build.md`.

### Gate verification

- Clean configure/build: OK, no warnings.
- `ctest --test-dir build/host --no-tests=error`: 1/1 passed (exit 0).
- Deliberately wrong assertion: 1/1 failed (exit 8).
- Empty test run with `--no-tests=error`: exit 8 (empty run is an error).
- ASan+UBSan sanitizer build/test: 1/1 passed (exit 0).

### Evidence

- `build/reports/s01-evidence.md` (generated; not committed).
- `build/reports/s01-junit.xml` (generated; not committed).

---

## S02 — Fixed-Hardware Feasibility

### Goal

Prove that four firmware skeletons — `wc_ccu.elf` (Pico 2 W), `wc_psu.elf`
(STM32G030K6), `pc.elf` (STM32G030K8), `vc.elf` (STM32G030F6) — each link with
startup code (and FreeRTOS where applied) and stay within their real device
Flash/SRAM regions, plus produce the feasibility artifacts (part/pin matrix,
memory partition plan, blocked-feature register, maps/size reports).

### Results

- Arm GNU toolchain (`gcc-arm-none-eabi` 14.2.rel1) installed to a user-local
  prefix `~/.local/arm-none-eabi-toolchain` (sudo unavailable non-interactively;
  same binaries as `apt install gcc-arm-none-eabi`).
- FreeRTOS kernel pinned at `V11.1.0` (FetchContent, sources only); Cortex-M0
  port used for STM32G0.
- Cross-compile toolchain file `cmake/toolchains/arm-none-eabi.cmake`; firmware
  build entry `firmware/CMakeLists.txt` (separate build dir, `-nostdlib`).
- Self-contained STM32G0 (Cortex-M0+) and RP2350 (Cortex-M33) startup with vector
  tables; shared `FreeRTOSConfig.h`; minimal safe-output `main()` per role.
- Four feasibility artifacts in `docs/`: `capability-matrix.md`,
  `memory-partitions.md`, `blocked-features.md`.

### Gate verification

| Target | Part | Flash | RAM | Link |
| --- | --- | --- | --- | --- |
| pc.elf | STM32G030K8 | 5364 B / 46 KiB (11.4%) | 4512 B / 8 KiB (55.1%) | OK |
| wc_psu.elf | STM32G030K6 | 5364 B / 14 KiB (37.4%) | 4512 B / 8 KiB (55.1%) | OK |
| vc.elf | STM32G030F6 | 5364 B / 14 KiB (37.4%) | 4512 B / 8 KiB (55.1%) | OK |
| wc_ccu.elf | RP2350 | 148 B / 4 MiB (~0%) | 0 B / 512 KiB (0%) | OK (placeholder) |

All four ELFs link within device regions with no host-only symbols; `.map`,
`.hex`, `.bin` and size reports produced.

### Known limitations / deferred

- Exact Flash/SRAM datasheet values are UNVERIFIED (planning values used); ST and
  Pi product pages were unreachable during review.
- Schematic pin mappings unconfirmed (see `docs/capability-matrix.md`).
- CCU FreeRTOS + Pico SDK + lwIP integration deferred (S02 skeleton is a
  memory-region placeholder).
- Real bootloader bring-up deferred (16 KiB region reserved only).

### Evidence

- `build/reports/s02-evidence.md` (generated; not committed).
- `build/reports/s02-size-report.md` (generated; not committed).

---

## S03 — Core Contracts, Clock and Event Engine

### Goal

Build the deterministic foundation: fixed-width time/sensor-quality/event/command
contracts, a virtual monotonic clock, and an event engine ordering events by
`(time_us, priority, device_id, insertion_sequence)` with next-deadline
advancement, pause/step, reset generations and a canonical trace. Add a minimal
FreeRTOS (POSIX) adapter proving the same core functions run under a real
scheduler.

### Results

- `shared/control/time.{h,c}` — monotonic `irr_time_us` (int64, saturating) and
  `irr_calendar_t` (validity + UTC offset), kept strictly separate.
- `shared/control/quality.h` — sensor quality enum + scaled telemetry value.
- `shared/control/event.{h,c}` — event types and deterministic total order.
- `shared/control/command.{h,c}` — bounded fixed-capacity command-output ring.
- `sim/core/engine.{h,c}` — deterministic engine: sorted event queue, generation
  on reset (stale callbacks discarded), zero-time loop bound, pause (no hidden
  time), canonical trace.
- `irrigation-rtos-smoke` — FreeRTOS POSIX port + task/queue driving the shared
  engine (real-time only).

### Gate verification

- Trace determinism, pause-no-hidden-time, stale-callback-after-reset,
  equal-time precedence, zero-time bound, overflow boundaries: all pass
  (`test_time`, `test_engine`).
- RTOS adapter smoke passes (task + queue -> engine -> 4-event trace).
- ASan+UBSan build passes all 4 tests; project warnings clean.

### Known limitation

- FreeRTOS software-timer daemon (`configUSE_TIMERS=1`) hangs under the V11.1.0
  POSIX port when it is the first scheduled task; smoke uses task+queue only.
  Timer/watchdog integration deferred to S19 (recorded, not passed silently).

### Evidence

- `build/reports/s03-evidence.md` (generated; not committed).

---

## S04 — Configuration and Scenario Harness First

### Goal

Build the file-driven foundation for behavioral tests: a versioned YAML
configuration schema (topology, capabilities, profiles, initial physical state)
and a scenario schema (timestamped inputs + `always`/`never`/`eventually_within`
assertions), parsed by a pinned `yaml-cpp` with a headless runner.

### Results

- `sim/scenario/config.{h,cpp}` — config schema v1 with strict validation
  (schema version, unknown fields, duplicate YAML keys, duplicate IDs,
  outlet range, unknown units, networks-without-PC).
- `sim/scenario/scenario.{h,cpp}` — scenario schema v1 with assertion parsing.
- `sim/scenario/yaml_util.{h,cpp}` — duplicate-key detection via the yaml-cpp
  event parser (yaml-cpp silently keeps the last duplicate otherwise).
- `sim/scenario/runner.{h,cpp}` — deterministic observation timeline + assertion
  evaluation + JSON report.
- `irrigation-sim` CLI — exit 0 (pass), 1 (assertion failure), 2 (schema error).
- yaml-cpp pinned at 0.8.0 (host-only; not linked into targets).
- Named fixtures `configs/{default,standalone,maximum}.yaml` (maximum = 32 VC);
  example scenarios under `scenarios/`.

### Gate verification

- Invalid schema rejected (schema version, unknown fields/units, duplicate keys,
  duplicate IDs, bad references, outlet range) — `test_config` passes.
- Failed assertion → nonzero exit (1); missing/parse error → exit 2; pass → 0.
- Per-case storage isolation (`workdir/<id>.json`) and repeat-run determinism.
- `always`/`never`/`eventually_within` semantics covered by `test_scenario`.
- ASan+UBSan build passes all 6 tests.

### Note

- Fixture scenarios are runnable harness examples, not acceptance scenarios
  (those require real controller behavior at S10-S12).

### Evidence

- `build/reports/s04-evidence.md` (generated; not committed).

---

## S05 — Serialization Codec v1

### Goal

A versioned packed binary codec plus CRC24 for the shared protocol (pure C,
linked into host and MCU targets), with explicit resource limits and byte
budgets; a JSON codec for golden vectors; a fixed-record storage probe; and
negative/fuzz tests.

### Results

- `shared/comm/crc24.{h,c}` — CRC-24/OpenPGP (canonical vector 0x21CF02).
- `shared/comm/message.h` — minimal two-type catalog (ping, telemetry).
- `shared/comm/codec.{h,c}` — versioned packed codec: version+type+payload+CRC24,
  little-endian, rejects unknown version/type, short/trailing bytes, CRC
  mismatch, overflow; per-type byte budget (ping 9 B, telemetry 26 B).
- `shared/comm/codec_json.{h,c}` — strict JSON codec (rejects NaN/Inf, unknown/
  missing fields, trailing).
- `shared/data/storage.{h,c}` — fixed-record storage probe with CRC24 integrity
  and a 32-bit min-serialization fallback.
- Codec + CRC24 linked and exercised (`hal/mcu/codec_exercise.h`) in all four
  target skeletons; resource reports refreshed.

### Gate verification

- CRC24 canonical vector; byte-exact round-trip; trailing/short/CRC/version/type/
  overflow rejected; JSON round-trip + NaN/unknown/missing/trailing rejected.
- Fuzz: all single-bit mutations of a valid frame rejected (208/208).
- Storage probe round-trips; corruption detected; u32 min path round-trips.
- ASan+UBSan passes all 9 tests.
- Target refresh: STM32G0 images 5940 B flash / 4512 B RAM (codec adds ~576 B).

### Evidence

- `build/reports/s05-evidence.md` (generated; not committed).
- `build/reports/s05-size-report.md` (generated; not committed).

---

## S06 — Transport, Discovery and Link Supervision

### Goal

A link layer (addressing, sessions, sequencing, supervision) over the S05 codec,
a virtual byte-timed half-duplex bus exposing only UART-observable outcomes,
serial-based discovery/address assignment, a documented wire budget, and the
standalone diagnostic CLI contract; verified against SC01-SC12 on the virtual
transport.

### Results

- `shared/comm/link.{h,c}` — link frame (dst/src/session/seq + CRC24) and a
  per-link supervisor: one outstanding request, bounded retries, sessions,
  terminal-command fencing, bounded response cache, idempotent lease renewal.
- `shared/comm/transport.{h,c}` — virtual bus: delivered frames, collisions,
  corrupt bytes, silence; truncation + corruption-injection hooks.
- `shared/comm/discovery.{h,c}` — bit-serial trie search; duplicate-serial and
  over-capacity bounded faults.
- `shared/comm/wire_budget.{h,c}` — byte/frame/scan/poll/lease/utilisation.
- `shared/comm/host_adapter.{h,c}` + `shared/comm/cli.h` +
  `docs/standalone-diagnostic-cli.md` — host serial-adapter + CLI contract.
- Link layer linked + exercised in all four target skeletons; resource report
  refreshed.

### Gate verification

- Link frame round-trip; CRC/short/overflow rejected; supervisor retries,
  stale/duplicate handling, cache eviction, terminal fencing, lease
  idempotency, session/sequence rollover.
- Transport collision/corruption/silence/truncation+resync.
- Discovery 32 unique -> 1..32; duplicates and >32 detected.
- Wire budget at 115200 8N1 for 32 VC (byte ~86 us, lease > poll+scan+active).
- SC01-SC12 protocol-level handlers pass; ASan+UBSan passes all 15 tests.
- Target refresh: STM32G0 images 6580 B flash / 4512 B RAM (codec+link ~1216 B
  over S02 skeleton).

### Evidence

- `build/reports/s06-evidence.md` (generated; not committed).
- `build/reports/s06-size-report.md` (generated; not committed).

---

## S07 — Durable Storage and Recovery

### Goal

Bounded media adapters with error injection (NOR/FRAM/SD/MCU flash), explicit
record encoding/validation, two-slot config commit and recovery, an
append/recovery primitive, and revision staging/reconciliation with a safe
unarmed fallback; verified against interruption at every boundary and reopen
after restart.

### Results

- `shared/data/media.{h,c}` — NOR/FRAM/SD/MCU-flash adapters + fault injector
  (whole-op failure and torn-write-after-N-bytes).
- `shared/data/record.{h,c}` — record encoding with magic/version/length/CRC24.
- `shared/data/config_store.{h,c}` — two-slot commit/recovery; record CRC is
  the atomic commit point.
- `shared/data/append_log.{h,c}` — bounded linear append/recovery primitive.
- `shared/data/revision.{h,c}` — staging/commit/reconciliation + persisted
  safe unarmed fallback.

### Gate verification

- Media NOR/FRAM/SD semantics, bounds, fault + torn-write injection.
- Record round-trip + magic/CRC/length/short rejection.
- Config store torn-write recovery matrix (tear points 0/4/8/12/16/18) always
  recovers the prior valid slot; reopen-after-restart recovers from the medium
  only.
- Append log round-trip, torn-tail discard, capacity enforcement.
- Revision unarmed/armed/fallback/unarm persistence across reopen.
- ASan+UBSan passes all 20 tests. Host-side only; no target relink this step.

### Evidence

- `build/reports/s07-evidence.md` (generated; not committed).

---

## S08 — Physical World, Sensors and Fault Injection

### Goal

Water-conserving tank/pipe/pump/valve models with pulse flow capture, pressure
dynamics and bounded soil/environment evolution; a full telemetry catalog;
scoped fault injection through model inputs; and recording/replay with
numerical diagnostics.

### Results

- `sim/world/{tank,pipe,pump,valve,flow_meter,soil}.{h,cpp}` — first-order
  physical models with strict conservation.
- `sim/world/sensors.{h,cpp}` — raw/calibrated telemetry with capability/quality.
- `sim/world/fault.{h,cpp}` — scoped electrical/hydraulic/communication/storage
  fault injection.
- `sim/world/recorder.{h,cpp}` + `sim/world/system.{h,cpp}` — recording/replay,
  diagnostics and a closed conservation path.
- `cmake/unity.cmake` — enabled Unity double-precision assertions.

### Gate verification

- Conservation (mass-balance residual 0); empty-tank no-flow; tank clamping.
- Integration-step convergence toward analytic e^-1; pulse resolution;
  priming/coast; unobservable parallel-valve fault; soil profile bounds.
- Sensors VALID/STALE/UNSUPPORTED; scoped faults via model inputs only.
- ASan+UBSan passes all 22 tests. Host-only C++; no target relink this step.

### Evidence

- `build/reports/s08-evidence.md` (generated; not committed).

---

## S09 — Independent PSU Behavior

### Goal

PSU power coordination in a static-state C++ `PsuController` (no heap/exceptions/
RTTI) that reuses the C telemetry primitive: supply checks, CCU boot enable,
downstream-rail authorization, battery/temp/rail monitoring, CCU-loss policy,
requested shutdown, local protection priority, indicator patterns and an
update-recovery power-state interface; with a measured Flash/RAM footprint.

### Results

- `controllers/wc/psu/psu_controller.{h,cpp}` — static-state controller with a
  two-step bring-up (Off -> RailsUp -> On), local-protection latch, CCU-loss
  grace, mains/battery source selection and standalone-PC external-rail
  preservation.
- `controllers/CMakeLists.txt` — `irr_wc_psu` promoted to a STATIC library.
- Target build links the C++ controller via a C bridge (`irr_psu_selfcheck`).

### Gate verification

- Rail failure and unavailable feedback -> fail-safe latched fault.
- CCU reset with PSU alive (rails held, CCU reboot); CCU-loss grace expiry ->
  controlled shutdown.
- Mains-to-battery transition; critical temperature -> fault.
- Shutdown preserves the standalone-PC external rail; update preserves power
  state. Protections are local (no HTTP dependency).
- ASan+UBSan passes all 23 host tests.

### Measured footprint

PsuController adds +892 B flash / +20 B RAM on STM32G030K6 (wc_psu 7468 B text,
52.1% of the 14 KiB app region).

### Evidence

- `build/reports/s09-evidence.md` (generated; not committed).
- `build/reports/s09-size-report.md` (generated; not committed).

---

## S10 — PC Local Actuator and Safety Core

### Goal

PC pump/valve ownership as a C11 `irr_pc_t` context: output ownership with a
state/guard table, local permits and terminal STOP fencing, pulse accounting,
startup/stop envelopes and verified stop, symptom detectors with common-cause
exclusions, a single reserve-pump attempt, and durable operation/counter records;
with a measured Flash/RAM footprint.

### Results

- `controllers/pc/pc_controller.{h,c}` — C11 controller (explicit context, no
  heap/C++ runtime): OFF/IDLE/PRIMING/DELIVERING/COASTING/STOPPED/FAULT state
  machine, protection lattice, pump reserve, cumulative + dose meters.
- `irr_pc` promoted to a STATIC library; linked into the `pc` target.
- `tests/unit/test_pc.cpp` — 18 tests, including a closed-loop hydraulic run.

### Gate verification

- Safe outputs on every reset/lease/pressure/time/volume fault; terminal STOP
  fences stale START/RENEW; reserve tried once (only on verified pump failure,
  never a flow/pressure symptom) with dose/meter preserved.
- Protections: wet, sensor fail (no volume claim), pressure disagreement >5%
  (common-cause excluded), blockage, empty tank, stuck-open/stuck-closed,
  sustained post-stop flow lockout.
- Infeasible dose rejected before actuation; standalone isolation lockout with
  manual-intervention indication and no false stopped-flow claim.
- Closed-loop `HydraulicSystem`: STOPPED + dose/stop verified, bounded overshoot,
  mass conservation. ASan+UBSan passes all 24 host tests.

### Measured footprint

PcController adds +2548 B flash / 0 B RAM on STM32G030K8 (pc 9124 B text, 19.4%
of the 46 KiB app region).

### Evidence

- `build/reports/s10-evidence.md` (generated; not committed).
- `build/reports/s10-size-report.md` (generated; not committed).

---

## S11 — VC Core

### Goal

VC valve ownership as a C11 `irr_vc_t` context: addressed commands, lease expiry
and safe boot, position/electrical diagnostics with optional sensors, LED
identification/status, per-boot counters and two-slot persistent identity; with
a measured Flash/RAM footprint.

### Results

- `controllers/vc/vc_controller.{h,c}` — C11 controller (explicit context, no
  heap/C++ runtime): OFF/IDLE/OPENING/OPEN/CLOSING/FAULT, addressed command
  gate, lease expiry, bounded stuck detection, LED, identity persistence.
- `irr_vc` promoted to STATIC; controller + storage primitives linked into the
  `vc` target.
- `tests/unit/test_vc.c` — 13 tests.

### Gate verification

- Valve OFF at boot/reset; addressed-only commands; lease expiry de-energizes;
  stale renewal rejected (no reactivation); retransmitted renewal idempotent.
- Optional sensors skip mechanical confirmation (no fabricated mismatch);
  commanded-vs-mechanical distinction with bounded stuck detection.
- Missing electrical sensor -> SENSOR fault; open/short coil -> COIL fault.
- LED identify/status; per-boot counters; identity survives reload; writes
  bounded to one commit per boot (valve controller writes nothing).
- ASan+UBSan passes all 25 host tests.

### Measured footprint

VcController adds +2460 B flash on STM32G030F6 (vc 9036 B text, 63.1% of the
14 KiB app region); +128 B bss is the self-check FRAM stand-in for external FRAM.

### Evidence

- `build/reports/s11-evidence.md` (generated; not committed).
- `build/reports/s11-size-report.md` (generated; not committed).

---

## S12 — WC Commissioning and Delivery Coordinator

### Goal

WC-specific orchestration as C++17 classes (no parallel C orchestration):
device inventory/topology with serial binding and replacement, per-link
supervision with conservative lease bounds, and a serialized delivery sequencer
that drives the C actuator cores through commands only; with a measured
footprint on the CCU target.

### Results

- `controllers/wc/ccu/wc_coordinator.{h,cpp}` — `CommissioningCoordinator`,
  `DeviceSupervisor`, `WateringCoordinator` (bounded member state, no
  heap/exceptions/RTTI).
- `irr_wc_ccu` promoted to STATIC; linked into the `wc_ccu` target.
- `tests/unit/test_wc_coordinator.cpp` — 11 tests driving real `irr_vc_t` /
  `irr_pc_t` cores.

### Gate verification

- Full delivery to Done with real cores; lost VC ACK keeps the pump waiting;
  simultaneous requests serialized with separate accounting; conservative lease
  bound forces renew before the PC permit.
- PC-only loss aborts + closes VC; VC-only loss stops PC immediately; uncertain
  closure inhibits the destination; aborted dose never resumes on reconnect.
- Replacement preserves history and requires re-arm; conflicts rejected.
- ASan+UBSan passes all 26 host tests.

### Measured footprint

Coordinator classes add +1496 B flash / 0 B RAM on RP2350 (wc_ccu 2852 B text;
stack-instantiated, no static state).

### Evidence

- `build/reports/s12-evidence.md` (generated; not committed).
- `build/reports/s12-size-report.md` (generated; not committed).

---

## S13 — Scheduling, Moisture Campaigns and Standalone Handover

### Goal

Shared C11 scheduling primitives usable by WC and standalone PC: recurrence +
persisted occurrence claims with missed-occurrence policy and time guards;
bounded moisture doses with post-soak validation and rolling reservations; and
explicit PC-program load/read-back/enable with AUTO/SLAVE handover.

### Results

- `shared/control/scheduler.{h,c}` — recurrence, occurrence claims, missed policy,
  civil/epoch and weekday helpers.
- `shared/control/moisture.{h,c}` — bounded dose + soak + rolling daily cap.
- `shared/control/standalone.{h,c}` — program load/read-back/enable + mode fencing.
- Modules added to `irr_shared_c` and linked into the `pc` target.

### Gate verification

- Calendar/epoch round-trip; daily/weekly/N-days recurrence; night window crosses
  midnight correctly; backwards clock never re-claims; forwards jump skips+counts
  missed (SC19-SC22).
- Dry sensor doses once in window; soak validates target; no premature repeat;
  daily cap bounds repeat watering; stale sensor inhibits (SC16-SC18, SC24, SC66,
  SC68).
- Program valid only after read-back; enabled only explicitly; AUTO requires a
  verified+enabled program; mode change rejected during delivery (SC55-SC56, SC88).
- ASan+UBSan passes all 29 host tests.

### Measured footprint

Scheduler + moisture + standalone add +2388 B flash / 0 B RAM on STM32G030K8
(pc 11512 B text, 24.5% of the 46 KiB app region).

### Evidence

- `build/reports/s13-evidence.md` (generated; not committed).
- `build/reports/s13-size-report.md` (generated; not committed).

---

## S14 — Checks, Maintenance and Local User Interface

### Goal

WC C++17 boot-integrity and check-run coordination with bounded deadlines and
dependency-based readiness; C11 maintenance operations through normal actuator
ownership; and local UI state with a fault-clear vs acknowledgement distinction.

### Results

- `controllers/wc/ccu/check_coordinator.{h,cpp}` — `BootIntegrityCoordinator` +
  `CheckRunCoordinator`.
- `shared/control/maintenance.{h,c}` — fill/blow-out, refill, counters,
  ready-for-power-off.
- `shared/control/calibration.{h,c}` — validated setpoint edits.
- `shared/control/local_ui.{h,c}` — fault condition vs ack, LED priority.
- Modules linked into the `pc` and `wc_ccu` targets.

### Gate verification

- Boot readiness requires all blocking checks; dependency failure degrades the
  dependent scope; deadlines bounded; optional checks do not block. No automatic
  hydraulic startup test.
- Check runs: BUSY, cancellation, reboot -> incomplete (never PASS), skipped/
  unsupported checks listed and never fabricated as PASS.
- Fill/blow-out bounded and dose-free; refill reconciles + preserves consumption;
  counter reset retains lifetime; ready-for-power-off requires stop+flush.
- Calibration rejects order violations and infeasible budgets; valid edits audited.
- Fault ack while condition persists stays inhibited; LED priority preserved.
- ASan+UBSan passes all 33 host tests.

### Measured footprint

- pc (maintenance+calibration+local_ui): +300 B flash / 0 B RAM.
- wc_ccu (check coordinators): +492 B flash / 0 B RAM.

### Evidence

- `build/reports/s14-evidence.md` (generated; not committed).
- `build/reports/s14-size-report.md` (generated; not committed).

---

## S15 — Historical Data, Reports and Query Services

### Goal

Durable telemetry/event/check-run history over the S07 media primitives, bounded
raw-range/cursor and aggregation queries, identity/water/counter preservation,
and retention/eviction with gap-visible partial history on media loss.

### Results

- `shared/data/history.{h,c}` — bounded ring store with wrap/eviction, reboot
  recovery, and CRC-visible gaps.
- `shared/data/query.{h,c}` — range/cursor queries and min/max/mean/count/gap
  bucket aggregation with exact edges.
- `shared/data/persist.{h,c}` — serial/calibration/water/counter/time snapshot
  over the two-slot store.
- Linked into the `wc_ccu` target.

### Gate verification

- Reboot recovery, ring wrap (bounded retention), torn-write and SD-removal gaps
  visible (not fabricated), fast capacity population kept bounded.
- Aggregation on exact bucket edges; invalid samples visible as gaps and never
  averaged; uncertain time preserved separately, never bucketed.
- Identity/counters round-trip; media loss returns defaults with identity_valid
  = false.
- ASan+UBSan passes all 36 host tests.

### Measured footprint

- wc_ccu (history+query+persist+deps): +4076 B flash / 0 B RAM (512 B bss is
  self-check backing only).

### Evidence

- `build/reports/s15-evidence.md` (generated; not committed).
- `build/reports/s15-size-report.md` (generated; not committed).

---

## S16 — Host Update and Recovery Workflow

### Goal

Manifest-driven chunked image transfer with durable progress and explicit
activation states, per-role recovery and safe-output behavior, and
interrupted-transfer/wrong-image rejection.

### Results

- `shared/comm/hash.{h,c}` — CRC-32 content hash (one-shot + streaming).
- `shared/data/update.{h,c}` — staged-transfer state machine over the two-slot
  store + staging region, with durable progress and IDLE/STAGING/ACTIVE states.
- Linked into the `wc_ccu` target.

### Gate verification

- Maintenance ownership required; fixed-hardware roles report UNAVAILABLE;
  wrong role/version/length rejected; hash mismatch rejected at finalize.
- Reboot mid-transfer resumes from durable progress and re-verifies the hash;
  torn chunk does not advance progress (retransmit applies exactly once);
  rejection clears the durable record; begin-after-active is BUSY.
- ASan+UBSan passes all 38 host tests.

### Measured footprint

- wc_ccu (hash + update): +744 B flash / 0 B RAM (+192 B bss is self-check
  backing only).

### Evidence

- `build/reports/s16-evidence.md` (generated; not committed).
- `build/reports/s16-size-report.md` (generated; not committed).

---

## S17 — WC API and Browser Workflows

### Goal

Bounded `/api/v1` HTTP service and accessible UI over the real S12-S16
primitives: System Checks, telemetry charts, log/update flows and SSE resnapshot.

### Results

- `shared/comm/json.{h,c}` — bounded JSON writer + strict parser.
- `shared/net/http.{h,c}` — minimal fixed-route HTTP/1.1 core (bounded, chunked SSE).
- `hal/host/socket.{h,c}` — host POSIX TCP adapter.
- `controllers/wc/ccu/check_run_c_api.{h,cpp}` — extern "C" bridge over the C++ coordinator.
- `controllers/wc/api/wc_api.{h,c}` — `/api/v1` routes wired to history/query/update + check-run bridge.
- `apps/wc_server.c` + `webui/{index.html,app.js,style.css}`.

### Gate verification

- Loopback socket integration: status, check-run start/list/cancel, malformed
  command rejected (400), telemetry aggregation (exact bucket edges), update
  begin/chunk/activate, SSE resnapshot. ASan+UBSan passes all 41 host tests.

### Measured footprint

- No target delta (host-validated; on-target lwIP binding deferred to S19).

### Evidence and limitations

- `build/reports/s17-evidence.md` (generated; not committed).
- Playwright/browser + manual mobile/keyboard acceptance BLOCKED: Node.js is not
  installed in this environment; documented as an open gate, not fabricated.

---

## S18 — Simulator API and Browser Workflows

### Goal

Host-only simulator listener with model edits, fault injection, execution
control (pause/step/speed/reset) and scenario runs; ground truth separate from
WC telemetry; simulator routes excluded from targets.

### Results

- `sim/api/sim_api.{h,cpp}` — world model edits, scoped faults, control, scenarios.
- `apps/sim_server.cpp` (loopback 8081) + `testui/{index.html,app.js,style.css}`.

### Gate verification

- Loopback integration: ground truth, model edit, fault inject/clear, pause
  (no advance), single-step, reset (new generation), scenario run.
- Target route exclusion: no simulator API/mutation symbols in any target ELF.
- ASan+UBSan passes all 42 host tests.

### Measured footprint

- No target delta (host-only).

### Evidence and limitations

- `build/reports/s18-evidence.md` and `build/reports/s18-route-exclusion.md`
  (generated; not committed).
- Playwright/browser + manual mobile/keyboard acceptance BLOCKED (Node.js
  absent); documented as an open gate.

---

## S19 — Consolidate RTOS and Resource Evidence

### Goal

FreeRTOS integration beyond smoke (critical-progress independence, bounded queue
overflow, stalled-worker detection), a resource ledger, and refreshed target links.

### Results

- `tests/rtos/rtos_{progress,overflow,stall}.c` + shared `irr_add_rtos_test`.
- `build/reports/s19-resource-ledger.md` (queue/stack budgets, async-driver list).

### Gate verification

- Control progress independent of a slow I/O task; queue overflow drops excess
  without corruption; stalled worker flagged (no silent bypass). Host 45/45,
  sanitizer 41/41 (rtos excluded from ASan), four target links unchanged.

### Measured footprint / limitations

- No target delta (host RTOS work). Host stack measurements do not replace
  target high-water/interrupt-latency (deferred). Host `configUSE_TIMERS=0`
  (POSIX port timer-daemon hang), documented.

### Evidence

- `build/reports/s19-evidence.md` and `build/reports/s19-resource-ledger.md`
  (generated; not committed).

---

## S20 — Final Acceptance and Handover

### Goal

SC01-SC96 traceability, clean acceptance run, fixture/concurrent-UI exercise,
catalog reconciliation and handover documentation.

### Results

- `build/reports/s20-traceability.md` — 96-case matrix (78 VERIFIED, 18 PARTIAL).
- `build/reports/s20-acceptance.md` — clean rebuild, sanitizer, target memory.
- `tests/integration/test_concurrent.c` — concurrent WC + simulator listeners.
- `docs/blocked-features.md` (S17-S19 additions) and `docs/build.md` (server execs).

### Gate verification

- Host clean rebuild 46/46; sanitizer 42/42; four target links unchanged.
- Concurrent listeners interleave control traffic, history reads and fault
  injection; ground truth stays on the simulator listener.

### Outcome (reported, not counted as passes)

- The 96 file-driven YAML cases and the end-to-end watering loop were completed
  in the follow-up S21 (see below); Playwright blocked (Node.js absent); target
  high-water/interrupt latency, CCU lwIP runtime and datasheet/pin confirmation
  deferred to hardware bring-up.

### Evidence

- `build/reports/s20-traceability.md` and `build/reports/s20-acceptance.md`
  (generated; not committed).

---

## S21 — Behavioral Scenarios and End-to-End Watering Loop

### Goal

Author all 96 requirement scenarios (SC01-SC96) as file-driven cases against the
real controller cores, and tie the schedule/moisture/manual decision primitives
to the `WateringCoordinator` delivery sequencer through a portable end-to-end
watering loop, while keeping every unit/integration/RTOS test passing.

### Results

- 96 behavioral scenarios (98 files: SC37/SC38 split into PC and VC variants)
  authored and passing, covering SC01-SC96 in the plan's section 9 and 11.4.
- `controllers/wc/ccu/watering_loop.{h,cpp}` — `WateringLoop` (portable C++17, no
  heap/exceptions/RTTI): up to 4 plan entries, one per destination; each entry
  carries an optional recurrence schedule and/or moisture campaign; `step()`
  claims a due schedule occurrence or dry-soil dose only after the delivery is
  enqueued (at-most-once), then advances the coordinator; `manualDeliver()` for
  one-shot requests.
- Wired into `irr_wc_ccu` and the `wc_ccu` firmware target; scenario runtime
  gains `loop.init`/`loop.add`/`loop.manual` actions and `loop.*` observations.
- Three integration scenarios (SC097 schedule, SC098 moisture, SC099 manual)
  drive real deliveries to `wc.done` and assert the release counters.

### Gate verification

- Host clean rebuild: 148/148 (40 unit + 3 integration + 4 rtos + 101 scenario
  files).
- Sanitizer (ASan+UBSan, rtos excluded): 144/144.
- Four target ELFs link within memory regions; `watering_loop.cpp` compiles for
  Cortex-M33 in `wc_ccu`.

### Outcome

- SC097-SC099 are integration cases added on top of the 96 requirement scenarios.
- The loop is controller-side only: CCU `main.c` remains a self-check placeholder,
  and exposing manual/schedule/moisture triggers over the HTTP API is a separate
  on-target integration step (lwIP/Pico SDK deferred to hardware bring-up).

### Evidence

- `build/reports/s21-evidence.md` (generated; not committed).

---

## S22 — Fix RTOS Host-Test Shutdown Deadlock

### Goal

The host RTOS tests (`tests/rtos/rtos_{smoke,progress,overflow,stall}.c`)
intermittently hung under `ctest`. `vTaskEndScheduler()` in the FreeRTOS V11.1.0
POSIX port has a shutdown race: `vPortCancelThread()` cancels the idle task and
then `event_signal()` blocks on the idle task's event mutex, while the canceled
idle thread holds that mutex inside `pthread_cond_wait()` and never releases it.
The tick thread (`xTimerTickThreadShouldRun`) is therefore never stopped, so
`main()` stays in `sigwait()` and the test process never exits.

### Results

- All four RTOS tests now terminate by calling `_exit(verdict)` from the
  worker/monitor task once the pass/fail verdict is known, instead of relying on
  `vTaskEndScheduler()` to return control to `main()`.
- `main()` no longer asserts the verdict after `vTaskStartScheduler()`; that code
  is now unreachable because the task exits the process directly.

### Gate verification

- 30/30 clean runs of `rtos_progress` and `rtos_stall` (previously ~30% hang rate).
- Host clean rebuild 148/148 in ~9.5 s; no test hangs.

### Outcome

- The tests still assert the same behaviour (queue overflow, progress
  independence, stalled-worker detection); only the shutdown mechanism changed.
- The POSIX-port `vTaskEndScheduler()` race itself remains in the vendored
  FreeRTOS source; a root-cause patch (cancellation-safe `event_wait`) is
  deferred.

---

## S23 — Browser CORS for the Web UIs

### Goal

The static `webui/` and `testui/` pages call the APIs at `127.0.0.1:8080/8081`
with absolute URLs. The HTTP layer sent no `Access-Control-Allow-Origin` header
and did not handle `OPTIONS`, so a stock browser blocked the cross-origin fetch
from `file://` and the UIs showed "unreachable".

### Results

- `shared/net/http.c` now emits `Access-Control-Allow-Origin: *`,
  `Access-Control-Allow-Methods: GET, POST, OPTIONS`, and
  `Access-Control-Allow-Headers: Content-Type` on every response (including SSE).
- `OPTIONS` preflight is answered with `204 No Content` after the request is
  fully consumed, without routing, so the connection closes cleanly.

### Gate verification

- `tests/unit/test_http.c` grew `test_cors_headers_present` and
  `test_options_preflight` (7/7 unit cases pass).
- Live check: `GET /api/v1/status` and `OPTIONS /api/v1/check-runs` on both
  servers return the CORS headers with no connection reset.
- Host clean rebuild 148/148; sanitizer build compiles.

---

## S24 — Web UI Rebuild + WC Host API Extensions

### Goal

Rebuild `webui/` into the five-section product UI (Dashboard, Control, Diagnostics,
Configuration, History) described by `input_documents/webui.md` and
`input_documents/ui_draft.md`, extend the WC host API so the UI is functional
end-to-end, and add backend + UI acceptance tests. Locked constraints: no build
step (ordered classic `<script>` tags, `file://`-safe), all mutations `POST` with
identifiers in the JSON body/query (the router is exact-match, no path parameters),
and an in-memory host model (never fabricated device reads).

### Results

- **Host model** (`controllers/wc/api/wc_api.c` + new `wc_api_util.h`): file-scope
  `wc_host_model_t` (uptime/battery/flow/capacity, mode, pump, 4 valves, watering
  mode, schedule, 8 lanes, degraded) seeded in `irr_wc_api_init`. Pure helpers
  (`wc_parse_hhmm`, `wc_query_str`, enum string mappers, channel mappers) live in
  a `static inline` header so they are unit-testable without widening the public
  header.
- **New routes**: `GET /telemetry/current`, `GET/POST /control` + `/control/{mode,pump,valves}`,
  `GET/POST /config/{watering,schedule,lanes}`, `GET /config/zones` (read-only stub),
  `GET /history/logs` (channel/cursor/limit pagination via `irr_query_range`),
  `GET /history/export` (bounded CSV/JSON). `/status` gains `degraded`; the SSE
  snapshot gains `mode` and `watering_active`.
- **Frontend**: `webui/index.html` shell + `js/` split into `i18n.js` (en/ru),
  `api.js`, `state.js` (SSE reconnect snapshot), eight components and five section
  modules, with a hash router in `app.js`. English UI with Russian strings retained
  in the ru dictionary.
- **Tests**: `tests/unit/test_wc_api_json.c` (helper boundaries),
  `tests/integration/test_wc_api.c` (per-route happy path, mutation→GET round-trip,
  400/404 paths, pagination, export), `tests/integration/test_concurrent.c`
  (control-vs-checkrun serialization).
- **Docs**: `plans/API.md` route/schema table updated; `README.md` manual-run
  section describes the five sections; `docs/blocked-features.md` records the
  Playwright fallback (Node still absent).

### Gate verification

- `cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug -DIRR_WARNINGS_AS_ERRORS=ON`
  and `cmake --build build/host --parallel` clean.
- `ctest -L unit` 41/41, `ctest -L integration` 3/3; full suite 149/149.
- Playwright specs are authored under `webui/` (`package.json`, `playwright.config.js`,
  `tests/acceptance.spec.js`) but cannot run without Node; the SC59/SC60/SC79-SC84
  browser gates stay open in `docs/blocked-features.md` and coverage falls back to the
  C integration suite plus manual `file://` checks.

### Outcome

- The host API remains a stub over an in-memory host model; invalid readings degrade
  to `null`/`unknown`. Zone editing and watering-config persistence (`config_store`)
  are deliberately deferred to later steps.

---

## S25 — Two WC Build Options (Sim + Target) and Pico SDK CCU

### Goal

Split the project into two build options: (1) a **simulation platform** on the
host (watering-schedule core, Web UI, RS-485 codec, configs, logs, simulated
hardware) and (2) a **target firmware** build with the full HAL + SDK stack for
compile and RAM/FLASH checks — the RP2350 CCU now links the Pico SDK, FreeRTOS,
lwIP and the cyw43 WiFi driver instead of the previous non-FreeRTOS placeholder.

### Results

- **Two CMake presets** (`CMakePresets.json`): `sim` (host, Debug, tests) and
  `target` (cross, MinSizeRel, size-gated). `README.md` documents both.
- **Pico SDK vendored** into `third_party/pico-sdk` (tag 2.1.1) with the
  `cyw43-driver` and `lwip` submodules initialized (`git submodule update --init`).
- **CCU rebuilt on the real stack** (`firmware/CMakeLists.txt`): `wc_ccu` is now
  an `add_executable` under `pico_sdk_init()` linking `pico_cyw43_arch_lwip_sys_freertos`
  + `pico_stdlib`, with `irr_attach_freertos(wc_ccu CM33_NTZ)`, a CCU
  `FreeRTOSConfig.h` (`hal/mcu/rp2350/freertos/`), `lwipopts.h`
  (`hal/mcu/rp2350/lwipopts.h`) and a `controllers/wc/ccu/main.c` that inits
  stdio/cyw43/FreeRTOS and runs the WC core self-checks.
- **Toolchain relocation fixes** (`cmake/toolchains/arm-none-eabi.cmake` +
  `cmake/toolchains/specs/nosys.specs`): the Debian cross-gcc keeps newlib under
  `.../arm-none-eabi/newlib`, so the specs file is exposed via a repo-local `-B`
  dir and the Cortex-M33 multilib `-L` is added for the Pico SDK link; the
  `-ffreestanding -fno-builtin` pair moved from the shared toolchain flags into
  the STM32G0 targets so the Pico SDK (hosted newlib) does not inherit it.

### Gate verification

- `cmake --preset sim && cmake --build --preset sim` clean; `ctest` 149/149.
- `cmake --preset target && cmake --build --preset target` clean. Size gate:

  | Target | Flash | RAM | headroom |
  | --- | --- | --- | --- |
  | pc | 11812 / 47104 B (25%) | 4512 / 8192 B (55%) | 44% |
  | vc | 9040 / 14336 B (63%) | 4640 / 8192 B (56%) | 43% |
  | wc_psu | 7472 / 14336 B (52%) | 4532 / 8192 B (55%) | 44% |
  | wc_ccu | 304900 / 4194304 B (7%) | 275492 / 524288 B (52%) | 47% |

### Outcome / deferred

- The CCU image now proves the full stack compiles and links within the RP2350
  regions; on-target WiFi credentials and the lwIP-bound HTTP/SSE server remain
  hardware bring-up work (the main task is a compile-level init only).
- TinyUSB and btstack submodules are intentionally not initialized (USB/BLE
  unused); the RP2350 FreeRTOS integration needs a later pass for the real task
  set (bus master, storage worker, HTTP/SSE).

---

## S26 — Simulator Web UI

### Goal

Rebuild `testui/` into the two-panel device-tree / properties simulator described
by `input_documents/simui.md`, back it with a new host-only in-memory topology +
hydraulic pressure-propagation model, extend the simulator API to expose and mutate
that model, and persist the configured structure to a JSON fixture. Update
`README.md`, `implementing.md`, `plans/API.md` and `FILE-INDEX.md`.

### Results

- `sim/world/topology.{h,cpp}` — configurable topology (mandatory WC, up to 4 PCs
  seeded with one, four fixed irrigation lines each, 0–30 VCs per line) with
  `makeDefaultTopology()`, `findLine`/`findVc`, `addVc`/`removeVc` (contiguous
  1-based renumbering on remove).
- `sim/world/environment.{h,cpp}` — `SimEnvironment::propagate`: a VC reports
  pressure only when its PC pump is on (and not pump-faulted), its line valve is
  open, the line is not broken, and `physical_sim` is enabled.
- `sim/world/topology_io.{h,cpp}` — strict JSON (de)serialization over the bounded
  shared writer/parser plus host-only `fopen` fixture I/O (not subject to
  `IRR_HTTP_MAX_BODY`). Added `irr_json_end_object_value` to the shared reader for
  nested objects.
- `sim/api/sim_api.{h,cpp}` — 10 new `/api/v1/topology*` routes (GET, settings,
  wc/pc/line/vc mutations, vc add/remove, save/load); `irr_sim_api_set_fixture_path`;
  pressure recomputed on read, after each mutation and in `tick`; `reset` also resets
  the topology to defaults. `apps/sim_server.cpp` gains an optional `--fixture <path>`
  argument.
- `testui/` rebuilt into a two-panel tree/properties UI (`index.html`, `style.css`,
  `js/{api,tree,properties,app}.js`): toolbar (pause/step/reset/speed, physical_sim,
  save/load, scenario), device tree with expand/collapse and per-line VC add/remove,
  and per-object property forms + fault checkboxes; no build step, `file://`-safe.
- Tests: `tests/unit/test_simui_topology.cpp` (seeding, VC bounds/renumbering,
  pressure matrix, JSON round-trip, malformed/out-of-range rejection, file round-trip)
  and `tests/integration/test_simui_api.c` (route shape, mutation→GET round-trips,
  vc add/remove + 30-VC bound, unknown-id 404, malformed 400, save→load).
- Docs: `plans/API.md` §2 (routes + fixture schema), `README.md` §3, `FILE-INDEX.md`,
  and this entry.

### Gate verification

- `cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug -DIRR_WARNINGS_AS_ERRORS=ON`
  and `cmake --build build/host --parallel` clean.
- `ctest -L unit` 42/42, `ctest -L integration` 4/4; full suite 151/151
  (42 unit + 4 integration + 4 rtos + 101 scenario files).
- `cmake --preset target && cmake --build --preset target` clean — no topology/
  simulator symbols leak into target ELFs (the new code is `irr_sim`/`irr_sim_api`,
  host-only).

### Outcome

- The topology + pressure model is an approximation (pressure presence, not flow
  conservation); the mass-balance `HydraulicSystem` remains the source of truth for
  scenario physics. Adding more than one PC is deferred (per simui §4). Browser/
  Playwright acceptance remains blocked (Node.js absent), covered by the C
  integration suite plus manual `file://` checks.

### Evidence

- `build/reports/s26-evidence.md` (generated; not committed).

---

## S27 — Sim ↔ WC Model Bridge

### Goal

Make the simulator Web UI (8081) drive the physical state that the TIS Web
FrontEnd (8080) reflects, and vice-versa for pump/valve, while keeping the
simulator strictly host-only (target firmware never links it). Consolidate the
two host servers into one process with two listeners.

### Results

- `controllers/wc/api/wc_api.h/.c` — added `IRR_WC_MAX_VALVES`,
  `irr_wc_world_t` (projected capacity/pump/valves/degraded only) and an optional
  host-only `irr_wc_world_source_t` seam with `irr_wc_api_set_world_source`.
  `wc_refresh_world()` projects the registered source into `g_wc.model` at the
  top of `/status`, `/telemetry/current`, `/control` (GET) and `/events`;
  `/control/pump` and `/control/valves` delegate to the source when set (unknown
  valve id → 404) and fall back to the unchanged stubs otherwise.
- `sim/world/wc_projection.{h,cpp}` — pure `irr::projectWcView` implementing the
  field mapping (capacity clamp 0..100 with a zero-capacity invalid guard, pump
  running/available vs `fault_pump`, valve open/available vs `fault_break`,
  coarse `degraded` across WC/PC/line faults).
- `sim/api/sim_api.{h,cpp}` — `irr_sim_api_world_read/set_pump/set_valve` over
  `g_topo` (mutations run `SimEnvironment::propagate`).
- `apps/sim_wc_server.cpp` — replaces `apps/wc_server.c` and
  `apps/sim_server.cpp`: one process, two listeners (8080 WC+webui, 8081
  sim+testui), a single-threaded `select()` loop, and the bridge registered via
  `irr_wc_api_set_world_source`. `start.sh`/`stop.sh` now use the single
  `sim_wc_server` pid.
- Tests: `tests/unit/test_simui_wc_projection.cpp` (capacity clamp, pump, valve,
  degraded, empty-PC guard) and `tests/integration/test_wc_sim_bridge.c`
  (sim→WC capacity/pump/degraded, WC→sim pump/valve, unknown-valve 404).
- Docs: `README.md`, `plans/API.md` (field-mapping table + bridge note),
  `plans/ARCHITECTURE.md`, `plans/BUILD.md`, `docs/build.md`, `FILE-INDEX.md`,
  and this entry.

### Gate verification

- `cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug -DIRR_WARNINGS_AS_ERRORS=ON`
  and `cmake --build build/host --parallel` clean.
- `ctest -L unit` 43/43, `ctest -L integration` 5/5; full suite 153/153
  (43 unit + 5 integration + 4 rtos + 101 scenario files). Existing
  `test_wc_api`/`test_concurrent`/`test_sim_api`/`test_simui_api` unchanged
  (no world source registered → stub path byte-for-byte identical).
- `cmake --preset target && cmake --build --preset target` clean — no sim/
  projection symbols leak into target ELFs (`wc_projection.cpp` is `irr_sim`,
  host-only; the `wc_api.c` additions are guarded by the unset-source fallback).

### Outcome

- The projection is presence/level, not flow physics: `flow_ml_min`,
  `battery_pct` and `uptime_s` remain WC stubs. `degraded` is a coarse
  "any fault" signal. Browser/Playwright acceptance remains blocked (Node.js
  absent), covered by the C integration suite plus manual `file://` checks.

### Evidence

- `build/reports/s27-evidence.md` (generated; not committed).

## S28 — Sim ↔ WC VC/Topology Projection

### Goal

Make the simulator's VC inventory visible to the TIS Web UI **Configuration →
Zones** step: add a second read-only projection (the network/VC tree) on top of
the S27 physical-field projection, and give every sim VC a unique serial
(`VC-0001`, `VC-0002`, …) so the tree is legible.

### Results

- `sim/world/topology.{h,cpp}` — added `irr::nextVcSerial` (max `VC-%04d`
  numeric suffix + 1, minimum 1; removals leave gaps but a live serial is never
  reused). `makeDefaultTopology()` now seeds its four default VCs with distinct
  serials `VC-0001`..`VC-0004` via a running counter. `handle_topology_vc_add`
  computes `nextVcSerial(g_topo)` *before* `addVc` and stamps the new VC.
- `controllers/wc/api/wc_api.h` — added `IRR_WC_MAX_LINES`/`IRR_WC_MAX_VCS_PER_LINE`,
  `irr_wc_vc_t`, `irr_wc_topology_t`, and a 4th optional `read_topology` callback
  on `irr_wc_world_source_t` (backward-compatible: existing `= {}`/`memset`
  registrations leave it null).
- `sim/world/wc_projection.{h,cpp}` — added `irr::projectWcTopology`: `configured`
  always true, `pcs[0]`'s lines (id 1..4) with their VCs (id, serial, `online`)
  bounded by `IRR_WC_MAX_VCS_PER_LINE`; empty-PC guard projects zero lines.
- `sim/api/sim_api.{h,cpp}` — added `irr_sim_api_world_read_topology` over `g_topo`.
- `controllers/wc/api/wc_api.c` — `wc_read_topology` helper; `handle_config_zones`
  rewritten to emit the projected tree (`{"configured":true,"zones":[{"id":n,
  "vcs":[...]},…]}`) with a real JSON writer, an 8192-byte stack buffer and an
  `overflow → 500` guard, while keeping the byte-for-byte `{"configured":false,
  "zones":[]}` stub when no source is registered.
- `apps/sim_wc_server.cpp` / `tests/integration/test_wc_sim_bridge.c` — register
  `read_topology = irr_sim_api_world_read_topology`.
- `webui/js/sections/configuration.js` — render each zone as a network heading
  plus its VC list (`VC <serial>`) instead of a `JSON.stringify` dump;
  `webui/js/i18n.js` gained `config_network`/`config_vc` (en + ru).
- Tests: `test_simui_wc_projection.cpp` (`test_wc_topology_projection`), a
  distinct-serial + `nextVcSerial` assertion in `test_simui_topology.cpp`, and
  `test_wc_sim_bridge.c` (`test_sim_vc_add_to_wc_zones`, VC add on line 4 →
  `VC-0005` visible under zone 4). All additions live in existing executables,
  so the CTest count is unchanged.
- Docs: `README.md`, `plans/API.md` (§1 zones schema + §2 topology projection),
  `FILE-INDEX.md`, and this entry.

### Gate verification

- `cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug -DIRR_WARNINGS_AS_ERRORS=ON`
  and `cmake --build build/host --parallel` clean.
- `ctest --test-dir build/host --output-on-failure --no-tests=error` green:
  43 unit / 5 integration / 4 rtos / 101 scenario = 153/153. Existing
  `test_wc_api`/`test_concurrent` unchanged (no source registered → `/config/zones`
  stub path byte-for-byte identical).
- `cmake --preset target && cmake --build --preset target` clean; no
  `projectWcTopology`/`nextVcSerial`/`read_topology` symbols in any target ELF
  (all new code is `irr_sim`/`irr_sim_api`/`wc_api.c`, host-only; the `wc_api.c`
  additions are guarded by the unset-source fallback).

### Outcome

- The projection is read-only: the sim UI remains the source of truth for VC
  topology; WC→sim VC mutations are out of scope, and `GET /api/v1/devices` is
  unchanged. The system-level "max 32 VCs total" bound is not enforced by this
  host bridge. Browser/Playwright acceptance remains blocked (Node.js absent),
  covered by the C integration suite plus manual `file://` checks.

### Evidence

- `build/reports/s28-evidence.md` (generated; not committed).

## S29 — RS-485 Network Discovery → WC Model

### Goal

Replace the S28 direct `projectWcTopology` projection with a real RS-485
network: each simulator VC runs the actual `irr_vc_t` controller core on a
simulated bus, the WC discovers the VCs over the wire (HELLO → serials →
address assignment) and commands them (OPEN/CLOSE) over the same bus, and the
WC builds its own network tree and configuration from the discovered inventory.

### Results

- `shared/comm/message.{h,c}` + `codec.c` — added `IRR_MSG_HELLO`,
  `IRR_MSG_HELLO_ACK` (serial), `IRR_MSG_OPEN`, `IRR_MSG_CLOSE`,
  `IRR_MSG_STATUS`, `IRR_MSG_STATUS_ACK` (open), all within the 32-byte codec
  budget; `codec.c` round-trip tests extended.
- `sim/world/rs485_network.{h,cpp}` (new) — owns an `irr_bus_t` (master + one
  node per VC), one real `irr_vc_t` core per `g_topo` VC, an on-wire discovery
  search (broadcast HELLO, collect `HELLO_ACK` serials with an inter-frame idle
  gap, then `irr_discovery_assign`), a command path (`applyOpen`/`applyClose`
  send link frames over the bus and drive the VC valve state machine), and a
  `snapshot()` that fills `irr_wc_topology_t` (id/serial/`online`/`open`) purely
  from the discovery result.
- `sim/api/sim_api.{h,cpp}` — `g_network` resynced on init and after
  `/topology/vc/add|remove`, `/topology/load`, and control `reset`; stepped in
  `irr_sim_api_tick`; `irr_sim_api_world_read_topology` now reads the discovery
  snapshot instead of the projection.
- `controllers/wc/api/wc_api.{h,c}` — `irr_wc_vc_t` gained `open`;
  `handle_config_zones` emits `open`; `handle_config_lanes_get` derives one lane
  per discovered network when a source is present (stub otherwise).
- `sim/world/wc_projection.{h,cpp}` — `projectWcTopology` removed (the S27
  physical projection is unchanged).
- Tests: `test_rs485_network.cpp` (discovery snapshot, OPEN/CLOSE over the bus,
  empty network), `test_codec.c` (new message round-trips), and the bridge
  integration test asserts the discovery-derived zones/lanes.

### Gate verification

- `cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug -DIRR_WARNINGS_AS_ERRORS=ON`
  and `cmake --build build/host --parallel` clean.
- `ctest --test-dir build/host --output-on-failure --no-tests=error` green:
  44 unit / 5 integration / 4 rtos / 101 scenario = 154/154. Existing
  `test_wc_api`/`test_concurrent` unchanged (no source registered → stub path).
- `cmake --preset target && cmake --build --preset target` clean; no
  `Rs485Network`/`applyOpen`/`projectWcTopology` symbols in any target ELF
  (all new code is `irr_sim`/`irr_sim_api`/`wc_api.c`, host-only).

### Outcome

- The WC now learns the VC inventory over RS-485 rather than reading `g_topo`
  directly; the sim's `g_topo` remains the source of truth for *physical*
  topology (which VC exists and on which line), injected as the WC's network
  config during `resync`. The per-VC valve state (`open`) is a real `irr_vc_t`
  output driven by OPEN/CLOSE over the bus (unit-tested); the line-level
  hydraulic pressure model is unchanged, and the schedule-driven watering loop
  is not yet wired into the live HTTP surface.

### Evidence

- `build/reports/s29-evidence.md` (generated; not committed).

---

## S30 — WC Web UI gap closure (PC/VC discovery, tank fullness, network panel, per-VC config, history/maintenance/watering wiring)

Implements `plans/wc-webui-implementation-plan.md` (T1–T11). The full gap
analysis is in `plans/wc-webui-gap-plan.md`.

### Changes

- **T1 — device role in discovery:** `shared/comm/message.h` adds
  `irr_dev_role_t` and extends `irr_msg_hello_ack_t` to `{serial, role}`;
  `codec.c` packs/unpacks the role byte (payload 5 bytes, total 10, within the
  32-byte budget). `test_codec.c` round-trips the role.
- **T2/T3 — one bus for all PCs + VCs:** `Rs485Network` now discovers every
  `topo.pcs[*]` (role=PC) and every VC of every line (role=VC) on one bus,
  assigning sequential addresses with the role carried separately (D5 fallback,
  avoids `discovery.c` regressions). `irr_wc_topology_t` gains `pc_count`/`pcs[]`,
  `address` on VCs, `wc_fault_rs485`, and a flat `net_vcs[]` (all-PC) view capped
  at `IRR_WC_MAX_VCS` (32).
- **T4 — `/devices` + `/network`:** `handle_devices` reports real discovered
  PCs/VCs + `found` counts; new `GET /api/v1/network` reports bus health
  (`ok|degraded|fault`) and per-node status. Stub paths are unchanged.
- **T5 — tank capacity/fullness:** `irr_wc_world_t` carries `capacity_ml`/
  `water_ml` (projected in `projectWcView`), emitted by `/telemetry/current`
  and rendered in the Status Card.
- **T6 — network panel:** `webui` renders a Network status panel + per-PC/VC
  rows with online/offline classes (i18n EN+RU).
- **T7 — per-device sensors:** `irr_wc_vc_t`/`irr_wc_net_vc_t` carry sensor
  readings (validity-gated), filled from `VcState`; `GET /api/v1/telemetry/devices`
  renders on Diagnostics.
- **T8 — per-VC config:** bounded (≤32) store in `wc_api.c` keyed by serial;
  `GET/POST /api/v1/config/vc` (subset-patch, `serial` in body, unknown serial
  → 404 when a source is registered) + a Configuration UI card.
- **T9 — watering history/usage:** `IRR_HISTORY_CH_WATERING` channel;
  `GET /api/v1/history/usage` aggregates retained watering records; rendered in
  History.
- **T10 — maintenance:** file-scope `irr_maintenance_t`; `POST
  /api/v1/maintenance/fill|blowout|load` + `GET /api/v1/maintenance` (exclusive
  ownership via `irr_maint_begin`); Maintenance control in the UI.
- **T11 — WateringLoop wired:** host-only `WateringLoop` runtime in `sim_api.cpp`
  (commissioning + supervisor + coordinator + loop), fed by the WC watering
  schedule via `irr_wc_api_get_watering_cfg` and the discovered network, stepped
  from `irr_sim_api_tick`, applying `VcOpen`/`VcClose` to the RS-485 network.
  Run state is exposed via `GET /api/v1/watering/status`. PC pump/valve behavior
  stays in the hydraulic sim (D2: no `irr_pc_t` core on the bus yet).

### Gate verification

- `cmake --preset sim && cmake --build --preset sim` clean; `ctest` 154/154.
- `cmake --preset target && cmake --build --preset target` clean; no
  `Rs485Network`/`applyOpen`/`syncWatering`/`stepWatering`/`handle_network`/
  `handle_telemetry_devices`/`handle_config_vc`/`handle_history_usage`/
  `handle_maintenance`/`read_watering_status` symbols in any target ELF
  (all new code is `irr_sim`/`irr_sim_api`/`wc_api.c`/`webui`, host-only).

### Deviations

- D5 fallback (sequential addresses + role reported) instead of role ranges:
  the D5 ranges (`VC 0x10..0x2F`) exceed `IRR_BUS_MAX_NODES` (32) and would
  regress the S06 discovery tests; the fallback is explicitly sanctioned by the
  plan.
- "unknown serial → 404" for `/config/vc` is enforced only when a world source
  is registered (a "known" serial requires a discovered inventory); the no-source
  round-trip test exercises upsert + validation instead.
- D6 tank fullness stays sourced from `topo.wc.tank_*_ml` (per the plan's
  default); the raw PC `LEVEL` sensor remains a follow-up.

---

## S31 — RS-485 Node Runtime (decode → dispatch → step → encode)

Implements `plans/rs485-runtime-plan.md` Phase A plus the target-portability
slice of Phase B. The goal is one portable C11 on-wire loop shared verbatim by
the firmware and the simulator, replacing the sim's hand-rolled VC dispatch and
giving `main.c` a real command loop to grow into.

### Changes

- `hal/include/byte_link.h` — `irr_byte_link_t` seam (`tx`/`rx_available`/
  `rx_read`/`idle`): the only hardware-dependent thing the runtime touches.
- `shared/comm/stream_parser.{h,c}` — incremental byte-stream framer. Link
  frames carry no length field, so the inter-frame idle gap is the delimiter;
  a partial frame times out and resyncs (CRC/overflow), emitting a decoded
  `irr_link_frame_t` or an error.
- `shared/comm/node_runtime.{h,c}` — `irr_node_t`: drain RX → parser → address
  filter (`irr_link_frame_is_for`) → `apply` callback → pack/queue response →
  TX on idle. Controller-agnostic (the `apply` callback bridges to a core).
- `shared/comm/master_runtime.{h,c}` — `irr_master_t`: encode/queue a command
  frame with session/sequence (`irr_master_send`/`irr_master_send_msg`), and
  drain RX into a decoded response message (the bus-owner side of the loop).
- `shared/comm/message.h` + `codec.c` — PC command catalog added:
  `IRR_MSG_PC_START` (valve/volume/deadline/permit), `IRR_MSG_PC_STOP`,
  `IRR_MSG_PC_RENEW`, `IRR_MSG_PC_STATUS` + `IRR_MSG_PC_STATUS_ACK`
  (state/fault/dose_complete), all within the 32-byte codec budget.
- `shared/comm/bus_byte_link.{h,c}` — `irr_byte_link_t` over the virtual
  `irr_bus_t` (sim/host); passive, so the engine drives `irr_bus_step()`.
- `controllers/vc/vc_node.{h,c}` — VC dispatch binding (`irr_vc_node_apply`):
  HELLO→HELLO_ACK(serial,role), OPEN/CLOSE→`irr_vc_command`, STATUS→
  STATUS_ACK(open). Added to `irr_vc`.
- `controllers/pc/pc_node.{h,c}` — PC dispatch binding (`irr_pc_node_apply`):
  HELLO→HELLO_ACK(role=PC), PC_START→`irr_pc_start`, PC_STOP→`irr_pc_stop`,
  PC_RENEW→`irr_pc_renew`, PC_STATUS→PC_STATUS_ACK. Added to `irr_pc`.
- `hal/include/uart_driver.h` + `hal/mcu/uart_byte_link.{h,c}` — the UART/RS-485
  driver seam (`set_de`/`tx_busy`/`tx_byte`/`rx`) and a byte-link adapter over it
  (asserts DE on TX, idle = not transmitting).
- `third_party/stm32g0/` — vendored STM32G0 LL (usart/gpio/rcc/bus/dma/pwr/utils)
  + CMSIS device/core headers, wired into the STM32 firmware targets and
  compiled for Cortex-M0+.
- `hal/mcu/stm32g0/uart_driver_stm32g0.c` — real (polling, LL-only) RS-485 driver
  over `irr_uart_driver_t`, pin-muxed from `input_documents/` (PC: USART1
  PA9/PA10/PA12; VC: USART1 PA2/PA3/PA1), selected per-target via
  `IRR_RS485_PINMAP_PC`/`IRR_RS485_PINMAP_VC`; strong `irr_platform_uart_driver()`.
  Not hardware-verified.
- `controllers/pc/main.c`, `controllers/vc/main.c` — the task now runs the real
  loop when a driver is present: `irr_node_tick()` → `irr_pc_step()`/`irr_vc_step()`
  every 1 ms; `pc_node.c`/`vc_node.c`/`uart_byte_link.c`/`uart_driver_stm32g0.c`
  are compiled into the target images.
- `sim/world/rs485_network.cpp` — VC nodes now run through `node_runtime` and
  the master through `master_runtime` over `irr_bus_t`; the hand-rolled
  `sendCommand` decode/dispatch is removed. Discovery (trie) and `applyOpen`/
  `applyClose` semantics are unchanged.
- `hal/mcu/node_exercise.h` — `irr_node_runtime_selfcheck()` drives one node
  against a scripted in-memory byte link; wired into the four target `main.c`
  files so the runtime is linked and measured. `stream_parser.c`/`node_runtime.c`
  added to every firmware target.
- `controllers/wc/ccu/ccu_runtime.{h,cpp}` + `controllers/wc/ccu/main.c` — the
  portable CCU main cycle: `CcuRuntime` owns commissioning + device supervisor +
  watering coordinator + watering loop + boot-integrity checks; `ccu_main_task`
  now ticks it every 1 ms via a dual C/C++ bridge (`irr_ccu_runtime_tick`). The
  RS-485 bus master, HTTP/SSE server and PSU UART remain separate hardware-bound
  tasks.

### Tests

- `tests/unit/test_node_runtime.c` — one VC node over `irr_bus_t`: HELLO→
  HELLO_ACK, OPEN→STATUS(open)→CLOSE→STATUS(closed), foreign-address ignored.
- `tests/unit/test_rs485_runtime.c` — master + 4 VC nodes over `irr_bus_t`:
  unicast addressing, STATUS/STATUS_ACK round-trip, corruption → resync.
- `tests/unit/test_pc_node.c` — master + 1 PC node over `irr_bus_t`:
  HELLO_ACK(role=PC), PC_START→PRIMING, PC_STATUS→STATUS_ACK, PC_STOP→COASTING.
- `tests/unit/test_uart_byte_link.c` — a node over `uart_byte_link` + a mock
  UART driver: HELLO→HELLO_ACK with DE asserted, and NULL-driver safety.
- `tests/unit/test_ccu_runtime.cpp` — `CcuRuntime` boot readiness and a
  manual-delivery step producing the `VcOpen` command.

### Gate verification

- Host non-scenario suite 58/58 (49 unit + 5 integration + 4 rtos).
- Firmware cross-build + size gate clean: node runtime + stream parser + uart
  byte-link + role bindings + the STM32G0 polling driver + the CCU runtime now
  link into all four images (vc 11464 B flash 80% / 4956 B RAM 60.5%; headroom
  ≥ 39%; wc_ccu 308408 B flash / 278300 B RAM).

### Deviations / deferred

- The STM32G0 driver is a minimal polling USART (no DMA/ISR, HSI16 clock, no PLL);
  on-wire verification and DE-turnaround timing measurement remain hardware
  bring-up. It is real register code, not a fabricated-passing stub.
- The CCU bus master (discovery + poll over RS-485), the lwIP HTTP/SSE binding,
  the PSU UART and the storage worker are not yet created as tasks; `ccu_main_task`
  ticks the runtime with no bus feedback and applies no command on target.
- PC pump/valve behavior stays in the hydraulic sim (D2: no `irr_pc_t` core on
  the `irr_bus_t` yet); the sim drives VCs over the virtual bus via `node_runtime`.
- The per-peer retry/dedupe supervisor (`irr_link_t`) is still applied by the
  caller (CCU coordinator), not baked into `master_runtime`.

---

## S32 — Host CCU harness: hardware → host substitutes

Implements `plans/host-ccu-harness-plan.md`. The CCU application now runs on the
host with portable substitutes for every peripheral, so the full watering +
diagnostics + persistence cycle is testable (and speed-runnable) without
silicon.

### Changes

- `hal/include/hal.h` — portable HAL seam: `irr_hal_now_us()` (sim time on host,
  SysTick/RTC on target) and `irr_hal_tick_interval_us()` (1 ms beat).
- `hal/host/hal_host.{h,c}` — host clock/timer implementation: a settable
  virtual `now_us` and configurable beat interval (`irr_hal_host_set_now`).
- `hal/host/file_media.{h,c}` — "files instead of flash": wraps an `irr_media_t`
  (backing buffer owned by the caller) with POSIX load/save, so the WC
  config/history/update backing can survive process restart.
- `sim/api/sim_api.{h,cpp}` — `irr_sim_api_set_speed(double)` and
  `irr_sim_api_now_us()` accessors (the speed field already existed behind the
  `/api/v1/control` JSON route).
- `apps/sim_wc_server.cpp` — `--speed <n>` CLI preset (x1/x2/x10) applied at
  startup; the same multiplier is also settable at runtime via
  `POST /api/v1/control {"action":"speed","speed":<n*1000>}`.

### Tests

- `tests/unit/test_file_media.c` — file save/load round-trip, missing-file,
  truncated-file (torn image) handling.
- `tests/unit/test_sim_speed.cpp` — tick advances `now_us` by `step_dt_us * speed`
  (x10 == 10·x1) and a zero/negative multiplier is rejected.

### Gate verification

- Host non-scenario suite 60/60 (51 unit + 5 integration + 4 rtos).
- Firmware cross-build + size gate unchanged (all new code is host-only and not
  linked into the four MCU images).

### Deviations / deferred

- The host CCU "harness" is the existing `sim_wc_server` (real HTTP + virtual
  RS-485 bus + watering loop + speed); it is now extended with the `--speed`
  preset and a file-backed storage primitive, but the WC `config_store`/`history`
  backing is not yet wired to `file_media` (still the in-memory `g_wc.backing`) —
  wiring persistence across restart is the next step.
- Real WiFi/cyw43, PSU UART, and MCU flash remain hardware bring-up.

---

## S33 — CCU integration: full dose cycle + persistence + target bus master

Closes the "logic yes, integration no" gap from S32: the watering coordinator's
commands are now actually applied and its feedback actually collected.

### Host integration (the testable core)

- `sim/world/rs485_network.{h,cpp}` — PCs now run their real `irr_pc_t` core on
  the virtual bus (like VCs), with a deterministic peripheral projection
  (pressure/flow/tank/pulses). Added `applyPcStart/Stop/Renew`, `pcFeedback`
  (terminal / dose-complete / dose-ul) and `vcMoisturePct`.
- `sim/api/sim_api.cpp:stepWatering` — dispatches **all** `WcCmdKind`s (was only
  VcOpen/VcClose; PcStart/PcStop/PcRenew/VcRenew were dropped), fills the full
  coordinator `Feedback` (VC open/close from the bus, PC terminal/dose from the
  PC core), and passes real soil-moisture telemetry + a day index.
- Fixed a role-qualification bug: WC-side PC serials are `| 0x80000000`, so
  `Rs485Network::findPcBySerial` now matches either form (VCs were unaffected).
- `tests/integration/test_dose_cycle.c` — drives the sim until three 5 ml
  schedule doses complete end-to-end over the bus (VC open → PC start → deliver
  → PC stop → VC close → accounted 3×5000 ul) and every VC is closed again.

### Persistence (files instead of flash)

- `controllers/wc/api/wc_api.{h,c}` — `irr_wc_api_persist_load/save(path)`:
  load/save the whole durable backing (config slots + history + update stage)
  through `hal/host/file_media`, rebuilding the config-store/history/update
  views on load. `irr_wc_api` links `irr_hal_host_io`.
- `apps/sim_wc_server.cpp` — `--persist <path>` (load at startup, save on
  SIGINT/SIGTERM); the serve loop now ticks the sim on a 10 ms select timeout so
  the world advances in real time even with no clients (at `--speed N`, N×).
- `tests/unit/test_wc_persist.c` — save/load byte-identical round-trip and
  missing-file semantics.

### Target integration (compile/size-checked only)

- `controllers/wc/ccu/ccu_runtime.{h,cpp}` — C bridge extended with
  `irr_ccu_order_t` (the full PC delivery order), commissioning helpers
  (`add_device`/`bind_destination`/`arm`/`note_link`), and `irr_ccu_runtime_tick`
  now outputs the order for PC commands.
- `controllers/wc/ccu/main.c` — the CCU task now drives the portable
  `irr_master_t` over the UART byte-link: it collects `STATUS_ACK` /
  `PC_STATUS_ACK` into feedback, maps the returned command to wire frames, and
  records honest boot checks (identity pass; config-from-flash and on-wire
  address assignment still deferred). A provisional static inventory stands in
  until a SET_ADDRESS discovery protocol exists.
- `firmware/CMakeLists.txt` — `wc_ccu` now links `master_runtime.c` +
  `uart_byte_link.c`; size gate unchanged (7 % flash / 53 % RAM).

### Gate verification

- Host non-scenario suite 62/62 (52 unit + 6 integration + 4 rtos).
- Firmware cross-build + size gate clean (wc_ccu 309432 B flash).

### Still deferred (documented, hardware/protocol-bound)

- Pico SDK UART driver for the CCU (`irr_platform_uart_driver()` returns NULL).
- On-wire SET_ADDRESS / discovery address assignment (message catalog gap).
- Config load from flash and WiFi/lwIP/HTTP bind on target.

---

## S34 — Integrate unwired modules (host clock + moisture campaign)

Implements `plans/integrate-unwired-modules.md`: wires two audited-but-dormant
pieces into the real path; the rest are documented as deferred with concrete
blockers (see plan).

### Phase 1 — host clock seam

- `sim/api/sim_api.cpp` — the sim now drives `irr_hal_host_set_now(g_sim.now_us)`
  each tick and `irr_hal_host_set_tick_interval(g_sim.step_dt_us)` at init, so
  `irr_hal_now_us()` / `irr_hal_tick_interval_us()` are a live second view of the
  sim clock (previously dead).
- `sim/CMakeLists.txt` — `irr_sim_api` links `irr_hal_host_io`.
- `tests/unit/test_hal_clock.c` — `irr_hal_now_us()` tracks `irr_sim_api_now_us()`
  and scales with `--speed`.

### Phase 2 — moisture campaign through the sim

- `controllers/wc/api/wc_api.h/.c` — `irr_wc_watering_cfg_t` gains
  `moisture_enabled` + `humidity_target_pct`; the model seeds `moisture_enabled
  = false`, `irr_wc_api_get_watering_cfg` copies both, and `/api/v1/config/watering`
  GET/POST round-trip `"moisture_enabled"`.
- `sim/api/sim_api.cpp` — `syncWatering` folds the new fields into its
  fingerprint and, when enabled, fills each entry's `irr_moisture_config_t`
  (dose = portion×1000 ul, dry = target−10%, wet = target, soak 30 min, daily cap
  4×dose); `stepWatering` converts VC moisture percent → permille (the campaign's
  units) and provides a reading even while idle (first discovered VC).
- `tests/integration/test_moisture_dose.c` — a dry VC (30% < 50% dry) triggers a
  moisture release and a delivered dose.

### Deferred (documented in the plan, not faked)

Telemetry wire path, `irr_link_t` supervisor, on-wire discovery/address-assignment,
PSU loop, check-run/storage on target, and the vestigial `host_adapter` /
`codec_json` / `wire_budget` modules.

### Gate verification

- Host non-scenario suite 64/64 (53 unit + 7 integration + 4 rtos).
- Firmware cross-build + size gate clean (wc_ccu unchanged 309432 B).

---

## S35 — Finish integrating the unwired modules

Completes `plans/integrate-unwired-modules.md` (all remaining items).

### Telemetry wire path (tested)

- `controllers/vc/vc_node.{h,c}` — `irr_vc_node_ctx_t` gains a live soil-moisture
  reading; `irr_vc_node_apply` answers `IRR_MSG_TELEMETRY` with a TELEMETRY
  response (device id + permille value + quality).
- `sim/world/rs485_network.{h,cpp}` — `vcMoisturePct` now reads moisture **over
  the wire** (`readTelemetry`: send TELEMETRY, drain the master RX), and the VC
  node context mirrors the sensor each beat.
- `tests/unit/test_rs485_runtime.c` — TELEMETRY request/response round-trip
  (30% → 300 permille, valid quality).

### SET_ADDRESS / discovery primitive (tested)

- `shared/comm/message.h` + `codec.c` — `IRR_MSG_SET_ADDRESS` / `IRR_MSG_SET_ADDRESS_ACK`
  with a 1-byte address payload.
- `shared/comm/node_runtime.{h,c}` — the runtime rebinds `node->addr` on
  SET_ADDRESS and invokes an optional transport rebind hook; `irr_node_set_rebind`.
- `shared/comm/bus_byte_link.{h,c}` — `irr_bus_byte_link_rebind` moves the link
  to the new bus slot.
- `tests/unit/test_rs485_runtime.c` — master sends SET_ADDRESS, the node rebinds
  and answers STATUS at the new address.

### Target firmware loops now run their controllers (compile-checked)

- `controllers/wc/psu/psu_runtime.h` + `psu_controller.cpp` — C bridge over the
  C++ `PsuController`; `psu/main.c` now resets and steps it each beat with
  sampled rail/battery/temperature inputs (was self-check + idle only).
- `controllers/pc/main.c` — instantiates and feeds `standalone`, `calibration`,
  `local_ui` and `maintenance` (fault reporting + dose consumption) in the loop.
- `controllers/wc/ccu/main.c` — `irr_platform_config_load()` seam drives boot
  check 2, and `irr_ccu_checkrun_mark_incomplete()` records an interrupted
  check-run on boot; `check_run_c_api.cpp` is now linked into `wc_ccu`.

### Vestigial code

- Removed `shared/comm/host_adapter.{h,c}` + `tests/unit/test_host_adapter.c`
  (redundant with `bus_byte_link`). `codec_json` and `wire_budget` remain as
  unit-tested utilities (the latter is used by the SC06 acceptance scenario).

### Still deferred (documented, hardware/protocol-bound)

- Full on-wire discovery sweep: SET_ADDRESS exists, but nodes need unique
  provisional boot addresses before a multi-drop discovery.
- `irr_link_t` retry supervisor in the CCU loop: the coordinator already
  re-emits unacknowledged commands, so a separate transport retry is redundant
  there (the supervisor remains used by the scenario runner).
- Pico SDK UART driver, config-from-flash, WiFi/lwIP/HTTP bind on target.

### Gate verification

- Host non-scenario suite 63/63 (52 unit + 7 integration + 4 rtos).
- Firmware cross-build + size gate clean (wc_ccu 309612 B; pc/vc/psu unchanged).

---

## S36 — Node identity from flash + on-wire discovery

### Per-node RS-485 identity in local flash

- `shared/comm/node_identity.{h,c}` — fixed 16-byte record (magic + serial +
  role + address + CRC24) stored in a reserved NOR flash region; `make` /
  `valid` / `load` / `store`.
- `apps/node_id_builder.c` — host builder that writes the record into a flash
  image at a reserved offset (or prints it as hex); a fleet is programmed with
  unique addresses without recompiling.
- `hal/mcu/stm32g0/flash_identity_stm32g0.c` — read-only NOR media over the
  memory-mapped internal flash identity region (strong `irr_platform_flash_media`).
- `controllers/{pc,vc}/main.c` — boot resolves the identity: a valid flash
  record wins, else the compile-time constant (`*_DEFAULT_SERIAL` /
  `*_DEFAULT_ADDRESS`). Both targets now link `node_identity.c` (+ `media.c`
  for PC, which previously lacked it).
- `tests/unit/test_node_identity.c` — store/load round-trip, blank fallback,
  CRC corruption rejection.

### On-wire discovery (uses the unique flash addresses)

- `shared/comm/master_runtime.{h,c}` — `irr_master_receive_from` reports the
  frame source address so a master can learn a responder's bus address.
- `controllers/wc/ccu/ccu_runtime.{h,cpp}` — `irr_ccu_runtime_address(serial)`
  looks up a commissioned device's address.
- `controllers/wc/ccu/main.c` — replaces the provisional static inventory with
  a real HELLO discovery sweep: broadcast HELLO, collect HELLO_ACKs (serial +
  role + source address), commission each responder, and bind VCs to sequential
  destinations. Because nodes carry unique flash addresses, no SET_ADDRESS is
  needed at bring-up.

### Gate verification

- Host non-scenario suite 64/64 (53 unit + 7 integration + 4 rtos).
- Firmware gate clean: pc 14772 B (31%), vc 11744 B (81%), wc_ccu 309692 B (7%).

### Still hardware-bound (documented, not faked)

- Pico SDK UART driver (`irr_platform_uart_driver` weak → NULL on CCU), the
  STM flash *write* driver (the builder writes; firmware reads via memory map),
  config-from-flash (weak `irr_platform_config_load` seam), and WiFi/lwIP/HTTP
  bind on the RP2350 target.

---

## S37 — WebUI update: 9-section UI + per-zone irrigation + full control surface

Implements `plans/1793046562332-webui-update-plan.md` (Phase 1–3). Supersedes the
S30 5-section UI and closes the `webui2.md` gaps against the per-zone irrigation
model (D9) and the WC/PC/VC control operations.

### Frontend (Phase 1)

- `webui/index.html` — 9-item nav (Dashboard · Control · Watering · Diagnostics ·
  Configuration · Maintenance · History · System Checks · Updates) + 4 new section
  containers + ordered `<script>` tags for the new section/component files.
- `webui/js/app.js` — registers `watering/maintenance/system-checks/updates`
  routes; header date/time boxes (`#header-date`/`#header-time`) alongside the
  footer.
- `webui/js/sections/watering.js` — watering mode/schedule/lane cards moved out of
  Configuration (Phase 1 built on the global config), plus per-zone irrigation
  cards + manual start/stop/abort.
- `webui/js/sections/maintenance.js` — tank status (`op`, `capacity_ul`,
  `available_ul`, `commissioned_ul`, `ready_for_power_off`, `empty_tank_fault`)
  + fill/blow-out/load, moved out of Control.
- `webui/js/sections/system-checks.js` — check-runs with Minimal/Medium/Maximum
  preset check-id lists (system.md §5 stage matrix).
- `webui/js/sections/updates.js` — role picker + file upload (CRC-32 content hash
  matching `shared/comm/hash.c`) + progress + activate.
- `webui/js/sections/control.js` — watering run state, pump selection
  (auto/main/reserve), PWR1/PWR2 power lines + ready-for-power-off.
- `webui/js/sections/diagnostics.js` — active-fault list grouped by controller
  (WC/PC/VC fault flags) + RS-485 network + exchange stats + error logs.
- `webui/js/sections/configuration.js` — network/per-VC/controller-settings.
- `webui/js/sections/dashboard.js` + `components/status-card.js` — overall
  OK/Wrn indicator + environmental gauges (pressure/lx/°C) from the first online
  VC + reserve gauge.
- `webui/js/sections/history.js` — watering-journal card (channel=watering).
- `webui/js/components/settings.js`, `zone-config.js` — controller settings +
  per-zone irrigation/zone-editing cards.
- `webui/js/i18n.js` — en/ru keys for all new sections/labels.
- `webui/style.css` — green accent for the Watering section + header boxes.

### Backend (Phase 2 + Phase 3 core)

- `controllers/wc/api/wc_api.h` — `irr_wc_vc_t`/`irr_wc_net_vc_t` gain the five
  VC fault flags (valve/pressure/temp/light/**moisture**); `irr_wc_pc_t` gains the
  six PC fault flags + `flow_ml_min`/`delivered_ml`/`pressure_in/out_pa`/
  `active_pump`/`pump_cycles`/`pump_runtime_s`; `irr_wc_topology_t` gains WC
  peripheral faults (config_flash/oled/buzzer) + exchange statistics
  (crc_errors/retries/last_valid_response_age_us); `irr_wc_world_t` gains
  pressure/active-pump. New world-source callbacks (`set_power`, `poweroff`,
  `set_pump_select`, `reset_stats`, `watering_cmd`, `zone_cmd`) + the
  `irr_wc_zone_cmd_t` zone-mutation command.
- `controllers/wc/api/wc_api.c` — new routes + handlers:
  - `GET/POST /config/settings` (D6): WC CCU/PSU tolerance/alarm/calibration +
    timing, with a persisted diagnostic-mode toggle in a second two-slot config
    store appended to the durable backing.
  - `GET/POST /config/zones`: per-zone irrigation list (`irrigation`) is
    field-additive to the legacy topology tree; POST subset-patches one zone.
  - `POST /config/zones/add|remove|retype` + `/config/zones/vc/replace|reassign`
    (D4): forwarded to the world model and resynced.
  - `POST /watering/start|stop|abort` (D3): optional `vc_serial`/`line_id` target,
    reconciled with the host `WateringLoop` supervisor.
  - `POST /control/pump/select`, `POST /control/power`, `POST /control/poweroff`,
    `POST /stats/reset`.
  - `/network` now emits `wc_faults`, per-node `fault_flags`, `stats`, and
    per-PC flow/pressure/pump resource state.
  - Per-zone store (`g_zones[36]`) + idempotent `zones_seed()` migration from the
    legacy `config/watering`/`config/lanes` (task #29) so the UI never shows empty
    config.
- `sim/world/topology.h` — `VcState.fault_moisture_sensor`; `PcState.fault_flow` +
  `active_pump` (serialized in `topology_io.cpp`, injectable via `/topology/vc|pc`).
- `sim/world/rs485_network.{h,cpp}` — `snapshot()` fills the new fault/flow/
  pressure/pump fields + exchange stats; runtime pump cycles/runtime, delivered
  volume, and CRC/retry counters are accumulated in `step()`; `resetStats()`.
  `/topology/vc` + `/topology/pc` now resync the network so injected faults are
  immediately visible to the WC.
- `sim/api/sim_api.{h,cpp}` + `apps/sim_wc_server.cpp` — the six new world-source
  callbacks (power, poweroff, pump-select, stats-reset, manual watering, zone
  mutation) wired through to `g_topo`/`g_network`/`g_watering`.
- `controllers/wc/ccu/watering_loop.h` — `kMaxEntries` 4 → 36 (32 VC + 4 VC-less
  lines, D9/D10); `wc_coordinator.cpp` handles `vc_serial == 0` (line-only)
  deliveries by skipping the VC open/lease/isolate phases.
- D7: `sim/api/sim_api.cpp` keeps a rolling per-VC sensor ring (`sample_sensors()`
  every simulated second) + `irr_sim_api_world_read_sensor_history`; `/history/
  telemetry` accepts `device`/`sensor` and buckets the ring.
- D11: `fault_flow`/`fault_pressure_diff` (leak → PRESS2 drop > 5% span) derive in
  `Rs485Network::step()`; `fault_moisture_timeout` tracked in `stepWatering`; all
  surface in `/network` fault_flags + set `degraded` + emit `EVENT` entries via
  `wc_log_fault_events` (pull-based onset diff).

### Gate verification

- `cmake --preset sim && cmake --build --preset sim` clean; `ctest` 165/165.
- `cmake --preset target && cmake --build --preset target` clean; no `Rs485Network`/
  new `handle_*`/`irr_sim_api_world_*`/`zone_*`/`g_zones`/`g_settings`/`resetStats`/
  `sample_sensors`/`wc_log_fault_events` symbols in any target ELF (all new code is
  `wc_api.c`/`irr_sim`/`irr_sim_api`/`webui`, host-only). `wc_ccu` 309828 B flash /
  286380 B RAM (54%, headroom 45%).
- New integration coverage: `test_wc_api.c` (config/settings round-trip +
  validation, config/zones irrigation, no-source 404s for forwarded routes) and
  `test_wc_sim_bridge.c` (settings, zone add/remove, manual watering, pump-select/
  power/stats-reset, network stats + injected moisture-sensor fault, sensor
  history, pressure-diff diagnostic, fault→event log). `test_dose_cycle.c` now
  covers the four-destination (3 VC lines + VC-less line 4) cycle.

### Deviations / deferred

- Per-zone irrigation is exposed on `GET/POST /config/zones` as a field-additive
  `irrigation` array alongside the legacy topology tree (rather than replacing the
  tree), so the existing `config/zones` consumers and the `configured` field stay
  byte-compatible.
- `/config/zones/retype` is a registered route but a no-op: the physical model has
  no network-type field to retype.
- `flow_ml_min`/`delivered_ml`/`pump_cycles`/`pump_runtime_s`/`PRESS1`/`PRESS2` are
  runtime-derived and live on the RS-485 `PcNode` (not the editable `PcState`);
  only `fault_flow`/`active_pump` are editable/serialized on `PcState`.
- D7 per-device/sensor telemetry history is implemented: the sim keeps a rolling
  per-VC sensor ring (`sample_sensors()` on every simulated second) and
  `GET /history/telemetry?device=&sensor=` buckets it via a new
  `read_sensor_history` world-source callback. The durable history ring remains
  the scalar channel (unchanged).
- D11 abnormal monitoring is implemented end-to-end: no-flow (`fault_flow`) and
  PRESS1/PRESS2 mutual-difference (`fault_pressure_diff`, > 5% span on leak) are
  derived per PC in `step()`; moisture-timeout (`fault_moisture_timeout`) is
  tracked in `stepWatering` against `max_duration_s`. All three surface in
  `/network` fault_flags, set `status.degraded`, and emit `EVENT` history entries
  on onset via a pull-based diff (`wc_log_fault_events`).
- D10 VC-less-line volume delivery is implemented: `syncWatering` adds a
  line-only `WateringEntry` (`vc_serial = 0`) for each empty line, and
  `WateringCoordinator` skips the VC open/lease/isolate phases for it, metering
  flow on the PC's own line valve. `test_dose_cycle` now accounts four
  destinations (3 VC lines + line 4).
- D12 `IRR_RECUR_MONTHLY` is still not wired: the host `WateringLoop` consumes the
  legacy global watering config for its schedule entries; the per-zone
  schedule (period/weekday_mask/interval/`interval_basis`) is stored and editable
  via `/config/zones` but not yet bound to a monthly recurrence.

---

## S38 — Single RS-485 bus, per-VC flower-valve watering, autonomous operation

Hardens the watering model against the physical topology: all PCs and VCs share
one RS-485 interface, each VC is a flower-watering valve on its own hydraulic
line (independent of other VCs on the same or different lines), and watering runs
from the controller tick with no web client in the loop.

### Findings (no code, already correct)

- **One RS-485 bus**: `Rs485Network::resync()` puts the master, every PC and every
  VC on a single `bus_`; `controllers/wc/ccu/main.c` drives one `irr_master_t` on
  one UART. Discovery is role-aware over that single bus.
- **Autonomous watering**: on the CCU, `ccu_main_task` runs `irr_ccu_runtime_tick`
  on its own `for(;;)` beat (collect bus feedback → step the loop → apply the
  command) independent of HTTP; in the simulator, `irr_sim_api_tick` → `stepWatering`
  does the same. The web UI only configures/observes; nothing gates on a client.

### Changes

- **Per-VC watering**: `sim/api/sim_api.cpp` `syncWatering()` now commissions every
  discovered VC and binds each to a unique destination (0..N-1 in `net_vcs` order),
  then creates one `WateringEntry` per VC (previously one per line, first VC only —
  which dropped the second VC on a line and collided destinations). VC-less lines
  get one line-only entry per (PC, line), derived from `net_vcs` across all PCs.
- **Destination/valve decoupling**: `DeliveryRequest` and `WateringEntry` gain a
  `valve_index` (the PC's line outlet 0..3). The destination is now a pure watering
  target; the PC outlet comes from `valve_index`, not `destination - 1`. Updated
  `stepWatering`, `irr_ccu_runtime_tick`, and the manual-watering path to use it.
- **Multi-PC correctness**: entries reference the owning PC (`pc_id`), not always
  `pcs[0]`.
- **Capacity**: `kMaxDevices` 16 → 40 (32 VC + 4 PC + PSU on one inventory) and
  `kMaxDestinations` 32 → 36 (32 VC + 4 VC-less lines).

### Gate verification

- `cmake --preset sim` + build clean; `ctest` 165/165 (dose-cycle now expects five
  destinations — four VCs plus the VC-less line 4; schedule-open asserts five
  claimed schedules).
- `cmake --preset target` clean; no new host-only symbols; `wc_ccu` 309844 B flash
  / 287764 B RAM (54%, headroom 45%).

---

## S39 — Remaining implementation plan (Tasks 1–3, 6–12, 22–23, 25, 27)

Implements `plans/remaining-implementation-plan.md`. Host tasks are verified
end-to-end; firmware tasks are compile/size-gated with hardware gates recorded
in `docs/blocked-features.md`.

### Docs and WebUI (Task 27, 1)

- Extracted the WebUI update plan into `plans/1793046562332-webui-update-plan.md`
  and replaced the inline copy in `plans/irrigation-system-plan.md` with a
  pointer; `plans/GUIDE.md` now lists S01–S38 plus both new plan files.
- Extracted the host static-file handler into `apps/static_files.{h,c}` (same
  gzip-sibling + `..` guard), shared by `sim_wc_server` and the new
  `tests/integration/test_webui_serve.c`. The test builds a minified dist tree
  with `tools/minify.py`, checks the three representative files + `.gz`
  siblings, gzip serving, plain serving, and traversal 404. The plan status and
  build docs are reconciled.

### Watering/config model (Tasks 10–12, 25)

- `shared/control/scheduler.{h,c}`: `IRR_RECUR_MONTHLY`, `day_of_month`,
  `irr_days_in_month`; month-end clamping for days 29–31.
- `sim/api/sim_api.cpp`: per-zone schedules bind to `WateringLoop` entries when
  authored (`explicit_schedule`), with the legacy global schedule as fallback;
  the fingerprint covers the zone schedules. `/watering/status` exposes the
  bound plan (`recur`/`day_of_month`).
- `sim/world/topology.*` + `wc_api`: line `network_type` (line/trunk/pyramid),
  strict JSON round-trip, `POST /config/zones/retype` (int or string body),
  and `network_type` in the zone/line projections.
- `wc_api`: new two-slot zone region (`IRR_WC_API_ZONE_*`) with packed 44-byte
  records + CRC24; persisted after every zone mutation, loaded on init/persist
  load, and a valid region suppresses legacy seeding.
- `PcState.level_ml/level_valid` + PC `TELEMETRY`; `Rs485Network::readPcLevel`;
  `/telemetry/current` sources tank fullness from a valid LEVEL reading and
  reports `level_valid`, falling back to the WC tank model when stale.

### Communication checks and sim faults (Tasks 9, 8)

- Check `6` (`COMM_LOAD`) evaluates `irr_wire_budget_compute` for 32 VC at
  115200 and records `poll_cycle_us`/`lease_us`/`utilization_permille`; it fails
  at an unrealistic baud (2400) and the check-run list carries the numbers.
- `Rs485Network` gained per-node `DriverFaults`: RX overrun (real parser
  overflow + idle resync), DE turnaround delay, teardrop abort, and ADC latency
  (delayed/stale moisture). `POST /topology/driver-faults` toggles them.

### Storage and provisioning (Tasks 23, 22)

- `hal/host/sd_file_media.{h,c}` + a 144000-slot (100 days at 1/min) long-term
  history ring; every durable append writes the hot FRAM ring and the SD ring.
- `shared/net/http`: generic chunked begin/send/end; `/history/export` streams
  bounded pages from the SD ring (CSV/JSON) instead of building one buffer.
- `shared/control/provisioning.{h,c}`: bounded credential state machine,
  validation, AP/connected/fault status and URL display; `wc_api` persists
  SSID/passphrase in a two-slot NET region and serves
  `GET/POST /config/network` (passphrase never returned). Configuration and
  Dashboard render a URL/QR placeholder.

### Firmware (Tasks 2, 3, 6, 7)

- STM32G0 static allocation: `configSUPPORT_STATIC_ALLOCATION=1`,
  dynamic=0, heap=0, `heap_4.c` not linked, `hal/mcu/freertos/static_memory.c`
  provides idle/timer memory, and each app uses `xTaskCreateStatic` (256 words).
- Buffer budget documented in `docs/resource-budgets.md`; the STM32 LL UART is
  polled with no staging ring (`IRR_UART_RX_RING_BYTES=0`; 82 B minimum if an
  IRQ ring is added).
- PC audit removed `scheduler`, `moisture`, `standalone` and `calibration`
  (self-check-only); `vc` keeps `record`/`config_store` for its identity
  self-check (documented deferral).
- CCU Phase C: `hal/mcu/rp2350/uart_driver_pico.c` (UART1 GP8/GP9, DE GP7, IRQ
  RX ring) and the four-task set (bus master, HTTP, PSU, storage). HTTP/PSU/
  storage are explicit compile-level "not wired" tasks; no fabricated success.

### Gate verification

- `cmake --preset sim && cmake --build --preset sim` clean; firmware size gate
  clean: `pc` 11888/47104 B flash, 3324/8192 B RAM; `vc` 11280/14336, 3316/8192;
  `wc_psu` 8700/14336, 2828/8192; `wc_ccu` 310788/4 MiB, 288292/512 KiB
  (45% RAM headroom).
- `ctest --test-dir build/host` 169/169: 56 unit, 8 integration, 4 rtos, 101
  scenarios. New coverage: `test_webui_serve`, `test_rs485_driver_faults`,
  `test_provisioning`, `test_sd_history`, monthly scheduler tests, zone persist
  (torn write), level telemetry, retype, comm-load and streaming export.

### Deviations / deferred

- CCU HTTP/SSE, PSU UART protocol and durable storage stay "not wired" until
  WiFi credentials/pins/media are confirmed on silicon; the image compiles and
  passes the size gate.
- The host SD substitute is byte-addressable (`erase_size 1`); a real SD medium
  needs a block-aware history layer.
- `irr_wc_api` remains host-only (file media + 3.4 MiB SD backing), so the CCU
  does not link the product HTTP route table yet.
