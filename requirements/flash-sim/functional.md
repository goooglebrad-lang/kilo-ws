# FLS — Functional Requirements (FLS-F-xxx)

Scope: tester-visible media setup, persistence and recovery experiments; product storage services remain specified in `technical.md`.

### FLS-F-001 — Inspectable persistent test media and recovery  [priority: M · status: planned] {NEW:2026-11-14}

The tester shall select isolated per-device file-backed media, inspect identity/kind/geometry/layout and sync/error state, snapshot or clone a test image, and explicitly choose retained-media reboot versus destructive fresh provisioning. Invalid/incompatible images shall produce actionable errors without silently erasing live state. Recovery results shall distinguish committed, discarded, corrupt, incomplete and uncertain data; exported artifacts shall exclude credentials and identify compatibility limitations.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §8 items 5,9; SIM-F-013; sim/test-ui.md Storage Window; flash-sim/design-context.md
- **Verify:** Planned acceptance FLS-A01: save/reopen/snapshot/clone, reboot retaining bytes, explicit erase, import truncated/incompatible image and inspect a failed commit; verify distinct results and no implicit re-arm or secret export.
- **Task:** GP-10
- **Evidence:** —
- **Deprecated by:** —
