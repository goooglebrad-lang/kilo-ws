# Architecture Handoff

## Purpose and Authority

This package describes desired software behavior, not a claim of implementation
or unattended-operation qualification. The developer and end user are the same
person (`input_documents/system.md`, section 8); user and service/test roles below
are interaction contexts, not new accounts or password requirements.

Use this precedence for the current requirements exercise:

1. The user's explicit immutable-hardware constraint.
2. Original intent and physical constraints in `../input_documents/`.
3. Stable-ID requirements, with conflicts explicitly tracked in `../DECISIONS.md`.
4. Confirmed as-built facts and measurements in `../../docs/` and source code.
5. `../../plans/` as implementation history/intent, not acceptance evidence.
6. Analogue observations as design input, never automatic project requirements.

`webui2.md` explicitly supersedes earlier UI drafts, but its implementation-driven
restrictions cannot silently remove source system functions. Where sources
disagree, record the competing statements and the resolution status. Do not edit
the source documents to hide disagreements. There is no `plan/` directory in the
inspected repository; the requested planning material is in `plans/`.

## Product Boundary

| Element | Supported product scope | Explicit exclusion/qualification |
| --- | --- | --- |
| WC | One Pico 2 W CCU and existing STM32G030K6 PSU; local Web server, display/keys, control, history, switched rails | Not a Linux Raspberry Pi host; no additional radio, RTC, storage or display assumed |
| PC | One STM32G030K8; two alternative pumps; one common flow meter; four normally closed outlet valves; existing pressure and other sensors; 1 Mbit FRAM | No independent per-output flow measurement; no new refill actuator; pressure/pin conflicts require as-built confirmation |
| VC | 0-32 STM32G030F6 devices depending on commissioned topology; one switched valve and documented soil/light/temperature/supply sensing per device | No position, pressure, flow or coil-current sensor is described; electrical evidence is not mechanical closure |
| Hydraulic installation | One reservoir; pyramid or trunk networks assigned to existing PC outlets; VC can feed one plant or group | Software cannot guarantee equal real distribution or eliminate a physical siphon; installation assumptions require qualification |
| Standard profile | WC controls PC and VCs; PC normally on PWR1 and VCs on PWR2 | Rail mapping must be verified before software uses it as isolation evidence |
| Standalone profile | PC externally powered; preloaded program; four pyramid outputs; optional diagnostic computer on the same protocol | No WC/VC/cloud required; diagnostic computer cannot contend with a WC master |
| Browser | Local desktop/mobile UI without user password | Trusted LAN, not public Internet; no dependency on CDN or cloud for core use |
| Host tools | Simulator, physical-world model, scenario runner, separate test UI, file-backed media | Expanded virtual hardware does not expand the production hardware contract |

Default three-pyramid/one-trunk topology is a template, not proof that hydraulic
connections were detected. A configured network may use 1-4 existing outlets as
the source allows, but the architecture must explicitly validate paths and meter
attribution; it must not infer simultaneously deliverable independent resources.
The production baseline remains one PC and up to 32 VCs system-wide.

## User Outcomes

| Goal | User outcome | Principal requirements |
| --- | --- | --- |
| UG-01 Install and understand | Identify devices, verify mapping, diagnose readiness and arm safely | SYS-F-003, SYS-F-006, SYS-F-008 |
| UG-02 Water plants predictably | Define portions, groups, schedules or soil-moisture intent; inspect resulting behavior | SYS-F-007; WC-F-001..WC-F-005 |
| UG-03 Intervene safely | Inspect/stop a run, cancel all work and keep it suspended until explicit re-arm | SYS-F-001, SYS-F-008 |
| UG-04 Recover and maintain | Understand faults, replenish ledger, prime/blow out, replace a device and recommission | SYS-F-009, SYS-F-011 |
| UG-05 Explain consumption | Distinguish requested, measured common-meter, estimated destination and uncertain water | SYS-T-010, SYS-T-011 |
| UG-06 Operate locally | Continue protection and eligible autonomous work without browser, WiFi or Internet | SYS-F-002, SYS-T-021 |
| UG-07 Preserve and service | Export/import, reset explicit scope, update compatible software and inspect recovery limitations | SYS-F-005, SYS-F-011, SYS-T-012 |
| UG-08 Develop reproducibly | Exercise real control semantics against simulated world/fault/media inputs and assert outcomes | SYS-F-010, SYS-T-014 |

## Functional Decomposition

These are responsibility boundaries for architecture, not mandatory source-file
names, threads, classes or a new hardware partition.

| Subsystem | Smaller responsibilities | Inputs and owned outputs |
| --- | --- | --- |
| WC CCU configuration | Identity registry, topology, sensor binding, calibration/limit revisions, import/export | Owns commissioned system revision; sends validated effective device configuration |
| WC policy | Schedule occurrence generation, moisture eligibility, day/night windows, group targets, caps/cooldown | Produces bounded requests, never directly writes actuators |
| Hydraulic operation owner | Admission, resource/budget reservation, operation identity, queue, lifecycle, stop/recovery | One ordered owner for shared meter/manifold; reconciles actual PC/VC observations |
| WC diagnostics/data | Readiness/fault aggregation, self-test coordination, typed telemetry, logs/history | Qualified observations and attributed records; not simulator truth |
| WC presentation/connectivity | WiFi provisioning, local HTTP/events, local display and key input | Validated user intent into the same command owner; status from authoritative snapshots |
| WC PSU | Local voltage/current/temperature acquisition, rail protection, battery/power policy, CCU heartbeat, indicator output | Physical protection remains local even when CCU communication fails |
| PC execution | Mode/authority, accepted delivery, outlet sequencing, pump selection and PWM, shared-meter accounting | Owns local actuator outputs and bounded physical execution |
| PC protection/storage | Sensor plausibility, local trips, reserve-pump eligibility, FRAM state, service counters, standalone scheduler | Local stop independent of WC; durable standalone program and counters |
| VC | Identity/configuration, bounded valve permit, voltage evidence, soil/light/temperature acquisition, health and LED | One valve output; fresh qualified readings; no unobserved hydraulic guarantees |
| Communications | Portable C codec, framing/CRC, addressed bus scheduling, identity/discovery, sessions/retries, UART PSU exchange | Correlated requests/replies and link quality; no duplicated control authority |
| Product UI | Nine source sections plus onboarding, detailed editors, dialogs and local-display states | User tasks, validation, acceptance/completion distinction, stale-state handling |
| Simulation | Deterministic time/world, peripheral adapters, physical topology, model parameters and scenarios | Supplies observations through HAL; does not bypass production policy |
| Fault simulation | Fault registry, activation/duration, injection boundary, expected reaction and audit trail | Separate injected truth from reported diagnosis; restore reproducibly |
| Media simulation | FRAM/NOR/SD geometry, persistence, torn writes, errors, endurance/retention model limits | Reproducible byte-level device behavior, not unconstrained host filesystem semantics |

## Ownership and Interface Contracts

| Data or action | Standard authority | Standalone authority | Required contract |
| --- | --- | --- | --- |
| Topology/program | WC commissioned revision | PC standalone program | Version, capabilities, ranges and atomic effective revision |
| Active hydraulic operation | WC operation owner plus PC local protection/execution | PC operation owner/protection | Operation ID, owner/session, target, expiry, caps and completion evidence |
| VC calibration/counters | WC record keyed by serial; VC applies relevant volatile state | Not applicable | Replacement does not inherit unrelated identity or silently reset old history |
| PC calibration/counters | PC FRAM, WC reads/manages validated revision | PC FRAM | Writes bounded and audited; lifetime reset distinct from ordinary settings |
| PSU limits/protection | PSU local enforcement, CCU requests configuration | Not applicable | CCU cannot override local hard protection; heartbeat expiry behavior specified |
| Civil time | WC valid clock and propagation policy | PC clock validity/holdover | UTC/offset/quality; monotonic limits independent |
| Telemetry/history | Source device owns measurements; WC aggregates stores | PC supported local records | Unit, validity, age, source, calibration and gaps |
| Physical fault injection | Simulator only | Simulator only | Never a product endpoint or a hidden safety bypass |

The architecture agent must produce an interface catalogue with message/schema
versions, byte/JSON types, length limits, units, error taxonomy, allowed states,
correlation and retry rules. Existing HTTP `/api/v1` routes and POST mutation
convention in `docs/API.md` are compatibility inputs, not permission to omit
missing functions. Protocol changes require compatibility/rejection behavior,
not speculative backward-compatibility layers without a concrete consumer.

## Cross-Subsystem State Model

| State/transition | Preconditions | Observable result |
| --- | --- | --- |
| Boot to validating | Initialize outputs safe; validate stored role/configuration and persisted suspension/fault state | Reset reason, configuration and clock validity visible; no stale command replay |
| Validating to disarmed or ready | New/changed/invalid setup stays disarmed. A previously commissioned enabled role may regain readiness after validation without a new browser/diagnostic connection; global-abort/fault latches persist | Standalone PC can autonomously execute future eligible occurrences; interrupted operations are never resumed |
| Disarmed to ready | Confirmed mapping, valid relevant limits, no blocking fault, explicit commissioning/arming | Eligible targets identified; unsupported optional peripherals do not inhibit unrelated safe work |
| Request to queued/admitted | Valid current owner/revision, resource and cap checks, durable reservation | Distinct rejected, queued or accepted status with operation ID |
| Admitted to executing | Required PC/VC permits and observed prerequisites | Measured progress; valve command not presented as physical proof |
| Executing to stopping | Target reached, STOP, timeout, fault, power policy or global abort | Pumps/outputs made safe without waiting for log storage |
| Stopping to completed/aborted/uncertain | Reconcile meter, output evidence, post-stop observation and durable record | Requested versus delivered/uncertain quantities and isolation quality retained |
| Any to suspended/faulted | ABORT_ALL or relevant latched critical condition | Queue cancelled as specified; no automatic re-arm on acknowledgement |
| Restart during operation | Previous durable operation found incomplete | Aborted/uncertain; no replay or automatic remaining-dose delivery |
| Enter maintenance/update | Exclusive authority; safe current state; operator prerequisites | Automatic watering cannot compete; exit requires readiness re-evaluation |

These states are a shared behavioral vocabulary. Architecture may use different
internal enumerations but must demonstrate all transitions and rejection paths.

## Engineering Parameter Register

Do not invent deployment-safe numeric defaults. Reuse CP-01..CP-20 in
`docs/capability-matrix.md`; the following groups make their dependencies explicit.
Every value needs unit, allowed range, configured value, provenance, owner,
validation test and invalid/missing behavior. Preferences are separate from
physical measurements in `DECISIONS.md`.

| Group | Values to establish | Gate and owner |
| --- | --- | --- |
| EP-01 Electrical | Confirmed pins/polarity, ADC scaling/reference limits, rail/current limits, brownout, battery temperature/voltage | PC/VC/PSU boot and protection; as-built inspection/measurement |
| EP-02 Hydraulic | Pressure range/disagreement, flow pulse calibration/minimum measurable dose, priming allowance, valve travel, residual flow, siphon/hold-up | PC and WC admission/isolation; physical qualification |
| EP-03 Water policy | Per-dose and daily caps, maximum runtime, soak/cooldown, moisture hysteresis, sensor freshness, no-progress limits | WC/PC policy; user intent constrained by qualified physical bounds |
| EP-04 Bus/safety | Baud/frame size, polling/service budget at 33 slaves, retries, node silence, command expiry, watchdog, total stop latency | Communications and local controllers; worst-case target load test |
| EP-05 Time | Offset policy, RTC drift/holdover validity, sync age, occurrence identity, clock-jump behavior | WC/PC scheduler; clock discontinuity tests |
| EP-06 Storage | Confirmed memory/erase geometry, atomicity, retention rates, >3-month requirement implemented as existing 100-day target, headroom and failure policy | WC/PC storage; all-series capacity calculation and fault tests |
| EP-07 Resources | Queue bounds, task/interrupt budgets, stack high-water, heap/pool policy, assets and update image sizes | Each fixed MCU; complete linked service qualification |
| EP-08 Model fidelity | Flow/pressure/moisture/environment models, sensor noise/failure, model tolerances and validity domain | Simulator; comparisons with physical observations |

No architecture sign-off may hide an unresolved safety value behind a generic
"configurable" statement. Engineering can proceed with explicit symbolic bounds,
but affected deployment behavior stays gated until measured and approved.

## Current Implementation Cautions

The read-only inventory found portable C/C++ primitives and host/target builds,
but `plans/gpt_remaining.md` retains major integration work. In particular:

- `docs/ARCHITECTURE.md` describes target HTTP/PSU/storage placeholders; host and target compositions are not yet equivalent.
- A discovery helper operating on a supplied serial array is not proof of collision-free physical RS-485 commissioning (`docs/SYSTEM-DESIGN.md`, discovery section).
- Linked-image size checks do not prove completed services fit. `docs/resource-budgets.md` notes an unattached configuration owner; CCU networking uses SDK heap facilities.
- A one-series 100-day history calculation is not the required all-device/all-sensor retention budget.
- Component commit/clock/journal tests do not establish durable end-to-end admission and reboot behavior.
- CI configuration was inspected, not executed: default target builds require an Arm toolchain not explicitly provisioned by the inspected workflow.

These observations qualify evidence; this documentation change does not modify
application code or repair CI. Preserve implemented component evidence while
keeping full-service qualification separate (SYS-T-013, SYS-T-014, SYS-T-020).

## Architecture Deliverables and Acceptance

The next architecture agent shall provide component/deployment diagrams, runtime
ownership and task scheduling, interface/schema catalogue, state machines,
storage/update layout and recovery, fixed-hardware resource/timing budgets,
fault/readiness matrix, security boundary, UI-to-command mapping and a phased
verification plan. Each decision shall cite requirement IDs and unresolved gates.
Do not treat these required artifacts as already completed by this handoff.

Use `acceptance.md` for system tests, component design-context documents for
subsystem tests, `../SOURCE-COVERAGE.md` for original-source traceability and
`../DECISIONS.md` for proposals and blockers. Online comparisons are in
`../analogues/`; adopt a behavior only after reconciling it with fixed hardware
and this project's stronger local safety requirements.
