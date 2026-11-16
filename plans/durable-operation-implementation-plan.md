# Durable Operation Implementation Plan

Date: 2026-11-14. Status: keyed-store/owner/policy milestones and independent-review
fixes verified; final merged gates passed. Full contracts remain incomplete.
Launched shared-owner configuration/persistence was verified
before beginning this batch.

## Selected Requirements

| Requirement | Required outcome |
| --- | --- |
| SYS-T-003 | Stable operation identity and durable client retry/idempotency semantics, with accepted/executing/terminal outcomes distinguished |
| SYS-T-005 | Occurrence claims, reservations and recovery state committed before irreversible dispatch; no interrupted-dose replay |
| FLS-T-005 | Journal lifecycle, retained request keys, non-reused IDs, safe restart guards and bounded journal maintenance |

These are one transaction boundary, not three disconnected primitive additions.
At batch selection, `operation_store` explicitly excluded client idempotency,
effective budget reservation/settlement, clean checkpoints/re-enable and compaction.
Key retention is now implemented; full budget settlement, clean re-enable and
compaction remain open. A caller-filled `reserved_ul` is not a reservation ledger.
Existing tests remain partial evidence, not substitutes for missing integration.

## Implementation Sequence

1. Inventory actual journal/request formats, owner dispatch gates, occurrence and
   moisture state. Define a versioned bounded admission record containing stable
   client key or occurrence identity, owner/session/configuration revision,
   destination, requested amount, effective cap reservation and state. Distinguish
   manual client keys from scheduler occurrence keys and moisture campaign doses.
   Never synthesize a fresh key on behalf of a retrying client.
2. Validate and atomically reserve against authoritative limits before admission.
   Commit claim/reservation and admission before any valve/pump action. Failed or
   ambiguous commit leaves dispatch inhibited; storage cannot block emergency stop.
   Retained duplicate keys return the original result without a second dispatch or
   charge. Define explicit mismatch, stale key, full capacity and exhaustion errors.
3. Persist dispatch intent and terminal reconciliation using the existing single
   owner. Keep pre-dispatch cancellation separate from post-dispatch uncertainty;
   observed volume, uncertain amount and reservations must reconcile without
   inventing exact destination delivery. Recovered interrupted work is never
   replayed or resumed. Preserve actual soak and campaign restrictions, including
   invalid-clock/unknown-downtime behavior, without changing user policy choices.
4. Implement a durable clean checkpoint and explicit re-enable protocol. A safe
   idle restart may restore eligibility for future commissioned work; an open,
   uncertain, revoked or ABORT_ALL run stays inhibited until its documented recovery
   procedure completes. Closing a process is not by itself a clean checkpoint.
5. Add bounded maintenance/compaction that preserves high-water identity, unresolved
   hazards, retained keys, claims and necessary budget/soak evidence. Define key
   retention and exhaustion explicitly; eviction cannot make a known retry a new
   operation. Reject unsupported existing formats or migrate with validated,
   recoverable publication; never silently format unknown/lost journals.
6. Route the actual launched HTTP and scheduled/moisture paths through these
   semantics. Keep legacy raw bypasses refused; adapt clients where request fields
   change. Do not add another API-local ledger or shadow control owner.

## Verification

- Repeated identical START before/after acknowledgement and restart returns the
  retained outcome; mismatch and exhausted retention cannot silently water again.
- Kill/reopen using durable bytes only at claim, reservation, admission,
  dispatch-intent, physical dispatch, terminal, clean-checkpoint and compaction
  boundaries. Observe independent actuator commands and ledger effects, not just
  journal flags. No full target-hardware qualification is inferred from host tests.
- Preserve independent zone occurrence identity, rolling caps and soak through
  backward/forward time changes, unknown downtime, midnight and configuration edits.
- Exercise full media, ambiguous required barriers, sequence wrap/exhaustion,
  retained-key capacity and competing manual/schedule/moisture requests.
- Test fresh/clean-idle restart separately from interrupted, uncertain and globally
  aborted restart. Assert outputs initially off and future-work eligibility only
  under the intended commissioned authority.
- Extend existing operation-store, configuration/owner, policy and launched HTTP
  tests; run full host, ASan/UBSan and fresh firmware resource gates. Add actual
  command/results to implementing log and preserve linked requirement dashboard.

## Scope Boundaries

Required engineering limits come from explicit qualified inputs; physical response,
VC mechanical closure and common-meter accuracy remain separate qualification
gates. Do not select missed-occurrence, failed-soil fallback or battery preferences
implicitly. A passing primitive or a test-only snapshot is not full implementation;
mark these requirements implemented only when their complete integrated contracts
and applicable acceptance procedures are satisfied.

## Execution Record

- Added retained nonzero 128-bit request keys with V4 admissions and compatible
  replay of supported older records. Durable lookup spans beyond the eight-entry
  RAM cache and returns original outcomes/conflicts without fresh append or ID use.
- Added runtime `startClientOperation` and actual launched HTTP operations, with
  mandatory client key/stable zone/revision, lossless readback and scoped STOP.
  Matching cold retries retain the uncertain terminal operation; fresh requests
  remain inhibited after an interrupted authority run.
- Added strict 80-byte V1 policy records through journal kind9 and the same
  operation-store writer. Moisture debits and occurrence claims precede ADMIT;
  replay conservatively rebases unknown-downtime restrictions.
- Final merged Werror host 191/191 and strict ASan+UBSan 187/187 (RTOS excluded)
  passed after review corrections. Clean firmware rebuild and ELF-remeasured
  resource gate summary passed 4/4 under input identity
  `34eecf969ea8cd224280c353e1af1a81bf8da303dfb384e6ba851c93bb583b46`.
  Commands, actual image sizes and qualification limits are in implementing log.
- Actual launched HTTP tests pass commit/CAS/retry -> SIGKILL -> original terminal
  uncertain retry, fresh-key inhibition and scoped active STOP -> terminal/model
  pump off. New two-zone global-revision, queued/active moisture cancellation and
  configuration-restriction recovery regressions pass. Full retained ID lookup
  covers terminal cache eviction without policy reapplication or budget refunds.
- Independent follow-up review confirmed all three reported defects fixed and
  found no further high/medium issue within that bounded correction scope. Managed
  moisture restriction edits after history intentionally remain BUSY until safe
  coordinated persistence is implemented; no RAM-only success is acknowledged.

The next phase below implements the normal-irrigation shared ledger and a bounded
offline compact-export primitive. Complete clean checkpoints/audited re-enable,
unknown-water reconciliation, coordinated profile/policy migration and safe host
adoption/publication of compacted media remain open. Keep SYS-T-003, SYS-T-005 and
FLS-T-005 planned until complete acceptance, not just primitive/host milestones.

## Next Phase: Atomic Shared Water Ledger

The RAM `irr_budget_t` is not yet an admission authority. Reuse it as a validated
projection under the operation store's single writer, rather than add a second
independent journal or reserve against an unpublished candidate operation ID.

1. Add strict budget configuration/inventory/rebase records using journal kind10.
   Explicit profile ID, tank capacity/protected reserve and each zone's rolling
   cap/minimum interval form a bounded committed configuration batch. Inventory is
   explicitly reconciled, never assumed full or refilled on every profile load.
2. Use ADMIT V5: retain V4 fields and append committed budget-profile ID plus
   accounting class (121 payload bytes, below the existing128-byte limit).
   Prepare the real ledger reservation using the store-selected ID, with no live
   mutation; publish the ledger and operation only after the same ADMIT is synced
   and read back. Failed writes cannot leave a durable orphan reservation/ID.
3. Compose a side-effect-free budget preflight before spending local policy state.
   Dispatch intent commits the ledger dispatch transition. Terminal commit atomically
   cancels/refunds only never-dispatched work, or settles measured common flow plus
   bounded uncertainty after qualified isolation. Requested/estimated volume is
   never a substitute for consumption evidence. Unknown evidence fences inventory
   and rolling consumption; tank reconciliation alone cannot erase that fence.
4. Rebuild all16 retained ledger slots from journal order, independently of the
   eight-result cache. Validate historical monotonic epochs and durably record a
   conservative rebase before new-boot classifications/settlements. Unknown downtime
   ages nothing. A failed/full rebase fences accounting and admission but must not
   suppress physical STOP/CLOSE recovery commands.
5. Require explicit budget configuration and initial inventory for the launched
   commissioned profile. Provision inventory only during explicit all-absent
   provisioning, never normal startup. Existing unbudgeted journals stay readable
   diagnostically but cannot be silently treated as budget-authoritative. Maintain
   explicit compatibility tests and fail closed on unsupported authority migration.
6. Verify competing manual/schedule/moisture requests, duplicate no-charge, unknown
   inventory, reserve/cap/interval/capacity exhaustion, pre/post-dispatch cancellation,
   excess/unknown settlement, ID allocation faults, all16 debits, repeated cold
   rebase, actual HTTP kill/reopen and no automatic refill. Then run independent
   review and complete host/sanitizer/fresh-resource gates.

Budget profile changes are frozen in this phase until coordinated migration exists.
Dry diagnostics do not fabricate water admissions; unsupported wet maintenance/test
paths remain explicitly refused. This phase does not silently authorize clean
checkpoint, unknown-water recovery or compaction. Those contracts must be designed
against the resulting ledger and retained-key invariants before implementation.

## Ledger and Export Execution

Normal-irrigation ledger admission now uses V5 ADMIT (121-byte payload), containing
the store-selected operation ID and actual reservation in one durable publication.
Typed kind10 profile/inventory/rebase batches require explicit fixed input; normal
restart never reapplies initial inventory. All16 ledger slots recover independently
of the eight-result cache. Pre-dispatch confirmed zero-water cancellation refunds
only the shared reservation, never the moisture bucket. Dispatched work settles
qualified common-meter evidence or conservatively fences unknown exposure.

Launched schema2 profiles declare budget geometry, protected reserve, initial
inventory, rolling limits and minimum interval. Optional `flow_observation` declares
meter qualification, quiet duration and maximum sample age; absence is unqualified.
Both durations and their sum are validated before provisioning media. Electrical
VC acknowledgement alone cannot prove hydraulic isolation. Explicit proof requires
distinct fresh post-stop/post-close common-counter samples spanning the configured
quiet window; replay, stale/future/pre-stop samples, pulses or wrap fail closed.
No production duration, inventory or calibration default is invented.

The host test suite exercises both unqualified/uncertain settlement and explicit
synthetic qualified settlement through the actual HTTP server. It compares measured
common volume with inventory/spendable/accounted debit and verifies duplicate retry
does not charge twice. The synthetic counter generator is not physical/hydraulic
model qualification; target observation bounds and meter accuracy remain gates.

`operation_compact` performs only an offline export into an explicitly blank,
disjoint caller region. It validates the whole source, removes only superseded
approved complete V1 policy snapshots, preserves all other payloads/order and
retained keys/IDs/guards/ledger facts, and verifies exact output plus cold semantics
before publishing a summary. It neither rewrites source nor adopts a new runtime
generation. Host fd/inode ownership and atomic publication remain a distinct next
implementation step. Mandatory retained history can still exhaust capacity safely.

Independent review found two additional preflight defects: opaque callback context
could alias scratch storage, and invalid combined observation timing could create
media before rejection. Both are fixed with boundary regressions. Follow-up review
confirmed the corrections and found no residual high/medium issue in that bounded
scope. Final merged Werror host192/192, strict sanitizer188/188 and fresh
ELF-remeasured firmware4/4 gates pass under input identity
`5637cd961d8941687f02cf428ec569fb8ed1c1f764c2106f98044478a13f1cc5`.
Exact commands, image sizes and qualification limits are in implementing log.

The actual host publication phase in `offline-control-compaction-plan.md` is now
implemented and verified without runtime startup side effects or authority changes.
It closes the host-simulation FLS-T-005 journal contract, not every broader GP-11
task. The next proposed phase is `clean-control-checkpoint-plan.md`; it does not
permit clearing interrupted, revoked or unknown-water authority.
