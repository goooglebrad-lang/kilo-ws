# WC — Functional Requirements (WC-F-xxx)

User-visible watering behavior: zone definition and dosing, policy selection, schedules and preview, suspension/seasonal adjustment, optional weather adjustment, and maintenance/check-run workflows.

### WC-F-001 — Zone definition and dose calculation  [priority: M · status: planned] {NEW}

The WC shall define each zone by plant/group count, network type, owning outlet/VC, total or per-plant dose with explicit basis, allowed time window, maximum duration and enabled state, and shall compute the Pyramid target as plant count × commissioned per-plant dose using checked arithmetic and meter/pipe uncertainty. It shall validate physical split assumptions rather than infer plant count from VC count.

- **Origin:** GR-09
- **Added:** 2026-11-07 · **Changed:** 2026-11-14
- **Trace:** GR-09 · F33
- **Verify:** GS-09; test_config_service · test_ccu_runtime (verified four/eight-plant basis, 35-zone profile and advancing-time dispatch; production/physical qualification pending; docs/implementing.md)
- **Task:** GP-07/GP-09
- **Evidence:** —
- **Deprecated by:** —

### WC-F-002 — Zone policy selection  [priority: M · status: planned] {NEW}

The WC shall assign each zone exactly one selected policy — OFF, scheduled-volume or moisture-campaign — and shall treat the schedule in moisture mode as an eligibility window, not a second unconditional volume trigger. Optional wet-skip in scheduled mode shall be explicit, and all decisions shall use that zone's own commissioned soil sensor rather than another active zone or air humidity.

- **Origin:** GR-10
- **Added:** 2026-11-07 · **Changed:** 2026-11-14
- **Trace:** GR-10 · F07 · F31
- **Verify:** GS-10/GS-11; test_ccu_runtime · test_watering_loop (verified typed policy/soil binding, retained state and OFF-enable milestones; production routing and durable policy recovery pending; docs/implementing.md)
- **Task:** GP-08
- **Evidence:** —
- **Deprecated by:** —

### WC-F-003 — Schedule model and preview  [priority: M · status: planned] {NEW}

The WC shall support daily, selected-weekday, every-N-days with persistent anchor, explicit multiple start times and monthly day-of-month with documented clamp-to-month-end, and shall preview actual next occurrences, conflicts, skip reasons and feasibility. Missed windows shall be skipped by default, not caught up in a burst.

- **Origin:** GR-14
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-14 · F29 · F30
- **Verify:** GS-15
- **Task:** GP-07
- **Evidence:** —
- **Deprecated by:** —

### WC-F-004 — Suspension and seasonal scaling  [priority: S · status: planned] {NEW}

The WC shall provide zone disable, seasonal date range, timed suspension/rain delay and bounded manual seasonal percentage that stop affected automatic runs safely and cancel queued occurrences without later catch-up. Resumption shall require readiness and normal future eligibility.

- **Origin:** GR-18
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-18
- **Verify:** GS-20
- **Task:** GP-39
- **Evidence:** —
- **Deprecated by:** —

### WC-F-005 — Optional weather adjustment  [priority: O · status: planned] {NEW}

The WC shall apply optional weather or temperature adjustment to outdoor zones only when explicitly enabled with location/exposure, source, timestamp, freshness and failure policy, while indoor/covered zones ignore rain by default. Weather indication shall remain advisory and shall never trigger automatic blow-out.

- **Origin:** GR-19
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-19
- **Verify:** GS-20
- **Task:** GP-40
- **Evidence:** —
- **Deprecated by:** —

### WC-F-006 — Maintenance and check-run workflows  [priority: M · status: planned] {NEW}

The WC shall implement exclusive, bounded, interruptible prime/load, blow-out and refill/reconcile maintenance jobs under the same actuator owner as watering, requiring operator acknowledgement of inlet/filter setup. Check runs shall terminate with honest PASS/FAIL/UNSUPPORTED/SKIPPED/INCOMPLETE results, and water consumption shall be kept separate from air runtime and maintenance statistics.

- **Origin:** GP-30
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-30 · F12 · F36
- **Verify:** GS-29/GS-30
- **Task:** GP-30
- **Evidence:** —
- **Deprecated by:** —

## Source Expansion (2026-11-14)

These additions specify planned behavior, not implementation evidence. Source-derived
obligations and proposed refinements are distinguished in each block. Open hardware
facts and policy decisions are recorded in [design-context.md](design-context.md).

### WC-F-007 — Commissioning journey and readiness  [priority: M · status: planned] {NEW:2026-11-14}

The WC shall guide initial installation through CCU/PSU initialization, non-actuating self-diagnosis, WiFi/time status, discovery of PC/VC identities, topology mapping, configuration validation and explicit commissioning confirmation. It shall distinguish discovered, configured, reachable and irrigation-ready devices; discovery or browser connection shall not alone authorize watering. The default fixture shall expose one PC, two VCs, three Pyramid networks and one Trunk network, with expansion to at most 32 VCs.

- **Origin:** input_documents/system.md §§3-4; proposed readiness refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** SYS-F-002 · WC-T-007 · input_documents/system.md:23-55
- **Verify:** Planned acceptance: default and 32-VC fixtures; missing PC, duplicate identity, unknown time and disconnected WiFi produce distinct readiness reasons; confirmation cannot override missing hydraulic prerequisites.
- **Task:** GP-19/GP-21
- **Evidence:** —
- **Deprecated by:** —

### WC-F-008 — Controller-owned unattended operation  [priority: M · status: planned] {NEW:2026-11-14}

The WC shall execute commissioned schedule and soil-moisture policies without a connected browser and shall continue eligible local operation during WiFi loss when required clock, safety and device evidence remain valid. It shall expose why each zone is eligible, waiting, suspended or unavailable, including a missing sensor, lost device, exhausted budget or invalid clock, without treating network connectivity as hydraulic readiness.

- **Origin:** input_documents/system.md §§6-7; SYS-F-002
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md:68-75 · WC-F-002 · WC-T-013
- **Verify:** Planned acceptance: close all browsers and disconnect WiFi through a scheduled occurrence; eligible work executes once, invalid-time work does not start, STOP remains effective.
- **Task:** GP-19/GP-34
- **Evidence:** —
- **Deprecated by:** —

### WC-F-009 — Diagnostic depth and actionable results  [priority: M · status: planned] {NEW:2026-11-14}

The WC shall offer minimal WC-only, medium all-controller and maximum hydraulic-inclusive self-tests. Each result shall identify the checked controller/sensor, observed value and units where applicable, applicable limits, timestamp/quality, outcome and operator action. It shall preserve unrelated component results when one component fails and shall disclose unsupported checks. Hydraulic tests shall report common pressure/flow responses as evidence, not proof of individual branch delivery or mechanical valve position.

- **Origin:** input_documents/system.md §5; proposed evidence presentation refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md:51-66 · SYS-F-003 · WC-F-006
- **Verify:** Planned acceptance: run each depth with an unreachable VC, failed PSU sample and unsupported valve-position check; retain per-check outcomes and never synthesize PASS.
- **Task:** GP-21/GP-30
- **Evidence:** —
- **Deprecated by:** —

### WC-F-010 — Per-serial service configuration and replacement  [priority: M · status: planned] {NEW:2026-11-14}

The WC shall retain per-serial VC calibration, valve activation counts and energized duration, warning/emergency limits and sensor diagnostic limits, plus equivalent CCU/PSU settings. Service edits shall be validated, read back where remote, and report saved versus effective revisions. Replacement shall preserve the retired device's history separately from the replacement's resource counters and shall require explicit mapping and calibration confirmation before the replacement controls a zone.

- **Origin:** input_documents/wc.md §3; proposed replacement refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/wc.md:135-141 · WC-T-007 · WC-T-014
- **Verify:** Planned acceptance: replace a VC at the same address with a new serial; no old calibration or lifetime counter silently becomes the new device's verified data; reject inverted thresholds and incompatible revisions.
- **Task:** GP-09/GP-21
- **Evidence:** —
- **Deprecated by:** —

### WC-F-011 — Power status and operator shutdown  [priority: M · status: planned] {NEW:2026-11-14}

The WC shall expose PSU input/battery voltage, available battery-temperature samples, PWR1/PWR2 requested state and measured evidence, current faults and CCU-link freshness. It shall distinguish mains, battery and unknown power source where the existing hardware supports that distinction. A shutdown request shall report stopping, persistence pending, ready or unsafe/uncertain and identify manual intervention; battery percentage or charging state shall not be invented from a voltage sample alone.

- **Origin:** input_documents/wc.md §§2,5; proposed shutdown-state refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** WC-T-005 · WC-T-006 · WC-T-015 · SYS-F-004
- **Verify:** Planned acceptance: mains loss, stale PSU UART, missing temperature and storage failure each produce honest states; emergency stop precedes any storage wait.
- **Task:** GP-31
- **Evidence:** —
- **Deprecated by:** —

### WC-F-012 — Long-term records and gaps  [priority: M · status: planned] {NEW:2026-11-14}

The WC shall provide watering history, diagnostic/event history including WiFi-client connections, current errors and recorded PC/VC/WC sensor series in bounded ring storage retaining more than three months at the approved full-inventory sampling profile. It shall disclose oldest available data, missing intervals, invalid timestamps and storage degradation, and distinguish measured common-meter consumption, estimated plant allocation and uncertain water loss.

- **Origin:** input_documents/wc.md §3
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/wc.md:137-140 · WC-T-003 · CP-16
- **Verify:** Planned acceptance: populate every approved series for the retention interval at maximum inventory; verify wrap/gaps and typed watering/event queries. A scalar-slot count alone is not acceptance.
- **Task:** GP-11/GP-24
- **Evidence:** —
- **Deprecated by:** —
