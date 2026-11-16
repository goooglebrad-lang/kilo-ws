# Simulator Test UI Specification

Status: planned functional elaboration for SIM-F-012..015, FLT-F-001..002 and
FLS-F-001, 2026-11-14; not an implemented-screen claim. Sources:
`input_documents/simui.md` items 1-13, `input_documents/sim.md` §§2-10 and
`input_documents/system.md` §8. See `design-context.md` for unapproved conflicts.
Product UI and WC local display are separate and are not redesigned here.

## Workbench Window

The test interface shall identify itself as SIMULATOR / NOT REAL HARDWARE at all
times and remain distinct from the product listener. Ports 8080/8081 are current
defaults, not fixed hardware or non-configurable protocol requirements. The
header shall show run ID, generation, virtual time, civil time/validity, seed,
paused/running state, physics state and product-compatible/exploratory label.

```text
+----------------------------------------------------------------------------+
| SIMULATOR | Run/Generation | Virtual time | Civil time quality | Seed        |
| [Pause/Resume] [Step interval] [Speed] [Reset...] [Physics] [Product UI]      |
+---------------------------+------------------------------------------------+
| Physical Fixture Tree     | Selected object: stable identity / generation  |
| WC (CCU + PSU)            | [Inputs] [Observed] [Faults] [Connections]      |
|  PC-0001                  | Name | value | unit | quality | source | age   |
|   Line 1: pyramid/trunk    | Editable world input: [value] [Apply] [Cancel]|
|    VC-0001                | Controller state: read-only                    |
|   Line 2                  | Model truth: explicitly labeled                |
|   Line 3                  | Validation / unsupported hardware explanation  |
|   Line 4                  | [Add VC...] [Remove...] where applicable       |
+---------------------------+------------------------------------------------+
| [Timeline] [Scenario Campaign] [Storage] [Trace] [Save/Load Fixture...]       |
| Latest action/result | outstanding mutation | connection state | errors     |
+----------------------------------------------------------------------------+
```

Selection shall use stable IDs, not tree position. Expand/collapse, keyboard
navigation and visible focus shall not mutate simulation state. Tree badges shall
distinguish physical presence, powered state, communication availability, discovered
state and active injection; a model fault badge is not a controller diagnosis.
At narrow widths tree/properties shall stack or switch with preserved selection;
critical state and execution controls shall remain accessible without hover.

All editable fields shall show unit, supported range and owner. Apply shall be
disabled for unchanged/invalid/in-flight data; field-level errors shall retain
entered values. Cancel shall discard only unsubmitted edits. Successful submission
shall show effective virtual time and generation; HTTP success alone shall not
imply controller acceptance. Stale revision/generation shall require refresh and
explicit reapplication, never silent overwrite. Disconnection shall mark values
stale and disable mutations; reconnect shall resnapshot before enabling edits.

## Object Properties

| Selection | Editable physical inputs / configuration | Read-only observations and constraints |
| --- | --- | --- |
| Workspace | Fixture selection, bounded step interval, declared environment/model parameters | Fixture compatibility, active controller instances, capability list, seed/profile/hash |
| WC | External mains/battery/rail conditions through supported adapters; explicit clock stimulus; supported flash/OLED/buzzer/RS-485 failure inputs | CCU/PSU states, irrigation state, civil-time validity, commanded/effective rails, requested vs measured power and controller diagnoses |
| PC | Supported tank/world inputs, hydraulic load, leak/pump/valve/meter/storage/RS-485 injection parameters | Immutable identity, observed address/mode, primary/reserve pump outputs, four outlet commands/feedback, pressure/flow quality, dose and local protection |
| Line | Physical connection/type fixture, resistance/storage/model parameters when supported, line-break input | PC outlet binding, valve output/effective flow, model-only downstream pressure, affected VCs and hazard scope |
| VC | Supported soil/environment/light/temperature inputs or explicit sensor override, supply/coil/mechanical fault inputs | Identity, observed address, valve command vs physical position, moisture/light/temperature quality and age; downstream pressure is model-only, not a hardware VC reading |

Schedules, product calibration, pressure targets and ordinary start/stop shall be
viewable here when available, but edited only through a labeled link/action to the
product API/UI. If a test deliberately forces an actuator physically, its control
shall be named an injection, not a product command. Derived pressure override is
allowed only as declared model-only stimulus and cannot qualify VC sensor safety.
Unsupported inputs shall show a disabled control and capability explanation;
no cosmetic checkbox may pretend to exercise a real peripheral path.

## Fixture Editor And Persistence Dialog

The tree shall show one WC workbench root, one PC by default and four lines per
PC, with add/remove VC controls on a selected line. A PC-only execution fixture
shall mark WC/VC absent rather than silently instantiate them. The default selector
shall distinguish source system default from the 2/1/1/0 UI demo. Product mode
shall enforce 32 VCs overall as well as applicable per-line limits; future multi-PC
and larger layouts shall be explicitly unsupported/exploratory until approved.

Add shall show destination PC/line, unique stable identity and capability profile.
Remove shall summarize affected connections, pending actions and active operations.
Changes during watering shall be refused or require an explicit safe stop and
new-generation transition according to the approved runtime policy; never reset
all controller cores unnoticed. Fixture load shall preview schema version, counts,
identity collisions, compatibility and replacement scope before atomic application.
Invalid files shall leave live topology/media unchanged. Save shall show path/run
namespace and success/error without overwriting another run's media. Destructive
load/reset shall require confirmation and distinguish unsaved fixture edits from
controller-persistent data. Browser data is not authoritative until server readback.

## Execution And Reset Dialog

Pause shall stop virtual advancement, not merely freeze rendering. Step shall be
enabled only when paused and show the exact interval/event mode being requested.
Speed shall alter wall pacing only and display the effective value. Physics shall
default on; disabling it shall show a persistent warning and declare which sensor
inputs become manual, frozen or unavailable. It shall not silently manufacture
healthy measurements. Reset shall preview initial fixture, seed, time and chosen
retain/erase-media policy, cancel old-generation actions and show a new generation.

## Fault Composer And Active-Fault Window

```text
+---------------------------------------------------------------+
| Inject fault: target [PC-0001 / meter]  boundary [pulse input]   |
| Mode [absent/stuck/intermittent/delay...] capability [supported] |
| Start [virtual instant] Duration [bounded / until removed]      |
| Parameters [value + unit + range] Seed [if stochastic]          |
| Affected scope [shared tank/PC/line/VC/media]                    |
| [Validate] [Schedule/Apply] [Cancel]                             |
+---------------------------------------------------------------+
| Active faults: ID | target | effective time | state | [Remove]  |
| Model injection state != controller diagnosis                  |
+---------------------------------------------------------------+
```

The form shall distinguish scheduled, effective, expired, removed, rejected and
unsupported injections. It shall show conflicts between overlapping injections
and the approved composition rule or reject the combination. Removing a fault
shall remove the input only; controller fault acknowledgement, recovery and re-arm
shall use product controls. Active faults and overrides shall remain visible
across selection changes and be included in replay artifacts.

## Scenario Campaign Window

The tester shall select versioned scenario files, fixture, seed and timing profile;
validate before execution; inspect each scenario's conditions/actions/expected
outcomes and requirements; and run one or the campaign sequentially. The window
shall show progress, current virtual deadline, qualified distinct case count,
coverage family and pass/fail/unsupported/skipped/not-run totals. Stop/cancel shall
produce a cancelled, not passed, verdict and leave outputs in the declared safe
state. A campaign summary shall not count parse-only cases toward the minimum 50.
Selecting a failed assertion shall open expected versus actual observations at
the relevant virtual instant and a trace link; export shall include replay inputs.

## Timeline And Trace Window

The timeline shall show ordered external actions, wire activity/errors, actuator
outputs, sensor samples/quality, controller state changes and assertions with
run/generation, virtual timestamp and stable target. Filters shall not change the
recorded trace. Truth, controller observation and expected result shall use distinct
columns/labels. Dropped/truncated trace data shall be explicitly counted. Units,
sample age and invalidity shall remain visible; unavailable values shall not be
rendered as zero. Manual edits shall appear as replayable external actions.

## Storage Window

The tester shall inspect per-device media kind, identity, geometry, schema/layout,
file namespace, dirty/sync/error state and retained-media policy; snapshot or clone
test images; schedule operation-level tear/sync/corruption faults; and request
reopen/reboot tests. Every destructive erase/import shall name the device/media
and require confirmation. Raw images shall be treated as test artifacts, not
product backups guaranteed compatible with hardware. Export shall redact secrets.

## Auxiliary Windows

### Window Sketches

These sketches enumerate the remaining dialogs; each uses the global validation,
generation, stale-state and confirmation rules above. They are schematic layouts,
not requirements for new hardware or a particular frontend framework.

```text
+---------------------- Fixture / Add / Remove -----------------------+
| Profile [system default v] [PC-only] [UI demo] Compatibility [value]  |
| File [Choose...] Schema [value] Devices [count] Errors [list]         |
| Destination [PC / line] Serial [value] Capability [profile]           |
| Impact: affected paths / active jobs / media replacement              |
| [Validate] [Add] [Remove...] [Save...] [Load...] [Cancel]              |
+---------------------------------------------------------------------+

+---------------------- Execution / Reset ----------------------------+
| State [paused/running] Virtual time [value] Generation [value]        |
| Step [interval + unit] Mode [interval / event] Speed [factor]         |
| Physics [on/off] Input consequence [manual/frozen/unavailable list]   |
| Reset: Fixture [name] Seed [value] Time [value + validity]            |
| Media [retain / erase] Affected files [list]                          |
| [Pause/Resume] [Step] [Apply speed] [Reset...] [Cancel]                |
+---------------------------------------------------------------------+

+---------------------- Scenario Campaign ----------------------------+
| Scenarios [Choose files...] Fixture [name] Seed [value] Profile [v]   |
| Selected case: preconditions / actions / expected outcome / req IDs  |
| [Validate] [Run selected] [Run campaign] [Cancel run]                 |
| Progress [case / count] Deadline [virtual] Qualified cases [count]    |
| PASS [n] FAIL [n] UNSUPPORTED [n] SKIPPED [n] NOT RUN [n]              |
| Assertions: expected | actual | instant | [Trace]                    |
| [Export replay bundle] [Close]                                      |
+---------------------------------------------------------------------+

+---------------------- Timeline / Trace -----------------------------+
| Run [ID] Generation [ID] Filters [target / kind / time / quality]     |
| Instant | Source | Model truth | Controller observation | Expected   |
| ... ordered rows ...                                                |
| Coverage [interval] Dropped/truncated [count] [Earlier] [Later]       |
| [Clear filters] [Export trace] [Close]                               |
+---------------------------------------------------------------------+

+---------------------- Storage / Recovery ---------------------------+
| Device [serial] Medium [NOR / FRAM / SD / MCU flash]                  |
| Geometry [values] Namespace [path] Layout/schema [versions]          |
| Dirty [state] Sync [state] Error [detail] Retention [policy]          |
| Image [Choose...] Fault [operation / boundary / parameters]          |
| Impact preview [target / bytes / restart / generation]               |
| [Snapshot] [Clone] [Inject...] [Reopen] [Reboot...]                    |
| [Import...] [Erase...] [Export sanitized] [Cancel/Close]              |
+---------------------------------------------------------------------+
```

### Auxiliary Element Contracts

| Element | Purpose and behavior |
| --- | --- |
| Fixture profile selector | Selects the proposed physical fixture; selection alone does not replace live state or arm product configuration |
| Fixture file chooser | Stages a file for schema/identity/capability validation; parsing errors remain visible without side effects |
| Destination selector | Names the exact existing PC/output for a proposed VC; disallows missing or incompatible destinations |
| Serial field | Requires a unique stable identity within the fixture; never silently renumbers another device |
| Capability selector | Restricts observations to the chosen physical profile; exploratory profiles carry a persistent non-product label |
| Compatibility/schema/count/error readouts | Explain product limits, effective schema and rejected entries; never silently truncate over-capacity devices |
| Impact preview | Lists affected paths, active work and persistent media; refreshes when the proposal changes |
| Validate | Performs non-mutating checks and reports field/path errors; does not imply commissioned hydraulic validity |
| Add | Applies only a validated addition under the topology mutation policy; reports new generation/effective state |
| Remove | Requires impact confirmation; active operations must be safely settled or removal refused |
| Save | Exports the current validated fixture, not a fabricated firmware backup; reports file namespace and errors |
| Load | Applies a validated preview atomically after explicit replacement confirmation; invalid load preserves live fixture/media |
| Pause/Resume | Requests virtual-engine state transition; observed state remains distinct from pending request |
| Step interval and mode | Choose a bounded duration or supported event step; enabled only while paused |
| Step | Advances exactly the declared interval/event boundary once; duplicate submission cannot silently produce extra steps |
| Speed and Apply speed | Set wall-clock pacing only; effective rate displayed; simulated time semantics unchanged |
| Physics toggle | Requires acknowledgement of consequences; unsupported inputs become declared manual/frozen/unavailable, not healthy |
| Reset fixture/seed/time fields | Define initial replay inputs and civil-time validity; reset preview names their source |
| Retain/erase-media selector | Explicitly selects persistent-state treatment; erase requires named-media confirmation |
| Reset | Cancels old-generation queued actions, applies reviewed initial state and reports new generation; not an ordinary screen refresh |
| Scenario file chooser | Selects one or more versioned scenarios and displays parse/validation results |
| Campaign fixture/seed/profile selectors | Define deterministic initial conditions; disabled while executing unless an explicit new-run action is used |
| Case description | Shows initial conditions, timed actions, expected observations and requirement references without editing expected results during execution |
| Run selected | Starts only the validated selected scenario with independent assertions |
| Run campaign | Executes the validated list sequentially; shows actual behavioral-case count, not merely file count |
| Cancel run | Stops execution safely and records cancelled/not-run outcomes, never PASS |
| Progress/deadline/verdict readouts | Show virtual deadline and honest results; unsupported or not-run cases cannot count as successful qualification |
| Assertion row and Trace link | Open the relevant expected/actual observation at its virtual instant; no state mutation |
| Export replay bundle | Exports initial state, seed, profile, actions, assertions and observed artifacts with secret handling |
| Timeline filters | Filter target/kind/time/quality without deleting recorded events or changing simulation |
| Timeline rows | Keep model truth, controller observation and expected result in separate columns with source/age/quality |
| Earlier/Later | Bounded trace paging; expose coverage gaps and dropped/truncated counts |
| Clear filters / Export trace | Restore full view or export the selected view with its filter/coverage metadata; no control action |
| Device/medium selectors | Bind all storage actions to the displayed stable identity and supported medium |
| Geometry/namespace/layout/status readouts | Read-only actual test-backend description, including dirty/sync/error state; no claim of target hardware durability |
| Image chooser | Stages import bytes for size/schema/geometry checks; does not overwrite media immediately |
| Fault operation/boundary/parameter fields | Select supported media fault point and bounded parameters; distinguish media tear from host file-publication failure |
| Snapshot/Clone | Capture or copy test media into isolated run namespaces; never overwrite another run's active image |
| Inject | Uses the same fault composer provenance and lifecycle contract; injection does not force firmware diagnosis |
| Reopen | Reopens actual stored bytes under declared retained-media policy, not an in-memory state shortcut |
| Reboot | Reviews controller/generation impact and restarts through normal initialization; old active dose does not resume |
| Import/Erase | Require explicit device/media and destructive-action confirmation; failed validation leaves prior bytes intact |
| Export sanitized | Exports a replay-compatible sanitized artifact or explicitly restricts raw export; never silently includes WiFi credentials |
| Cancel/Close | Cancel discards unsubmitted dialog edits only; Close does not stop a running campaign or erase active faults |

## Acceptance Walkthroughs

| Test | Preconditions / action | Observable acceptance |
| --- | --- | --- |
| UI-S01 | Open UI demo; select WC, PC, each line and VC | 2/1/1/0 tree, correct stable selection, field units/provenance and no fake VC pressure sensor |
| UI-S02 | Add VC, save, remove, reload | Validated identity/connection round trip; no product commissioning or automatic re-arm |
| UI-S03 | Load malformed/over-capacity fixture | Field/path error; previous world and media unchanged; no truncated inventory |
| UI-S04 | Pause; poll both UIs; step then change speed | Paused virtual time unchanged; one declared step; canonical outputs independent of pacing |
| UI-S05 | Inject line break while pump is commanded on | World effect visible, controller reaction follows normal supported sensors; no direct diagnosis write |
| UI-S06 | Remove break and acknowledge/re-arm separately | Injection removed; no implicit fault-clear or restart of interrupted dose |
| UI-S07 | Concurrent edit/reset from another client | Stale generation refused; old scheduled actions cannot enter new run |
| UI-S08 | Run minimum campaign including forced failure | At least 50 qualified cases, truthful verdict/count, expected/actual trace and replay bundle |
| UI-S09 | Inject media tear, reboot retaining media | Recovery shown from reopened bytes, explicit uncertain/aborted run and no automatic dose replay |
| UI-S10 | Disconnect/reconnect; narrow viewport and keyboard navigation | Stale state/disabled writes; fresh resnapshot; every critical control accessible |
| UI-S11 | Disable physics and override supported sensor input | Persistent warning, explicit override source/quality and reproducible log; restore policy visible |
| UI-S12 | Load PC-only fixture and attach diagnostics | No active WC/VC; read-only monitoring does not steal AUTO authority |

These are planned browser acceptance cases linked through SIM-A01..04, not claims
that existing test_simui tests exercise every workflow. Controller safety, timing,
conservation and storage assertions also require headless/component tests.
