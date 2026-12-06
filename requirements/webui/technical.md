# UI — Technical Requirements (UI-T-xxx)

Scope: technical contracts behind the local web UI (query/export cursors, local access security, static asset serving, HTTP origin/media boundary, browser acceptance).

Planned screen, data and acceptance contracts are detailed in
[screen-specification.md](screen-specification.md). Existing v1 routes and host
simulator projections are context, not proof of target firmware capabilities.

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

Browser acceptance shall exercise all nine sections plus desktop, mobile and keyboard use, conflict/retry/reconnect, origin policy and slow-client behavior against the real service.

- **Origin:** GP-35
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-35 · F26
- **Verify:** GS-38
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
limits. STOP dispatch shall remain independent of form validation and storage.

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
Numeric timing candidates in the screen specification remain tentative pending
controller timing and hardware qualification.

The one-shot product snapshot client shall validate full owner projections, expire transport freshness after six monotonic seconds, invalidate malformed/failed refreshes, and resnapshot on reconnect or browser restoration without submitting commands. Incomplete owner eligibility is unknown, never implicit healthy status. Telemetry receipt freshness and source quality shall remain independent of snapshot freshness. ABORT/transport loss/route disposal shall invalidate pending run readbacks before they can restore ordinary transition controls. These browser budgets do not qualify target sensor age or STOP latency.

- **Origin:** new · webui2.md §2 · GR-38
- **Added:** 2026-11-14 · **Changed:** 2026-12-01
- **Trace:** UI-F-002 · UI-T-001 · SYS-T-013
- **Verify:** UI-AC-10 · UI-AC-12 (complete native-browser acceptance planned); test_browser_live_status · test_browser_service_controls · test_http (owner projection/freshness, delayed/invalidated readback, explicit recovery, sticky transport failures; docs/implementing.md)
- **Task:** GP-26/GP-28/GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-T-009 — Firmware and export transfer bounds  [priority: M · status: planned] {NEW}

Firmware upload shall negotiate actual accepted chunk/body bounds, target capacity,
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
