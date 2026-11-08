# WC — Functional Requirements (WC-F-xxx)

User-visible watering behavior: zone definition and dosing, policy selection, schedules and preview, suspension/seasonal adjustment, optional weather adjustment, and maintenance/check-run workflows.

### WC-F-001 — Zone definition and dose calculation  [priority: M · status: planned] {NEW}

The WC shall define each zone by plant/group count, network type, owning outlet/VC, total or per-plant dose with explicit basis, allowed time window, maximum duration and enabled state, and shall compute the Pyramid target as plant count × commissioned per-plant dose using checked arithmetic and meter/pipe uncertainty. It shall validate physical split assumptions rather than infer plant count from VC count.

- **Origin:** GR-09
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-09 · F33
- **Verify:** GS-09
- **Task:** GP-07/GP-09
- **Evidence:** —
- **Deprecated by:** —

### WC-F-002 — Zone policy selection  [priority: M · status: planned] {NEW}

The WC shall assign each zone exactly one selected policy — OFF, scheduled-volume or moisture-campaign — and shall treat the schedule in moisture mode as an eligibility window, not a second unconditional volume trigger. Optional wet-skip in scheduled mode shall be explicit, and all decisions shall use that zone's own commissioned soil sensor rather than another active zone or air humidity.

- **Origin:** GR-10
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-10 · F07 · F31
- **Verify:** GS-10/GS-11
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
