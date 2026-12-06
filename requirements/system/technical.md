# SYS — Technical Requirements (SYS-T-xxx)

System-wide technical contracts: authority, arbitration, time, durability, records, resources and qualification.

### SYS-T-001 — Boot-safe authority selection  [priority: M · status: blocked] {NEW}

The system shall boot safe and explicitly select either WC-controlled or standalone authority; readiness gates shall depend on the operation rather than irrelevant optional peripherals, invalid role/config/calibration shall inhibit affected watering, and TEST mode shall never disable electrical limits, bounded actuation, stop, or ownership guards.

- **Origin:** GR-01
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-01 · F06 · F09
- **Verify:** GS-01/GS-02
- **Task:** GP-04
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-002 — Single hydraulic command arbiter  [priority: M · status: planned] {NEW}

A single command arbiter shall own each hydraulic resource across automatic, manual, maintenance, self-test, and update operations, serializing all shared-manifold/common-meter deliveries with no simultaneous pumps; the queue shall be bounded and deterministic with fair order, expiry, and explicit rejection.

Manual requests shall share the durable automatic FIFO without interrupting active
delivery or bypassing existing admission/dispatch guards. Waiting and total-live
capacity shall be reported separately and saturation explicitly rejected without
allocating another operation. Every tick shall durably cancel expired/closed-window
waiting work before removal and release its shared reservation exactly once while
preserving survivor order. Terminal persistence failure shall fence new work and
retain the active safety-stop path. Waiting shall not extend original deadlines.

Live queue inspection shall be a pure bounded owner-thread copy of active work
and current logical FIFO positions, separate from retained history and total-live
capacity. It shall not advance expiry/dispatch or mutate policy, storage or budget.
Original monotonic and local-civil bounds shall retain their declared time bases;
remaining/reached evidence shall apply only at the stated observation, never imply
a renewed permit, and be unavailable across invalid/reset monotonic domains.
Queued-only cancellation shall atomically validate authority, retained-media/ledger
continuity and current undispatched membership before durable terminal/release and
removal. A row that became active shall be refused without active-STOP fallback.
Ambiguous commit shall remain fenced/uncertain, never a successful cancellation or
double reservation credit; successful cancellation shall not imply physical isolation.

- **Origin:** GR-02
- **Added:** 2026-11-07 · **Changed:** 2026-12-02
- **Trace:** GR-02 · F36
- **Verify:** GS-07/GS-12 (full draw-class/target qualification pending); test_ccu_runtime · test_wc_coordinator · test_operation_api · test_control_run_api · test_host_owner_http · test_browser_watering; live FIFO/cancel coverage: test_host_control_owner · test_live_queue_http · webui/tests/queue.node.cjs; full Werror218/218, ASan/UBSan214/214 (RTOS excluded), Node320/320 and clean Arm ELF4/4 pass
- **Task:** GP-18
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-003 — Operation identity and idempotent START  [priority: M · status: planned] {NEW}

Every start shall carry an operation ID, target, config revision, and idempotency key, with acceptance, queuing, and observed execution reported separately; duplicate START shall return the same operation, clean completion shall permit a distinct later operation without clearing unrelated faults, and stale sessions shall not reopen outputs.

- **Origin:** GR-06
- **Added:** 2026-11-07 · **Changed:** 2026-11-14
- **Trace:** GR-06 · F02
- **Verify:** GS-05/GS-06; test_operation_store · test_ccu_runtime · test_operation_api · test_host_owner_http (verified retained-key/owner and two-zone retry milestones; full remaining contracts pending; docs/implementing.md)
- **Task:** GP-18
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-004 — Time base (monotonic vs UTC/offset/DST)  [priority: M · status: planned] {NEW}

The system shall separate monotonic safety time from valid UTC with an explicit local offset/timezone policy, using a configured fixed offset without automatic DST at minimum and stating so in the UI; repeated DST local times shall execute once and nonexistent local times be skipped, and time changes shall never extend live permits or replay claims.

- **Origin:** GR-15
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-15 · F30
- **Verify:** GS-13/GS-16
- **Task:** GP-06
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-005 — Crash-durable occurrence and claim state  [priority: M · status: planned] {NEW}

The system shall persist occurrence identity, claims, operation status, budget reservations, and soak recovery state before irreversible actuation; configuration changes shall not recreate eligible occurrences, and interrupted runs shall recover as aborted or uncertain with outputs off, never automatically delivering the remaining portion after reboot.

Software occurrence identity shall explicitly name its local civil time basis. Durable claims shall bind recurrence semantics independently of dose/global revision, precede admission, and retain conservative exclusion evidence through legacy-record recovery and compaction. A claim-only interrupted write sequence shall never reopen the occurrence; invalid/backward clock authority shall not grant a claim. Scan-write coalescing shall preserve closed-window exclusions even when counters saturate. Explicit idle recovery shall record a disabled audit checkpoint, preserve uncertain water/revocation, and require a separate fresh explicit enable.

- **Origin:** GR-17
- **Added:** 2026-11-07 · **Changed:** 2026-12-01
- **Trace:** GR-17 · F08
- **Verify:** GS-19; test_operation_store · test_ccu_runtime · test_watering_loop · test_operation_compact · test_idle_recovery_http · test_host_owner_http (software occurrence/idle-recovery milestone and durable reservation/settlement, rebase and restriction preservation; unknown-water reconciliation, target durability/RTC qualification pending; docs/implementing.md)
- **Task:** GP-11
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-006 — Isolation evidence and hydraulic uncertainty  [priority: M · status: planned] {NEW}

The system shall distinguish electrical command, voltage evidence, hydraulic response, and mechanically verified closure, and shall treat post-stop flow, suspected siphon, check-valve leak, air, and occlusion as observable conditions rather than certain component labels; unknown isolation shall inhibit the entire shared affected path, including other VCs on a trunk.

- **Origin:** GR-22
- **Added:** 2026-11-07 · **Changed:** 2026-11-15
- **Trace:** GR-22 · F43
- **Verify:** GS-23/GS-24; test_wc_coordinator · test_ccu_runtime · test_host_owner_http (verified electrical-only ACK classification, qualified fresh quiet-flow observation and preserved uncertainty; full fault scope and installed hydraulic qualification pending; docs/implementing.md)
- **Task:** GP-18/GP-21
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-007 — Fault matrix and readiness derivation  [priority: M · status: planned] {NEW}

The system shall publish a fault matrix with detection evidence, severity, affected scope, debounce, worst-case detection/stop time, latch, clear prerequisites, and operator action, and shall derive readiness and LED/UI priority from it; acknowledgement shall silence and record awareness only and shall not clear a present critical condition.

- **Origin:** GR-25
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-25 · F42
- **Verify:** GS-14/GS-25
- **Task:** GP-21
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-008 — Config versioning and validation  [priority: M · status: planned] {NEW}

Configurations and calibrations shall be versioned and validated for units, ranges, overflow, and cross-field constraints before narrowing, using atomic revisions with readback and explicit effective status; edits to a relevant active run shall be rejected or staged until stopped, and every exposed setting shall affect behavior or be clearly unsupported or read-only.

Unsaved draft inspection shall share canonical normalization and semantic checks
with save, bind its result to the supplied revision, and return stable field/reason
evidence without invoking preparation, journal writes/rebind, arming changes,
policy/campaign mutation or ID/water allocation. A valid draft shall not imply
later save/admission permission. Saved effective explanation shall use the control
projection and classify current stored/derived/inactive/unsupported values; missing
historical field-presence evidence shall not be invented as explicit or inherited.

- **Origin:** GR-31
- **Added:** 2026-11-07 · **Changed:** 2026-12-01
- **Trace:** GR-31 · F21 · F32
- **Verify:** GS-18/GS-32; test_config_service · test_configuration_api · test_host_control_owner · test_ccu_runtime · test_browser_watering · test_host_owner_http (pure inspection/effective explanation and portable validation milestones; full provenance/calibration/target closure pending; docs/implementing.md)
- **Task:** GP-09
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-009 — Crash-durable commit semantics  [priority: M · status: planned] {NEW}

The system shall define crash-durable commit separately from in-memory acceptance, document a persistent state location for normal host launch with explicit ephemeral mode, and ensure MCU storage respects actual erase/block geometry and RAM limits; short reads or writes shall not corrupt live state.

- **Origin:** GR-32
- **Added:** 2026-11-07 · **Changed:** 2026-11-14
- **Trace:** GR-32 · F19
- **Verify:** GS-19/GS-33; test_file_media · test_wc_config_faults · test_host_persist_startup (verified adapter/refusal milestones only; product per-response durable composition pending; docs/implementing.md)
- **Task:** GP-10
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-010 — Operation records  [priority: M · status: planned] {NEW}

The system shall store production operation records capturing operation/zone/device IDs, trigger, config/calibration revision, requested/common-meter/estimated-destination/uncertain volume, start/end monotonic and valid civil times, outcome, fault, and isolation quality; replacement shall preserve historical attribution.

Retained-ID reads shall preserve typed lookup results: only a complete validated
retained-journal absence may be reported as not retained. Storage/corruption/identity
and unavailable evidence shall not become absence or zero delivery. Wide values,
unknown times and owner provenance shall remain exact, and readback shall not
claim live execution, full lifetime coverage or admission/recovery permission.

Recent, retained-ID and exported owner evidence shall preserve recorded rejection
(integer 0..12), isolation quality (integer 0..3) and effective revision (canonical
uint32 decimal string). Invalid or missing evidence shall not receive healthy
defaults. Recorded electrical evidence shall not imply hydraulic isolation,
mechanical closure or a current safety guarantee.

Explicit Diagnostics lookup shall preserve this same typed retained-ID contract
and strict recorded-field rendering, validate authority before and after the read
including absence, and never convert historical outcomes into current readiness
or recovery/actuation permission. Failed reads shall remain unknown, not absence.

- **Origin:** GR-33
- **Added:** 2026-11-07 · **Changed:** 2026-12-03
- **Trace:** GR-33 · F11 · F39
- **Verify:** GS-05/GS-34 (complete typed history/physical attribution pending); test_operation_api · test_ccu_runtime · test_browser_history · test_browser_diagnostics · test_host_owner_http (typed retained-ID readback and shared strict Diagnostics evidence; docs/implementing.md)
- **Task:** GP-27
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-011 — Telemetry retention budget  [priority: M · status: planned] {NEW}

The system shall store per-device and per-sensor telemetry with unit and quality rather than an untyped scalar stream, and shall calculate at least 100-day capacity from all configured series and approved rates plus events, index, gaps, and headroom; counters and dropped intervals shall be logged explicitly, and an optional SD failure shall yield degraded history with coverage rather than fabricated data.

- **Origin:** GR-34
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-34 · F39
- **Verify:** GS-35/GS-36
- **Task:** GP-27
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-012 — Update staging and recovery  [priority: M · status: planned] {NEW}

Updates shall declare target role/hardware/protocol version, real size, integrity, and recovery capabilities, with realistic chunking and staging that fit the hardware plus defined cancel, resume, status, and second-update behavior; an update shall hold exclusive maintenance authority with outputs safe and sufficient power, and ACTIVE shall never be treated as proof of running new firmware.

- **Origin:** GR-36
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-36 · F17
- **Verify:** GS-37
- **Task:** GP-32
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-013 — Bounded resources and time arithmetic  [priority: M · status: planned] {NEW}

All queues, buffers, and loops shall be bounded and complete services sized on fixed flash/RAM, with scheduler advancement idempotent and incremental, overflow-safe time and counter arithmetic, and measured stack margins; long storage or export work shall be paged and run at lower priority.

- **Origin:** GR-48
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-48 · F21 · F29
- **Verify:** GS-17
- **Task:** GP-34
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-014 — CI gates and hardware qualification  [priority: M · status: planned] {NEW}

CI shall separately gate host, sanitizer, browser, and cross-build/resource checks with explicit failure when required tools are missing, publishing revision, configuration, seed, results, limitations, and resource artifacts; actual target timing, stack, interrupt, and watchdog checks shall be performed before deployment.

- **Origin:** GR-47
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-47 · F26
- **Verify:** GS-46
- **Task:** GP-37
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-015 — Checked units arithmetic  [priority: M · status: implemented] {NEW}

The system shall provide checked scaled arithmetic with saturating addition and subtraction, range clamping, and checked multiplication and division so that unit conversions and control calculations cannot silently overflow.

- **Origin:** S03
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S03
- **Verify:** test_units
- **Task:** —
- **Evidence:** test_units
- **Deprecated by:** —

### SYS-T-016 — Two-clock time contract  [priority: M · status: implemented] {NEW}

The system shall maintain a two-clock time contract separating a saturating monotonic microsecond counter from a calendar time carrying explicit validity and a fixed UTC offset, so safety timing never depends on civil-clock validity.

PC/VC task adapters shall extend wrapping RTOS ticks before conversion under declared tick-width, rate and sampling assumptions; raw tick rollover shall not postpone established monotonic expiry.

- **Origin:** S03
- **Added:** 2026-11-07 · **Changed:** 2026-11-23
- **Trace:** S03 · GP-06
- **Verify:** test_time · test_rs485_runtime
- **Task:** —
- **Evidence:** test_time · test_rs485_runtime
- **Deprecated by:** —

### SYS-T-017 — Static allocation and resource size gates  [priority: M · status: planned] {CHANGED:2026-11-14}

Control-path application firmware shall use static allocation within fixed flash/RAM and enforce per-role resource size gates. Platform/network-library allocation, if required by the existing CCU stack, shall have an explicit bounded budget and allocation-failure behavior and shall not consume protected control-path resources. Complete linked services, including worst-case stacks, buffers and platform allocations, shall be proven to fit the target hardware rather than only passing self-checks. Existing size-gate component reports do not establish complete-service qualification.

- **Origin:** S02
- **Added:** 2026-11-07 · **Changed:** 2026-11-14
- **Trace:** S02 · S25 · S19
- **Verify:** s02-size-report.md · s19-resource-ledger.md (component evidence); system/acceptance.md SA-11 (complete-service qualification pending)
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-018 - Immutable hardware and truthful capability contract  [priority: M · status: planned] {NEW:2026-11-14}

All implementation and architectural choices shall fit the existing hardware described in the input documents and confirmed by the as-built capability register. No requirement shall be satisfied by adding sensors, actuators, memory, wiring, processors or power hardware. Conflicting descriptions shall become explicit commissioning/verification gates. A capability shall distinguish documented, confirmed, unavailable and unverified states; unsupported or unverified diagnoses shall never be reported as a passed test or a measured fact. Software inference shall state its evidence and uncertainty.

- **Origin:** user instruction 11; input_documents/wc.md, pc.md, vc.md; derived constraint
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** SYS-T-006; system/architecture-handoff.md; DEC-01
- **Verify:** system/acceptance.md SA-10 (specified, not executed)
- **Task:** requirements-to-architecture
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-019 - Explicit ownership and interface completeness  [priority: M · status: planned] {NEW:2026-11-14}

The architecture shall assign each persistent datum, safety action and external command one authoritative owner for each supported installation. Interface definitions shall specify units, bounds, freshness, identity, revision, authorization/ownership, rejection reasons, timeout, retry/idempotency and reboot recovery. HTTP, local display and diagnostic clients shall use the same control semantics; the test UI shall not become a production control authority. A serial or HTTP acknowledgement shall be distinguished from durable acceptance, actuation and verified completion.

- **Origin:** input_documents/system.md sections 3, 6-8; derived interface completeness
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** SYS-T-003; SYS-T-008; SYS-T-009; system/architecture-handoff.md
- **Verify:** system/acceptance.md SA-05, SA-11 (specified, not executed)
- **Task:** requirements-to-architecture
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-020 - Quantified engineering and release gates  [priority: M · status: planned] {NEW:2026-11-14}

Before implementation of a safety-dependent action is accepted for deployment, its required thresholds and worst-case timing shall be recorded with units, owner, supported range, derivation, validation evidence and behavior when unknown. The end-to-end detection-to-isolation bound shall include sampling, filtering, scheduling, bus contention/retries, actuator response and observation. Simulation defaults shall not become commissioned limits. Missing values shall inhibit the affected action, not unrelated safe diagnostics, and shall be visible to the operator.

- **Origin:** input_documents/system.md sections 5, 7; derived verification requirement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** SYS-T-007; SYS-T-013; SYS-T-014; system/architecture-handoff.md parameter register
- **Verify:** system/acceptance.md SA-06, SA-10, SA-11 (specified, not executed)
- **Task:** requirements-to-architecture
- **Evidence:** —
- **Deprecated by:** —

### SYS-T-021 - Passwordless local access boundary  [priority: M · status: planned] {NEW:2026-11-14}

The product shall not require a user password and shall remain operable without cloud services. It shall identify its trusted-local-network assumption and shall not claim that browser request protections authenticate a person or protect against hostile LAN clients. Mutations shall enforce the existing same-origin/request validation contract, bounded input processing and irrigation safety checks. WiFi credentials shall be excluded from ordinary logs and history exports. The simulation fault-control interface shall not be exposed on deployed firmware.

- **Origin:** input_documents/system.md section 1; input_documents/webui2.md sections 1-2; derived boundary
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** SRC-UI; SYS-F-002; SYS-F-005; UI-T-002; DEC-08
- **Verify:** system/acceptance.md SA-13 (specified, not executed)
- **Task:** requirements-to-architecture
- **Evidence:** —
- **Deprecated by:** —
