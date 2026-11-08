# UI — Technical Requirements (UI-T-xxx)

Scope: technical contracts behind the local web UI (query/export cursors, local access security, static asset serving, HTTP origin/media boundary, browser acceptance).

### UI-T-001 — Query and export cursors  [priority: M · status: planned] {NEW}

Query and export cursors shall not drop or duplicate records at page boundaries, nor silently mix units or channels. They shall define snapshot/eviction behavior, ordering, range filtering and truncation/coverage indicators while keeping RAM and I/O time bounded.

- **Origin:** GR-35
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-35 · F18
- **Verify:** GS-34/GS-35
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
