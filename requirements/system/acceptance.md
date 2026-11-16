# System Acceptance Scenarios

These are **specified acceptance tests, not execution evidence**. Existing GS/SC
identifiers remain unchanged. SA identifiers cover the source-driven expansion
and link user outcomes to subsystem verification. Automated tests should record
revision, fixture, seed, clock policy, initial persistent state and observed
outputs. Hardware-dependent assertions require target measurements as well.

| ID | Preconditions and action | Required observable outcome | Requirements |
| --- | --- | --- | --- |
| SA-01 | Fresh default fixture, valid physical mapping, no commissioned configuration; boot and discover | One WC, one PC and two VCs are identified; three pyramids and one trunk can be configured; outputs remain off until validation and explicit arming | SYS-F-006; SYS-T-001 |
| SA-02 | Boot PC alone with absent, corrupt and valid standalone program in separate trials; separately reboot while idle, mid-dose and after ABORT_ALL; attach read-only diagnostics | Absent/corrupt program cannot water. Valid enabled commissioned standalone role may execute future occurrences after an idle reboot without a diagnostic host; mid-dose reboot aborts the old dose without replay; ABORT_ALL suspension survives reboot. Diagnostics use the same protocol and cannot create a second master | SYS-F-006; SYS-T-019; SYS-T-005; SYS-F-001 |
| SA-03 | Configure 32 VCs, attempt a 33rd, duplicate addresses, conflicting output mappings, device replacement and backup import | Supported maximum is bounded; invalid additions/mappings are rejected with reasons; replacement retains old historical identity and requires new validation; no discovery-triggered actuation | SYS-F-006; SYS-F-007; SYS-F-011 |
| SA-04 | Configure portion and moisture targets, pyramid group count, invalid ambient-humidity binding, stale soil reading, overlapping schedule requests | Derived group volume is inspectable; invalid bindings rejected; stale soil never triggers moisture dosing. Only an explicitly selected and commissioned schedule fallback may run under PREF-02; otherwise target is suspended. Shared meter/manifold operations serialize; queued/denied reason visible | SYS-F-007; SYS-T-002 |
| SA-05 | Start, duplicate START, wrong-target STOP, correct STOP, ABORT_ALL; disconnect browser and reconnect | One operation per key; unrelated operation unaffected; stop cancels remaining doses; global abort latches suspension; reconnect reconciles state without resending unsafe commands | SYS-F-001; SYS-F-008; SYS-T-003; SYS-T-019 |
| SA-06 | Inject leak indication, pressure disagreement, bus loss, post-stop flow and storage failure separately | Response uses declared scope/timing/fault matrix; isolation confidence is honest; present critical faults cannot be cleared by acknowledgement; unaffected safe diagnostics remain usable | SYS-F-008; SYS-T-006; SYS-T-007; SYS-T-020 |
| SA-07 | Record refill, prime and blowout separately; deny physical preparation; expire limit; request competing watering | Refill changes ledger only; unconfirmed preparation cannot start; maintenance is bounded and exclusive; stop stays available; maintenance/uncertain water is not logged as delivered plant water | SYS-F-009; SYS-T-002; SYS-T-010 |
| SA-08 | Export, import wrong schema/identity/calibration, perform network-only and irrigation reset, replace VC | Invalid import has no partial effect; valid import requires validation/re-arm; secrets excluded; reset scope explicit; historical/lifetime records not silently erased | SYS-F-005; SYS-F-011; SYS-T-008 |
| SA-09 | Begin compatible/incompatible update; interrupt staging/activation; reboot; submit a second update | Incompatible image rejected; outputs safe; status distinguishes staged/running version; recovery follows actual target capability; no assumed dual-bank rollback; second update has defined behavior | SYS-F-011; SYS-T-012 |
| SA-10 | Compare firmware/host capability reports against fixed hardware; remove or invalidate required commissioning values | No invented VC pressure sensor, valve-position feedback or charger telemetry; unverified capabilities are not PASS; affected operation blocked; reports state what evidence is missing | SYS-T-018; SYS-T-020 |
| SA-11 | Maximum configured devices, export/history activity, malformed/busy bus, counter wrap and restart | Bounded queues and CPU/memory use; stale commands cannot energize outputs; measured worst-case safety timing fits approved limits; crash does not replay occurrence | SYS-T-005; SYS-T-013; SYS-T-019; SYS-T-020 |
| SA-12 | Run >=50 scenario suite twice from same state/seed, then alter fault timing and restart a persisted simulation | Repeatability demonstrated; expected results asserted, not merely logged; production control path retained; test UI physical overrides do not masquerade as sensor evidence | SYS-F-010; SYS-T-014 |
| SA-13 | Use UI on trusted LAN without password; lose Internet; send cross-origin mutations, invalid payloads and test-only requests to product endpoint | Local operation continues; invalid/cross-origin requests rejected by specified policy; no test-only actuation/fault API on target; credential export/logging absent; LAN trust limitation disclosed | SYS-T-021; SYS-F-002 |
| SA-14 | Remove WiFi/SD/display independently, invalidate civil time and simulate power loss during watering | Protection remains local; invalid civil time inhibits scheduled starts; optional UI/history failures show degradation; interrupted delivery is aborted/uncertain and never automatically resumed | SYS-F-002; SYS-F-004; SYS-T-005; SYS-T-011 |

## Exit Criteria

Every mandatory requirement needs a linked executable test or an explicit manual
inspection/measurement procedure. Missing tools, unavailable hardware, unknown
limits and unsupported checks are not passes. Release acceptance requires source
coverage, resolved release-blocking decisions, end-to-end target resource/timing
evidence and traceable results for both supported installation modes. Existing
`implemented` labels refer to their cited evidence; they are not blanket product
qualification.
