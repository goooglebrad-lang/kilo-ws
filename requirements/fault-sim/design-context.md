# Fault Experiment Design Context

Status: planned architecture input, 2026-11-14. Source basis:
`input_documents/system.md` §§5,8; `input_documents/sim.md` §5;
`input_documents/simui.md` items 3,8-13; existing FLT-T-001..004.
The following coverage matrix is not an approved diagnosis or hardware redesign.

| Boundary | Candidate supported modes to qualify | Required causal observation |
| --- | --- | --- |
| Power | mains loss, brownout, per-rail loss, shared-rail failure | Effective rail -> controller reset/input quality -> local outputs; preserve external PC supply distinction |
| Mechanical/hydraulic | pump off/ineffective, valve stuck open/closed/leaking, line break/resistance, empty tank | Physical flow/pressure/volume -> installed measurements -> controller stop/inhibition |
| Sensor | missing, stale, stuck, out-of-range, bias, delayed sampling | Signal/quality/age -> tolerance/plausibility decision, not direct fault-latch assignment |
| Communication | dropped/corrupted/delayed bytes, simultaneous TX, overrun, early/late DE, stale/duplicate response | Actual parser/link/controller input and freshness/lease expiry, not a UI communication flag alone |
| Storage | read/program/erase failure, tear boundary, sync error, corruption, media removal/full | Backend result/reopened bytes -> storage recovery -> disarmed/uncertain state |
| Controller | isolated restart/watchdog/heartbeat loss | Boot-session change, volatile-state reset, durable recovery and unaffected neighbors |

Qualification must enumerate actual implemented target/mode combinations and reject
the rest. Candidate sensor faults apply only to installed sensors; VC downstream
pressure is model truth, not VC telemetry on the fixed source hardware. Shared
rail, bus, tank and PC hydraulic paths create common-cause scope; per-zone UI
selection must not narrow a real shared hazard.

Open, unapproved decisions: precedence when a stuck-sensor override meets a sensor
disconnect; whether hydraulic faults combine additively or require an explicit
model; exact brownout/reset thresholds; detector latency bounds; injection removal
recovery policy. Use named bounded parameters and explicit combination rejection
until resolved. No invented physical threshold or automatic fault clearing is
authorized. A detector cannot establish unobservable mechanical feedback merely
because the simulator knows true valve position.

Evidence shall contain run/generation, seed, target, boundary, mode/parameters,
effective/removal times, affected inputs/quality, diagnosis and output trace,
expected outcome and actual verdict. Existing implemented flag/driver tests are
not proof of all matrix combinations or on-target detectability.
