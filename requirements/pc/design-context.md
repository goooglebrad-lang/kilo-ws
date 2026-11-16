# PC Design Context

## Status and Sources

Primary: [PC source](../input_documents/pc.md), [system source](../input_documents/system.md).
Supporting design: `plans/irrigation-system-plan.md` §§3-4,
`plans/gpt_plan.md` §§2-3, `docs/capability-matrix.md`, `docs/STORAGE.md`,
`docs/blocked-features.md`. New requirements are planned, not implementation claims.
Legacy host evidence does not establish physical pin mapping, sensor availability,
pressure-loop stability, mechanical isolation or complete target resource fit.
Policy refinements below remain proposals pending user approval.

## User Goals and Decomposition

| Goal / owner | Responsibility | Fixed resources / requirements |
| --- | --- | --- |
| Standalone user / program scheduler | Execute preloaded four-Pyramid program with valid time; allow diagnostic access without another actuator owner | Existing RTC/crystal + 1-Mbit FRAM; PC-F-004, PC-T-014 |
| WC operator / command arbiter | One active hydraulic operation; explicit authority, accepted/rejected commands and safe STOP | Existing RS-485; PC-T-005, PC-T-009 |
| Pump controller | Healthy-pump selection/alternation, local PWM pressure loop, justified reserve changeover | PUMP1/PUMP2 + passive inlet check valves; PC-F-006, PC-T-003/010 |
| Flow meter | Hall pulse capture, cumulative operation/lifetime metering, quality/uncertainty | One shared inlet SINK, not four outlet meters; PC-T-011 |
| Outlet sequencer | Establish selected path, pump, coast, de-energize normally closed outlet, evaluate stop evidence | VALVE1..4; PC-T-001/006 |
| Diagnostic supervisor | Qualify ADC/reference/ground, pressure/wet/level/supply/current and environment | Existing channels only; PC-T-002/012/015 |
| Durable-state owner | Program/settings/calibration, pump/valve wear, current/historical faults and operation records | Fixed 128 KiB FRAM; PC-T-013 |

The hydraulic path is tank/filter -> shared Hall meter -> two parallel passive
one-way valves/pumps -> common manifold with pressure sensing -> four normally
closed outlet valves -> installed Pyramid or Trunk. Passive OWVALVE elements are
not controllable outputs. A single inlet meter observes aggregate intake; branch
hold-up, priming, leaks and unequal Pyramid branches prevent exact per-plant attribution.
Six M outputs do not imply six pumps or extra outlet valves. Exact M-to-actuator
mapping remains a gate. PC application/shared portable logic remains C11 with
FreeRTOS/STM32 LL adaptation, not a duplicated simulator controller.

## Mode and Operation Matrix

| State / event | Source obligation | Qualification / proposed refinement |
| --- | --- | --- |
| Boot AUTO | `pc.md` §4 explicitly enters AUTO | Conflicts with persisted authority; see PC-C01; never infer that blank configuration is enabled |
| AUTO valid standalone | Four Pyramid programs, no WC/VC, full diagnostic protocol | Valid time/program/caps before admission; diagnostic attachment does not seize control |
| SLAVE | Actuate by RS-485 commands | Independent local safety remains active; explicit permit/session and observable results |
| TEST | Direct pump/valve/LED commands and diagnostic/counter controls, some diagnostics disabled | Proposed explicit entry, bounded runtime and declared suppression; user must approve non-bypassable protection set |
| Loading | Inlet in water; sequential outlet operation, observe pressure/flow | Confirm manual setup, cap duration/water and record each stage |
| Blow-out | Inlet removed from water; sequential outlets and pump | Air-capable source pumps do not imply Hall air-volume calibration |
| STOP / power-off | Stop/isolate and save required state | No storage wait before de-energization; no no-flow assertion from invalid meter |
| Pump low flow | Source requests reserve switch and fault flag | Diagnose shared causes first; at most one bounded justified reserve attempt is later-policy proposal |
| Power failure / reset | Outlet valves are source-specified normally closed | Electrical off does not prove a physically stuck valve closes or siphon stops |

## Acceptance Matrix

| Key | Scenario | Measurable outcome / unresolved bound |
| --- | --- | --- |
| PC-A01 | Every outlet and both pumps, minimum/normal/maximum feasible dose | Correct mapped path; one owner; delivered common-meter error within CP-03 envelope including coast; minimum dose derived, not guessed |
| PC-A02 | PRESS1/PRESS2 differ at exactly 5% then above 5% full scale | Disagreement only above source threshold, with approved filtering; differing sensor ranges require a defined comparison basis |
| PC-A03 | Ready/wait/fault/water/software-failure/power-off/startup LED states | Match source §5 waveform and green/red pairing; software-failure red ON, fatal red sharp+green OFF, nonfatal red soft; target timing tolerance open |
| PC-A04 | Missing pulses, stuck high/low sensor, flow after STOP | Distinguish zero/invalid; latch residual-flow uncertainty; stop latency <= CP-11; no automatic refund of uncertain water |
| PC-A05 | Low flow from pump wear versus empty/filter blockage/closed path | Only supported cause asserted; no reserve attempt on shared hazard; existing partial meter preserved |
| PC-A06 | ADC reference/ground out of range or excessive spread | Dependent analog conclusions invalid; no two healthy pressure votes from one bad reference |
| PC-A07 | FRAM write interruption, full event ring, corrupt program | Prior valid generation recovered or unarmed; safety fences/counters survive bounded eviction; STOP still serviced |
| PC-A08 | Time jump, host diagnostic reconnect, authority change during delivery | No duplicate occurrence or dual owner; transition settles outputs before new authority |
| PC-A09 | Wet enclosure, blocked outlet, both pumps failed, low supply | Approved protection priority/scope; record terminal reason, not merely generic failure |

## Conflicts and User Decisions

| Key | Conflict / question | Constraint and needed answer |
| --- | --- | --- |
| PC-C01 | Source AUTO after every power-up versus PC-F-002 and later D01 persisted WC_CONTROLLED/STANDALONE | Confirm boot/authority semantics separately for commissioned standalone and WC installations, including unclean reset; proposed safe unarmed fallback is not retroactive approval |
| PC-C02 | PRESS1/PRESS2 on I2C in §1 versus a single PA0 ADC pressure input in §7 | Verify existing installed channels/interfaces/full scale; unavailable second channel means dual cross-check unsupported, not invented hardware |
| PC-C03 | M1..M6 mapping absent; inconsistent LED labels; LEVEL trigger/echo pins absent; PA13/PA14 overlap SWD/ADC | Verify schematic ownership/polarity; no arbitrary assignment or additional pins/sensors |
| PC-C04 | Source coil/valve faults and leak/blockage language is inferential | Approve diagnostic observability matrix; voltage/current/pressure/flow evidence cannot directly prove mechanical closure |
| PC-C05 | RTC with crystal does not define backup/retention | Confirm actual RTC validity/holdover and behavior after total power loss without adding backup hardware |
| PC-P01 | TEST disables unspecified diagnostic algorithms | Select allowed suppressions, physical confirmation and maximum direct-drive duration; protection bypass must not be silently enabled |
| PC-P02 | Source alternation plus 30,000 h limit lacks exhaustion/replacement semantics | Decide strict alternation versus runtime balancing, warning/service threshold, inhibit-at-limit and service reset authorization |
| PC-P03 | Sequential maintenance lacks completion and emergency bounds | Approve per-outlet timeout/pressure/flow envelopes, water/air accounting and stop/close ordering |

## Unresolved Engineering Inputs

CP-02 tank geometry/dead zone/reserve; CP-03 Hall calibration/max pulse frequency,
debounce/air response and dose error; CP-04 pump curve/PWM/pressure/control cadence;
CP-05 valve timing/leakage; CP-06 line hold-up/siphon risk; CP-08 caps; CP-10 pressure
full scale and reference tolerances; CP-11 reaction/isolation deadlines; CP-14 bus
budget; CP-15 time quality; CP-16 complete FRAM region budget; CP-18 complete target
stack/resource/timing measurements. Each requires an approved numeric profile and
evidence. Simulation fixture constants are not deployed engineering values.

## Analogue Cross-Check

[Analogue comparison](../analogues/comparison-and-applicability.md) A1/A5/A6
reinforces the existing single-meter attribution limit and the need to separate
notification from immediate protection. AR-V08/09/14 are candidate scenarios for
post-stop flow, shared-path low-flow faults and sub-pulse doses. No analogue supplies
the project's reserve-failover eligibility, PWM tuning or stop deadline; those stay
unresolved in CP-03/04/11 and [the decision register](../DECISIONS.md).
