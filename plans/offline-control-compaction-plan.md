# Offline Control Compaction and Publication

Status: implemented and verified for host offline publication. No clean restart
authority, completion of the broader GP-11 task, or installed-hardware qualification
is inferred. Hardware remains unchanged.

Bounded design review preceded implementation. Final safety review found a late
published-journal close-error reporting defect; the correction explicitly checks
both descriptors without double-close and reports uncertainty without rollback.

## Goal and Boundary

Add explicit `sim_wc_server --compact-control` maintenance over existing persistent
control files. The process must not start a simulator, serve HTTP, provision media,
append runtime recovery evidence or adopt ownership. It validates the current
profile/configuration and existing journal, publishes a verified compacted sibling
atomically, then exits. Ordinary startup later performs conservative recovery.

No opaque key/outcome expires. Preserve operation IDs/high-water, guards/revocation,
unresolved hazards, inventory/reservations and every budget event. Prune only
superseded approved complete policy snapshots. Mandatory history can still fill
the media; compaction is not permission to forget a retry or clear a fault.

## Implementation Steps

1. Factor only small host helpers shared with `ControlOwner::open`: strict profile
   parse/qualification, explicit binding validation, existing-media inspection,
   inode locking and budget-profile construction. Do not duplicate normal startup
   or construct a second live runtime/store authority.
2. Expose a pure normalized-entry projection over a supplied disarmed commissioning
   registry, preserving the existing checked conversion used by `CcuRuntime`.
   Add a configuration-aware, validation-only policy codec over bounded projected
   entries. Reuse the current decoder; reject `apply=true`, mode mismatch and
   invalid moisture restoration without mutating the workspace. Existing structural
   `policyRecord(apply=false)` alone is insufficient for this maintenance contract.
3. Add static host maintenance entry
   `ControlOwner::compactOffline(snapshot_path, profile_path, summary, error)` with
   outcomes NotPublished, Published and PublishedDurabilityUncertain. Caller holds
   compatibility snapshot/SD sidecar locks; maintenance holds `.control.lock` and
   all required actual media inode locks until return. Validate lock regular type,
   single link and no-follow as well as descriptor/path inode continuity.
4. Recover configuration with local service/staging and the shared pure validator.
   Check the optional clock without runtime checkpoint writes. Recover operations
   into independent caller-owned store/budget scratch with required identity,
   guard, budget and configuration-aware policy validation; compare the recovered
   profile exactly. Never call runtime `configureOperationStore`, budget rebase,
   inventory reconcile, clock sync or first-run enable during maintenance.
5. Reserve `.control-operations.compact.tmp` in canonical/inode namespace preflight
   against snapshots, both sidecar locks, all media, profile and `.control.lock`,
   including normal startup while the temp name is absent. Refuse any pre-existing
   temp object; do not delete files on a guess that they are stale.
6. Under the same ownership, exclusively create the sibling temp at the existing
   operations geometry and prove source/destination inode disjointness. Run the
   verified portable exporter with explicit offline/blank/disjoint/codec contracts.
   Sync, reopen and independently verify its inode, complete record stream/tail
   and cold semantics using the deletion plan; source remains unchanged.
7. Recheck source and temp descriptor/path identity immediately before `renameat`.
   Atomically publish over `control-operations.bin`, then sync the held directory
   descriptor. Never continue through an old runtime FD. A post-rename failure is
   publication uncertainty, not rollback; report it distinctly and exit.

## CLI and Safety Semantics

Require an existing persistent namespace and profile. Reject provisioning, enable,
ephemeral, fixture and other explicit execution-only options in maintenance mode.
Perform namespace validation before sidecar/temp creation. Dispatch maintenance
before simulator initialization or compatibility-snapshot loading. No shutdown,
clean marker, re-enable, refill or hydraulic assurance is implied by successful
compaction. A fresh normal startup must retain all prior suspension requirements.

Before rename, cleanup may remove only the proven inode created by this invocation.
Never erase/truncate source. After rename, never restore an old FD or perform a
reverse rename. Keep locks through required publication barriers; advisory locks
assume cooperating processes, not hostile filesystem writers.

## Acceptance and Fault Tests

- Actual CLI export/publication/fresh reopen, including no-gain export, evicted
  keys, explicit IDs, all ledger slots, uncertain/interrupted work and deleted-zone
  policies. No runtime append, rebase, guard, inventory or HTTP attachment occurs.
- Byte-identical config/clock/profile and prepublication source on rejection;
  configuration-mode mismatch, invalid moisture evidence, corrupt/torn tails,
  wrong budget/profile/identity and unknown policy codecs fail before publication.
- Every namespace/lock alias: absent reserved temp names, stale temp, symlink,
  hardlink, canonical aliases, inode contention, lock type/link count and geometry.
- Inject create/write/sync/reopen/read/verify/rename/directory-sync failures. Assert
  publication result separately from export summary; postrename errors do not
  manufacture rollback or success.
- Terminate child before rename, after rename/before directory sync and after
  successful publication. Reopen validates whichever authoritative generation
  survived, with no ID/key/hazard loss or automatic interrupted-dose replay.
- Run independent review, full Werror host suite, strict ASan/UBSan and fresh
  ELF-matched firmware gates after changes; update implementing log, stable-ID
  traceability and linked STATUS only from actual evidence.

Clean checkpoints/audited cold re-enable, unknown-water recovery, policy/profile
migration, wet maintenance and installed-hardware qualification remain separate
contracts. Do not label their parent requirements complete from this phase alone.

## Execution Evidence

- Added shared pure normalized-entry projection and configuration-aware immutable
  policy validation. Maintenance does not use normal runtime attachment, rebase,
  recovery-terminal classification, clock sync or first-run enable.
- Actual `--compact-control` runs before simulator/API initialization and legacy
  snapshot loading. It uses existing directory/media ownership, validates namespaces
  and typed state, verifies a reopened sibling and publishes atomically, then exits.
- Unit fault/crash coverage has 13 test groups, including five prepublication faults,
  all four postrename directory/journal-close uncertainty cases and three child
  SIGKILL boundaries. Each published-journal descriptor closes exactly once.
- Actual CLI integration covers refusal options, aliases/locks/stale temp, retained
  unknown operations and keys after cold reopen, no-gain export and no mutation of
  compatibility/configuration/clock/profile state. No RPC/runtime authority is enabled.
- Full Werror host 194/194, strict ASan+UBSan 190/190 (RTOS excluded), and clean
  ELF-matched firmware gates 4/4 pass. Fresh input identity:
  `418c915dda6ebe2a419f9e241f9a2bb6018ef950335eec20d587249e4b0e01e9`.
- Exact results and clause audit are recorded in `docs/implementing.md`. FLS-T-005
  is implemented within its host-simulation journal contract; SYS-T-005/SYS-T-009,
  clean checkpoints/audited re-enable and target qualification remain incomplete.

Next phase: `clean-control-checkpoint-plan.md`. Its design is not an implementation
or authorization to clear an interrupted, revoked or unknown-water run.
