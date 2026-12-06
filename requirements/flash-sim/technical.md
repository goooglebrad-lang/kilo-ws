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

### FLS-T-005 — Operation journal + ID allocation + recovery  [priority: M · status: implemented] {CHANGED:2026-11-15}

The operation journal shall record ADMIT, DISPATCH_INTENT and terminal states with never-reused operation IDs, request-key retention, a boot-run guard and bounded compaction, so interrupted runs recover as aborted or uncertain with outputs off instead of replaying the remaining dose.

Implementation evidence covers this flash-simulation/host journal contract and its
portable codecs. It assumes retained validated history and independently supplied
expected identity; it does not claim resistance to malicious whole-state rollback,
completion of every GP-11 task, target storage/peripheral integration, or physical
hydraulic qualification. Clean-close/re-enable remains a separate system contract.

- **Origin:** GP-11
- **Added:** 2026-11-07 · **Changed:** 2026-11-15
- **Trace:** GP-11 · F08
- **Verify:** GS-19; test_operation · test_operation_store · test_operation_compact · test_ccu_runtime · test_control_compaction_unit · test_control_compaction · test_host_owner_http
- **Task:** GP-11
- **Evidence:** test_operation_store · test_operation_compact · test_control_compaction_unit · test_control_compaction · test_host_owner_http; docs/implementing.md (2026-11-15 offline publication, fault/crash matrices and scoped clause audit; host 194/194, sanitizer 190/190, fresh ELF 4/4)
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

Until a merged typed-history authority exists, legacy scalar usage shall explicitly
identify hot-only source selection, honor canonical half-open UTC bounds, exclude
unknown-time samples from ranged totals, and disclose retained-source gaps,
evictions, unreadable/invalid and unknown-time counts without claiming complete
coverage. Owner recent-operation export shall pin authority/generation/high-water
and assemble the bounded snapshot before publishing a file; it shall not imply
full-journal coverage, shared-ledger reconciliation or UTC attribution.

The separate schema-1 JSON qualified scalar export shall accept only optional
canonical signed-int64 half-open UTC bounds and select SD else hot, never merge.
It shall scan full physical capacity across recovered holes, preserve invalid
scalar values with explicit validity, exclude/count unknown time even without
bounds, and declare `unit:null`. Its footer shall distinguish metadata-guarded
`scan_complete` from always-false complete-history coverage. Source changes shall
invalidate scan completion; unchanged counters do not prove byte-pinned media.
Transport-truncated JSON/footer or chunk termination shall not imply success.
The shipped legacy CSV/JSON export contract shall remain unchanged.

Separate schema-1 scalar pages shall use paired canonical uint32 cursor and
64-lowercase-hex snapshot selectors, strict source/channel/half-open int64 range
filters and a 1..32 page limit (default 16). A stateless logical-content SHA-256
shall cover selectors, ring metadata and every physical slot's read status and
decoded contents, including nonmatching samples and holes. Two O(capacity) scans
shall agree before output; changed pins shall fail with 409, unavailable selected
media with 503. Returned bounded entries shall not be reread during output.
Selected-source coverage shall remain incomplete, with null units, explicit
validity/unknown-time policy and no hot/SD merging, byte-media authentication,
full-history or low-latency target qualification claim.

- **Origin:** GP-28
- **Added:** 2026-11-07 · **Changed:** 2026-12-03
- **Trace:** GP-28 · F20 · F40
- **Verify:** GS-34/GS-35 (complete history qualification planned); test_wc_api (qualified scalar export and history-pages strict queries/exact filtered set/content-pin conflicts/holes and unknown evidence/wrapped maximum pages/already-pinned output) · test_browser_history (range/source/coverage and bounded owner snapshot export milestone)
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

### FLS-T-013 — Fixed-hardware file-media fidelity and namespace  [priority: M · status: planned] {NEW:2026-11-14}

Host media adapters shall reuse the portable C media/record APIs and model SPI NOR, SD, FRAM and MCU flash only where declared by the device capability/fixture. Each medium shall declare capacity, erase/program/block alignment, erased value, overwrite rules, operation timing/fault model and durability boundary. Images shall use isolated run/device namespaces and validated identity/geometry/layout; missing, inaccessible, truncated, oversized and incompatible files shall be distinct outcomes, not all treated as new erased media. No host file shall imply that additional storage hardware exists on a controller.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** 2026-11-14
- **Trace:** input_documents/system.md §8 items 5,9; input_documents/wc.md storage hardware; FLS-T-001; hal/host/file_media.c; flash-sim/design-context.md
- **Verify:** Planned acceptance FLS-A02: geometry/alignment/bit-transition limits per medium, absent versus permission-denied file, short/extra bytes, identity/layout mismatch and concurrent isolated runs; invalid image load leaves published state unchanged. Verified adapter milestone: test_file_media (17 cases), test_host_persist_startup; production namespaces and complete profile coverage pending (docs/implementing.md).
- **Task:** GP-10
- **Evidence:** —
- **Deprecated by:** —

### FLS-T-014 — Honest durability barriers and byte-level crash recovery  [priority: M · status: planned] {NEW:2026-11-14}

Host snapshot publication shall distinguish write, flush, file sync, rename, directory durability and readback outcomes; failure at a required barrier shall not be acknowledged as durable. Tests shall independently model target program/erase tears and host image-publication interruption, reopen from persisted bytes with fresh controller objects, and verify last valid commit or explicit safe recovery. Whole-image atomic replacement shall not mask a target torn-record test, and graceful shutdown alone shall not constitute power-loss evidence.

Queued-only cancellation tests shall validate actual retained identity/tail/run and
ledger continuity before append, including a same-authority/same-head replacement
image with changed accounting. Successful terminal commit shall release the shared
reservation once before FIFO removal; repeated or no-longer-waiting requests shall
not credit again or stop active work. Write/sync/readback failures shall report
ambiguous commit, fence further work and retain conservative accounting and the
active safety-stop path, without claiming physical isolation or target durability.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** 2026-12-02
- **Trace:** input_documents/system.md §8 item 9; FLS-T-002; FLS-T-004; hal/host/file_media.c fsync_parent_dir; docs/STORAGE.md; flash-sim/design-context.md
- **Verify:** Planned acceptance FLS-A03: fail every required publication barrier and each relevant record write/erase boundary, reopen using only durable bytes, assert no false durable success, no mixed generation and no replay of interrupted watering. Verified adapter milestone: test_file_media (both-adapter required-barrier matrix with reopened bytes). Queued-cancel continuity/failure coverage: test_ccu_runtime · test_operation_api · test_live_queue_http; full Werror218/218 and ASan/UBSan214/214 (RTOS excluded) pass. Complete integrated acknowledgement recovery and target-media qualification remain pending.
- **Task:** GP-10 / GP-11
- **Evidence:** —
- **Deprecated by:** —

### FLS-T-015 — Storage campaign capacity, migration and safety qualification  [priority: M · status: planned] {NEW:2026-11-14}

Storage acceptance shall cover full/removed/read-only media, corrupt metadata/payload, layout/schema incompatibility, counter rollover, repeated recovery/compaction, history gaps and concurrent stale revisions under bounded I/O. Migration/provisioning shall be explicit and never silently format an unknown image. Oracles shall distinguish missing history from zero measurements and shall prove affected operations remain disarmed or terminal/uncertain after interrupted persistence. Host filesystem guarantees shall be reported separately from physical medium guarantees.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §§5,8; FLS-T-003..007; FLS-T-009..010; SIM-T-013; flash-sim/design-context.md
- **Verify:** Planned acceptance FLS-A04: isolated CI matrix covering every listed condition with reopened-media and output assertions, bounded wall/virtual deadlines and retained failing images; unsupported hardware durability shall remain an explicit qualification gap.
- **Task:** GP-10 / GP-36
- **Evidence:** —
- **Deprecated by:** —
