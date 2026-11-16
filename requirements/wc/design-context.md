# WC Design Context

## Status and Provenance

This is requirements/design context, not an implementation record. The original
[WC source](../input_documents/wc.md) and [system source](../input_documents/system.md)
are primary. Existing requirement IDs/statuses are retained; host tests cited by
legacy implemented blocks do not establish target drivers, physical protection or
full-product resource fit. All 2026-11-14 additions are planned. Proposed policies
below require user approval; merely citing a later plan is not approval.

Supporting interpretation: `plans/irrigation-system-plan.md` §§3-4.1.2,
`plans/gpt_plan.md` §§2-3, `docs/capability-matrix.md`, `docs/STORAGE.md`,
`docs/blocked-features.md`. The capability matrix calls D01-D15 adopted, whereas
the plan calls policy approval a gate; preserve this provenance discrepancy for
the parent decision register rather than treating historical wording as consent.

## User Goals

| Goal | User outcome | Requirements |
| --- | --- | --- |
| Commission without guessing | See installed identities, wiring assumptions and missing prerequisites before enabling irrigation | WC-F-007, WC-T-018 |
| Leave the installation unattended | Local schedule/moisture decisions survive browser/WiFi loss without hidden unsafe fallback | WC-F-008, WC-T-001..006 |
| Diagnose a failed plant group | Understand which power, device, sensor or hydraulic dependency failed and what remains unknown | WC-F-009, WC-T-013 |
| Replace/service a device | Preserve traceable history without inheriting an unrelated device's calibration or wear | WC-F-010 |
| Shut down safely | Know whether outputs, water movement and required records support power removal | WC-F-011, WC-T-015 |
| Investigate past watering | Compare measured consumption, estimates, faults and sensor history with explicit gaps | WC-F-012, WC-T-022 |

## Decomposition and Interfaces

| Owner | Responsibilities | Inputs and outputs | Failure boundary |
| --- | --- | --- | --- |
| CCU configuration/commissioning | Desired topology, immutable serial bindings, calibration/settings revisions, arm state | User requests, discovered identity, remote readback -> effective configuration | Mismatch inhibits affected scope, not fabricated defaults |
| CCU policy/admission | Schedules, moisture campaigns, inventory/caps, single admitted hydraulic owner | Quality-tagged observations and clock -> bounded operation requests | No fresh prerequisite means explicit waiting/rejection |
| CCU executor/supervisor | Prepare VC, start PC, renew permits, stop/isolate, recover uncertain operations | Matched command results/status -> phase/outcome and fault scope | Accepted command is not physical completion |
| CCU services | Product/local UI projections, records, query/export | Snapshots -> displays/API/history | Slow clients/SD cannot own actuator state |
| PSU protection | Existing power/current/temperature observations, PWR1/PWR2 and verified CCU power control | Dedicated UART request + local measurements -> effective outputs/faults | Local trip wins over CCU request |
| PSU indication | RDY/ACC PWM from CCU mode code, with local protection status | Mode code + freshness -> existing LEDs | Stale code must not imply healthy charging |

WC-specific application classes remain C++17 for both CCU and PSU per the
architecture plan; shared protocol/storage/calibration primitives remain C11.
FreeRTOS and actual Pico SDK/STM32 LL adapters do not justify duplicate host logic.
This does not resolve the conflicting PSU C11 request in `docs/TODO.md`.

## Operating and Failure Matrix

| Situation | Required externally honest behavior | Acceptance focus |
| --- | --- | --- |
| Initial power-up | Non-actuating checks and commissioning/readiness reasons | Default fixture + missing PSU/PC/VC; no boot hydraulic test |
| Valid unattended operation | One selected policy per zone; fresh inputs and budgets | Browser absent/WiFi down through next occurrence |
| Clock invalid or shifted | Calendar work inhibited; monotonic STOP/lease timing unaffected | Forward/backward sync and reset |
| Missing VC on shared Trunk | Scope based on dependency/evidence, not all healthy by discovery | Lost ACK, stale boot context, shared hazard |
| CCU freezes or UART fails | PSU applies approved independent protection/heartbeat policy | Measure withdrawal deadline, no restart oscillation |
| Mains lost | Report verified battery/source information and approved load policy | Low battery + missing probe + unavailable charge status |
| SD absent/full/busy | Honest history gaps/degradation; essential state separated | STOP timing unaffected by export/storage stalls |
| Shutdown interrupted | Ready only with applicable stop/isolation/durable evidence | Uncertain flow/persistence cannot become ready |

## Contradictions and Unresolved Decisions

| Key | Source conflict or engineering question | Required resolution without hardware changes |
| --- | --- | --- |
| WC-C01 | `wc.md` §2 calls display OLED 320x240; §4 uses LCD PIO/SPI and 240x320 constants | Confirm installed display/controller/interface/orientation; qualify layout at both orientations until known; do not replace display |
| WC-C02 | PSU PB6 is TIM16_CH1 in pin table, TIM1_CH3 in timer list; PA8 is rail-enable GPIO and also listed TIM1_CH1; PA13/PA14 are SWD/analog; four debug LEDs and CCU 5 V control lack a complete binding | Confirm actual existing net/peripheral ownership; unused alternatives cannot be simultaneously enabled; unmapped functions unavailable |
| WC-C03 | Battery LiIon or LiPol, nominal 12 V monitoring, and 2.7/5.4 V taps do not define cell topology/charger/state-of-charge | Obtain actual battery/charger specification; no invented charge algorithm, dual battery gauges or percentage |
| WC-C04 | CCU DE define is GPIO7 but comment says GP6 | Confirm wiring before enabling bus output; software default is not schematic evidence |
| WC-C05 | Source says three self-test stages but enumerates four domains | Model four domains grouped into minimal/medium/maximum depth; seek approval of grouping, not invented missing checks |
| WC-C06 | RDY full and partial ready both say WiFi connected; charging/discharging LED state lacks actual charger evidence | Separate irrigation readiness, link status and verified power evidence; agree precedence/freshness and fallback display |
| WC-P01 | Rail retry/heartbeat grace, load shedding and clean/unclean restart behavior | Proposed bounded retries/no automatic uncertain-operation resume; user must approve policy and CP-11/12/13 values |
| WC-P02 | Essential store unavailable, optional SD unavailable, retained incomplete operations | Approve which scopes inhibit admission and durable recovery behavior; STOP never waits for approval-dependent storage work |

## Engineering Acceptance Gates

No unresolved number below is a deployment default. Synthetic fixtures may test
logic but must remain labelled and cannot satisfy target acceptance.

| Parameter set | Required measurable definition/evidence | Owner |
| --- | --- | --- |
| CP-01 | Verified full pin map, display resolution/orientation, ADC scaling, media geometry | Existing schematic/assembly review |
| CP-11/12 | Sampling, warning/trip/hysteresis, heartbeat grace, rail withdrawal/recovery and maximum STOP latency | PSU/load fault bench |
| CP-13 | Actual chemistry/topology/capacity, charger observability, temperature ranges and reserve test | Battery/charger documentation + discharge test |
| CP-14 | Maximum inventory poll/renew/retry utilization including STOP reserve | Bus timing measurement |
| CP-16 | All series/event bytes/day + indexes and >3-month retention within fixed NOR/SD | Storage budget + wrap/recovery tests |
| CP-18/19 | Complete linked service image, stacks/headroom, UI/export latency under load | Target map and measured timing |

Root decision/traceability/status indexes are integrated by the parent. This
document does not alter source documents or approve a hardware redesign.

## Analogue Cross-Check

[Analogue comparison](../analogues/comparison-and-applicability.md) A1/A4/A6
supports shared-meter serialization, independently tested offline autonomy and
explicit measured/estimated evidence. AR-V06/07 are useful additional fixtures:
Internet loss, WiFi loss and browser absence are different failures, and a cold-cache
browser must not rely on external assets. These are research-backed acceptance
ideas, not approval of another product's policies, hardware assumptions or timeouts.
User-policy choices remain in [the decision register](../DECISIONS.md).
