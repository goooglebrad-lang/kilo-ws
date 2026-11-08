# FLS — Technical Requirements (FLS-T-xxx)

Durable flash/media storage: media models, records, configuration, journal, history and query services.

### FLS-T-001 — Media kinds + fault injection  [priority: M · status: implemented] {NEW}

Storage media models (NOR, FRAM, SD, MCU flash) shall enforce erase/program physics, bounds, alignment and backend sync, and shall support fault injection including whole-operation failure, torn write after N bytes and one-shot sync faults.

- **Origin:** S07
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S07
- **Verify:** S07 tear-matrix tests 0/4/8/12/16/18
- **Task:** —
- **Evidence:** S07 tear-matrix tests 0/4/8/12/16/18
- **Deprecated by:** —

### FLS-T-002 — record/config_store/revision/append_log  [priority: M · status: implemented] {NEW}

Records shall carry magic, version, length and CRC-24; two-slot config_store shall recover the highest valid counter; revision staging shall commit and read back with a persisted unarmed fallback; append_log shall discard torn tails, and all state shall survive reopen from medium.

- **Origin:** S07
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S07
- **Verify:** S07 reopen-from-medium test
- **Task:** —
- **Evidence:** S07 reopen-from-medium test
- **Deprecated by:** —

### FLS-T-003 — Stable effective config + safe apply  [priority: M · status: planned] {NEW}

Configuration shall be versioned with stable IDs, explicit effective fields and CAS revisions, applied as a staged readback/manifest transaction that disarms the affected scope, with every writer routed through CAS and invalid or stale writes rejected.

- **Origin:** GP-09
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-09 · F21
- **Verify:** GS-32
- **Task:** GP-09
- **Evidence:** —
- **Deprecated by:** —

### FLS-T-004 — Durable media ports + paged storage  [priority: M · status: planned] {NEW}

Storage shall use bounded read/program/erase/sync media ports with atomic host file replacement, paged append storage and redundant layout manifests under a documented state directory, so that short or interrupted writes cannot corrupt live state.

- **Origin:** GP-10
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-10 · F19
- **Verify:** GS-33
- **Task:** GP-10
- **Evidence:** —
- **Deprecated by:** —

### FLS-T-005 — Operation journal + ID allocation + recovery  [priority: M · status: planned] {NEW}

The operation journal shall record ADMIT, DISPATCH_INTENT and terminal states with never-reused operation IDs, request-key retention, a boot-run guard and bounded compaction, so interrupted runs recover as aborted or uncertain with outputs off instead of replaying the remaining dose.

- **Origin:** GP-11
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-11 · F08
- **Verify:** GS-19
- **Task:** GP-11
- **Evidence:** —
- **Deprecated by:** —

### FLS-T-006 — Typed production history + retention budget  [priority: M · status: planned] {NEW}

History shall use typed, versioned records carrying device, sensor, zone and operation identity and unit/quality, with per-series retention budgets sized for at least 100 days of every configured series plus events, index, gaps and headroom, and gaps logged rather than fabricated.

- **Origin:** GP-27
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-27 · F39
- **Verify:** GS-35
- **Task:** GP-27
- **Evidence:** —
- **Deprecated by:** —

### FLS-T-007 — Query + usage + streaming export  [priority: M · status: planned] {NEW}

Query, usage and export shall use snapshot/generation/high-water cursors that neither drop nor duplicate records at page boundaries, merge hot and SD data with explicit gap and coverage reporting, keep units and channels unmixed, and bound streaming session RAM and I/O time.

- **Origin:** GP-28
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-28 · F20 · F40
- **Verify:** GS-34/GS-35
- **Task:** GP-28
- **Evidence:** —
- **Deprecated by:** —

### FLS-T-008 — history/query/persist  [priority: M · status: implemented] {NEW}

The history ring shall heal corrupt slots and expose wrap, eviction and gaps distinctly, query shall page by half-open range and cursor with exact-edge bucket aggregation, and persist shall snapshot serial, calibration, water and counter state with explicit identity-validity semantics.

- **Origin:** S15
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S15
- **Verify:** S15 wrap/SD-removal tests
- **Task:** —
- **Evidence:** S15 wrap/SD-removal tests
- **Deprecated by:** —

### FLS-T-009 — layout_manifest + media_region + config_service  [priority: M · status: implemented] {NEW}

A redundant versioned layout manifest shall validate geometry and commit via erase/sync/write/readback with CAS refresh, media regions shall pin verified media identity, generation and epoch, and config_service shall own 32-zone typed configuration with tombstones, CAS on every mutation and unarmed recovery.

- **Origin:** GP-09
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-09 · GP-10
- **Verify:** config-service suite · manifest suite · region suite
- **Task:** —
- **Evidence:** config-service suite (13 cases) · manifest suite (14 cases) · region suite (8 cases)
- **Deprecated by:** —

### FLS-T-010 — operation_store + clock_store + journal  [priority: M · status: implemented] {NEW}

The operation store shall carry an identity marker, provision-empty support, ADMIT/DISPATCH_INTENT/terminal records and a boot-run guard with recovery projection; clock_store shall persist a versioned checkpoint with ordered-history recovery and UTC invalidation; journal records shall use sync/readback barriers and corruption fences.

- **Origin:** GP-11
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-11 · GP-06
- **Verify:** operation-store suites · clock-store torn-position tests
- **Task:** —
- **Evidence:** operation-store suites (13/27/33/39/45 cases) · clock-store 91 torn positions
- **Deprecated by:** —

### FLS-T-011 — SD long-term history + chunked export  [priority: M · status: implemented] {NEW}

A long-term SD history ring shall complement the hot store, and history export shall stream in bounded chunks with range-correct, gap-aware output.

- **Origin:** S39
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** Task-23 · S39
- **Verify:** test_sd_history
- **Task:** —
- **Evidence:** test_sd_history
- **Deprecated by:** —

### FLS-T-012 — Per-zone config persistence  [priority: M · status: implemented] {NEW}

Per-zone configuration shall persist in a two-slot region of stable records, with restoration from the committed slot so zone settings survive reboot.

- **Origin:** S39
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** Task-12 · S39
- **Verify:** zone-persist tests
- **Task:** —
- **Evidence:** zone-persist tests
- **Deprecated by:** —
