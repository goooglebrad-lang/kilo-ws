# Simulator Architecture Context

Status: planned architecture input, 2026-11-14. Requirements SIM-F-012..015 and
SIM-T-010..013 extend, not certify, existing implementation claims. Conflict
resolutions in this file are proposals, not approved decisions.

## Source And Boundary Map

Authoritative intent: `input_documents/system.md` §8 (complete portable control,
automatic world model, operator edits, file scenarios, at least 50 cases, file media),
`input_documents/sim.md` §§1-10 and `input_documents/simui.md` items 1-13.
Hardware constraints: `input_documents/{wc,pc,vc}.md`. Existing implementation:
`sim/{engine,world,scenario,api}/`, `controllers/{wc,pc,vc}/`, `hal/host/`.
Design context: `plans/{host-ccu-harness-plan,rs485-runtime-plan,gpt_plan}.md`,
`docs/{ARCHITECTURE,SYSTEM-DESIGN,TESTING,STORAGE}.md`.

| Subsystem | Owns | Must not own |
| --- | --- | --- |
| Fixture/config loader | Versioned physical layout, identities, initial conditions and supported capabilities | Product commissioning approval |
| Virtual clock/event owner | Monotonic/civil clocks, seeded randomness, stable ordering and bounded stepping | HTTP-request-driven advancement |
| Controller instances | Shared application state machines, policy, safety and diagnosis | Hidden access to world truth |
| World | Tank, pumps, lines, outlets, soil, environment and physical faults | Firmware diagnosis or command success |
| Peripheral adapters | Observability, conversion/quality/latency, serial timing and file-media operations | A second independent watering policy |
| Scenario runner | Timed external actions, independent assertions, run isolation and verdict | Editing internal fault latches to manufacture a pass |
| Test UI/API | Fixture/input editing, execution requests and truth/observation display | Product settings/actuation bypass |
| Product UI/API | Real product commands and controller snapshots | Simulator-only fault/time controls |
| Recorder/report | Canonical trace, hashes, coverage and replay bundle | Replacing actual results with expected values |

Candidate event phases are external actions, byte/rail delivery, controller service,
actuator/world update, sensor sampling and observations. Their exact ordering,
especially a stop and renewal at the same instant, requires explicit approval and
regression vectors; this list does not silently select an implementation algorithm.

## Conflicts And Open Scenarios

| Ref | Source conflict / risk | Proposed handling, not approved |
| --- | --- | --- |
| S-01 | system §3 default has two VCs; simui default has four (2/1/1/0) | Name two distinct fixtures; do not rewrite either source or claim they are identical |
| S-02 | simui allows 0-30 VCs per line and future PCs; system caps VCs at 32 overall; rs485_network.cpp resync currently caps creation | Product fixture has at most 32 total and no silent truncation; larger/multi-PC fixtures are explicitly exploratory, not expanded product support |
| S-03 | simui demands VC pressure; VC hardware has moisture/light/temperature and valve voltage but no pressure sensor | Display derived hydraulic pressure as model-only; expose controller pressure only where hardware supports it. No sensor addition is proposed |
| S-04 | Mandatory WC workbench tree conflicts with real PC-only source configuration | Keep a workspace root if useful, but no running WC/VC in the standalone execution fixture |
| S-05 | sim.md projection makes direct pump/valve mutations convenient; SIM-T-001 requires commands/snapshots | Qualify current projections as seams, not target parity; normal actuation goes through controller command paths. Forced physical defects are separate explicit injections |
| S-06 | sim.md claims bit-serial discovery; SYSTEM-DESIGN §1.6 says simulator serialization masks reply race | Use contention-realistic adapter tests and COM-T-016 before qualifying discovery |
| S-07 | host harness plan contains both full-host completion claims and pending task wiring / speed multiplied into time increments | Require trace-equivalence and declared task mocks, not completion labels, as parity evidence |

Unresolved scenario semantics requiring approval include add/remove powered device
during watering, partially applied fixture edits, resume after sensor-override removal,
multiple simultaneous faults, reset while a media operation is in flight, civil-time
jumps across schedule windows, counter rollover and deterministic equal-time events.
Safe acceptance is no automatic re-arm, no hidden controller reset on ordinary
property refresh, stale generation rejection and explicit outcome uncertainty.

## Coverage Allocation

At least 50 distinct behavior-assessed cases are required by SIM-F-014/SIM-T-004.
The following allocation is a proposed minimum planning baseline, not a claim that
existing SC files already satisfy it. Each case needs preconditions, external
conditions, timed actions, expected outputs/timing, negative-actuation assertions,
requirements and supported fixture/capability classification.

| Coverage family | Minimum distinct cases | Required examples |
| --- | --- | --- |
| Topology/discovery/commissioning | 8 | default, PC-only, 32 VCs, duplicate address, duplicate serial, missing/replaced node, simultaneous responders, over-capacity |
| Watering policy | 8 | manual, daily, weekly, moisture, disabled zone, overlap, missed window, repeat cycles |
| Protocol/authority | 8 | malformed/old version, retry/dedup, stale session, stale STOP, lease/renew loss, mixed role, diagnostic attach, owner conflict |
| Hydraulic/sensor behavior | 8 | empty tank, pump stuck-off, valve stuck-open, break, leak, meter loss, sensor stale/range, soil lag |
| Power/reset/safety | 6 | mains loss, shared rail loss, CCU loss, PC reboot, VC reboot, safe restart without dose replay |
| Storage/history/configuration | 8 | tear, sync failure, corrupt CRC, incompatible layout, full media, removal, stale revision, recovery/export gap |
| Workbench/reproducibility | 4 | pace-independent replay, paused reads, generation reset, invalid fixture/browser validation |
| Total | 50 | Boundary and repeated-cycle variants must test distinct behavior, not duplicate names |

Run default, standalone and maximum fixtures where applicable; document why an
inapplicable combination is excluded. Each safety hazard needs a no-actuation or
bounded-shutdown oracle observing controller outputs, not merely a UI indicator.
Numerical dose/mass tolerances and timing limits are named model/profile parameters
with provenance, not fabricated laboratory measurements.

## CI Acceptance And Realism Limits

Required logical lanes: strict schema/unit tests; adapter/component tests; headless
50-case campaign; test-UI browser checks; sanitizer-enabled host checks where
supported; target compile/size gates; separately reported hardware qualification.
Each lane must identify dependencies and explicit unsupported/skipped results.
Use the repository's actual build/test commands only after checking configured
targets; a default target-enabled configure requiring an absent ARM compiler is
not evidence of a host test failure or a successful host campaign.

Replay bundle: run ID, source/build hashes, model/schema version, initial fixture,
seed, civil-time validity, monotonic origin, timing/physics profile, initial media
hashes or copies, ordered external actions, canonical observations, assertions,
final media hashes and logs. Redact secrets. Byte-identical canonical traces apply
within the declared deterministic platform/numeric model; cross-platform tolerance
and normalization require a documented comparison rule.

The model can verify software ordering and reaction to prescribed faults. It
cannot alone prove RF reception, analog accuracy, actual UART ISR latency/DE timing,
electrical bus behavior, real flash/SD power-loss semantics, pump/valve leakage,
soil calibration or MCU resource headroom. Those remain explicit hardware gates.
