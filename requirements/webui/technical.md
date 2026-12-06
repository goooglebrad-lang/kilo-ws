# UI — Technical Requirements (UI-T-xxx)

Scope: technical contracts behind the local web UI (query/export cursors, local access security, static asset serving, HTTP origin/media boundary, browser acceptance).

Planned screen, data and acceptance contracts are detailed in
[screen-specification.md](screen-specification.md). Existing v1 routes and host
simulator projections are context, not proof of target firmware capabilities.
The approved Home01 plus six-destination shell supersedes the historical nine-tab
layout. Existing test references are historical component evidence, not qualification
of these planned interaction/data changes. Planned UI-AC-19 through UI-AC-24 extend
the existing acceptance scenarios without renumbering them.

### UI-T-001 — Query and export cursors  [priority: M · status: planned] {NEW}

Query and export cursors shall not drop or duplicate records at page boundaries, nor silently mix units or channels. They shall define snapshot/eviction behavior, ordering, range filtering and truncation/coverage indicators while keeping RAM and I/O time bounded.

Qualified scalar export shall remain a separate schema-1 JSON endpoint, not a
replacement for shipped legacy CSV/JSON. It shall disclose SD-else-hot/not-merged
selection, null unit, physical-slot scan coverage, invalid scalar flags and excluded
unknown-time counts. Only canonical signed-int64 optional half-open UTC bounds
are accepted. Metadata-guarded scan completion shall never claim complete history
or a byte-pinned snapshot; changed sources and truncated transport remain explicit
non-success evidence. Owner recent-operation export retains its distinct pinned,
bounded projection contract.

The separate `/api/v1/history/pages` schema-1 contract shall require paired
snapshot/cursor continuations, canonical selectors, selected-source physical-ring
ordering and explicit end/coverage metadata. Its SHA-256 logical pin shall include
all physical-slot read statuses/contents, metadata and source/channel/range filters;
pre-output verification shall reject changed pins without publishing mixed pages.
Unknown time shall be included only without bounds; invalid samples shall retain
flags. Page exhaustion shall not mean complete history. Two capacity scans per
page shall not be claimed as low-latency target or byte-media-authenticity evidence.

- **Origin:** GR-35
- **Added:** 2026-11-07 · **Changed:** 2026-12-03
- **Trace:** GR-35 · F18
- **Verify:** GS-34/GS-35 (complete history qualification planned); test_wc_api (qualified scalar export and six history-pages strict-query/set/pin/hole/wrap/pre-output cases); test_browser_history (bounded owner export)
- **Task:** GP-28
- **Evidence:** —
- **Deprecated by:** —


### UI-T-002 — Local access security and safe API  [priority: M · status: planned] {NEW}

Local access shall remain passwordless while enforcing same-origin/explicit development-origin policy, CSRF protection appropriate to that policy, strict bounded parsing and no mutation via GET. Simulator and fault endpoints shall be disabled in firmware; diagnostic edits shall require confirmation, audit and immutable hard limits, and unauthenticated control shall never be exposed to the Internet.

- **Origin:** GR-39
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-39 · F16
- **Verify:** GS-40
- **Task:** GP-26
- **Evidence:** —
- **Deprecated by:** —

### UI-T-003 — Static asset and gzip serving  [priority: M · status: implemented] {NEW}

The server shall serve static UI assets byte-exactly, including gzip siblings and a path-traversal guard, through a shared static-file module used by both product and simulator listeners.

- **Origin:** GP-05
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-05 · Task-1
- **Verify:** test_webui_serve
- **Task:** —
- **Evidence:** test_webui_serve
- **Deprecated by:** —

### UI-T-004 — HTTP origin/media boundary  [priority: M · status: implemented] {NEW}

Every HTTP response, including SSE, shall carry the required CORS headers, and OPTIONS preflight shall be answered 204 without routing. Mutations from foreign origins, mismatched Host or cross-site fetch metadata shall be rejected, and request/response media types enforced.

- **Origin:** S23
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S23 · GP-05
- **Verify:** test_cors · test_http
- **Task:** —
- **Evidence:** test_cors · test_http
- **Deprecated by:** —

### UI-T-005 — Browser and concurrency acceptance  [priority: M · status: planned] {NEW}

Browser acceptance shall exercise Home01, all six bottom destinations and retained
secondary workflows, the brand-only interactive header and global STOP on desktop,
mobile and keyboard, plus conflict/retry/reconnect, origin policy and slow clients
against the real service. UI-AC-19 through UI-AC-24 are planned, not new pass evidence.

- **Origin:** GP-35
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-35 · F26
- **Verify:** GS-38 · UI-AC-19 · UI-AC-20 · UI-AC-21 · UI-AC-22 · UI-AC-23 · UI-AC-24 (planned)
- **Task:** GP-35
- **Evidence:** —
- **Deprecated by:** —

### UI-T-006 — Capability and observation projection  [priority: M · status: planned] {NEW}

The UI data adapter shall carry device identity, role/hardware capability, boot/session
identity, source timestamp, receive age, quality, units and revision, and distinguish
command intent/acknowledgement from observed actuator, electrical and hydraulic
evidence. It shall reject out-of-order observations, invalidate prior-boot freshness,
and never derive closure or destination volume certainty from a command echo.
Unsupported features shall be unavailable with a reason; existing legacy v1 gaps
shall not be filled with invented state or a call to a simulator endpoint.

- **Origin:** new · webui2.md §§2,5 · docs/API.md
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** UI-F-002 · UI-F-019 · SYS-T-006 · SYS-T-012
- **Verify:** UI-AC-09 · UI-AC-10 · UI-AC-14 (planned)
- **Task:** GP-25/GP-26/GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-T-007 — Mutation identity and revision-safe forms  [priority: M · status: planned] {NEW}

Each planned service mutation shall use a bounded typed request, target and revision,
with idempotency for operation starts and explicit durability/effectiveness readback.
Network timeout shall preserve the request identity for status reconciliation, not
generate another start. Configuration conflict shall preserve the user's draft and
offer reviewed reapplication against fresh state, not blind overwrite. Client-side
validation shall improve feedback but never replace service authorization and hard
limits. The only web stop dispatch shall be global STOP/ABORT_ALL, independent of
form validation and storage; exact-operation backend/local STOP remains unchanged.
Line OFF is a revision-bound effective-enable mutation with reviewed scoped stop/
cancel impact, not an exact-operation stop affordance. Queued-only cancel retains
the fresh exact-row/authority unchecked-review, invalidation and read-only ambiguous
outcome reconciliation of UI-F-018; becoming active shall never convert it to STOP.

- **Origin:** new · docs/API.md · GR-06 · GR-31
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** SYS-T-003 · SYS-T-008 · WC-T-014 · UI-F-018 · UI-F-023
- **Verify:** UI-AC-05 · UI-AC-08 · UI-AC-15 (planned)
- **Task:** GP-09/GP-25/GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-T-008 — Freshness, reconnection and bounded rendering  [priority: M · status: planned] {NEW}

All assets, fonts, translations and safety help needed for the product interface
shall be served locally and verified with an empty browser cache and no Internet.
Live rendering shall use ordered bounded snapshots/events, explicit gap detection,
bounded reconnection backoff and complete snapshot resynchronization before ordinary
mutation controls recover. Per-source freshness limits and measured UI delivery
budgets shall be declared and verified on target; transport connected alone shall not
prove current process state. Telemetry, logs and charts shall use bounded paging and
decimation while retaining coverage/quality information. Browser suspension and
wall-clock changes shall not extend freshness or controller safety permissions.
Other target timing candidates require controller/hardware qualification; they shall
not replace the established six-monotonic-second transport expiry with a tentative
three-second value. Source age, transport receipt age and physical stop latency are
separate quantities.

The one-shot product snapshot client shall validate full owner projections, expire transport freshness after six monotonic seconds, invalidate malformed/failed refreshes, and resnapshot on reconnect or browser restoration without submitting commands. Incomplete owner eligibility is unknown, never implicit healthy status. Telemetry receipt freshness and source quality shall remain independent of snapshot freshness. ABORT/transport loss/route disposal shall invalidate pending run readbacks before they can restore ordinary transition controls. These browser budgets do not qualify target sensor age or STOP latency.

- **Origin:** new · webui2.md §2 · GR-38
- **Added:** 2026-11-14 · **Changed:** 2026-12-01
- **Trace:** UI-F-002 · UI-T-001 · SYS-T-013
- **Verify:** UI-AC-10 · UI-AC-12 (complete native-browser acceptance planned); test_browser_live_status · test_browser_service_controls · test_http (owner projection/freshness, delayed/invalidated readback, explicit recovery, sticky transport failures; docs/implementing.md)
- **Task:** GP-26/GP-28/GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-T-009 — Firmware and export transfer bounds  [priority: M · status: planned] {NEW}

Debug07 firmware upload shall negotiate actual accepted chunk/body bounds, target capacity,
offset and acknowledged byte count, never assume browser-selected length is accepted,
and reconcile interrupted sessions before a second upload. Integrity success shall
not imply authenticity, compatibility or a running version. Backup and history export
shall use bounded streaming/pages, safe attachment names, schema/unit/coverage metadata
and untrusted-content handling; imports shall validate completely before atomic
publication and shall not execute embedded HTML or script.

- **Origin:** new · webui2.md §§4.7,4.9 · docs/API.md
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** SYS-T-012 · SYS-F-005 · UI-T-001 · UI-F-022 · UI-F-023
- **Verify:** UI-AC-12 · UI-AC-14 · UI-AC-16 (planned)
- **Task:** GP-28/GP-32/GP-39
- **Evidence:** —
- **Deprecated by:** —

### UI-T-010 — Local presentation adapter and qualification  [priority: M · status: planned] {NEW}

Web and local display projections shall use the same authoritative operation, readiness,
fault and configuration semantics without making the display task an actuator owner.
Key debouncing/repeat shall be bounded and deterministic; safety shortcuts shall be
available without navigating a modal, and a failed display/keyboard/LED shall be
diagnosed independently. Framebuffer/font/QR memory, text clipping, orientation,
I2C/button latency and indicator timing shall be qualified on existing hardware before
declaring local UI support. Debug LEDs shall not become required user safety channels.

- **Origin:** new · wc.md §§2,4,5
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** UI-F-024 · WC-T-016 · SYS-T-007 · SYS-T-013
- **Verify:** UI-AC-17 · UI-AC-18 (planned)
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### UI-T-011 — Typed topology, effective enable and manual admission  [priority: M · status: planned] {NEW}

The adapter shall expose typed PC, line, VC, grouped-outlet and stable-zone identities,
physical parent/binding, configuration revision and execution capabilities. Each actual
PC shall expose four line slots; unknown/unsupported slots shall not become fabricated
devices. Multi-PC inventory shall be separate from qualified multi-PC execution.
Configured enable, ancestor override, effective enable and inhibit reason shall be
separate fields; effective OFF shall preserve descendant configured flags. Line OFF
requests shall bind scope and CAS revision and report scoped active stop/queued cancel
outcomes separately from setting persistence and observed physical evidence. Line ON
shall not dispatch, rearm, clear a latch or rewrite child settings.

A typed independent manual policy shall carry exact amount, unit/basis (including
per-plant versus total), applicable plant count, maximum runtime, hard-limit/budget
constraints, target and effective revision. Missing/invalid policy or required gates
shall disable IRG Start with a reason; no automatic-mode inference or amount editor
shall fill it. One IRG intent shall map to one bounded dose and stable idempotency
identity. Timeout/reconnect shall reconcile that identity without duplicate dispatch.
Draft validation, accepted/persisted/effective values and execution eligibility shall
remain distinct. Stale or changed bindings/revisions shall invalidate admission.

- **Origin:** approved hierarchical control and independent manual dose
- **Added:** 2026-12-06 · **Changed:** —
- **Trace:** UI-F-015 · UI-F-018 · UI-F-027 · UI-T-006 · UI-T-007
- **Verify:** UI-AC-20 (planned)
- **Task:** GP-09/GP-25/GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-T-012 — Metric identity, quality and independent classifications  [priority: M · status: planned] {NEW}

Every metric shall identify its stable source/device/zone, metric kind, unit, value
representation, quality/validity, source observation time/time basis, receive age,
boot/session or counter epoch and applicable calibration/configuration revision.
Counter deltas/rates shall not cross reset epochs. Percentages, levels, reserve and
usage summaries shall identify denominator value/unit/source/revision and measured
versus configured/estimated basis; missing or incompatible denominators shall yield
unknown, not zero or a plausible inferred percentage. Common-meter volume shall not
be relabeled exact destination delivery. Unknown, unsupported, invalid, stale and
estimated values shall remain distinguishable in display and export.

Health, readiness, activity, link state and operation/check result shall be separate
typed enums with explicit unknown/unsupported states and domain-specific mappings.
For example a running activity is not a health result, ONLINE is not readiness, and
historical PASS is not current eligibility. Aggregation shall use the declared
worst-first severity rule within its own domain and preserve missing/stale evidence;
browser transport failure shall not fabricate a device WiFi/RS-485 fault. Source
quality and six-second snapshot transport freshness shall be classified independently.

- **Origin:** approved Status and telemetry evidence contracts
- **Added:** 2026-12-06 · **Changed:** —
- **Trace:** UI-F-005 · UI-F-008 · UI-F-021 · UI-T-006 · UI-T-008
- **Verify:** UI-AC-21 · UI-AC-23 (planned)
- **Task:** GP-26/GP-28/GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-T-013 — Typed multi-series telemetry and equivalent historical table  [priority: M · status: planned] {NEW}

History06 telemetry queries shall bind stable source identities, metric dimensions,
units, time basis/range, aggregation, bucket boundaries/resolution, source selection,
revision/pin and actual coverage. Unlike dimensions shall not share an unlabeled
scale or be silently summed. Each bucket/series shall retain sample count, quality,
gaps, unknown-time exclusions and retained/truncated coverage; no interpolation shall
invent observations or hide gaps. Bounded decimation shall disclose its aggregation.

The current-values table shall show latest observations with identity, units, source
age and quality; it is not an accessible equivalent of historical graph buckets.
A separate historical table shall use exactly the graph query/pin, series, buckets,
precision, nulls/gaps and coverage. Visible-telemetry downloads shall identify whether
they contain current samples, raw history or aggregates and preserve selected series,
dimensions, range, units, source, quality and coverage. Selection changes, disposal,
stale requests or changed pins shall not publish mixed-generation data. These files
shall not be represented as owner-operation exports or complete/lifetime history.

- **Origin:** approved History telemetry and accessibility contracts
- **Added:** 2026-12-06 · **Changed:** —
- **Trace:** UI-F-021 · UI-F-025 · UI-T-001 · UI-T-012
- **Verify:** UI-AC-23 (planned)
- **Task:** GP-28/GP-29/GP-35
- **Evidence:** —
- **Deprecated by:** —

### UI-T-014 — Canonical Logs and atomic Operations handoff/export  [priority: M · status: planned] {NEW}

Logs05 shall retain canonical irrigation operations, usage and events with stable
record/operation identity, source/authority and cursor provenance. Deduplication
across event/operation projections and page boundaries shall use canonical identity,
not timestamps or matching text; a lifecycle update shall not count as another dose.
Exact requested, measured common-meter, estimated and unknown quantities shall remain
separate. Subtotals shall declare filters, units, authority/snapshot, denominator
source, included record count, time basis and retained coverage/completeness. Unknown
volume is not zero; filtered/page-only sums are not complete usage, destination,
owner-ledger or lifetime totals. Legacy scalar usage keeps UI-F-011's range/gap rules.

Logs shall hand off a typed operation ID/filter context to History06's distinct
Operations view. That view shall support applicable target/source, time, lifecycle/
result filters, cursor paging and retained-ID lookup without changing control intent;
unsupported filters shall be explicit rather than silently ignored. Query, visible
rows, detail and export shall disclose their exact filter and authority/coverage
scope. Telemetry selection shall not silently substitute for operation filters.

Owner Operations CSV/JSON shall validate all pages under one exact authority,
generation and high-water before publishing any file; failure/conflict/navigation
shall discard partial output. Canonical wide IDs/amounts, recorded rejection 0..12,
effective uint32 revision strings, isolation quality 0..3, null measurements and
monotonic timestamp basis shall retain existing strict validation. Retained-ID lookup
shall use unchanged typed pre/post authority, including verified absence; unknown/
failed storage shall not imply absence. Existing legacy, qualified scalar and pinned
history-page schemas remain distinct (UI-T-001); visible telemetry downloads do not
replace, weaken or claim the atomic owner export contract.

- **Origin:** approved Logs/History Operations relocation
- **Added:** 2026-12-06 · **Changed:** —
- **Trace:** UI-F-011 · UI-F-021 · UI-T-001 · UI-T-007 · UI-T-013
- **Verify:** UI-AC-22 · UI-AC-23 (planned)
- **Task:** GP-27/GP-28/GP-29
- **Evidence:** —
- **Deprecated by:** —
