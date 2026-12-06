# WC — Technical Requirements (WC-T-xxx)

WC orchestration internals: soil calibration and moisture validity, bounded subdoses and soak, tank ledger and inventory, PSU/power policies, coordinator/runtime structure, product API and durable state, scoped faults, and portable service.

### WC-T-001 — Soil calibration and moisture validity  [priority: M · status: planned] {NEW}

Soil calibration shall be substrate/sensor-specific with dry/wet references, direction, plausible range, filtering, hysteresis, freshness and sensor warm-up, and a normalized raw ADC percentage shall not be labeled volumetric water content unless calibrated for it. Stale or failed sensors shall inhibit moisture-driven release, and any fallback to capped scheduled watering shall be separately enabled and reported.

- **Origin:** GR-11
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-11 · F07
- **Verify:** GS-10/GS-14
- **Task:** GP-08
- **Evidence:** —
- **Deprecated by:** —

### WC-T-002 — Bounded subdoses, soak and campaign  [priority: M · status: planned] {NEW}

The WC shall execute bounded subdoses with a soak/minimum inter-dose delay and a campaign maximum, evaluating moisture after infiltration rather than immediately after valve opening. Timing shall use monotonic duration so midnight cannot clear an active soak, and abort or fault shall cancel the remaining subdoses.

- **Origin:** GR-12
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-12 · F31
- **Verify:** GS-13
- **Task:** GP-08
- **Evidence:** —
- **Deprecated by:** —

### WC-T-003 — Tank ledger and rolling budgets  [priority: M · status: planned] {NEW}

All automatic, moisture, manual and hydraulic-test water draws shall use one tank ledger, and irrigation draws shall additionally share a per-zone rolling 24-hour cap and minimum interval, with an optional civil-day cap only where stricter. The WC shall reserve before actuation, reconcile measured use, retain conservative reservations for uncertain delivery, and never let an ordinary manual command bypass hard caps.

- **Origin:** GR-13
- **Added:** 2026-11-07 · **Changed:** 2026-11-15
- **Trace:** GR-13 · F31 · F37
- **Verify:** GS-12/GS-21; test_budget · test_operation_store · test_ccu_runtime · test_host_owner_http (verified V5 shared normal-irrigation reservation/settlement, caps and intervals; wet maintenance/test integration and full qualification pending; docs/implementing.md)
- **Task:** GP-12
- **Evidence:** —
- **Deprecated by:** —

### WC-T-004 — Tank inventory model  [priority: M · status: planned] {NEW}

One tank model shall use level/geometry where valid and a conservative metered ledger otherwise, tracking capacity, usable reserve, refill/reconcile events, uncertainty and available-to-reserve amount. Refill shall be confirmed measured or entered inventory rather than a reset of lifetime consumption, and the tank shall not default to full on reboot.

- **Origin:** GR-21
- **Added:** 2026-11-07 · **Changed:** 2026-11-15
- **Trace:** GR-21 · F37
- **Verify:** GS-21; test_budget · test_operation_store · test_host_control_owner · test_host_owner_http (verified explicit initial inventory, protected reserve, unknown fence and no-refill reopen; level/geometry qualification and measured refill/reconciliation pending; docs/implementing.md)
- **Task:** GP-12
- **Evidence:** —
- **Deprecated by:** —

### WC-T-005 — PSU rail protection and heartbeat loss  [priority: M · status: planned] {NEW}

The PSU shall independently enforce rail/temperature/supply protections and a bounded CCU-heartbeat-loss policy over the existing link, actually withdrawing affected rail/CCU outputs at grace expiry without uncontrolled restart cycling. It shall respect externally powered PC autonomy and make no claim that the WC can switch that external source.

- **Origin:** GR-26
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-26 · F35
- **Verify:** GS-27
- **Task:** GP-31
- **Evidence:** —
- **Deprecated by:** —

### WC-T-006 — Battery/mains transfer and load shedding  [priority: M · status: planned] {NEW}

Battery/mains transfer and load shedding shall be defined from the actual battery/charger specification, permitting a commissioned finish-current-dose policy only when its reserve is proven and otherwise stopping safely. Voltage, temperature and estimated reserve shall be exposed honestly, without a speculative charging profile or unverified software charging cutoff.

- **Origin:** GR-27
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-27
- **Verify:** GS-28
- **Task:** GP-31
- **Evidence:** —
- **Deprecated by:** —

### WC-T-007 — CommissioningCoordinator and DeviceSupervisor  [priority: M · status: implemented] {NEW}

The WC shall provide a CommissioningCoordinator with a bounded inventory (kMaxDevices 40), serial-to-destination binding (kMaxDestinations 36), stable-zone commissioning, history-preserving replacement and arm/disarm, plus a DeviceSupervisor that tracks link state, ACK pendency, leases and reachability and bounds the PC permit by the held lease.

Headless link-loss evidence shall suppress both commands and direct-core ACK/
feedback for the disconnected device while local cores continue permit/lease
expiry. Active-VC loss shall stop the reachable PC without treating unavailable
VC closure as acknowledged; reconnect shall not restart the interrupted request.
Command/feedback counters shall describe harness delivery, not wire timing or
physical isolation; zero dropped commands may mean none were emitted to a down link.

- **Origin:** S12
- **Added:** 2026-11-07 · **Changed:** 2026-12-03
- **Trace:** S12
- **Verify:** test_wc_coordinator; test_scenario (active-VC/PC-link loss and reinitialization); SC074 (active dose, one START/OPEN, no reconnect restart; headless only)
- **Task:** —
- **Evidence:** test_wc_coordinator
- **Deprecated by:** —

### WC-T-008 — WateringCoordinator and WateringLoop  [priority: M · status: implemented] {NEW}

The WC shall serialize each delivery as PrepareVc→AwaitVcAck→StartPc→Delivering→StopRequested→Isolating→Done/Aborted over a bounded queue with durable operation IDs and operation-scoped STOP plus ABORT_ALL, and shall drive up to 36 per-VC or VC-less line entries from schedule, moisture and manual triggers with an at-most-once claim after enqueue.

- **Origin:** S12
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S12 · S21 · S38
- **Verify:** test_dose_cycle · SC01-SC96
- **Task:** —
- **Evidence:** test_dose_cycle · SC01-SC96
- **Deprecated by:** —

### WC-T-009 — BootIntegrity and CheckRun coordinators  [priority: M · status: implemented] {NEW}

The WC shall run dependency-ordered boot checks through BootIntegrityCoordinator and check runs through CheckRunCoordinator, with run IDs, BUSY state, cancellation that verifies outputs stopped, and incomplete status preserved across reboot.

- **Origin:** S14
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S14
- **Verify:** boot-readiness/cancel tests
- **Task:** —
- **Evidence:** boot-readiness/cancel tests
- **Deprecated by:** —

### WC-T-010 — Shared CcuRuntime owner  [priority: M · status: planned] {NEW}

The WC shall compose clock, effective configuration, measurements, policy, arbiter, executor, faults, bus and storage completions into a single CcuRuntime owner shared by host and target, replacing separate host runtime instances, fingerprint reconstruction and direct simulator feedback.

- **Origin:** GP-19
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-19 · F06
- **Verify:** —
- **Task:** GP-19
- **Evidence:** —
- **Deprecated by:** —

### WC-T-011 — irr_wc_api routes  [priority: M · status: implemented] {NEW}

The WC shall expose status, devices/network, telemetry, control, configuration, watering start/stop/abort and run status, maintenance, check-run, history/usage/export and update functions through bounded `/api/v1` routes, with an SSE snapshot for live state.

- **Origin:** S17
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S17 · S24 · S37
- **Verify:** test_wc_api
- **Task:** —
- **Evidence:** test_wc_api
- **Deprecated by:** —

### WC-T-012 — Durable WC state layout  [priority: M · status: implemented] {NEW}

The WC shall persist configuration, update, history and settings state in a fixed durable layout with two-slot per-zone and network-credential regions and host file load/save.

- **Origin:** S07
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S07 · S17 · GP-09
- **Verify:** test_wc_persist
- **Task:** —
- **Evidence:** test_wc_persist
- **Deprecated by:** —

### WC-T-013 — Scoped fault, readiness and recovery policies  [priority: M · status: planned] {NEW}

The WC shall maintain a typed scoped fault registry carrying evidence, severity and dependency scope, and shall derive readiness, recovery, requalification and re-arm from it while distinguishing readable, suspended, isolated, fenced and unavailable states. Acknowledgement shall record awareness only and shall not clear a present critical condition.

- **Origin:** GP-21
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-21 · F25 · F43
- **Verify:** GS-14
- **Task:** GP-21
- **Evidence:** —
- **Deprecated by:** —

### WC-T-014 — Portable product service and revision API  [priority: M · status: planned] {NEW}

The WC shall expose a portable product service over CcuRuntime with revision-aware, idempotent v2 routes, operation-lifecycle and stop endpoints, and typed errors.

- **Origin:** GP-25
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-25 · F22
- **Verify:** GS-39
- **Task:** GP-25
- **Evidence:** —
- **Deprecated by:** —

### WC-T-015 — PSU link and safe shutdown  [priority: M · status: planned] {NEW}

The WC shall implement the separate PSU link with real power/rail evidence and an owned stop/isolate/flush and acknowledged power-off sequence, reporting not-ready when isolation or persistence is uncertain while never delaying emergency stop for storage.

- **Origin:** GP-31
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-31 · F35
- **Verify:** GS-31
- **Task:** GP-31
- **Evidence:** —
- **Deprecated by:** —

### WC-T-016 — WiFi provisioning and local UI state  [priority: M · status: implemented] {NEW}

The WC shall implement a bounded provisioning state machine (`NO_WIFI`/`CONNECTING`/`CONNECTED`/`AP_MODE`/`CREDENTIALS_SET`), persist SSID/passphrase credentials via `config_store`, expose `GET/POST /api/v1/config/network`, and surface a display URL/QR plus disconnected-vs-fault status through `local_ui`. Physical OLED/LCD/buzzer/button drivers remain explicit hardware gates.

- **Origin:** new
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** Task-22 · S39
- **Verify:** test_provisioning
- **Task:** —
- **Evidence:** test_provisioning · S39
- **Deprecated by:** —

## Source Expansion (2026-11-14)

Source obligations are distinguished from proposed refinements in Origin/Trace.
All additions are planned; refined policies remain unapproved until resolved in
[design-context.md](design-context.md) and [the decision register](../DECISIONS.md).

### WC-T-017 — CCU and PSU responsibility boundary  [priority: M · status: planned] {NEW:2026-11-14}

The WC shall preserve separate CCU and PSU firmware on the fixed Pico 2 W and STM32G030K6. CCU shall own topology, policy, the RS-485 master, service interfaces and history; PSU shall own local power observations, rail outputs, battery-temperature acquisition and protection. The dedicated UART shall carry bounded commands/results and timestamped-quality observations; RS-485 loss shall not be mistaken for PSU-link loss. A CCU command shall not override an active PSU protection.

- **Origin:** input_documents/wc.md §§1-2,5; architectural refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** WC-T-005 · WC-T-015 · plans/irrigation-system-plan.md §§3-4.1.2
- **Verify:** Planned component contract tests: independent resets/link cuts, stale replies and protection-versus-enable conflict; no cross-link state confusion.
- **Task:** GP-31/GP-34
- **Evidence:** —
- **Deprecated by:** —

### WC-T-018 — Fixed peripheral capability qualification  [priority: M · status: planned] {NEW:2026-11-14}

The WC shall bind only verified existing interfaces: CCU UART0 PSU, UART1 RS-485, PCF8575 buttons/buzzer/debug LEDs/peripheral power, shared SPI SD/W25Q16, display and I2C environmental sensors; PSU ADC/power switches, UART and 2-5 DS18B20 devices. Drivers shall reject unavailable/conflicting pin assignments and disclose unavailable functions. No reserved pin, extra sensor, changed wiring or substituted MCU shall be assumed to resolve a source discrepancy.

- **Origin:** input_documents/wc.md §§2,4; fixed-hardware constraint
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** docs/capability-matrix.md · docs/blocked-features.md · design-context.md WC-C01/WC-C02
- **Verify:** Planned pin/peripheral ledger review plus target compile; gate display orientation, PSU timer conflicts and unmapped CCU supply control until schematic evidence exists.
- **Task:** GP-01/GP-34
- **Evidence:** —
- **Deprecated by:** —

### WC-T-019 — Power acquisition validity and protection parameters  [priority: M · status: planned] {NEW:2026-11-14}

PSU measurements shall carry channel identity, scaled units, calibration revision, acquisition age and validity. Protection evaluation shall use commissioned trip/recovery limits, persistence/hysteresis, sample freshness and maximum reaction time. Reference/ADC invalidity shall invalidate dependent measurements rather than certify healthy power. Loss of a required temperature probe shall be distinguishable from a measured overtemperature. Thresholds, battery topology and load-shedding order remain unresolved engineering inputs, not guessed defaults.

- **Origin:** input_documents/wc.md §2; proposed protection refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** WC-T-005 · WC-T-006 · CP-11/CP-12/CP-13
- **Verify:** Planned boundary tests at warning/trip/recovery limits, stale ADC and 1-Wire CRC/missing-device faults; measured target reaction <= approved CP-11/CP-12 bounds.
- **Task:** GP-31/GP-34
- **Evidence:** —
- **Deprecated by:** —

### WC-T-020 — Independent rail control and restart discipline  [priority: M · status: planned] {NEW:2026-11-14}

The PSU shall maintain independent requested/effective/fault state for PWR1 and PWR2, sequence verified battery-enable signals together where required, and expose refusal causes. Emergency power withdrawal shall not wait for CCU acknowledgement. Recovery from a rail fault shall require a defined requalification and retry budget, shall not continuously power-cycle downstream devices, and shall invalidate pre-reset sessions before renewed actuation. Actual output-voltage evidence shall not be fabricated where only current or command state is accessible.

- **Origin:** input_documents/wc.md §2; proposed restart policy pending approval
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** WC-T-005 · WC-T-015 · CP-12 · design-context.md WC-P01
- **Verify:** Planned acceptance: overload one rail while the other remains within limits; failed enable and repeated heartbeat loss cannot create unbounded restart cycles. Exact delays/retries require CP-12 approval.
- **Task:** GP-31
- **Evidence:** —
- **Deprecated by:** —

### WC-T-021 — Acquisition and media isolation from control  [priority: M · status: planned] {NEW:2026-11-14}

The CCU shall bound I2C/SPI/UART queues and shared-SPI ownership, use explicit SD/NOR chip selection and initialization rates supported by the existing media, and separate slow display/history/network work from control deadlines. Peripheral-power transitions shall invalidate pending samples/media operations and require reinitialization before reuse. An SD timeout, stuck I2C bus or display refresh shall not prevent PC STOP dispatch or independent PSU protection.

- **Origin:** input_documents/wc.md §§2,4; proposed execution refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** WC-T-010 · WC-T-018 · CP-11/CP-18
- **Verify:** Planned stress tests: SD busy, NOR write, display refresh and maximum telemetry concurrently; bounded queue rejection and STOP service within approved timing budget.
- **Task:** GP-19/GP-34
- **Evidence:** —
- **Deprecated by:** —

### WC-T-022 — Retention and essential-state partition budget  [priority: M · status: planned] {NEW:2026-11-14}

The CCU shall define exact versioned media regions for essential configuration/operation recovery and optional telemetry/events on the fixed W25Q16 and 16 GB SD. The full-inventory budget shall include each series' cadence, encoded bytes, index/checkpoint overhead, faults/events and wrap policy. Optional-ring eviction shall never erase active reservations, authority/operation fences or device calibration. Capacity or media failure shall yield explicit degradation, not fabricated persistence completion or an assumed full tank.

- **Origin:** input_documents/wc.md §§2-3; proposed partition refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** WC-F-012 · WC-T-012 · CP-16 · docs/STORAGE.md
- **Verify:** Planned exact-size ledger and full-profile retention test; interrupt each publication/compaction boundary and recover the previous valid essential generation.
- **Task:** GP-09/GP-10/GP-11
- **Evidence:** —
- **Deprecated by:** —
