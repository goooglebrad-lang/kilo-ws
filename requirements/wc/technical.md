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
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-13 · F31 · F37
- **Verify:** GS-12/GS-21
- **Task:** GP-12
- **Evidence:** —
- **Deprecated by:** —

### WC-T-004 — Tank inventory model  [priority: M · status: planned] {NEW}

One tank model shall use level/geometry where valid and a conservative metered ledger otherwise, tracking capacity, usable reserve, refill/reconcile events, uncertainty and available-to-reserve amount. Refill shall be confirmed measured or entered inventory rather than a reset of lifetime consumption, and the tank shall not default to full on reboot.

- **Origin:** GR-21
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-21 · F37
- **Verify:** GS-21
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

- **Origin:** S12
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S12
- **Verify:** test_wc_coordinator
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
