# Irrigation System Architecture and Implementation Plan

## 1. Scope and Readiness

Reviewed against all six documents in `input_documents`: `system.md`, `wc.md`,
`pc.md`, `vc.md`, `webui.md`, and `ui_draft.md`. This is the canonical plan;
the older copy under `.kilo/plans/` is not maintained.

**Ready to begin incremental host-simulator and target-skeleton implementation.**
Physical deployment is not approved by this plan. Board bring-up remains outside
the agreed milestone; hardware confirmation gates appear in section 10.

Architecture review status: the software decomposition is suitable, subject to the
S02 memory/peripheral feasibility gate. MCU parts are fixed by user decision;
hardware substitution is not an available remedy. Do not interpret a skeleton
link as evidence that the complete application and recovery loader fit.

The entire hardware design is fixed, not only MCU order codes: no added sensors,
memory, RTC backup, protection circuitry, transceivers or changed wiring is assumed.
Schematic verification identifies existing capabilities; it is not a redesign step.
Unavailable capabilities must produce a documented limitation or safe software
degradation. A requirement that cannot be met on existing hardware is reported as
incompatible, never silently marked complete.

Confirmed decisions: fresh architecture, lightweight HTML/CSS/JavaScript UIs,
full host simulation, four MCU target skeletons, incremental implementation and
unit tests. Two Web UIs remain separate: WC product UI and Simulator testing UI.
Do not restore the previous deleted source tree or overwrite unrelated work.

Use portable C11 for functionality with a common implementation across controllers.
Implement WC-specific functionality using C++17 classes, including CCU and PSU
application logic. PC and VC application code remains C11; the host harness uses
C++17. Vendor SDK/startup code retains its supplied language. All target firmware uses FreeRTOS, STM32 LL
or Pico SDK adapters. Documentation and explanatory code comments are English.
Preserve the draft's Russian UI labels, separated from application logic.

## 2. Review Findings and Corrections

The earlier plan had implementation-blocking inconsistencies:

| Finding | Correction |
| --- | --- |
| Accelerated world clock mixed with real FreeRTOS waits | Deterministic core runner plus separate real-time FreeRTOS integration runner |
| All devices respond to broadcast HELLO | Bounded discovery with collision resolution and serial-based assignment |
| Pump starts before VC acknowledgement; WC alone limits delivery | Prepare destination first; PC enforces local limits and command lease |
| Single inlet meter without exclusive delivery ownership | Serialize destinations; separate measured inlet volume from estimated plant delivery |
| Universal 15-second cap | Validate duration against requested volume and calibrated profile |
| Raw binary structs as persistent format | Explicit byte encoding, version/CRC, atomic committed generations |
| Scenario engine and target checks introduced late | Introduce them before controller behavior; grow tests with each increment |
| Unit tests and duplicates counted toward 50 scenarios | Separate unit tests from 60 uniquely identified behavioral scenarios |
| Required firmware updates excluded | Implement update behavior and recovery tests on host; defer physical bootloader bring-up |

These corrections replace earlier assumptions, including claims that a single
POSIX FreeRTOS scheduler or a seeded PRNG alone guarantees deterministic execution.

## 3. Components, Domain and Ownership

| Firmware | Hardware | Responsibility | Target |
| --- | --- | --- | --- |
| WC/CCU | Pico 2 W | Scheduling, topology, bus master, WebUI, history, display/keyboard | `wc_ccu.elf` |
| WC/PSU | STM32G030K6 | Independent power protection, battery, rails and indicators | `wc_psu.elf` |
| PC | STM32G030K8 | Pumps, pressure, flow, four outlets, local safety, standalone program | `pc.elf` |
| VC | STM32G030F6 | One valve, optional sensors, local lease and diagnostics | `vc.elf` |

Fixtures: default WC + PC + 2 VC with three Pyramid networks and one Trunk;
standalone PC with external power and four Pyramids; maximum WC + PC + 32 VC.
More plants may share a VC, but only 32 independently controlled VC endpoints exist.

Use stable IDs for device serial, network, destination, plant/group, sensor binding,
schedule, configuration revision and operation. Bus address is mutable routing,
not device identity. PC outlets are numbered 1..4.

A network owns 1..4 outlets; reject conflicting ownership. For multiple feeds,
configuration selects one feed per delivery; concurrent feeds are not enabled in
the first milestone. A destination is a Pyramid branch group or a VC group.
Convert per-plant volume using group size. Validate references, plant counts and
sensor bindings; prohibit Trunk destinations in standalone PC programs. A sensor-only
VC may monitor a Pyramid without using its valve in the hydraulic path.

CCU owns desired system configuration and per-serial VC calibration/resource history.
PC persists local settings, standalone schedules, counters and faults in FRAM.
VC persists identity/address and bounded local safety settings. PSU owns live
power protection independently of CCU availability.

## 4. Software and Simulation Architecture

```mermaid
flowchart TB
  UI[WC WebUI] --> API[CCU command handlers]
  API --> CORE[Portable controller logic: shared C and WC C++ classes]
  RTOS[FreeRTOS task adapters] --> CORE
  RUN[Deterministic event runner] --> CORE
  CORE --> LIB[Shared protocol and storage libraries]
  CORE --> HAL[Per-device HAL]
  LIB --> HAL
  HAL --> HOST[Host bus and storage images]
  HAL --> MCU[STM32 LL and Pico adapters]
  TEST[Simulator UI and scenario files] --> RUN
  RUN --> WORLD[Physics and fault model]
  WORLD <--> HOST
```

### 4.1 Execution and Time

Core controller functions initialize state, process timestamped events, and return
the next deadline. They are nonblocking and contain no direct FreeRTOS calls or
wall-clock reads. Target task adapters call the identical shared C functions and
WC C++ class implementations used by the simulator. Protocol
and persistence libraries are also independent of the OS.

- `irrigation-sim`: deterministic single-thread event runner, supporting headless
  scenarios and interactive pause/step/acceleration. All device deadlines, UART byte
  timing, leases, physics and faults use one virtual monotonic clock.
- `irrigation-rtos-smoke`: real-time FreeRTOS POSIX adapter integration. Test task,
  queue, timer and watchdog behavior. A shared scheduler does not prove independent
  MCU timing. Do not accelerate this runner or claim deterministic task interleaving.

Advance to the next event or bounded physics integration step. Order events by
`(time_us, priority, device_id, insertion_sequence)`. At equal timestamps apply
power/fault changes, physical input updates, bus/sensor delivery, controller timers,
then assertions. Bound zero-time event loops. External UI commands enqueue recorded
events; they cannot mutate simulator state from HTTP threads.

Acceleration changes wall-clock pacing only, never physical integration resolution
or controller deadlines. Replay records configuration, scenario/model version, seed,
external inputs and trace. Require identical canonical traces on the same build and
platform; cross-platform floating-point comparisons use explicit tolerances.

Separate monotonic microseconds from calendar UTC. Time synchronization cannot
extend actuator leases. Model RTC validity/drift and actual retention assumptions.

### 4.1.1 Simulation Fidelity and Portability Contracts

Keep three validation levels separate:

| Level | What it validates | What it cannot establish |
| --- | --- | --- |
| Deterministic software-in-the-loop | Identical controller algorithms, codecs, persistence rules, operation ordering and fault reactions | RTOS scheduling, interrupt latency, electrical behavior |
| FreeRTOS host integration | Task adapters, queue ownership, timeout conversion and progress supervision | Real MCU timing, DMA/cache/peripheral correctness |
| Target compile/link now; hardware-in-the-loop later | ABI/build/resource feasibility now; measured timing and physical behavior later | A compile-only skeleton does not demonstrate control-loop stability |

The shared core consumes explicit sensor/protocol/timer events and emits bounded
commands. Slow HAL operations return pending/error and complete through events;
no core call waits for I2C conversion, flash erase, SD, HTTP or UART transmission.
Run identical timestamped input fixtures through direct-core and FreeRTOS adapters
and compare commands/outcomes, allowing declared real-time scheduling tolerance.
This checks adapter divergence without maintaining a second algorithm implementation.

Use fixed-width integers and documented scaled units in MCU control and wire formats
(for example mV, mA, Pa, microlitres, moisture permille); checked 64-bit intermediate
arithmetic where required. The C++ world model may use floating point. Avoid generic
variant objects, C++ containers, printf floating-point formatting and heap ownership
in small-MCU code. Timestamp snapshots shared with ISRs must be atomic; a 64-bit
read is not assumed atomic on Cortex-M0+.

Advance physics under the previous outputs before events at that timestamp change
the actuators. Split integration at every output/fault transition. Check dose and
pressure results using step-size halving and conservation bounds. Long calendar tests
can skip idle intervals analytically, but must preserve sensor and controller events.
Do not promise days-in-seconds performance before measuring event volume.

In deterministic runs, storage latency comes from modeled completion events, not
host disk speed; interrupted persistence applies only writes completed by virtual
time. File flushes protect test artifacts but do not define simulated device timing.

### 4.1.2 Language Boundary and WC Class Design

User-confirmed policy: common cross-controller implementations are C; WC-specific
implementations are C++ classes. Portability between host and target does not by itself
make WC-only functionality shared across controllers. Do not implement WC orchestration
in C merely because the simulator also runs it, or duplicate a shared C algorithm in C++.
WC means both CCU and PSU as defined in the original requirements; the two remain
separate binaries with distinct resource budgets.

| Responsibility | Language and ownership |
| --- | --- |
| Wire framing/CRC, message codecs, generic transport primitives | Shared C11 library |
| Storage record encoding, config transactions, event/data registration primitives | Shared C11 library |
| Recurrence algorithm used by WC and standalone PC, reusable calibration/quality/lease logic | Shared C11 functions with explicit contexts |
| PC actuator/pressure/flow controller and VC valve controller | C11 application modules |
| CCU topology, commissioning, watering orchestration, device supervision and check-run coordination | C++17 classes using shared C primitives |
| WC history-query coordination, API services, local display and update orchestration | C++17 classes; shared storage/protocol implementation stays C |
| PSU-specific power sequencing, protection coordination and indication | Small statically allocated C++17 classes; use shared C telemetry/protocol primitives |

Start CCU with cohesive responsibilities such as `WcController`, `DeviceSupervisor`,
`WateringCoordinator`, `CheckRunCoordinator`, `HistoryService` and `UpdateCoordinator`;
PSU with `PsuController`. These are responsibility boundaries, not a requirement to
create every class immediately. Introduce each at its implementing step. Use composition,
explicit ownership and bounded state; avoid inheritance trees and a class per message.
Core methods accept timestamped inputs and produce commands/next deadlines. Keep
FreeRTOS, sockets and physical driver access in adapters, not domain methods.

Shared headers must compile as C and C++, with guarded `extern "C"` declarations.
Do not expose classes, templates, STL types, exceptions or C++ references in C APIs.
Use opaque contexts, fixed-width values and explicit ownership; never pass objects
by value across the language boundary. C callbacks use a function pointer and `void *`
context; a static trampoline calls the owning class method. The owner must outlive
callbacks, and reset cancels callbacks before reinitialization. Do not reinterpret
serialized bytes as a C++ object or persist native object layouts.

For WC target builds disable exceptions and RTTI, use explicit status/error results,
and avoid dynamic initialization that touches hardware before startup. Prefer member
composition, fixed-capacity buffers and explicit `initialize/reset` methods. Standard
library utilities that do not allocate (for example `std::array`) are allowed where
their measured code size is acceptable; allocating containers are not the default.
PSU has no normal-operation heap use. RAII may manage bounded scoped resources, but
reset/power-loss safety must not depend on destructors executing after a hardware reset.
Do not apply embedded compiler restrictions to host-only YAML/browser tooling.

Build WC C++ sources into both host and target libraries without conditional copies
of algorithms. Link WC targets using the C++ linker with only necessary runtime support;
PC/VC targets must not acquire a C++ runtime dependency through shared libraries.
S02 must measure a representative C++ class plus C callback/codec boundary on the
fixed PSU MCU, not only an empty C skeleton. Refresh maps as classes are introduced.

Use Unity for shared C and PC/VC units. WC class tests are C++ test executables under
CTest and may invoke Unity assertions through C++ fixtures/trampolines; no additional
test framework is required. Test C headers in both languages, ABI callback lifetime,
multiple WC contexts, reset ordering and identical host/target serialization. Extend
the direct-core/FreeRTOS differential fixtures to the real WC classes. A C substitute
for a WC class in simulation does not satisfy the shared-implementation requirement.

### 4.2 HAL, Reset and World Model

Each physical MCU owns a context, `hal_t`, queues, timers and storage images. Power
loss immediately disables electrical outputs, cancels queued TX/callbacks and clears
volatile state. Reset preserves only durable records and creates a new boot generation.
Discard stale responses/callbacks. A physical stuck-valve fault can persist despite OFF.

HAL includes UART/DE, ADC, pulse capture, PWM, I2C/SPI, 1-Wire, storage, clocks,
display/buttons and indicators. Model flow as Hall pulses, not an ideal ADC reading.
Telemetry carries value, unit, timestamp and validity/quality. Firmware cannot inspect
simulator ground-truth faults; it diagnoses them through observable inputs.

Model tank volume, priming volume, pump curves, manifold pressure, pipe resistance,
valves, leaks/clogs, soil uptake/drainage, evaporation, light, temperature and battery.
Enforce conservation of water and nonnegative volumes. Equal Pyramid splitting is
an ideal fixture assumption; include asymmetric branches as faults. Pressure control
is a bounded PC-local loop with saturation and anti-windup, tuned by a profile.

Power wiring is configurable: default PWR1 supplies PC, PWR2 supplies VC; PSU supplies
CCU. Standalone PC has independent external power. PSU boots first, checks its supply,
enables CCU and keeps downstream rails off until authorized. Model mains loss with
battery separately from complete power loss. Battery charging/protection circuitry
is a hardware assumption, not an invented software charger. Profile parameters define
low-power behavior; no physical electrical limits are approved by simulation fixtures.

### 4.4 MCU Runtime and Resource Design

Planning capacities below are provisional device-family values, not vendor-verified
in this review. Verify exact order codes and package datasheets at S02:

| MCU | Planning Flash / SRAM | Architectural implication |
| --- | --- | --- |
| STM32G030F6 (VC) | 32 KiB / 8 KiB | Most constrained image; minimal task set and bounded buffers |
| STM32G030K6 (PSU) | 32 KiB / 8 KiB | Protection plus communication must fit with recovery/config reserves |
| STM32G030K8 (PC) | 64 KiB / 8 KiB | More code space, same tight RAM; FRAM does not extend executable RAM |
| RP2350 on Pico 2 W | 520 KiB SRAM; board external flash provisionally 4 MiB | WiFi/lwIP, UI and filesystem budgets still require measurement |

Start with these ownership boundaries, not one task per peripheral:

- VC: one application/control task plus RTOS idle; UART/ADC/timer ISRs capture into
  bounded buffers and notify it. Sensor conversions are asynchronous.
- PSU: one high-priority protection/control task and one lower-priority communication
  task. Protection never waits for UART, diagnostics export or CCU acknowledgement.
- PC: high-priority safety/control owner, communication owner, lower-priority
  persistence worker. Only control owns pump/valve outputs; other tasks submit requests.
- CCU: orchestration/bus owner, network service, storage worker and low-priority local
  UI service. Start on one RP2350 core; dual-core/SMP is not required for this workload.

The task sets are initial budgets, to be reduced/adjusted using measured stack usage.
Do not add a FreeRTOS timer-service task unless software timers are actually used.
FreeRTOS interrupt priorities and `FromISR` APIs must match each selected port.
High-priority control has a dedicated urgent-stop path independent of a full normal
command queue. Queue overflow, UART overrun and sensor I/O timeouts are explicit faults.

For every target report `.text/.rodata/.data/.bss`, vector/startup, bootloader reserve,
config pages, task/ISR stacks, TCBs, queues, DMA buffers and peak allocator use.
Initial engineering gate: retain at least 20% SRAM headroom after budgeted peak use;
verify stack high-water marks under stress later. Flash partitions must fit the real
device with an explicit growth reserve. If the budget fails, reduce task stacks/count
using measurements, share bounded buffers, remove unused linked code, and move only
noncritical presentation/history work to CCU. Keep local protection on PC/VC/PSU.
Do not silently remove required diagnostics, FreeRTOS or update recovery. If required
behavior still cannot fit, report a requirements conflict before the dependent step.

Illustrative VC communication budget: 512-byte RX ring, 288-byte encoded TX buffer,
143-byte decoded frame, a bounded command mailbox and one cached response. Avoid
queues of many full frames. RX ring size must cover measured worst-case service latency.
Use one compiled firmware image per MCU role; the host can instantiate many contexts,
but a VC target must not link the world model, YAML parser or other-controller code.

CCU SDK choice: Pico SDK with a compatible FreeRTOS/lwIP integration; choose one lwIP
threading model and obey its API ownership. Keep SD/NOR on their shared SPI bus under
one storage owner with separate chip-selects and transaction-specific clock rates.
Use FatFs for SD and an explicit small NOR configuration/event store, with the same
storage-facing C code exercised over host block images. Serve UI assets in chunks;
do not allocate a full framebuffer by default. A 320x240 RGB565 buffer alone costs
153,600 bytes; prefer tiles/scanlines until network and display budgets are measured.

FreeRTOS is an application requirement, not a requirement for the protected recovery
loader. A minimal bare-metal loader reduces Flash/RAM pressure. Validate MCU flash
erase/program behavior, vector relocation and update UART support independently.
Internal-flash writes happen with outputs safe and no active dose; do not assume
application code/interrupts can continue executing from the same flash bank during erase.

## 5. Watering and Fault Behavior

### 5.1 Operation State Machine

All automatic, manual, test and self-test commands pass through a single PC actuator
arbiter. Only one destination uses metered water at a time. Bound queued requests;
STOP and local protection preempt them.

`IDLE -> VALIDATE -> PREPARE -> STARTING -> DELIVER -> STOPPING -> VERIFY_STOP -> COMPLETE/ABORTED`

An unresolved shutdown enters `LOCKED_OUT`, not IDLE. Pump failover uses a bounded
`FAILOVER_CHECK` substate and does not create a new watering operation.

1. Validate configuration revision, topology, sensor freshness, water/power availability
   and calibrated limits. Reserve an operation ID and exclusive destination.
2. For Trunk watering, open the intended VC under a lease and receive acknowledgement.
   Electrical acknowledgement is not proof of mechanical opening.
3. Give PC a bounded delivery: operation ID, outlet, target volume, maximum duration,
   pressure limits. PC opens the outlet before starting its selected pump.
4. PC counts pulses and stops locally on target volume, deadline or fault. CCU renews
   leases and monitors status. VC lease expiry de-energizes its output.
5. Normal shutdown stops pump before closing the path; confirm PC idle, close VC,
   record outcome and volume. Emergency shutdown stops pump/isolates outlets immediately;
   local pressure protection covers unexpected VC closure.

CCU renews and confirms the VC lease before renewing PC delivery permission. The
remaining confirmed VC lease must exceed the PC permit plus bounded communication,
clock-drift and stop margins. Losing contact with VC therefore prevents extending
the pump permit. Unrelated telemetry must not renew an actuator lease. Validate
these inequalities against worst-case bus latency; no universal timeout is safe.

Lost ACKs cause status reconciliation, never a second dose. Reset aborts active work;
do not blindly resume. SLAVE communication loss stops PC on lease expiry, without
automatic transition to AUTO. TEST may mask selected diagnostics, never emergency
stop, electrical protection or deadlines.

PC boots in AUTO as required, but only waters with a valid, explicitly enabled
standalone program, valid clock and preflight. WC-managed configurations contain no
enabled standalone program. Mode changes stop active delivery before changing ownership.

### 5.2 Scheduling and Water Accounting

- Portion schedules support daily times, selected weekdays and anchored every-N-days
  recurrence with an explicit list of times. Do not infer times from an ambiguous count.
- Store UTC with configured local UTC offset initially; automatic timezone/DST rules
  are deferred. Persist occurrence IDs before starting. Backward clock changes/reboots
  must not repeat a dose; forward jumps skip/log missed occurrences rather than catch up.
- Moisture mode needs a mapped, calibrated, fresh sensor. Use target/hysteresis,
  bounded doses, soak/recheck delay, day/night window and daily volume cap. Handle
  windows crossing midnight. Missing/stale sensors inhibit that destination's moisture
  control. Persistent dry readings must not cause unlimited doses.
- The inlet meter measures aggregate inlet water. Priming, leakage and pipe storage
  affect actual delivery. Report measured inlet volume separately from estimated plant
  volume. Flow failure stops delivery; no implicit timed fallback.
- Low pressure alone does not prove pump failure. Check tank, current, flow, pressure
  agreement and path state. Try the healthy reserve at most once per operation;
  balance healthy pumps across successful operations and persist counters.
- Fill/blow-out require explicit water/air setup confirmation and bounded execution.
  Dry-flow expectations differ, but pressure/time limits remain active.

Values such as 750 ml/min, 50 L and 50 ml/plant are simulation examples only.
At 750 ml/min, four plants at 50 ml require 16 seconds before priming: the old
universal 15-second cap was invalid. Validate each volume/deadline pair against its
profile. Build limits (32 VC, frame sizes) are not editable diagnostic timing values.

Before switching destinations, confirm all other VC on that Trunk are commanded
closed and inspect idle flow/pressure where observable. A stuck-open parallel VC
can divert water without a distinguishable aggregate reading. The present hardware
cannot guarantee exact per-plant dosing or detect every such fault; the simulator
must include undetectable cases and show this limitation rather than invent telemetry.
Gravity siphoning after pump-off also depends on hydraulic layout and upstream
isolation. Pump OFF alone is not proof of stopped water. Physical valve and anti-siphon
behavior must be established before deployment.

### 5.3 Diagnostics

The fault matrix defines observable evidence, detection deadline, affected scope,
severity, action, latching and recovery. Tests specify expected behavior independently;
do not generate the expected answer from the same table used by firmware.

| Fault | Required behavior |
| --- | --- |
| CCU/bus loss in SLAVE | PC stops on lease, VC de-energizes, interrupted operation logged |
| Missing VC or stale moisture | Inhibit affected destination; unrelated validated destinations may continue |
| PC enclosure wet, overpressure or protective ADC failure | Stop PC delivery; latch until cleared and acknowledged/preflight passes |
| PRESS1/PRESS2 disagreement >5% full scale | Diagnose; inhibit pressure-dependent watering without arbitrary sensor selection |
| One verified pump failure | One reserve attempt, degraded alarm |
| Both pumps failed / tank empty | Stop; no automatic retry loop |
| Config corruption | Last valid commit or unarmed defaults |
| WiFi or SD unavailable | Safe local operation continues; degraded indication and bounded logs/gap reporting |

Self-test profiles: minimal WC, medium all controllers, maximum hydraulics. Preserve
all four source check groups (power, sensors, communication, hydraulics), despite
the source's inconsistent wording about three stages. Hydraulic tests are exclusive,
explicitly started operations. Unsupported diagnostics return UNKNOWN/UNSUPPORTED,
not PASS. Voltage-only feedback may not establish solenoid open/short or mechanical
movement; validate diagnostic observability against the actual board.

### 5.4 Core Invariants and Command Ordering

Implement these invariants in PC/VC handlers and assert them independently in tests:

- Pump enable requires an active operation, selected valid path, valid protection
  inputs, bounded volume/time budget and a live permit (or valid standalone authority).
- No new destination starts while the preceding operation is STOPPING, VERIFY_STOP
  or LOCKED_OUT. Acknowledging a fault never issues an actuator command.
- Lease renewal extends permission only. It cannot extend the immutable operation
  deadline, increase its dose limit, reopen a closed valve, or restart a terminal job.
- START/RENEW/STOP carry operation identity and command generation. STOP establishes
  a terminal fence: delayed START or RENEW for that operation cannot reactivate it,
  even after its response-cache entry is evicted. Use a session-scoped monotonically
  increasing operation number/high-water mark; establish a new session after reset.
- Local emergency stop and lease expiry win over commands at the same timestamp.
  At expiry, permission is invalid even if a delayed renewal arrives in that event batch.
- Only the PC control owner changes PC outputs; only the VC owner changes its valve.
  CCU arbitrates system requests, but cannot bypass either local owner's protections.

At every control evaluation, process in order: emergency/electrical protection,
protection-input validity, permit/deadline expiry, volume limit, phase-specific
hydraulic checks, then ordinary regulation and commands. Check raw safety limits
separately from filtered supervisory measurements. High-rate PWM generation belongs
to hardware timers; the bounded pressure loop must not depend on WebUI polling.

### 5.5 Bounded Start, Metering and Completion

STARTING has its own bounded startup interval and expected response envelope. Ramp
PWM within the selected pump profile and check pressure/current/flow response.
Startup suppresses only explicitly named transient diagnoses, never overpressure,
electrical protection, maximum duration, volume counting or enclosure-wet detection.
An unprimed path requires a separate bounded fill operation; automatic delivery
must not silently keep pumping in an attempt to prime indefinitely.

Define volume units and calibration explicitly: monotonic pulse count, calibrated
volume per pulse, total operation volume, and remaining budget. Count from the first
pump activation, through startup, failover and post-stop coast. Saturate/check arithmetic;
never reset the meter baseline on a reserve-pump transition. Model electrical pulses
and hydraulic inertia separately, including plausible-rate checks and pulse loss.

Commissioning supplies conservative flow bounds, pulse resolution, valve/pump stop
latency and coast volume. Minimum dose and acceptable overshoot must exceed measurement
and stop uncertainty. A portion deadline must exceed a conservative delivery-time
estimate plus startup/stop allowance while remaining below configured safety limits;
reject an infeasible request rather than silently truncate it. Predictive early stop
may use calibrated coast compensation, but report actual measured volume and uncertainty.

COMPLETE means the metered target is within declared tolerance, no abort condition
occurred, and the shutdown checks passed. Otherwise record PARTIAL/ABORTED or
OUTCOME_UNKNOWN with delivered estimate and reason. A time cap is an abort, never
proof of successful dosing. Never automatically top up an aborted or uncertain dose.

After pump OFF, observe available electrical feedback and flow/pressure over a bounded
settling interval, close the upstream outlet, then verify isolation with available
sensors. Sustained flow beyond the profile's coast/leak allowance causes LOCKED_OUT.
Residual pressure alone is not proof of continuing flow; closed systems may retain it.
Do not open an arbitrary destination to relieve pressure. If shutdown cannot be
verified, show UNKNOWN and block further delivery on the affected hydraulic resource.
When available, PSU may remove the mapped PC rail after CCU requests emergency
isolation; this is an additional layer, not PC's only stop mechanism. Standalone PC
has no remote rail-cut fallback. Shorted MOSFETs and stuck hydraulic isolation may
require hardware protection/manual intervention that firmware cannot supply.

### 5.6 Fault Detection, Diagnosis and Pump Failover

Separate the detector's observed symptom from its diagnostic hypothesis. For example,
`FLOW_LOW` is observable; `PUMP_FAILED` may remain unconfirmed. Store raw/filtered
evidence, sensor quality, operating phase, onset time and affected resource. Do not
label every low-pressure event a leak or every no-flow event a pump failure.

| Evidence in a validated operating phase | Action and diagnosis limits |
| --- | --- |
| Low/no flow, low pressure | Stop within bounded timeout; could be empty tank, lost prime, inlet restriction, pump or sensor failure |
| Low/no flow, high pressure | Stop for blocked path/stuck-closed valve; switching pumps is prohibited |
| High flow or unexpected flow with low pressure | Suspect leak/open path; stop/isolate; do not increase pumping to compensate |
| Flow persists after OFF/isolation | Suspect electrical/hydraulic isolation failure or siphon; lock out shared resource |
| PRESS1/PRESS2 disagree or protective ADC invalid | Stop; pressure evidence is unavailable, not evidence that a pump is bad |
| Valid empty-tank indication | Stop/inhibit; refill/preflight required, no reserve-pump trial |
| Observable pump electrical fault | Stop failed output; permit reserve only if shared supply, drivers and hydraulic path remain safe |

A reserve trial is allowed only after stopping the first pump, checking that no common
cause is active (tank, leakage, blockage, supply, ADC/pressure validity), and verifying
remaining operation time/volume and destination permission. At most one trial is
allowed. Reuse the same operation ID, cumulative volume, deadline and durable claim;
do not grant a fresh full dose or startup budget. Verify the reserve against its own
bounded response envelope. Failure stops and latches the operation/resource. Success
marks the first pump unavailable for future automatic selection until its recovery
procedure succeeds. Do not automatically retry a known-failed pump for runtime balancing.

Where feedback cannot distinguish a pump-specific fault from a common fault, report
ambiguous failure and stop. A diagnostic reserve trial with ambiguous evidence is not
an automatic recovery policy; it requires a separately bounded maintenance operation.

Detectors have phase-specific enable conditions, valid-sample requirements, warning
and trip limits, persistence/debounce duration, hysteresis and clear duration. Critical
electrical/pressure limits use the fastest available validated path; supervisory
debounce cannot mask them. A stale/missing protection sample is a fault itself.
Validate each detection latency plus output-stop latency against the profile's maximum
allowed uncontrolled water/pressure exposure. Thresholds remain hardware-calibrated,
not arbitrary constants selected solely to make simulation tests pass.

### 5.7 Moisture Campaigns and Durable Limits

A moisture campaign contains bounded dose operations separated by an explicit soak
interval. Start only after the low threshold persists for the configured valid-sample
window; stop the campaign when the target is reached after soak. Do not continuously
pump until an instantaneous soil reading rises. Stop at the allowed-window boundary
using a bounded final dose or inhibit a dose that cannot finish within the window.

Limit dose size, number of doses per campaign, campaign duration, rolling 24-hour
destination volume and minimum interval between campaigns. Persist reservations and
campaign progress before delivery so reboot or clock adjustment cannot reset the
budget. Claim scheduled and manual water against the same destination budget;
maintenance water has a separate explicit budget and audit record. If the clock or
durable budget state is uncertain after reboot, retain reservations/inhibit automatic
watering until reconciled; do not assume the budget became empty.

Use fresh post-soak readings; a flat reading can indicate slow soil response, bad
sensor placement or a failed sensor. Lack of response after a bounded campaign stops
further automatic dosing and raises a response fault. It does not prove sensor failure.
For group watering, one reference sensor does not establish each plant's moisture;
expose that approximation in configuration and history.

### 5.8 Fault Lifecycle and Recovery

Fault lifecycle is `SUSPECT -> ACTIVE -> CONDITION_CLEARED -> RECOVERED`; severity,
latching, acknowledgement and affected scope are separate fields. Rate-limit repeated
events while retaining first/last occurrence, count and evidence. Acknowledge means
the operator saw a fault; it does not assert that its cause disappeared.

User-confirmed recovery policy: informational connectivity faults can
clear after stable valid observations and normal handshake; leak, unexplained flow,
overpressure, electrical output faults and both-pump failure require the condition
to clear, operator acknowledgement and safe preflight. No recovery resumes an
interrupted operation. A later schedule occurrence is a new request subject to all
budgets and interlocks. Do not power-cycle or retry pumps repeatedly to clear faults.

Isolation scope follows hydraulics, not merely device identity. A soil sensor failure
may inhibit one destination; a VC stuck open may inhibit its entire Trunk; unknown
manifold leak or upstream isolation failure inhibits all PC destinations. Loss of a
closed-state acknowledgement for a VC on the same Trunk blocks that Trunk until
reconciled, even when a different VC was the intended destination.

### 5.9 Algorithm Verification Additions

Extend S10-S14 with transition-table unit tests covering every state, event and
guard, including simultaneous fault/command/timer events. Keep expected transitions
independent from the production transition table. Add these file-driven scenarios
beyond the existing 60; none replace a required case:

| ID | Case | Required outcome |
| --- | --- | --- |
| SC61 | Pump failure after a partial dose | Reserve uses only remaining dose/time; cumulative meter never resets |
| SC62 | Delayed START/RENEW after STOP and response-cache eviction | Terminal operation cannot restart |
| SC63 | Renewal arrives exactly at lease expiry | Expiry wins; no output reactivation |
| SC64 | Normal coast pulses versus sustained post-stop flow | Bounded coast counted; sustained flow locks out resource |
| SC65 | Low flow caused by blocked path or invalid pressure sensor | No automatic reserve-pump trial |
| SC66 | Moisture rises only after soak | No premature repeated dose; correct campaign termination |
| SC67 | Reboot/time change during moisture campaign | Durable reservation and rolling limit preserved |
| SC68 | Failed/stale sensor during delivery | Local protection/affected operation stops within declared deadline |
| SC69 | Fault acknowledged while physical condition persists | Remains inhibited; no actuation |
| SC70 | Uncertain closure of another VC on the same Trunk | Whole Trunk inhibited; unrelated isolated network policy checked |
| SC71 | Infeasible dose below resolution or beyond time budget | Configuration/request rejected before actuation |
| SC72 | Isolation unavailable in standalone PC | Lockout and explicit manual-intervention indication; no false stopped-flow claim |

### 5.10 Active Watering Link Supervision

WC supervises PC and every configured VC separately, including while actuators are
running. PC and VC independently supervise permission from WC using local monotonic
timers. A valid electrical bus connection alone is not evidence of a responsive
controller or a safe operation.

Keep separate state for transaction response deadlines, last valid status/measurement,
device boot/session identity, operation progress and actuator permit expiry. A CRC-valid
frame from another device, an old response, duplicate telemetry or a configuration
read must not refresh operation permission or measurement freshness. Only the matching
current-session renewal can extend a permit. Cache duplicate renewal results without
extending expiry again; otherwise retries could keep an unconfirmed output enabled.

Per-device link states: `UNKNOWN -> ONLINE -> SUSPECT -> LOST -> RECONCILING -> ONLINE`.
A missed response immediately records SUSPECT. Retry only within the remaining active
operation safety budget. LOST is declared when the configured supervision deadline or
bounded retry budget is exhausted. Do not wait for a slow inventory-discovery timeout
to stop watering. Link state and operation state are distinct: an aborted job stays
terminal even if the link recovers before the device is declared LOST.

| Failure during watering | WC response | Independent device response |
| --- | --- | --- |
| WC cannot confirm PC status/renewal | Stop sending new delivery permission; send idempotent STOP if possible; mark outcome uncertain and inhibit new PC jobs | PC stops on its existing permit/deadline/volume limit, without waiting for WC |
| WC cannot confirm the active VC | Do not renew PC permit; send PC STOP immediately when reachable; request VC close | VC de-energizes at local expiry; PC stops independently even if VC never replies |
| WC loses both PC and VC / shared bus fails | Abort orchestration; no new jobs; retain accounting reservation | Existing PC and VC local timers terminate actuation |
| Unrelated VC on another isolated network disappears | Mark device unavailable; inhibit its destination; current operation may continue if its dependencies remain healthy | Active PC/VC retain their own protections |
| Another VC on the active Trunk loses confirmed closure | Stop affected Trunk operation and inhibit that Trunk until reconciled | PC stops or expires; uncertain destination is not assumed closed |
| Replies lost but WC commands still reach device | Treat lack of confirmation as failure; bounded retries then STOP/no renewal | Any unacknowledged accepted renewal is bounded; duplicates cannot extend it again |
| Commands lost but replies/old telemetry still arrive | Reject stale matches as proof of command acceptance; abort on supervision deadline | Local permit expires despite received unrelated traffic |

When PC stop cannot be confirmed, do not immediately close the active VC solely
because a status reply was lost: that could deadhead a still-running pump. Stop renewing
both permits, attempt STOP, and rely on the validated PC-before-VC expiry ordering.
Retain the currently granted VC lease through the worst-case PC stop interval; its
local expiry still provides a bounded end. Emergency overpressure/other local faults
remain independent and may force immediate isolation. Consider mapped PSU rail removal
when available, but never assume it exists in standalone mode.

Compute conservative permit bounds without assuming synchronized MCU clocks. For
a renewal sent at WC monotonic time `t_send`, the earliest possible device expiry is
based on `t_send` plus the lease discounted for fast device-clock drift. The latest
possible expiry includes maximum command-delivery delay and slow-clock drift. Use
the earliest confirmed VC bound and the latest possible PC bound, including any
unacknowledged renewal that might have been accepted. Require:

`latest_PC_permit_expiry + maximum_PC_stop_latency + margin < earliest_confirmed_VC_expiry`

Before renewing PC, validate that inequality and enough remaining time for the
transaction/retry/STOP budget. Otherwise abort safely. Every permit is also capped
by the immutable operation deadline. Discard expired queued commands and drain old
session traffic so transport backlog cannot create an unbounded late renewal.

Define profile parameters for response timeout, bounded retries, maximum status age,
active supervision deadline, PC/VC leases, clock drift, transport delay and stop
latency. Enforce feasible inequalities using the worst-case bus budget from section 6.
Test detection-to-stop and maximum additional water bounds from these parameters;
do not invent one universal timeout for all hydraulic installations.

Reconnect enters RECONCILING: verify identity/boot/session, establish fresh command
authority if needed, read operation/output/volume/fault/config status, confirm safe
idle, and revalidate affected paths. Never replay START automatically. A communication
fault alone may clear after stable valid checks; serious latched hydraulic/electrical
faults still require the user-confirmed manual acknowledgement policy. Preserve the
interrupted operation as partial/unknown until evidence resolves it, without topping up.

Record device/operation ID, direction or transaction affected, timeout/CRC/overrun
counters, last valid response age, detection time, STOP attempts, permit bounds and
confirmed versus unknown output state. WC WebUI must show LOST/UNKNOWN, not stale
green status. Local PC/VC fault indication remains available when WC cannot communicate.

Add the following scenarios; S06 and S10-S12 implement these supervision rules:

| ID | Case | Required outcome |
| --- | --- | --- |
| SC73 | PC-only communication loss during Trunk delivery | WC aborts; PC locally stops; VC ordering respects worst-case PC expiry |
| SC74 | Active-VC-only communication loss while PC is reachable | Immediate PC STOP request, no renewed pump permission, VC local expiry |
| SC75 | Lost replies while renewals reach PC or VC | Bounded uncertainty; duplicate renewals do not indefinitely extend output |
| SC76 | Lost commands with stale/other-device responses arriving | No false freshness/permit extension; device stops locally |
| SC77 | Transient loss followed by reconnection after abort | Reconciliation clears link only; aborted dose never resumes |
| SC78 | Maximum bus load, asymmetric delays and clock drift | Permit inequality and detection-to-stop/water bounds hold or request is rejected |

## 6. Communication Contract

One C codec serves half-duplex RS-485 and private CCU/PSU UART. Explicit little-endian
fields, no raw struct casts. Proposed version-1 body:

`version:u8 | dst:u8 | src:u8 | type:u8 | payload_len:u16 | session:u32 | seq:u16 | flags:u8 | payload:0..128 | crc16:u16`

Use `0x7E` delimiters; escape `0x7E/0x7D` with `0x7D` and XOR `0x20`.
CRC-16/CCITT-FALSE covers header+payload. Maximum body is 143 bytes; worst-case
escaped frame including delimiters is 288 bytes. Reject bad length/version/flags
before dispatch; bound parser buffers and incomplete-frame timeout.

Master address 1, PC default 2, VC defaults 0x10..0x2F, broadcast 0xFF. PSU has fixed
endpoints on its private UART. Only one master initiates transactions; standalone PC
still responds as a slave to a diagnostic computer. Alarms are retrieved by polling.
One outstanding request per bus, bounded retries, explicit NAK versus timeout.
Retries reuse session/sequence/operation ID; duplicate requests return status rather
than repeat actuation. Start a new session after resets; reject old traffic and bound
retry caches. ACK means acceptance, not completion. Renew session before sequence wrap.

Discovery uses master-selected serial prefixes and dedicated response windows;
errors/timeouts trigger subdivision and bounded retries. A valid reply is verified
by serial-targeted unicast and the search continues excluding resolved identities,
so a captured reply cannot conceal another device. Assign/persist/verify address.
Unresolved or duplicate-serial discovery faults prevent affected devices being armed.
Simulate bus occupation and collisions. No simultaneous ACKs to broadcast STOP;
verify stopped state by unicast. Background discovery cannot starve lease renewals.

RS-485/UART does not supply reliable collision detection: overlap may produce no
frame, a CRC error or a valid captured frame. Test all three outcomes. Identity replies
are suppressed for the current discovery epoch only after acknowledged serial-specific
selection; reset clears suppression. Bound the prefix-search work and repeat inventory
passes. This is best-effort discovery, not a proof that every physical device exists.
Commissioning compares discovered devices against configured inventory; unresolved
devices stay unarmed. If automatic discovery fails electrically, allow commissioning
one connected device at a time. RS-485 bias, termination, transceiver unit load and
DE turnaround are hardware requirements; DE releases on UART transmission-complete,
not merely on DMA-buffer completion. Bus simulation must not expose an omniscient
collision flag to firmware that the real UART cannot provide.

Messages: identity/capabilities, telemetry/quality, delivery start/status/stop, leases,
modes, self-test, config stage/validate/commit/read, power, logs/counters, address
assignment, update begin/chunk/verify/activate/status. Initial simulation profile is
115200 baud 8N1, configurable. Calculate worst-case polling/lease budget for 32 VC,
including escaping, turnaround and retries; reject infeasible timing configurations.

For scale: at 115200 baud 8N1, a worst-case 288-byte frame occupies 25 ms.
Thirty-three devices with maximum-size request and response already consume 1.65 s,
before turnaround/retries. Thus a universal 500-ms full-inventory poll is infeasible
in that case. Use short active-operation status/lease frames with priority, slower
background telemetry, paginated history and paused/bounded maintenance transfers.
Publish the actual message-size/poll budget before choosing default lease settings.

## 7. Persistence, Updates and Web UIs

### 7.1 Durable Data

Encode record header (magic, schema, length, generation, CRC) and payload explicitly.
Two config slots and a final commit marker recover the newest complete generation
after torn writes. Stage and validate CCU/PC configuration; bind operations to revision
and inhibit on mismatch. Reject topology/calibration changes during delivery.

W25Q16 is 2 MiB; PC FRAM is 128 KiB. Simulate NOR page/sector boundaries and
erase-before-program; FRAM byte writes without erase; SD block/filesystem failures
using sparse images. Include MCU internal flash for identity/update testing.

C logging and registration libraries persist bounded event rings, operation records
and segmented sensor history. SD holds at least 100 days at configured recording
cadence, independent of telemetry polling. Example: 256 channels * 24 bytes * 1440
samples/day * 100 days = 884,736,000 bytes, plus indexes/filesystem/event overhead.
Validate capacity with spare space. RAM contains bounded caches only. Stream exports;
SD loss reports gaps and preserves essential bounded events. Record source, sequence,
time validity and quality; persist pump/valve runtime and activation counters.

PC durable occurrence claims live in FRAM. CCU must persist a claim in its available
durable journal before starting a scheduled operation; if persistence fails, inhibit
that automatic start rather than promise no double-dose. If only an in-progress claim
survives reset, treat its outcome as uncertain/aborted and do not redeliver. This is
at-most-once scheduling, not exactly-once physical delivery. Config commits across
devices are not one atomic transaction: use prepare/validate, per-device commit and
revision reconciliation, with affected destinations inhibited during incomplete rollout.
Reserve NOR wear budget for critical claims/faults, not high-rate telemetry.

### 7.2 Updates

Firmware updates are required by `system.md`. Implement host workflow for CCU, PSU,
PC and VC: upload manifest, verify target/version/length/hash, stage, transfer chunks,
verify, activate, report boot status. Reject updates during watering. CCU coordinates
PC/VC over RS-485 and PSU over UART; explicitly model PSU update power continuity.

Model a protected recovery loader and one application slot for small STM32 devices.
Interrupted updates remain recoverable through retransmission; do not assume dual-bank
rollback. CCU stages images on available storage. Test corruption, wrong target and
power failure. Final target bootloader layout and authenticity policy are deployment
gates; CRC/hash alone is not authenticity. Target skeletons reserve/check memory;
actual flashing and bootloader bring-up remain deferred.

PSU recovery loader must hold a defined CCU supply policy while updating; otherwise
the updater can disappear when the PSU application is erased. This behavior requires
early schematic/power-gate confirmation. Where it cannot be guaranteed, PSU update
requires an external service-power/update path; represent that limitation explicitly
in host capabilities rather than pretending an unattended update succeeds.

### 7.3 Interfaces

WC WebUI uses CCU command handlers in simulation and on target: dashboard, manual
control, schedules, diagnostics, configuration, history/CSV/JSON export, self-test
and updates. Provide mobile/desktop layouts, keyboard access, labels, focus and
textual status independent of color. Include host representations of local display,
QR/link, buttons, buzzer and LED patterns. Model WiFi provisioning through the local
interface; missing WiFi must not block safe autonomous operation.

Simulator WebUI has a separate host-only listener (default loopback 8081; WC host
listener 8080). Edit world conditions, inject scoped faults, pause/step/change pacing,
run scenarios and reset. It remains available with CCU off. Separate listeners do
not require separate processes. Production builds exclude simulator routes/symbols.

Define `/api/v1` status, devices, config revisions, operations, faults, history/export,
self-test, updates and SSE events. Mutations enqueue commands and return operation
IDs; expose accepted/running/completed/failed state. Validate inputs and stale revisions,
bound bodies/queues/slow-client buffers, resnapshot on SSE reconnect. HTTP/no password
matches requirements; use same-origin mutations and no wildcard CORS. Simulator
mutations never appear in WC API.

### 7.4 Power-On Checks and User-Started Diagnostics

These are required WC core services, usable through the WC WebUI on both the host
and actual system. They are not features restricted to the Simulator WebUI.

Boot sequence: `SAFE_OUTPUTS -> LOCAL_CHECKS -> INVENTORY_CHECKS -> READY/DEGRADED/BLOCKED`.
PSU performs its independent supply/protection checks before enabling CCU. CCU
validates configuration/schema/CRC, reset cause, storage availability, time validity,
local peripherals and PSU communication/status. It starts the diagnostic HTTP service
as soon as its dependencies permit, even when watering is BLOCKED. Then it enables
configured downstream rails in sequence and checks expected PC/VC identity, firmware
capability, configuration revision, communication, sensor quality and safe output state.
Every step has a deadline; a missing device cannot hang startup indefinitely.

Automatic boot checks are non-watering checks: do not energize pumps or open water
valves to test hydraulics on every power cycle. Electrical diagnostic pulses, if
required by a board, need a validated non-actuating profile; otherwise report that
check as requiring a manual actuator test. First commissioning or a changed topology
requires explicit initialization/arming confirmation. A previously commissioned system
may become eligible after successful boot checks, subject to existing interlocks and
durable schedules; it never resumes an interrupted operation.

Integrity is dependency-based, not one Boolean: unavailable WiFi/SD may yield
DEGRADED service, a failed PC blocks watering, and a failed VC can block its hydraulic
scope. Distinguish current health, last test result and readiness for each function.
A diagnostic result does not override an active fault or declare unobservable hardware
healthy. Continuous runtime checks and local safety protections remain active after boot.

WC WebUI **Diagnostics > System Checks** provides these actions:

- Run WC self-check (CCU and PSU).
- Run system integrity check (WC, PC and all configured VC; electrical/sensor/link checks).
- Run full check including hydraulics, with explicit confirmation that water will flow.
- Run a supported selected-subsystem check, view progress, or cancel a running test.

Use one check-run coordinator with a bounded queue and unique run IDs. Passive checks
may run during watering only if their profile is classified nonintrusive and fits the
communication budget. Destructive storage tests, communication load tests, configuration
changes and actuator/hydraulic checks require exclusive maintenance ownership. A request
conflicting with watering returns BUSY with the reason; the user can explicitly stop
watering and start again. Starting a test does not silently interrupt a dose. Cancelling
an intrusive test uses the normal stop/verify-stop path, never immediate release of
ownership. Browser disconnection does not cancel core execution; local deadlines still
apply. After a test, queued schedules undergo normal missed-occurrence/interlock rules.

Each run records trigger (boot/manual), profile, initiating command, start/end UTC and
monotonic duration, time validity, config/firmware revisions, tested inventory and results.
Each check records stable check ID, subsystem/device serial, what was checked, evidence
or measured value/unit, expected range/criterion, timestamp/duration, result, reason,
fault code and recommended action. Results are `PENDING`, `RUNNING`, `PASS`, `WARN`,
`FAIL`, `SKIPPED`, `UNSUPPORTED`, `TIMEOUT` or `CANCELLED`. Missing required checks or
unsupported coverage must not produce an unconditional overall PASS.

The page shows an overview and expandable WC/CCU, PSU, PC, each VC, storage, time,
WiFi/RS-485 and hydraulic-network rows. Show live health, last-run status/age and
watering availability separately. Drill-down lists every planned check, including
skipped checks and the reason. Support historical run selection and JSON/CSV report
export. Persist full run reports on SD; retain bounded last-summary/critical failures
on NOR. If persistence is unavailable, label the report volatile and expose the fault.
On reset mark a previously running report INTERRUPTED/INCOMPLETE at run level.

API: `POST /api/v1/check-runs`, `GET /api/v1/check-runs`,
`GET /api/v1/check-runs/{id}`, `POST /api/v1/check-runs/{id}/cancel` and run-scoped SSE
events. Return accepted run ID immediately; never hold an HTTP request open for an
entire hydraulic check. Read-only status/report access remains available when watering
is blocked, provided the CCU server itself is operational.

### 7.5 Telemetry History, Charts and Logs

WC WebUI **History > Telemetry** reads registered durable data, not only current RAM
telemetry. Select time range, WC/PSU/PC/VC, network/destination and sensor channels.
Provide preset and custom ranges, zoom/pan, legend, units, hover values and an accessible
table alternative. Plot compatible units together or in separate aligned panels;
overlay watering periods and fault/check-run markers when requested. Include soil
moisture, temperature, light, pressure, flow, tank level, voltage/current and battery
measurements actually available in the configuration.

Render charts in the browser using lightweight JavaScript and Canvas/SVG. No server-side
chart rendering or full-history transfer is required. A bounded query specifies channels,
time range and maximum points. Select raw samples for short ranges; for longer ranges
return time buckets with min/max/mean/count and invalid/gap counts so spikes are not
hidden by averaging. Display resolution/aggregation explicitly. Preserve gaps instead
of drawing lines across missing or invalid data. Do not fabricate zero measurements.
Show retained date range, storage loss, clock discontinuities and calibration changes;
records without valid UTC remain identifiable by boot ID/monotonic time and are not
silently placed on a trusted calendar axis. Export raw data separately through streaming.

WC WebUI **History > Logs** provides event/diagnostic logs, watering operation history,
fault transitions and self-test runs. Filter by time, severity, controller/subsystem,
fault code, operation/run ID and text. Use bounded cursor pagination and optional live
follow; reconnect without duplicating records. Show measured/estimated water and
partial/unknown outcomes in watering records. Keep active faults distinct from historical
fault events. Viewing/acknowledging a fault never deletes its history. Hide credentials
and sensitive configuration values from logs/exports.

Historical reads and exports are lower-priority storage jobs with bounded RAM and
concurrency. The control loop and leases must remain timely while a user loads a
100-day chart or exports logs. During SD removal show the available cached summary
and an explicit history-unavailable/gap state; do not claim full history is present.
Retention follows section 7.1 and exposes truncation/oldest retained record in the UI.

API: `GET /api/v1/history/telemetry` (range, channels, point budget),
`GET /api/v1/history/logs` (filters, cursor), and streaming export endpoints.
Specify schemas and upper limits in S15/S17 before implementing chart queries.
Test aggregate results against raw records, including peaks, gaps and bucket edges.

Required acceptance cases for these user-facing functions:

| ID | Case | Required outcome |
| --- | --- | --- |
| SC79 | Power-on with a missing VC and unavailable SD | Startup terminates; per-subsystem evidence and degraded/blocked scopes shown; no automatic hydraulic test |
| SC80 | User starts each supported check profile from WC WebUI | Run ID/progress/full check list and per-subsystem results available and persisted where possible |
| SC81 | Intrusive test requested during watering, then cancelled after explicit safe start | Initial BUSY response; explicit restart only; cancel stops/verifies outputs before releasing ownership |
| SC82 | Browser disconnect/reboot during a check | Reconnect shows running/completed report; reboot marks unfinished run incomplete, never PASS |
| SC83 | Historical chart with peaks, invalid samples and clock/storage gaps | Correct bounded aggregation, visible gaps/units/resolution, raw export available |
| SC84 | Long history/export and live logs during watering | Filters/pagination/reconnect correct; bounded memory; safety and lease deadlines still met |

## 8. Step-by-Step Implementation and Test Gates

Implementation starts only after approval. Each step adds code, relevant tests and
interface documentation together. Do not advance past failing gates. Unit tests
exercise behavior and boundaries, not trivial getters or duplicated implementation.
Use Unity for C units and CTest orchestration with `unit`, `integration`, `scenario`
and `rtos` labels. Pin FreeRTOS/SDK and host YAML parser versions; keep host dependencies
out of target links. Documentation is maintained throughout, not postponed to the end.

| Step | Deliverable and dependency | Gate before proceeding |
| --- | --- | --- |
| S01 | Host CMake, tests, CI and separate target build directories | Real core unit test runs; deliberately wrong expected result fails; warnings enabled |
| S02 | Four SDK/LL/FreeRTOS target skeletons, linker scripts, map reports; after S01 | Four ELF links within device regions; unsupported board drivers cannot return fake success |
| S03 | Core event API, clocks, reset lifecycle, event engine and minimal RTOS adapter; after S01 | Repeated virtual trace equal, pause has no hidden time, stale callbacks discarded; real-time adapter smoke passes |
| S04 | Versioned YAML configuration/scenario schema and headless runner; after S03 | Invalid schema rejected, unique IDs, per-case storage isolation, failed assertion gives nonzero exit/report |
| S05 | CRC, wire codec and incremental parser; after S01 | Golden byte vectors, escaping, bad length/version/CRC, truncation and resynchronization |
| S06 | Bus/UART links, discovery, retries, sessions, deduplication; after S03-S05 | Collision recovery, 32 VC discovery, duplicate command one effect, stale response ignored |
| S07 | NOR/FRAM/SD/internal-flash models, config codec and commit recovery; after S03 | Storage boundaries, torn writes, last-valid generation, unarmed invalid-config fallback |
| S08 | Calibration/quality pipeline, physical models and fault injection; after S03-S04 | Water conservation, Hall pulses, pressure response, stale/short/open readings; no fault-ID visibility to firmware |
| S09 | PSU startup, rail sequencing and battery policy; after S06-S08 | Independent boot, CCU cycle, downstream rail propagation, standalone external supply |
| S10 | PC arbiter, local protections, flow/pressure loops and pump selection; after S06-S09 | Safe outputs on reset/lease/pressure/time/volume faults; reserve tried at most once |
| S11 | VC valve lease and diagnostics; after S06-S08 | OFF on reset/timeout, sensorless operation, unsupported checks reported honestly |
| S12 | CCU topology/commissioning/delivery coordinator; after S10-S11 | VC ready before pump, lost ACK reconciled, exclusive volume accounting, failed path isolated |
| S13 | Schedule/moisture core and standalone PC program; after S07,S12 | Daily/weekly/N-days, midnight, clock changes, invalid RTC, soak/daily cap, no reboot double-dose |
| S14 | Fill/blow-out, boot/integrity checks, manual check-run coordinator, fault matrix and local UI; after S09-S13 | Bounded exclusive maintenance, four check groups, per-check evidence/status, cancellation/reboot reports, latched recovery, indicators |
| S15 | Durable telemetry/log/check-run history, chart aggregation, counters and streaming export; after S07,S13-S14 | Reboot persistence, 100-day fixture, min/max/mean/gap query correctness, ring wrap, SD loss, bounded RAM |
| S16 | Host update workflow/recovery model; after S06-S07,S10 | Wrong-target/hash rejection, interruption at each stage, recovery, update blocked during watering |
| S17 | WC API and lightweight UI including System Checks, telemetry charts and log viewer; after S12-S16 | Manual profiles/progress/subsystem reports, historical charts/filters/export, safe conflicts, SSE reconnect, mobile/keyboard access, update flow |
| S18 | Simulator API/UI; after S04,S08,S17 | Recorded-input replay, pause/step, scoped faults, CCU-off reachability, no target simulator routes |
| S19 | Complete FreeRTOS adapters and real-time integration; extend S03 through S18 | Bounded queues/stacks, priorities/watchdog, control not blocked by HTTP/storage; all four target links pass |
| S20 | Acceptance suite and documentation reconciliation; after all above | All 96 scenarios plus unit/integration/RTOS/browser tests, sanitizers, maximum topology and retention pass; catalog limitations explicitly reconciled |

Add scenarios continuously from S04; S20 completes coverage rather than introducing
testing. Cross-compile portable increments from S02 and inspect memory growth. STM32
uses static allocation, a small bounded task set and no normal-operation heap use.
CCU separates control from HTTP/storage where needed. ISRs capture/enqueue only;
watchdog refresh requires critical-task progress. Hardware timing needs later bench tests.

Expand S02 into four explicit feasibility artifacts before accepting its gate: exact
part/package/peripheral matrix, memory/bootloader partition spreadsheet, minimal
FreeRTOS linked images (add the real codec after S05), and pin-conflict/unsupported-driver report. Expand S03
with direct-core versus RTOS-adapter differential fixtures. Expand S08 with physics
step-size convergence, unobservable fault cases and quantified volume uncertainty.
Run S19 adapter checks incrementally after S09-S16; it is not permission to postpone
FreeRTOS integration until the application is complete.

Proposed layout: `shared/{comm,proto,config,log,data,control}`, `controllers/{wc/ccu,wc/psu,pc,vc}`,
`hal/{include,host,mcu}`, `sim/{core,world,bus,fault,scenario}`, `webui`, `testui`,
`configs`, `scenarios`, `tests`, `cmake`, `docs`.

These are future implementation commands, not evidence of an existing build:

```sh
cmake -S . -B build/host
cmake --build build/host
ctest --test-dir build/host -L unit --output-on-failure
ctest --test-dir build/host --output-on-failure
```

### 8.1 Execution Rules and Evidence

The S01-S20 table is the roadmap; the checklist below defines its executable work
packages. Follow ascending step order by default. Independent host work may proceed
when a hardware-evidence gate is blocked, but mark that gate BLOCKED and do not
declare the target milestone complete. Dependencies refer to completed contracts,
not merely directories or stub files. In particular S02 cannot require the codec
implemented in S05; revisit its resource report once the codec exists.

For each step record status (`NOT_STARTED`, `IN_PROGRESS`, `BLOCKED`, `VERIFIED`),
changed paths, tests/commands and results, scenario IDs covered, memory-budget change,
known limitations and next dependency. Store future implementation evidence under
`build/reports/`; keep durable interface/decision documentation in `docs/`. A check
box is not evidence by itself. Do not commit or alter existing work unless authorized.

Every step follows this loop:

1. Inspect the current worktree, applicable instructions and prerequisite evidence.
2. Specify inputs, units, outputs, ownership, invalid inputs and failure behavior.
3. Add meaningful behavioral tests; confirm the new assertion fails before its fix
   when practical. Do not leave intentionally failing tests in the completed suite.
4. Implement the smallest working increment using production core code in tests.
5. Run focused tests, dependent regressions and relevant target builds. Record failures
   and resolve them before accepting the gate; do not remove assertions to obtain green.
6. Update the contract, requirement/scenario mapping and completion evidence.

S01 must make CTest fail when an expected test label is empty; a successful run with
zero tests is not a pass. Use `--no-tests=error` where supported by the pinned version.
Sanitizer and target build directories are separate from the normal host build.
Run the complete implemented regression suite at each integrated step boundary;
run focused tests during local iteration. Browser checks begin when real endpoints exist.

### 8.2 Detailed Work Packages

#### S01: Reproducible Build and Test Foundation

1. Inventory existing changes and available tools; preserve source requirements and
   deleted legacy files. Record supported host platform (Linux baseline).
2. Create CMake targets separating shared C, PC/VC C, WC-specific C++ classes,
   host-only C++ and per-MCU adapters. Enable
   warnings on project code; do not apply project warning policy blindly to vendor code.
3. Integrate Unity/CTest and pinned dependency acquisition; establish test labels and
   JSON/JUnit report paths. Add one useful units/range-validation primitive and its test.
4. Configure CI to build and execute actual tests, with missing dependencies reported
   explicitly. Document normal host and sanitizer commands.

Verify clean configure/build, pass/fail exit propagation, no-tests failure and repeatable
dependency resolution. Evidence: build log, test inventory and first unit-test report.

#### S02: Fixed-Hardware Feasibility

1. Verify exact existing part/package data, SDK/port support, pin assignments and peripheral
   availability. List discrepancies; never resolve them by changing hardware.
2. Create separate `wc_ccu`, `wc_psu`, `pc`, `vc` target configurations and safe-output
   startup skeletons. Unsupported driver calls return explicit errors.
3. Link FreeRTOS and startup code; allocate provisional bootloader/config regions,
   static queues/task stacks and ISR stack budget. Produce maps using real device limits.
4. Prototype CCU network/SSE and storage interfaces at compile level; defer runtime proof
   to host adapters and eventual board testing. Add codec resources only after S05.

Verify all four links, no host-only symbols, exact memory bounds and resource headroom.
Evidence: maps, size reports, capability/pin matrix and blocked-feature register. If
schematics/tools are missing, report BLOCKED rather than inventing a successful gate.

#### S03: Core Contracts, Clock and Event Engine

1. Define fixed-width units, sensor quality, event/command types, explicit controller
   context and bounded command outputs. Define monotonic versus calendar time contracts.
2. Implement event ordering, next-deadline advancement, pause/step, pacing and reset
   generations. Split physical integration at actuator/fault changes.
3. Add a minimal FreeRTOS task adapter calling the same event handler; initialize
   asynchronous HAL operations with completion/error events.
4. Record canonical traces and reject zero-time non-progress loops.

Verify equal-time event precedence, expired permits versus late commands, integer
overflow boundaries, stale callbacks after reset and direct-core/RTOS fixture equivalence.
Evidence: trace comparisons and adapter smoke report; no accelerated RTOS claims.

#### S04: Configuration and Scenario Harness First

1. Define schema v1 for topology, capabilities, profiles, initial physical state and
   scenario events/assertions. Reject invalid references, duplicate keys and unknown units.
2. Create unarmed default, standalone and maximum-topology fixtures; never embed
   production calibration assumptions in parser defaults.
3. Implement headless sequential execution, isolated storage, deterministic seed,
   bounded run duration, failure traces and JSON/JUnit reporting.
4. Add `always`, `never`, `eventually_within` assertions and recorded external inputs.

Verify malformed configuration, intentional behavioral failure, timeout, cleanup and
repeat-run isolation. Evidence: schema contract and runnable harness examples. These
examples do not count as completed acceptance scenarios until they exercise real behavior.

#### S05: Shared Wire Codec

1. Freeze byte-level field definitions, length/CRC coverage, flags and legal message types.
2. Implement encoder, bounded incremental parser, escaping and incomplete-frame timeout.
3. Add independent golden vectors, truncation at every position, maximum escaping,
   invalid length/version/flags and random malformed-byte input tests.
4. Link the codec into all four target skeletons and refresh S02 resource reports.

Check shared headers from C and C++ translation units; WC links classes against the
same C codec archive, while PC/VC remain free of WC classes and C++ runtime dependencies.

Verify parser recovery and no out-of-bounds access under sanitizers; verify host/target
serialization uses identical bytes. Evidence: protocol contract, unit results and map delta.

#### S06: Transport, Discovery and Link Supervision

1. Implement byte-timed half-duplex bus and private UART link; expose UART-observable
   outcomes only, including collision capture, corrupt frames and silence.
2. Add one outstanding request, bounded retries, sessions, terminal command fencing,
   response-cache limits and idempotent lease renewal.
3. Implement discovery/address assignment and per-device link supervision. Compute
   actual wire budget with maximum topology and prioritized active-operation frames.
4. Add a host serial adapter and diagnostic CLI contract for standalone PC; validate
   against virtual transport now, real USB/serial hardware only when available.

Verify SC01-SC12 using protocol-level test handlers, then rerun against real controllers
at S10-S12. Add one-way faults, cache eviction and sequence/session rollover. Evidence:
transport tests, inventory trace and documented latency/lease budget, not just baud rate.

#### S07: Durable Storage and Recovery

1. Implement bounded media adapters and error injection for NOR, FRAM, SD and MCU flash.
2. Implement explicit record encoding, validation, two-slot config commit and recovery.
3. Add an append/recovery primitive for operation claims, counters and audit events;
   high-level history/query services follow at S15.
4. Define revision staging/reconciliation and safe unarmed fallback.

Verify interruption at each write/commit boundary, checksum/length/version failures,
device boundaries and real reopen after process restart. Evidence: recovery matrix;
do not prove persistence using in-memory state that survived the test.

#### S08: Physical World, Sensors and Fault Injection

1. Implement water-conserving tank/pipe/pump/valve models, pulse-based flow capture,
   pressure dynamics and bounded soil/environment evolution.
2. Add all catalog telemetry channels with raw/calibrated values and capability/quality.
3. Inject scoped electrical, hydraulic, communication and storage faults through model
   inputs, never by altering firmware diagnosis flags.
4. Implement recording/replay of manual conditions and model numerical diagnostics.

Verify conservation, integration-step convergence, pulse resolution, priming/coast,
unobservable parallel-valve faults and profile bounds. Evidence: quantitative model
tests and uncertainty assumptions; no assertion of measured real-plant accuracy.

#### S09: Independent PSU Behavior

1. Implement supply checks, CCU boot enable, downstream-rail authorization and mapped
   power propagation. Preserve standalone PC external power configuration.
2. Add battery/temperature/rail monitoring based solely on existing capabilities.
3. Implement CCU-loss policy, requested shutdown and local protection priority.
4. Add required indicator patterns and update-recovery power-state interface.

Implement PSU-specific coordination in `PsuController` C++ methods with static state;
reuse the C codecs/telemetry primitives and verify its measured Flash/RAM footprint.

Verify rail failures, CCU reset with PSU alive, mains-to-battery transitions, critical
temperature and unavailable feedback. Evidence: S09 scenarios and unchanged fixed-board
capability assumptions; protections must not depend on a working HTTP server.

#### S10: PC Local Actuator and Safety Core

1. Implement output ownership, state/guard table, local permits and terminal STOP fencing.
2. Add pulse accounting, pressure regulation, startup/stop envelopes and verified stop.
3. Implement symptom detectors, common-cause exclusions and single reserve attempt
   preserving cumulative volume/deadline.
4. Add mode transition fencing, durable operation/counter records and standalone authority
   guards; schedule generation follows at S13.

Verify normal dose plus each protection boundary, partial-dose failover, command/timeout
races, uncertain isolation and blocked paths. Assert both commanded outputs and modeled
water effect. Evidence: transition coverage and SC28-SC38, SC61-SC65, SC71-SC72 results
where dependencies are available; finish end-to-end cases at S12/S13.

#### S11: VC Core

1. Implement addressed commands, lease expiry, safe boot and current-operation fencing.
2. Add sensor acquisition/quality, electrical diagnostic evidence and optional sensor handling.
3. Implement LED identification/status, per-boot resource counters and persistent identity.
4. Report unsupported mechanical/electrical checks explicitly rather than fabricate PASS.

Verify valve OFF on reset/expiry, stale/double renewal, bounded flash writes, missing
sensors and commanded-versus-mechanical-state distinction. Evidence: VC unit/integration
reports and Flash/RAM delta on the fixed STM32G030F6.

#### S12: WC Commissioning and Delivery Coordinator

1. Implement inventory/topology validation, serial-to-destination binding, replacement
   workflow, revision reconciliation and explicit arming.
2. Implement request queue and delivery sequencing: prepare VC, bounded PC start,
   progress monitoring, STOP, isolation verification and durable outcome.
3. Implement per-link supervision, conservative lease bounds and reconnection reconciliation.
4. Test concurrent requests and topology changes using real PC/VC/PSU core instances.

Implement WC-specific behavior in the C++ coordinator/supervisor classes from section
4.1.2. Do not create parallel C orchestration merely for the deterministic runner.

Verify default/maximum topologies, no simultaneous destinations, lost acknowledgements,
PC-only/VC-only/bus-wide failures and manual serious-fault recovery. Evidence: complete
operation traces and SC25-SC27, SC49-SC50, SC62-SC63, SC70, SC73-SC78, SC86-SC87.

#### S13: Scheduling, Moisture Campaigns and Standalone Handover

1. Implement recurrence and persisted occurrence claims, missed-occurrence policy and
   time-validity guards; use the same scheduler library in WC and standalone PC.
2. Implement bounded moisture doses, post-soak validation, rolling reservations and
   campaign/day-window guards. Manual doses share destination budgets.
3. Implement PC-program load/readback/enable and explicit AUTO/SLAVE handover.
4. Define partial/uncertain outcomes so restart cannot silently repeat a dose.

Verify calendar boundaries, backwards/forwards changes, reboot at every claim/start/
completion boundary, sensor failure mid-dose and dry-sensor saturation. Evidence:
SC13-SC24, SC55-SC56, SC66-SC68, SC88-SC89 and durable replay reports.

#### S14: Checks, Maintenance and Local User Interface

1. Implement boot integrity coordinator with bounded deadlines and dependency-based readiness.
2. Implement manual profiles, per-check evidence, selected-device checks, cancellation,
   BUSY response and restart/incomplete-run semantics.
3. Add bounded fill/blow-out, tank refill, calibration/service-counter operations and
   ready-for-power-off workflow through normal actuator ownership.
4. Implement local buttons/display/URL/QR, WiFi-provisioning state and source LED tables.

Verify no automatic hydraulic startup test, no maintenance conflict, all planned checks
listed even when skipped, fault-clear versus acknowledgement distinction, safe cancel
and local recovery without WiFi. Evidence: SC39-SC48, SC69, SC79-SC82, SC90-SC96 as
core tests; browser versions follow at S17.

#### S15: Historical Data, Reports and Query Services

1. Build telemetry/event/check-run persistence and indexes over S07 media primitives.
2. Add bounded raw-range/cursor queries, min/max/mean/count/gap aggregation and streaming export.
3. Preserve serial/calibration identity, uncertain time, water estimates and resource counters.
4. Implement retention/eviction/capacity reporting and partial-history behavior on media loss.

Verify aggregate results against an independent raw-data fixture, exact bucket edges,
peaks/gaps, cursor continuity, reboot recovery and 100-day capacity. Evidence: SC51-SC54,
SC83 and storage-load tests. Report fast capacity population separately from real event replay.

#### S16: Host Update and Recovery Workflow

1. Define manifest, image identity/hash, transfer chunks, durable progress and activation states.
2. Implement per-role recovery models and safe-output behavior; enforce maintenance ownership.
3. Verify fixed-hardware PSU/CCU supply assumptions and expose unavailable update paths.
4. Add interrupted-transfer/erase/activation recovery and repeated-request handling.

Verify wrong image/version/length/hash, each interruption boundary, retransmission and
all four roles. Evidence: SC58 matrix and reserved target partition reports. A host
recovery model is not production bootloader validation; leave that distinction visible.

#### S17: WC API and Browser Workflows

1. Freeze bounded request/response schemas and asynchronous operation/check-run semantics.
2. Implement dashboard/control/configuration/diagnostics/history routes and command validation.
3. Build System Checks, telemetry charts, logs/filters/export and update UI using real APIs.
4. Add SSE resnapshot/reconnect, same-origin mutation checks, local assets and accessible UI.

Verify SC59, SC79-SC84 and lifecycle browser cases with Playwright, plus manual mobile
and keyboard checks. Assert incorrect commands are rejected and actual core state changes
match displayed state. Evidence: API reports, browser reports and bounded-request/client
load measurements; no mocked successful backend used as final acceptance.

#### S18: Simulator API and Browser Workflows

1. Add host-only listener and schema for model edits, faults, execution control and scenario runs.
2. Route all changes through recorded event inputs; expose ground truth separately from WC telemetry.
3. Implement pause/step/speed/reset and inspection with independent CCU availability.
4. Ensure product target link/route tables contain no simulator mutation capabilities.

Verify SC60 and concurrent Simulator/WC sessions, paused input ordering, reset isolation
and replay after manual fault changes. Evidence: browser tests, canonical trace comparison
and target symbol/route exclusion report.

#### S19: Consolidate RTOS and Resource Evidence

1. Complete per-target task/ISR/driver adapter ownership without changing core algorithms.
2. Rerun differential fixtures and real-time tests under UART, storage and HTTP load.
3. Inject queue overflow, stalled workers, I2C timeout, UART overrun and watchdog faults.
4. Refresh full link maps, queue/stack budgets and asynchronous-driver capability list.

Verify critical progress independent of slow clients/storage and no silent core bypass
in target code. Evidence: RTOS reports, four updated links and resource ledger. Host
stack measurements do not replace later target high-water/interrupt-latency measurements.

#### S20: Final Acceptance and Handover

1. Validate unique SC01-SC96 inventory and requirement-to-step-to-test traceability; report
   missing, skipped or unsupported cases separately, never count them as passes.
2. Run all implemented suites from a clean build and isolated runtime directories;
   repeat deterministic failures by stored seed/input trace and run sanitizer builds.
3. Exercise default, standalone and maximum fixtures; run both UIs simultaneously with
   control traffic, history reads and fault injection. Recheck all MCU memory reports.
4. Reconcile original catalog and user decisions, including fixed hardware and manual
   acknowledgement, against actual deliverables and outstanding limitations.
5. Deliver build/run/test instructions, configuration/schema/API/protocol contracts,
   diagnostic report examples, known limitations and acceptance evidence.

Gate: all required software behaviors are verified, or a specific incompatible requirement
is explicitly reported for user resolution. Do not label the full system complete merely
because code compiles, 96 files exist, or scenarios substitute unobservable hardware facts.

## 9. Behavioral Scenario Acceptance

Require 96 distinct file-driven cases: SC01-SC60 below, SC61-SC72 in section 5.9,
SC73-SC78 in section 5.10, SC79-SC84 in section 7.5, and SC85-SC96 in section 11.4,
separately from unit tests. Every YAML
case specifies schema version, ID, configuration fixture, initial external state,
timestamped inputs/faults, observations, tolerances/deadlines and cleanup. Use explicit
`at_ms`/`within_ms`, never ambiguous ticks. Assertions include `always`, `never`,
and `eventually_within`. Use stable fault codes and numeric outcomes rather than log text.
Controller mode changes go through command handlers; external state injection cannot
directly overwrite firmware internals. Output machine-readable results and failure traces.

| ID | Condition/action | Required result |
| --- | --- | --- |
| SC01 | Drop delivery ACK | One delivery; reconcile status |
| SC02 | Corrupt control frame | No actuation; CRC count increases |
| SC03 | Truncate frame then send valid frame | Resynchronize; apply only valid request |
| SC04 | Old-session response arrives | Ignore; current operation unchanged |
| SC05 | Bus disconnected during watering | Local PC stop and VC lease expiry |
| SC06 | Wrong destination address | Other device unchanged |
| SC07 | Discovery replies collide | Serial resolution succeeds or bounded fault reported |
| SC08 | 32 VC present | Unique bindings and feasible freshness/lease budgets |
| SC09 | Duplicate stored address | Serial-based reassignment before arming |
| SC10 | Hot-add VC | Discover; require configuration before watering |
| SC11 | VC reboot | Old commands/callbacks cannot reopen valve |
| SC12 | PWR1 absent at boot | PC unavailable; delivery inhibited |
| SC13 | Daily occurrence | One bounded portion |
| SC14 | Weekday schedule | Only selected days execute |
| SC15 | Every-N-days across month boundary | Correct anchored recurrence |
| SC16 | Moisture below threshold | One dose within allowed window |
| SC17 | Target reached after soak | No further dose |
| SC18 | Sensor stays dry | Daily cap prevents repeated watering |
| SC19 | Night window crosses midnight | Correct allowed interval |
| SC20 | Reboot during scheduled dose | Abort logged; occurrence not repeated |
| SC21 | Clock moves backwards | No duplicate occurrence |
| SC22 | Clock jumps forwards | Missed occurrences skipped/logged |
| SC23 | RTC invalid | Calendar watering inhibited |
| SC24 | Missing/stale moisture sensor | Affected moisture mode inhibited |
| SC25 | Four-plant Pyramid portion | Correct group volume within pulse tolerance |
| SC26 | Simultaneous Trunk requests | Serialized deliveries and separate accounting |
| SC27 | VC-open ACK lost | Pump waits for safe reconciliation |
| SC28 | Main pump verified failed | One reserve attempt; degraded fault |
| SC29 | Both pumps failed | Stop without restart loop |
| SC30 | Repeated healthy cycles | Balancing and resource counters persist |
| SC31 | Empty tank before/during delivery | Inhibit start or bounded stop |
| SC32 | Observable hydraulic leak | Stop within profile deadline |
| SC33 | Outlet blockage | Pressure protection stops pump |
| SC34 | PC enclosure wet | Fault stop and latched recovery |
| SC35 | Flow pulse sensor fails | Abort; do not report successful volume |
| SC36 | Pressure disagreement >5% full scale | Fault; dependent watering inhibited |
| SC37 | VC stuck open with observable unintended flow | Upstream isolation; no normal-completion claim |
| SC38 | VC stuck closed | Abnormal hydraulics; bounded abort |
| SC39 | Fill with water supplied | Bounded sequential fill; separate commissioning volume |
| SC40 | Blow-out with air setup | Bounded maintenance; no dose accounting |
| SC41 | Minimal self-test | WC-only checks, no unintended hydraulics |
| SC42 | Medium self-test | Configured controllers checked; missing device reported |
| SC43 | Maximum self-test | Four groups recorded; bounded water use |
| SC44 | Soil sensor short/parasitic input | Invalid quality; affected control inhibited |
| SC45 | Temperature/light sensor failure | Correct degraded scope |
| SC46 | ADC reference/ground out of tolerance | Measurements untrusted; dependent delivery stopped |
| SC47 | Mains loss with adequate battery | Policy-compliant continuity and indication |
| SC48 | Battery critical/overtemperature | Local protection and fault record |
| SC49 | PWR2 lost during Trunk watering | PC stops; no unattended dose |
| SC50 | CCU reboot, PSU remains powered | Safe rails/outputs; no premature replay |
| SC51 | Torn config commit | Last valid generation recovered |
| SC52 | Both config slots corrupt | Unarmed defaults, explicit configuration fault |
| SC53 | SD removed/full | Bounded buffers; essential events retained; gaps visible |
| SC54 | 100-day telemetry/history run | Retention budget/ring wrap verified |
| SC55 | Standalone PC boot with enabled program | Four-Pyramid operation without WC/VC |
| SC56 | AUTO/SLAVE/TEST change during delivery | Stop before ownership changes |
| SC57 | TEST actuator command exceeds limits | Reject/stop despite diagnostic masking |
| SC58 | Update interrupted or wrong image | Safe recovery or rejection; no unintended actuation |
| SC59 | Two Web clients plus SSE disconnect | Commands serialized, stale revisions rejected, reconnect resnapshots |
| SC60 | Simulator used while CCU is off | Test UI available; WC UI unavailable; replay preserved |

SC58 is parameterized over all four MCU roles and every update stage. SC44/45 also
use separate sensor/fault variants; variants do not replace missing scenario IDs.
Add golden-vector codec tests, malformed-input/fuzz tests, storage-boundary tests
and algorithm boundary tests independently of this scenario count.

Required architecture-review variants: SC07 covers capture/no-frame/CRC-error overlaps;
SC08 verifies measured wire utilization; SC27/49 verify lease-ordering margins; SC37
includes indistinguishable aggregate-flow cases without asserting impossible detection;
SC50/51 verify durable operation claims and revision reconciliation; SC58 tests PSU
power continuity/service-path capabilities. Add queue overflow, UART overrun, stalled
I2C, stuck storage worker and watchdog recovery to RTOS integration fault tests.

## 10. Hardware Gates and Final Acceptance

No hardware-only unknown blocks the host milestone. Keep the following explicit
before physical bring-up; do not silently resolve conflicting source pin tables:

The host model can proceed with explicit provisional profiles. Completion of the
target-skeleton gate remains conditional on exact part/peripheral/memory verification.
ST product-page requests timed out and the Raspberry Pi product page returned HTTP
403 during this review; the capacities in section 4.4 are planning values pending
successful vendor-datasheet verification, not newly verified specifications.

| Gate | Evidence required |
| --- | --- |
| Board pin/peripheral mappings | PC pressure is described as I2C but pin table names analog pressure; LEVEL pins and M1..M6 mapping need confirmation; VC alternate pins and PSU timer assignments need schematic verification |
| Display and debug pins | WC OLED/LCD and orientation descriptions differ; verify controller/interface; preserve SWD or document intentional pin reuse |
| Actuator/sensor characteristics | VC fail-closed behavior, diagnostic current/voltage circuitry, pressure range, pump curves, flow pulses/ml and minimum measurable dose |
| Power/RTC | Battery chemistry/BMS/charging/rail capacity, protection thresholds and actual PC RTC retention |
| MCU budgets | Verify device Flash/RAM from selected parts; reserve bootloader/config, include stacks/queues and linker-map headroom; do not grow memory regions to hide overflow |
| Update deployment | Confirm recovery path, physical flashing method and image authenticity policy |

If any target memory or SDK feasibility check fails at S02, stop the dependent target
work and document a concrete remedy before continuing that path. Host behavior must
not be presented as proof of physical valve closure, hydraulic accuracy or electrical safety.

Requirement coverage: `system.md` topology/startup/watering -> S09-S14; diagnostics ->
S10-S14; updates -> S16; simulation/config/scenarios -> S03-S08,S18,S20.
`wc.md` peripherals/power/storage -> S09,S14-S15,S17; `pc.md` modes/hydraulics/FRAM ->
S07,S10,S13-S15; `vc.md` identity/sensors/indicators -> S06,S11,S14;
`webui.md` and `ui_draft.md` -> S17-S18. This mapping must be preserved in test reports.

Milestone acceptance requires all step gates, 96 unique scenario files, separate unit
and RTOS integration suites, four target links with resource reports, reproducible
scenario replay, default/standalone/maximum configurations, both Web UIs, exports,
host update recovery, English documentation and recorded hardware limitations.
Run ASan/UBSan on portable core and deterministic harness; RTOS-port sanitizer
limitations must be documented separately, not used to disable core checks.

Planning validation consisted of source-document cross-checking, dependency review,
fault-path review and arithmetic checks. No implementation, build or test suite has
been run in this planning task. Physical board operation, target bootloader bring-up,
automatic DST database support and WC/PC redundancy remain outside this milestone.

### 10.1 Confirmed Hardware Constraint

The user confirmed that parts are fixed: STM32G030F6 for VC, STM32G030K6 for PSU,
STM32G030K8 for PC, and Pico 2 W for CCU. Do not propose or implement automatic MCU
substitutions. S02 is a mandatory feasibility gate for these exact parts. Resolve
resource pressure through measured software design within the fixed hardware; if
requirements remain incompatible, present the specific conflict and evidence for
a user decision rather than claiming full feasibility. Host simulation may continue
on independent work, but must retain the same resource-conscious core interfaces.

This restriction includes all existing board components and hydraulic/electrical
interfaces. Do not make added external service power, a new sensor, a larger flash
device, extra RTC backup or added anti-siphon hardware a prerequisite for success.
Use an existing service connection only if its presence is verified. If PSU updating
cannot preserve CCU power with existing circuitry, expose the actually available
service-update method or explicitly block that update path. Do not promise a method
that requires changing hardware. Likewise, where shutoff or fault discrimination is
not observable, report UNKNOWN and inhibit dependent operation rather than simulate
feedback that does not exist.

## 11. Requirements Catalog Completion Review

This review covers the six original source files and the subsequent user requirements.
The following workflows were previously implicit or incomplete. They are part of
the implementation scope, subject to the fixed-hardware capabilities above.

### 11.1 Commissioning and Lifecycle Workflows

| Use case and source | Required workflow and outcome | Implementation owner |
| --- | --- | --- |
| First installation (`system.md` section 4) | Start unarmed; provision WiFi locally; display current URL/QR when network available; discover expected inventory; validate topology; run selected checks; require explicit arming | S09,S12,S14,S17 |
| Default topology (`system.md` section 3) | Provide a named fixture with exactly three Pyramids, one Trunk and two VC; present unconfigured bindings explicitly, not as verified plumbing | S04,S12,S17 |
| Edit network type/count/feed/group (`system.md` section 4) | Stop affected work, stage changes, validate all outlet/VC/sensor references, reconcile revisions, invalidate affected commissioning evidence, then re-arm explicitly | S12,S17 |
| Replace or reassign VC (`system.md` section 4; `wc.md` data) | Identify physical device using its LED; bind new serial to destination explicitly; preserve old history; do not copy old hardware calibration or lifetime counters automatically | S06,S11,S12,S17 |
| Standalone PC program loading (`system.md` section 3; `pc.md` AUTO) | While connected to WC, validate and persist a PC-only four-Pyramid program, local time/offset and safety profile; read back and explicitly enable standalone authority before detachment | S07,S10,S13,S17 |
| Standalone diagnostics (`pc.md` AUTO) | Optional host diagnostic CLI uses the same C protocol and real serial adapter to read state, program/time/config, logs and modes; it is the sole master when connected; no Simulator API required | S06,S13,S19 |
| Manual valves/pumps (`webui.md`; `pc.md` TEST) | Support bounded selected-output tests through maintenance ownership; keep hard limits active; never expose unrestricted GPIO writes to the browser | S10,S11,S14,S17 |
| Tank refill and empty-tank recovery (`pc.md`) | Stop/inhibit while empty; detect valid refilled level or accept confirmed service input where sensing is unavailable; reconcile level versus metered consumption; clear fault through preflight, never reset lifetime water usage | S08,S10,S14,S17 |
| Sensor calibration and thresholds (`system.md` data; `wc.md`, `pc.md`) | Show raw and calibrated values/units; stage calibration points and warning/trip limits; validate range/order; commit to owning device; timestamp calibration revision in history | S07,S08,S14,S17 |
| Service counters (`pc.md` TEST; `wc.md` VC data) | Show pump/valve activation count, runtime, health and remaining configured service allowance; reset only selected service counters after confirmation; retain audit event and lifetime history | S07,S10,S11,S15,S17 |
| Ready for power-off (`pc.md` indication table) | Explicit stop, verify isolation, flush critical counters/config, acknowledge READY_FOR_POWER_OFF and show required LED pattern; PSU rail removal follows acknowledgement or bounded fault handling | S09,S10,S14 |
| Fill and drain/blow-out (`pc.md` section 3) | Confirm water/air setup, select networks, show pressure/flow and step progress, support cancellation; preserve VC sequencing for Trunk paths | S12,S14,S17 |
| WiFi loss/credentials changed (`wc.md`) | Local keyboard/display supports recovery; current local watering remains autonomous when safe; show disconnected versus system-fault status separately and update URL/QR after address changes | S14,S17 |
| No reliable calendar time (`system.md` startup; `pc.md` RTC) | Synchronize via CCU network or explicit local/diagnostic time setting; calendar schedules remain inhibited while invalid; retain monotonic safety timers | S03,S13,S14,S17 |
| Diagnostic settings editing (`system.md` data) | Explicit entry/exit from technological mode, range validation and confirmation; changing timeouts cannot invalidate active safety budgets; audit changes, no extra password required | S07,S14,S17 |
| Local indication (`wc.md`, `pc.md`, `vc.md`) | Implement the supplied device-specific LED/PWM and startup lamp-test tables, buzzer and buttons; arbitrate failure above ordinary ready status; unsupported sensing is not shown as healthy | S09,S11,S14 |
| History and daily use (`webui.md`, `ui_draft.md`) | Show per-network/group schedule, portion, moisture target, current operation, water statistics, help text, logs and chart navigation; unavailable battery/tank estimates show unknown, not fabricated percentages | S15,S17 |

An initial configuration fixture is not an automatically armed production configuration.
Topology edits and VC replacement invalidate only the affected commissioning scope,
but common manifold changes invalidate all dependent destinations. Deleting a device
from configuration must not delete its historical measurements or unresolved faults.

Standalone PC enable/disable is an explicit handover: stop, persist the new authority,
read back, then enter AUTO or SLAVE. Merely losing WC communication never enables
standalone watering. A diagnostic computer must not silently take over an active WC bus.

### 11.2 Measurement, Resource and Hydraulic Details

Include all described telemetry, not only soil/pressure: PC atmospheric temperature,
humidity, barometric pressure and light; both hydraulic pressure channels; flow pulse
frequency/width and total; tank level; housing leak; current/supply/reference/ground
channels. WC includes local environmental sensing and PSU input/rail/battery voltage,
available currents and 2..5 battery temperature sensors. VC includes input/valve voltage,
soil moisture, light and optional temperature. Expose capability and validity per channel.
If a named channel is absent or inconsistent with the fixed schematic, mark it unsupported
and record the source discrepancy. Never fabricate a reading to fill a dashboard card.

Calibrate ultrasonic tank distance using existing tank geometry and measured usable
capacity. Reconcile level estimate and consumption with uncertainty; refill changes
available volume, not cumulative use. Detect unreasonable changes as sensor anomalies.
Battery state-of-charge percentages are estimates only if the fixed hardware and
calibration support them; otherwise display voltage/power source and unknown charge.

The stated 30,000-hour pump resource is a service-limit input. Track runtime and starts
per pump and exclude a pump declared unavailable; expose service warnings. Do not treat
nominal lifetime as a measured guarantee or silently extend it. VC resource counters
must survive CCU polling gaps: VC reports per-boot counters; CCU checkpoints deltas by
serial/boot ID, avoids double counting, and labels unrecoverable power-loss intervals
as estimated/unknown. Avoid writing MCU flash on every valve transition.

Networks with 1..4 feeds require an explicit flow-path map, not one scalar outlet field.
Retain the serialized-feed policy until the same-destination multi-feed hydraulics can
be modeled and validated. Where existing plumbing needs simultaneous feeds, mark the
configuration unsupported by the first software milestone rather than change plumbing
or pretend one feed supplies it correctly. This is a documented software limitation
to reconcile with the general source requirement before claiming full system coverage.

### 11.3 Technology Choices and Feasibility Evidence

| Area | Concrete baseline | Feasibility test / limitation |
| --- | --- | --- |
| Build/toolchain | CMake, Ninja or Make generator, host GCC/Clang, Arm GNU toolchain; separate per-board build directories | Pin compatible versions during S01/S02; no fabricated version numbers; record licenses and build inputs |
| Language split | Shared cross-controller C11; PC/VC C11; WC-specific CCU/PSU C++17 classes; host harness C++17 | Guarded C ABI, WC target exceptions/RTTI disabled, static PSU allocation, mixed-language compile/link and resource checks |
| RTOS and SDK | FreeRTOS Kernel, STM32G0 CMSIS/LL, Pico SDK targeting RP2350 Arm core | Verify fixed-package pin functions, SDK port and memory regions; do not select RISC-V/SMP without need |
| Host config/scenarios | yaml-cpp in C++ harness only; explicit schema-version validation | Reject duplicate keys, unknown fields, invalid units and references; bound input size/alias expansion; no YAML in MCU firmware |
| MCU formats | Explicit binary wire/storage codec in C; bounded JSON at CCU API boundary | Use one bounded JSON parser such as jsmn and streaming JSON output; test escaping, lengths and malformed input; no full-document copies of history |
| Networking | lwIP with Pico FreeRTOS integration; host POSIX socket adapter | Prototype chunked HTTP responses and SSE with the selected SDK early; callbacks cannot block control/storage tasks |
| HTTP service | Small fixed-route HTTP/1.1 service, strict body/header limits, no general application server | Reject unsupported encodings; stream uploads/exports; no cloud/CDN dependency or application login required |
| Browser rendering | Vanilla JS, semantic HTML/CSS, Canvas/SVG charts; static assets served locally | Test on mobile/desktop and keyboard; bounded samples and table fallback; freeze dependencies if any chart library is later justified |
| Storage | FatFs over SD block interface; custom small NOR journals; FRAM records | Exercise actual portable storage code over host images; simulate partial writes, mounting/corruption and missing media |
| Unit/scenario tests | Unity, CTest, scenario JSON/JUnit reports; compiler sanitizers on host | Independent expected outcomes, separate test labels, measured resource budgets and reproducible failure seeds |
| Browser acceptance | Playwright in host test tooling only | Exercise both UIs against real simulator APIs, not mocked successful screenshots; no Node runtime on MCU |

Implement a small vertical feasibility slice during S02-S06: target core+codec links,
CCU minimal HTTP/SSE response, one file-backed config transaction, and one PC/VC
operation through simulated bus. This verifies the main boundaries before extensive UI
or hydraulic modeling. Continue with the same libraries after the slice; no throwaway
second protocol/server implementation. Hardware GPIO remains disabled in skeletons.

Simulation scalability must be measured with 32 VC and the configured channels. Bound
pending events, log buffers and Web clients; report queue overflows. Long-retention
tests can combine accelerated calendar tests with direct storage population to verify
100-day capacity without claiming that billions of sensor events ran in seconds.
Store which test used which method. Sensor conversion times, I2C/UART occupancy and
storage stalls remain modeled for control/fault timing scenarios.

Feasibility evidence still missing: exact schematic/package confirmation, full linked
MCU application sizes, measured task stacks, tested CCU networking/storage integration,
sensor calibration and real hydraulic response. Planning calculations and a feasible
decomposition do not replace these checks. Fixed hardware makes S02 a hard gate, not
a promise that every requirement necessarily fits.

### 11.4 Additional Acceptance Cases and Ownership

Add these distinct cases to the catalog; existing cases are not replaced:

| ID | Case | Required result |
| --- | --- | --- |
| SC85 | First commissioning without WiFi or valid bindings | Local recovery available; safe unarmed state; URL/QR appears only when usable |
| SC86 | Replace VC serial or reassign destination | Explicit mapping, calibration/counter separation, preserved historical identity and re-arming |
| SC87 | Change network type/feed mapping | Conflicts rejected; revisions reconciled; affected commissioning evidence invalidated |
| SC88 | Load standalone program then disconnect WC | Verified persisted authority, valid clock, PC-only operation; disconnect alone never enables AUTO |
| SC89 | Use diagnostic computer on standalone bus | Same protocol/config/log semantics; active WC-master conflict prevented |
| SC90 | Refill after empty-tank fault | Available-volume reconciliation and preflight; cumulative consumption preserved |
| SC91 | Edit calibration/setpoints/timeouts | Valid changes committed/audited; infeasible budgets rejected; history retains calibration revision |
| SC92 | Service counters and pump lifetime policy | Selected reset audited, lifetime retained, failed/unavailable pump never automatically selected |
| SC93 | Request shutdown during operation | Safe stop, durable flush, READY_FOR_POWER_OFF state/indication before planned rail removal |
| SC94 | WiFi credentials/address change and local buttons | Local operation remains safe, network recovery works, URL/QR and status update correctly |
| SC95 | Missing optional telemetry or invalid charge estimate | Explicit unavailable/unknown status; no invented values; dependent actions inhibited as required |
| SC96 | Device-specific lamp tests and fault/status transitions | Prescribed LED patterns and priority; hardware capability limitations visible |

S04 adds named fixtures and schema limits. S06 adds the optional standalone diagnostic
CLI adapter. S08 adds complete telemetry/capability and tank calibration models.
S12/S13 implement commissioning, replacement and standalone handover. S14 adds
technological mode, service operations, local provisioning and shutdown. S15 retains
identity/calibration/resource history. S17 covers these workflows with browser tests.
S20 reconciles every catalog use case, scenario and documented limitation against the
original six documents and later user decisions.


---

# WebUI Update Plan

Rebuild `webui/` so it satisfies `input_documents/webui.md` (5 top-level sections) and
`input_documents/ui_draft.md` (Screen A dashboard + Screen B watering configuration),
extend the WC host API so the UI is functional end-to-end, and add UI acceptance tests.

## Context

The current `webui/` (`index.html`, `app.js`, `style.css`) is a developer/API-debug page:
five `<section>` blocks (Status, Devices, System Checks, Telemetry, Update) that render raw
`<dl>` dumps and a telemetry `<table>`. No navigation, dashboard, control, configuration,
logs/export, or charts.

The WC API (`controllers/wc/api/wc_api.c`) is a host stub: `/status` returns hardcoded
`state:"ready"`, `/devices` returns all `online:true`. It exposes no environmental/power
readings, no pump/valve state, no control, no schedule, no zone config, no history logs,
and no export.

## Locked decisions

1. **Scope** — Frontend + WC host API + UI tests.
2. **UI tests** — Playwright (Node + Playwright) is the target, but Node is currently
   absent (`which node` returns nothing). Playwright is a documented prerequisite; if Node
   cannot be installed, the SC59/SC60/SC79–SC84 browser gates stay open in
   `docs/blocked-features.md` and coverage falls back to the C integration tests
   (`tests/integration/test_wc_api.c`, `test_concurrent.c`) plus manual `file://` checks.
3. **Language** — English UI; Russian strings from `ui_draft.md` kept in an i18n dictionary
   (`en` + `ru`).
4. **No build step** — vanilla HTML/CSS/JS; ordered classic `<script>` tags (NOT ES modules,
   which are CORS-blocked under `file://`).
5. **HTTP constraints (verified in `shared/net/http.c`)** — the router matches exact
   `method`+`path` pairs only (no path parameters); CORS advertises `GET, POST, OPTIONS`
   with `Content-Type` allowed. Therefore **all mutations use `POST`** and identifiers go in
   the JSON body or query string, never in the path. No `PUT`/`DELETE`.
6. **Host model, not device reads** — the new state is an in-memory host representation of
   the WC CCU (single-tenant, seeded defaults), consistent with the existing stub. On
   target, values the CCU cannot report are `null`/`unknown`, never fabricated. Persistence
   of watering config via `config_store` is a follow-up (this milestone keeps it in RAM).

## Target frontend structure

Five top-level sections via a single-page hash router (keeps `file://` support):

- **Dashboard** = ui_draft Screen A (Status Card, Debug Panel, Log List).
- **Control** = webui.md Control (mode AUTO/SLAVE/TEST, pump toggle, valve toggles).
- **Diagnostics** = webui.md Diagnostics (health overview, check-run controls + report,
  error logs).
- **Configuration** = ui_draft Screen B (watering mode selector, schedule settings, lane
  cards) + webui.md zone configuration (read-only topology, "unconfigured" flag).
- **History** = webui.md History (telemetry canvas chart, logs with cursor pagination,
  CSV/JSON export).

```
webui/
  index.html                     # shell: header, nav, section containers, footer
  style.css                      # design system: grid, cards, status colors, responsive
  js/
    api.js                       # fetch helpers, API base, error handling
    i18n.js                      # en/ru dictionaries + t(key)
    state.js                     # app state + SSE snapshot polling
    components/
      header.js                  # DashboardHeader: brand + connection + device status
      status-card.js             # StatusCard: uptime, battery, flow, capacity
      debug-panel.js             # DebugPanel: expand/collapse + navigate to Diagnostics
      log-list.js                # LogList: scrollable timestamp/lane/volume/status table
      watering-mode.js           # WateringModeSelector: maintenance/portion radios
      schedule.js                # ScheduleSettings: period/time/frequency
      lane-control.js            # LaneControl: per-lane cards
      help-popover.js            # HelpPopover: contextual help
      chart.js                   # lightweight Canvas chart (no server rendering)
    sections/
      dashboard.js  control.js  diagnostics.js  configuration.js  history.js
    app.js                       # router + boot + SSE wiring
```

## WC host API implementation plan

### 7.1 Host model state (`wc_api.c`)

Extend the file-scope singleton with an in-memory host model alongside the existing
`media/store/history/update/time_valid` fields. Defaults are seeded in `irr_wc_api_init`.

```c
#define IRR_WC_MAX_VALVES 4u
#define IRR_WC_MAX_LANES  8u

typedef struct {
    uint8_t valve_id[IRR_WC_MAX_VALVES];
    uint8_t open[IRR_WC_MAX_VALVES];
    uint8_t available[IRR_WC_MAX_VALVES];
    uint8_t valve_count;
} wc_valves_t;

typedef struct {
    uint32_t id;            /* 1-based */
    char     valve[4];      /* "V01".."V08" */
    int32_t  volume_ml;
    char     time[6];       /* "HH:MM" */
    uint8_t  status;        /* 0 ok, 1 partial, 2 full */
} wc_lane_t;

typedef struct {
    int64_t uptime_s;
    int32_t battery_pct;    bool battery_valid;
    int32_t flow_ml_min;    bool flow_valid;
    int32_t capacity_pct;   bool capacity_valid;

    uint8_t mode;           /* 0 auto, 1 slave, 2 test */
    bool    pump_running;
    bool    pump_available;
    wc_valves_t valves;

    uint8_t watering_mode;  /* 0 maintenance, 1 portion */
    int32_t humidity_target_pct;
    int32_t portion_ml;

    uint8_t period;         /* 0 night, 1 day, 2 allday */
    char    start_time[6];  /* "HH:MM" */
    int32_t freq_times;
    int32_t freq_per_days;

    wc_lane_t lanes[IRR_WC_MAX_LANES];
    uint32_t  lane_count;

    bool degraded;
} wc_host_model_t;
```

### 7.2 Endpoint set (additions/extensions to `g_routes`)

All mutations are `POST`; reads are `GET`. No path parameters. New routes reuse the
existing `query_int` helper plus a new `query_str`/`query_u32` helper for `channel`,
`format`, `cursor`, `limit`.

| Route | Status | Body / query | Response |
| --- | --- | --- | --- |
| `GET /api/v1/status` | extend | — | add `degraded:bool` to existing `{ok,state,time_valid}` |
| `GET /api/v1/telemetry/current` | new | — | `{uptime_s,battery_pct,flow_ml_min,capacity_pct,valid:{...}}` |
| `GET /api/v1/control` | new | — | `{mode,pump:{running,available},valves:[{id,open,available}]}` |
| `POST /api/v1/control/mode` | new | `{"mode":"auto\|slave\|test"}` | `200 {mode}` / `400` |
| `POST /api/v1/control/pump` | new | `{"run":bool}` | `200 {running}` |
| `POST /api/v1/control/valves` | new | `{"id":1,"open":bool}` | `200 {id,open}` / `400`/`404` |
| `GET /api/v1/config/watering` | new | — | `{mode,humidity_target_pct,portion_ml}` |
| `POST /api/v1/config/watering` | new | `{mode,humidity_target_pct,portion_ml}` | `200 {…}` / `400` |
| `GET /api/v1/config/schedule` | new | — | `{period,start_time,frequency_times,frequency_per_days}` |
| `POST /api/v1/config/schedule` | new | `{period,start_time,frequency_times,frequency_per_days}` | `200 {…}` / `400` |
| `GET /api/v1/config/lanes` | new | — | `{lanes:[{id,valve,volume_ml,time,status}]}` |
| `POST /api/v1/config/lanes` | new | `{"id":1,"volume_ml":20,"time":"18:05"}` | `200 {…}` / `400`/`404` |
| `GET /api/v1/config/zones` | new | — | `{configured:false,zones:[]}` (read-only stub) |
| `GET /api/v1/check-runs` | keep | — | already returns `run_id/status/planned/results`; no `{id}` variant (single in-memory run, no run-history store) |
| `GET /api/v1/history/logs` | new | `?channel=telemetry\|event\|checkrun\|any&start=&end=&cursor=&limit=` | `{entries:[{seq,channel,ts_epoch,value,time_valid}],next_cursor:<n\|null>}` |
| `GET /api/v1/history/export` | new | `?start=&end=&format=csv\|json` | bounded CSV/JSON of the retained ring |
| `GET /api/v1/events` | extend | — | snapshot adds `mode`, `watering_active` |

### 7.3 Handler notes (parse → validate → respond)

- **Input parsing** uses `irr_json_reader_t` exactly as `handle_checkrun_start` does:
  `irr_json_begin_object` → `irr_json_next_key` loop → `irr_json_read_int/bool/string`
  → `irr_json_skip_value` for unknown keys → `irr_json_end_object`. Malformed input →
  `400 {"error":"bad_request"}`.
- **Validation rules** (each returns `400`):
  - `mode` ∈ `auto|slave|test`; `watering_mode` ∈ `portion|maintenance`;
    `period` ∈ `night|day|allday`.
  - `humidity_target_pct` 0..100; `portion_ml` > 0; `volume_ml` > 0;
    `freq_times` ≥ 1; `freq_per_days` ≥ 1.
  - `start_time`/`time` match `HH:MM` (`sscanf("%2u:%2u")` with 0..23 / 0..59 bounds).
  - valve/lane `id` must be in `[1, count]` else `404 {"error":"not_found"}`.
- **Reused primitives**: `GET /history/logs` and `/history/export` call `irr_query_range`
  (`shared/data/query.h`) with a channel filter + cursor + limit (bounded, e.g. limit ≤ 64)
  over `g_wc.history`. `GET /check-runs` already lists `planned`/`results` via the
  `check_run_c_api.h` bridge; no change needed.
- **JSON writing** uses `irr_json_writer_t` into a fixed stack buffer (e.g. `char buf[2048]`)
  and `irr_json_w_null` for invalid readings; overflow sets `w.overflow` (guard before
  responding).
- **`/history/export`** serializes the retained ring (≤ 64 slots) as `format=csv`
  (`seq,channel,ts,value,valid\n`) or `format=json` (array of entries); Content-Type
  `text/csv` / `application/json`, Content-Length bounded. A true streaming exporter is
  deferred with the real SD-backed history.

### 7.4 Route table and header

- Append the new routes to `g_routes` in `wc_api.c` (only `GET`/`POST` entries).
- No public header change needed; state stays file-scope. If tests need to seed valves/lanes,
  they drive `POST` routes (or defaults are seeded in `init`), avoiding new public functions.

### 7.5 Tests

- `tests/integration/test_wc_api.c` — add cases per route: happy path (GET returns seeded
  shape), each mutation returns `200` + echoed state and a follow-up GET reflects it, each
  validation failure returns `400`, unknown valve/lane id returns `404`, and `history/logs`
  pagination returns a `next_cursor` (seed telemetry/event samples via
  `irr_wc_api_append_telemetry`).
- `tests/integration/test_concurrent.c` — add one case confirming a `POST /control/mode`
  and `POST /check-runs` serialize without corrupting state (reuse existing concurrency
  harness).
- `tests/unit/` — add JSON parse/write boundary tests for the new handlers if new helpers
  (`query_str`, `HH:MM` parser) are introduced; otherwise reuse existing `test_http.c` /
  `test_json` coverage patterns.
- Register any new C unit test via `irr_add_unit_test` in `tests/CMakeLists.txt`.

## Ordered tasks (detailed)

Tasks are ordered; backend (B) tasks are independent of frontend (F) tasks once the API
contract in §7.2 is frozen. Each task lists files, concrete steps, and a verify command.

### Phase B — WC host API

#### B1. Add host model state and helpers
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** define `IRR_WC_MAX_VALVES 4u`, `IRR_WC_MAX_LANES 8u` and the `wc_valves_t`,
  `wc_lane_t`, `wc_host_model_t` structs exactly as in §7.1. Add a `wc_host_model_t model;`
  field to the existing `wc_state_t`. Add string↔enum helpers (file-scope `static`):
  `mode_str`/`mode_from_str` (`auto|slave|test`), `watering_mode_str`/`watering_mode_from_str`
  (`maintenance|portion`), `period_str`/`period_from_str` (`night|day|allday`),
  `lane_status_str` (`ok|partial|full`), and `parse_hhmm(const char*, int *hh, int *mm)`
  (accepts exactly `HH:MM`, 0..23 / 0..59). Add `query_str(const irr_http_request_t *req,
  const char *key, char *out, size_t n)` mirroring the existing `query_int` loop, and
  `channel_from_str` (`telemetry|event|checkrun|any` → `IRR_HISTORY_CH_*`/`IRR_QUERY_CHANNEL_ANY`).
- **Verify:** `cmake --build build/host --parallel -DIRR_WARNINGS_AS_ERRORS=ON` passes with
  no new warnings.

#### B2. Seed defaults in `irr_wc_api_init`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** in `irr_wc_api_init`, after existing init, seed `g_wc.model` with host defaults
  (host representation, not device reads): `uptime_s=1296000`, `battery_pct=68` valid,
  `flow_ml_min=750` valid, `capacity_pct=92` valid; `mode=auto`, `pump_running=false`,
  `pump_available=true`; 4 valves `id 1..4`, `open=false`, `available=true`; `watering_mode=
  portion`, `humidity_target_pct=40`, `portion_ml=50`; `period=night`, `start_time="18:05"`,
  `freq_times=1`, `freq_per_days=2`; two lanes (`{1,"V01",20,"18:05",partial}` and
  `{2,"V02",15,"18:05",partial}`); `degraded=false`.
- **Verify:** existing tests still pass (`ctest -L unit`), confirming no init regression.

#### B3. Extend `/status` and `/events`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** in `handle_status`, append `"degraded":` + `irr_json_w_bool(&w, g_wc.model.degraded)`
  before `obj_end`. In `handle_events`, append `"mode"` (from `mode_str`) and
  `"watering_active"` (`= g_wc.model.pump_running`, host-model approximation) to the snapshot
  JSON before `irr_http_sse_send`.
- **Verify:** `ctest -L integration` — existing `test_status`/`test_sse_resnapshot` substrings
  (`"ok":true`, `"state":"ready"`, `event: snapshot`) still match.

#### B4. `GET /api/v1/telemetry/current`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** new `handle_telemetry_current`: write `{uptime_s, battery_pct, flow_ml_min,
  capacity_pct, valid:{battery, flow, capacity}}`. Emit `irr_json_w_null` for any reading whose
  `*_valid` is false. Use a `char buf[512]` writer; guard `w.overflow` before `respond_json_body`.
- **Verify:** add an integration assertion that a seeded default returns `"battery_pct":68`.

#### B5. `GET /api/v1/control`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** new `handle_control`: write `{mode, pump:{running, available},
  valves:[{id, open, available}]}` from `g_wc.model`. Use a `char buf[1024]` writer.
- **Verify:** integration assertion `"mode":"auto"` and at least one valve `id` present.

#### B6. `POST /api/v1/control/mode`, `/control/pump`, `/control/valves`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** three handlers following `handle_checkrun_start` parsing style.
  - `handle_control_mode`: parse `mode` string; reject unknown → `400`; store
    `g_wc.model.mode`; respond `200 {"mode":"…"}`.
  - `handle_control_pump`: parse `run` bool; store `g_wc.model.pump_running`; respond
    `200 {"running":bool}`.
  - `handle_control_valves`: parse `id` int + `open` bool; find `id` in
    `[1, valve_count]` else `404 {"error":"not_found"}`; store; respond `200 {"id":n,"open":b}`.
- **Verify:** integration: set `mode=test`, then GET `/control` shows `"mode":"test"`;
  unknown `id` returns `404`; malformed JSON returns `400`.

#### B7. `GET`/`POST /api/v1/config/watering`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** `handle_config_watering_get` writes `{mode, humidity_target_pct, portion_ml}`.
  `handle_config_watering_post` parses the same fields (any subset; missing keys keep current
  value), validates (`watering_mode` ∈ maintenance/portion; `humidity_target_pct` 0..100;
  `portion_ml` > 0), mutates, responds `200` with the full updated object.
- **Verify:** integration: POST `{"mode":"maintenance","humidity_target_pct":55}` → GET
  reflects both; `humidity_target_pct:101` → `400`.

#### B8. `GET`/`POST /api/v1/config/schedule`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** `handle_config_schedule_get` writes `{period, start_time, frequency_times,
  frequency_per_days}`. `handle_config_schedule_post` parses/validates (`period` ∈
  night/day/allday; `start_time` via `parse_hhmm`; `frequency_times` ≥ 1;
  `frequency_per_days` ≥ 1), mutates, responds `200` full object.
- **Verify:** integration: POST valid schedule → GET reflects; `start_time:"25:00"` → `400`.

#### B9. `GET`/`POST /api/v1/config/lanes` and `GET /api/v1/config/zones`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** `handle_config_lanes_get` writes `{lanes:[{id, valve, volume_ml, time, status}]}`.
  `handle_config_lanes_post` parses `id`, `volume_ml` (>0), `time` (`parse_hhmm`); find lane
  by `id` else `404`; mutate; respond `200` with the updated lane. `handle_config_zones`
  responds `200 {"configured":false,"zones":[]}` (read-only stub; full zone editing is out of
  scope).
- **Verify:** integration: POST lane `{id:1,volume_ml:25}` → GET shows 25; unknown id → `404`.

#### B10. `GET /api/v1/history/logs`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** `handle_history_logs`: parse `channel` (default `any`), `start`/`end` (default whole
  ring), `cursor` (default 0), `limit` (default 16, clamp ≤ 64). Call `irr_query_range(&g_wc.
  history, channel, start, end, cursor, samples, limit, &next)`. Write
  `{entries:[{seq, channel, ts_epoch, value, time_valid}], next_cursor}` where `next_cursor`
  is `irr_json_w_null` when the range is exhausted, else the returned cursor. Map channel
  number back to string via `channel_str`.
- **Verify:** integration: seed event/telemetry via `irr_wc_api_append_telemetry`; assert
  `next_cursor` and `entries` counts; `limit=0` → `400`.

#### B11. `GET /api/v1/history/export`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** `handle_history_export`: parse `start`/`end`/`format` (default `csv`). Iterate
  `irr_query_range` to exhaustion over the ring; serialize CSV
  (`seq,channel,ts,value,valid\n`) or JSON (array of `{seq,channel,ts_epoch,value,time_valid}`)
  into a bounded buffer. Respond with Content-Type `text/csv` or `application/json`.
  Unsupported `format` → `400`. (Bounded to the ≤64-slot ring; true streaming is deferred.)
- **Verify:** integration: `format=json` returns an array; `format=xml` → `400`.

#### B12. Register routes
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** append the new `GET`/`POST` entries to `g_routes` (order does not matter — exact
  match). Do not add `PUT`/`DELETE`. Reconfirm the existing `query_int` still used by
  telemetry/history.
- **Verify:** full rebuild + `ctest -L integration` (no 404 for new routes).

#### B13. Backend tests (integration + concurrency + unit)
- **Files:** `tests/integration/test_wc_api.c`, `tests/integration/test_concurrent.c`,
  `tests/unit/` (new `test_wc_api_json.c` if helpers warrant), `tests/CMakeLists.txt`.
- **Do:** add cases per §7.5: per-route happy path, mutation→GET round-trip, every `400`
  validation path, `404` unknown valve/lane, `history/logs` pagination `next_cursor`, and one
  concurrency case (`POST /control/mode` racing `POST /check-runs`). Unit-test `parse_hhmm`,
  `query_str`, and the string↔enum mappers at boundaries. Register new C unit via
  `irr_add_unit_test`.
- **Verify:** `ctest --test-dir build/host -L unit --output-on-failure` and
  `ctest --test-dir build/host -L integration --output-on-failure`.

#### B14. Document the API
- **Files:** `plans/API.md`.
- **Do:** add the §7.2 route/schema table and validation rules to the WC API section;
  mark mutations as `POST`-only and note the no-path-parameter constraint.
- **Verify:** proofread against `g_routes` (no doc-vs-code drift).

### Phase F — Frontend

#### F1. Shell + navigation (`index.html`)
- **Files:** `webui/index.html`.
- **Do:** replace the five debug `<section>`s with: a `<header>` (brand + `#status-line`
  connection text + `#device-status`), a `<nav>` with five `<a href="#dashboard|control|
  diagnostics|configuration|history">` links (plus matching `<section id=…>` elements), a
  `<footer id="footer-ts">`. Keep `<meta viewport>`, `role="status"`/`aria-labelledby` on
  sections, and load scripts as ordered classic tags (no `type="module"`): `i18n.js`,
  `api.js`, `state.js`, component files, section files, then `app.js`.
- **Verify:** open `webui/index.html` via `file://` in a browser — header, nav, and five
  empty section shells render; no console errors.

#### F2. `api.js` (fetch layer)
- **Files:** `webui/js/api.js`.
- **Do:** expose `const API = "http://127.0.0.1:8080/api/v1";`,
  `async function getJson(path)`, `async function postJson(path, body)` (sets
  `Content-Type: application/json`, returns parsed JSON or throws on non-2xx with the error
  text), and a `setStatus`/`setDevices`-agnostic error reporter. Replace the ad-hoc fetches in
  the old `app.js`.
- **Verify:** a temporary `getJson("/status")` console call resolves.

#### F3. `i18n.js`
- **Files:** `webui/js/i18n.js`.
- **Do:** define `I18N = { en: {...}, ru: {...} }` with keys for brand, section names, field
  labels, status words (`OK/Warn/Error`, `online/offline`, `unknown/unavailable`), and the
  Russian strings from `ui_draft.md` (`Виды полива`, `Порционный полив`, `Изменить настройку`,
  `Переход в отд. страницу`). Expose `t(key)` reading a `currentLocale` (default `en`) and a
  `setLocale(l)`.
- **Verify:** `t("brand")` returns the English brand; no missing-key exceptions for keys used
  by other files.

#### F4. `state.js` (shared state + SSE)
- **Files:** `webui/js/state.js`.
- **Do:** hold `state = { status, telemetry, control, config, checkrun, logs }`; `subscribe(fn)`
  notifies listeners on change; `connectSSE()` opens `/events`, updates `status`, and on
  `error`/`close` schedules a reconnect in 2 s (port the existing `connectSSE` behavior, one-shot
  snapshot semantics preserved).
- **Verify:** with `wc_server` running, `state.status` updates after connect.

#### F5. `app.js` (router + boot)
- **Files:** `webui/js/app.js`.
- **Do:** hash router that shows only the section matching `location.hash` (default
  `#dashboard`); call `loadDashboard()/loadControl()/…` on activation; `updateFooterTs()`
  renders current `DD/MM/YY HH:MM` into the footer; boot: `connectSSE()` + initial loads.
- **Verify:** navigating between hashes swaps visible sections; footer shows a timestamp.

#### F6. Header component
- **Files:** `webui/js/components/header.js`.
- **Do:** `renderHeader()` fills `#status-line` (Connected/Unreachable from `state.status`)
  and `#device-status` (three-state `OK/Warn/Error` dot + text, driven by `state.status.
  degraded`/devices). Status text is independent of color (a11y).
- **Verify:** header updates on SSE snapshot; text present even without CSS.

#### F7. Dashboard section
- **Files:** `webui/js/components/status-card.js`, `debug-panel.js`, `log-list.js`,
  `webui/js/sections/dashboard.js`.
- **Do:** `dashboard.js` fetches `/telemetry/current` (Status Card: uptime, battery bar,
  flow, capacity), `/status` (Debug Panel: expand/collapse + "navigate to Diagnostics" link),
  and `/history/logs?channel=any&limit=20` (Log List: scrollable table `timestamp/lane/volume/
  status`, color-coded, "show more" via cursor). Render "unknown/unavailable" for invalid
  readings.
- **Verify:** seeded defaults (battery 68%, flow 750, capacity 92) appear; invalid reading
  renders "unavailable", not "0".

#### F8. Control section
- **Files:** `webui/js/sections/control.js`.
- **Do:** mode radio group (`AUTO/SLAVE/TEST`) → `POST /control/mode`; pump toggle →
  `POST /control/pump`; per-valve open/close buttons → `POST /control/valves`. Re-render from
  `GET /control` after each mutation and on SSE.
- **Verify:** toggling a valve round-trips through the API and persists on refresh.

#### F9. Diagnostics section
- **Files:** `webui/js/sections/diagnostics.js`.
- **Do:** health overview from `/status` + `/devices`; check-run form (IDs) → `POST
  /check-runs`, `GET /check-runs` report (status/planned/results), `POST /check-runs/cancel`
  with BUSY handling; error logs from `/history/logs?channel=event`.
- **Verify:** starting a run shows `run_id`+status; cancel returns `cancelled`.

#### F10. Configuration section
- **Files:** `webui/js/components/watering-mode.js`, `schedule.js`, `lane-control.js`,
  `help-popover.js`, `webui/js/sections/configuration.js`.
- **Do:** `watering-mode.js` radios (`maintenance` ↔ `portion`) + humidity target (0..100) +
  portion amount (ml) → `POST /config/watering`. `schedule.js` period radios (Night/Day/All
  Day) + start time (`<input type="time">`) + frequency `times`/`per days` → `POST
  /config/schedule` (period/time only applies per ui_draft). `lane-control.js` cards per lane
  (valve id, volume, time, status) → `POST /config/lanes`. `help-popover.js` renders the ❓
  help text from `i18n`. Zones shown read-only from `GET /config/zones`.
- **Verify:** changing mode/amount and a lane volume round-trips; help popover shows text.

#### F11. History section
- **Files:** `webui/js/components/chart.js`, `webui/js/sections/history.js`.
- **Do:** `chart.js` draws `/history/telemetry` buckets on a `<canvas>` (min/max/mean, gaps
  shown as breaks, no lines across missing data); `history.js` shows the log list with
  cursor "next" paging and CSV/JSON export links hitting `/history/export`.
- **Verify:** seeded buckets render with visible mean values; export link downloads CSV/JSON.

#### F12. Styling + accessibility
- **Files:** `webui/style.css`.
- **Do:** two-column grid on Dashboard (Status Card left, Debug Panel right), single-column
  elsewhere; bordered cards with subtle shadow; status colors green/yellow/red plus text
  labels; responsive `@media` breakpoints (desktop/tablet/mobile); `:focus-visible` outline;
  ensure every control has a `<label>`/`aria-label` and status is text-not-color-only.
- **Verify:** resizing to mobile width keeps sections usable; keyboard Tab order is sane.

#### F13. UI acceptance tests (Playwright + fallback)
- **Files:** `webui/package.json`, `webui/playwright.config.js`, `webui/tests/*.spec.js`,
  `docs/blocked-features.md`.
- **Do:** add a minimal Playwright project (Chromium) with specs mapping SC59/SC60 and
  SC79–SC84 to browser cases (two clients + SSE reconnect; simulator with WC off; check-run
  lifecycle; telemetry chart gaps; long-history/export pagination). If Node cannot be
  installed, record SC59/SC60/SC79–SC84 as open gates in `docs/blocked-features.md` and rely
  on the C integration suite + manual `file://` checks.
- **Verify:** if Node present, `npx playwright test` passes; else the fallback is documented.

#### F14. Docs
- **Files:** `README.md`, `implementing.md`.
- **Do:** update README manual-run section to describe the five UI sections and new routes;
  append the implementation record to `implementing.md`.
- **Verify:** README commands match actual behavior.

### Cross-cutting

- After B14 and F12 are done, run the full validation commands in the next section and update
  `plans/API.md` if any schema drifted during implementation.

## Validation

- `cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug -DIRR_WARNINGS_AS_ERRORS=ON`
- `cmake --build build/host --parallel`
- `ctest --test-dir build/host -L unit --output-on-failure`
- `ctest --test-dir build/host -L integration --output-on-failure`
- Manual: `./build/host/bin/wc_server 8080`, open `webui/index.html` via `file://`; verify
  all five sections, status colors, keyboard nav, live SSE snapshot, and that `POST`
  mutations round-trip.
- If Node is installed: run Playwright specs for SC59/SC60 and SC79–SC84; otherwise record
  them as open gates.

## Risks / scope notes

- The host API stays a stub; new control/config endpoints are host-model representations,
  not real device reads. Values must degrade to `null`/`unknown`, honoring the
  "no fabricated data" invariant.
- Zone configuration full editing is out of scope (matches the plan's
  explicit-unconfigured-binding requirement); only read-only topology + flag.
- `file://` + ordered classic scripts required; no ES modules or build step.
- No path-parameter routing; all identifiers ride in the JSON body or query string.
- SSE is a one-shot snapshot in the host stub, not a persistent stream; live refresh is a
  frontend reconnect/poll concern (already reconnects every 2 s).
- Backend tasks 1–6 are independent of frontend tasks 7–13 once the contract in
  `plans/API.md` is frozen; they can be split across two implementation agents.
