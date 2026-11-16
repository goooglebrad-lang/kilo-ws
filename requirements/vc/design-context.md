# VC Design Context

## Status and Sources

Primary: [VC source](../input_documents/vc.md),
[WC source](../input_documents/wc.md) §3, and
[system source](../input_documents/system.md) §§1-2,5-7.
Supporting interpretation: `docs/capability-matrix.md` (D06/D07),
`docs/blocked-features.md`, `plans/irrigation-system-plan.md` §§3-4 and
`plans/gpt_plan.md` §3.5. New requirements are planned. Policy refinements are
pending user approval; no new hardware is proposed.

VC-F-001 retains its stable ID and legacy test_vc reference but is deprecated by
VC-F-004: its phrase "sensed position" is incompatible with the source pin inventory.
The historical test is not evidence of a physical position sensor. Apply the
evidence distinctions in VC-F-004/VC-T-005 when qualifying target behavior.

## User Goals and Responsibility Boundaries

| User goal / owner | Behavior | Requirements |
| --- | --- | --- |
| Water one plant or group / actuator owner | One valve, addressed control, bounded energization, honest command/electrical status | VC-F-002, VC-T-007 |
| Use soil feedback / sensor acquisition | Powered soil measurement with warm-up, per-installation calibration and freshness | VC-F-003, VC-T-006 |
| Locate service problem / diagnostics | Supply, sensor and switched-voltage faults without false mechanical certainty | VC-F-004, VC-T-005/009 |
| Recognize local status / indication | Existing LED patterns for link, drive, startup and failure | VC-F-005 |
| Replace a node / identity service | Persistent serial/address, unique provisioned routing, interrupted-write recovery | VC-T-008, WC-F-010 |

The VC owns immediate output/lease and local electrical evidence. The PC owns
common pressure/flow and pump/outlet protection. The WC owns plant/group mapping,
water allocation, moisture policy, per-serial calibration/resource history and
system diagnosis. No VC-local schedule, plant volume meter, pressure sensor,
coil-current sensor or valve-position switch exists in the source hardware.
PC/VC application code remains portable C11 with FreeRTOS and STM32 LL adapters.

## Fixed Channel and Evidence Matrix

| Existing channel | Observation / use | Does not establish |
| --- | --- | --- |
| PA11 valve drive | Requested PWM/enable to MOSFET | That the valve physically moved |
| PA0 switched voltage | Calibrated load-side voltage with supply/ADC quality | Coil current, winding continuity or watertight closure without additional circuit evidence |
| PA12 supply voltage | Supply warning/trip evaluation | Battery state of charge or power-source identity |
| PA6 supply + PA7 soil ADC | Powered/off-state soil electrical response and calibrated soil indicator | Per-plant water delivered, actual volumetric water content without calibration, separate enclosure leak sensor |
| PA5 light ADC | Installed light sensor signal | Pressure or hydraulic state |
| DS18B20 via listed alternate pins | Valid 1-Wire temperature with identity/integrity | Generic UART serial sensor or correctness of unresolved alternate pin map |
| RS-485/LED | Addressed command/status and operator indication | A command ACK as mechanical completion |

## Detectability and Acceptance Matrix

| Scenario | Permitted conclusion | Acceptance criterion / missing input |
| --- | --- | --- |
| Command off, low switched voltage | De-energized electrical evidence, if ADC/supply are valid | CP-05 commissioned off band/settle; no mechanical-closed claim |
| Command on, plausible switched voltage | Drive electrical evidence | CP-05 on band; not proof of coil continuity or water flow |
| Command on, voltage low | Electrical inconsistency, possible supply/driver/load/sense cause | Report ambiguity until existing-circuit bench procedure discriminates |
| Mechanically jammed open with normal voltage | May be electrically indistinguishable | No local STUCK certainty; PC hydraulic test may support a scoped suspected fault |
| Coil open versus failed ADC divider | May present indistinguishable observations | No definitive COIL/SENSOR split without demonstrable circuit evidence |
| Soil ADC short/parasite voltage | Supported sensor-electrical failure only after validated test | CP-09 off/on procedure, sample settle, limits and invalid quality |
| Missing DS18B20 / integrity failure | Invalid temperature channel, not healthy zero | Conversion timeout and freshness <= approved sample limits |
| Lease expires as RENEW arrives | De-energization wins exact boundary | Monotonic timestamp fixture; duplicate response does not refresh lease |
| Node reset with delayed old OPEN | No actuation in new boot/session | Current-session establishment and old-context rejection |
| Blank/torn/duplicate identity | Uncommissioned or ambiguous, not valid discovered endpoint | Previous valid generation or explicit invalid state, outputs off |
| Lost bus during open operation | Lease-based electrical stop, link-loss indication | Target maximum withdrawal latency <= CP-11; no guaranteed mechanical closure |

## Modes and Fault Priority

Boot/self-test, idle-linked, idle-unlinked, opening/energized, closing/de-energized,
faulted and power-absent states are observable lifecycle states, not new hardware
modes. No independent AUTO watering program is specified for VC. Diagnostic commands
share the same output owner; they do not obtain an unlimited lease. Non-actuating
checks may run at boot; hydraulic checks require system-level authorization.

Proposed precedence is applicable local emergency fault/expiry/STOP before OPEN or
RENEW, then sensor-quality advisory and indication. The exact supply-fault scope,
latching/requalification and re-arm policy require approval. A failed soil sensor
must inhibit moisture policy at the WC, not be treated as dry soil; whether a
separately enabled schedule-only fallback is permitted is an explicit user decision.

## Conflicts and Required Answers

| Key | Source contradiction / omission | Resolution needed |
| --- | --- | --- |
| VC-C01 | Source asks pre-energization coil short/open detection and mechanical fault reporting, but lists only voltage/supply observation; legacy VC-F-001 says sensed position | Validate detectability on existing schematic; otherwise ambiguous/unsupported, never add sensors or infer closure from ADC |
| VC-C02 | PB3/PB4/PB5/PB6 listed collectively for UART2/1-Wire with no unique actual route; PA1 says ReadEnable | Verify exact populated package/pins/transceiver polarity and 1-Wire circuit without remapping hardware |
| VC-C03 | Frequent LED pattern says 200 ms flashes with a 200 ms period; this leaves no off-time; soft pattern curve/period unspecified | Approve pulse width versus period and PWM tolerance; preserve explicit rare/fault timings |
| VC-C04 | "Moisture in control points" appears in diagnostic list, but no independent enclosure leak input is mapped | Do not expose a separate leak measurement; clarify whether this refers to soil electrical tests or an unsupported source check |
| VC-C05 | Normally closed behavior is explicit for PC valves, not VC valve mechanics | Confirm installed VC valve's de-energized behavior; do not transfer PC assumption to VC or assume no siphoning |
| VC-P01 | Flash identity fallback may be nonunique and per-boot commits consume endurance | Approve provisioning/boot-generation method with exact erase geometry and lifetime write budget |
| VC-P02 | Direct diagnostic actuation, maximum lease and fault reset policy unspecified | Approve bounded service procedure, permissions/confirmation and requalification limits |

## Engineering Gates

CP-01 exact pin/electrical map; CP-05 voltage bands, settling, actual valve behavior;
CP-09 soil calibration/warm-up/freshness; CP-11 diagnostic and de-energization reaction
times; CP-14 traffic/lease margins and independent clocks; CP-16 persistent identity
and resource-counter budget; CP-18 complete 32-KiB/8-KiB role resource measurements.
No values are selected here. Target voltage checks and physical bench tests must
qualify simulator observations; simulated mechanical truth is not production input.

## Analogue Cross-Check

[Analogue comparison](../analogues/comparison-and-applicability.md) A6 confirms
the evidence distinction as a transferable design principle, not a claim that an
analogue diagnoses these fixed valves. AR-V10 covers reset/lease behavior; AR-V14
covers honest incomplete checks. No research result adds a position/current sensor
or makes source-requested coil discrimination possible without circuit evidence.
Approval-dependent behavior remains in [the decision register](../DECISIONS.md).
