# Clean Control Checkpoints and Qualified Restart

Status: completed portable and explicitly qualified host-model step, 2026-11-15.
Verified Werror host 197/197, ASan+UBSan 193/193 (RTOS excluded), and clean Arm
ELF resource gates 4/4. Evidence is in `../docs/implementing.md`.
This does not close SYS-T-005/SYS-T-009 or broader GP-11 target/physical gates.
Offline publication never clears recovery or enables authority. Hardware stays fixed.

## Durable State Machine

```text
BOOTSTRAP -- qualified explicit first OPEN --> OPEN(token)
OPEN(token) -- qualified clean CLOSE -------> CLOSED(token)
OPEN(token) -- crash/revoke/ambiguity ------> FENCED
CLOSED(token) -- fresh checks + next OPEN --> OPEN(token + 1)
```

Recovery never restores live ownership. An unmatched OPEN, ABORT_ALL, unknown water
or unresolved hazard cannot become a clean checkpoint. CLOSED is eligibility for
fresh validation, not continuing permission or proof of physical isolation forever.

## Record and Compatibility Contract

- Retain legacy v1 guards with their original sequence-bound token validation.
- Add v2 OPEN with an independent monotonic token high-water, previous closed
  token, explicit enable intent, monotonic time and bound configuration revision.
  First v2 token is1; subsequent token is exactly retained high-water plus1.
- Add typed CLEAN_CLOSE kind11 with version/flags/basis, closing token, operation
  high-water, configuration revision, budget profile, close time, qualification
  generation, canonical configuration/commissioning digest, final policy digest
  and entry count. Proposed payload120 bytes fits the existing128-byte limit.
- Use a portable canonical digest; inspect existing hash primitives first. Hash
  explicit ordered fields, not raw structs, paths, JSON formatting or journal
  frame sequences. Include safety-relevant qualification and physical bindings.
- Add a typed monotonic run-revocation record (next free kind12) for STOP_ALL,
  including the CLOSED state. Frozen configuration does not disable emergency
  revocation. A committed revocation makes the prior CLOSE ineligible without
  opening another run, rebasing budgets or clearing hazards. Preserve it through
  replay/compaction. Failed writes still issue safety commands and fence RAM, but
  must not acknowledge durable suspension; never promise persistence through a
  failed storage barrier.
- Preserve every OPEN/CLOSE, ADMIT/key, dispatch, terminal and budget event during
  compaction. V1 guard sequence invariants remain; v2 tokens are independent of
  reframed sequences. Compare closed/open/token/intent/digests in cold equivalence.
- Historical CLOSE validation must not depend on policy records legitimately
  superseded by later snapshots. Validate the latest eligible CLOSED policy digest
  against its retained final projection; never synthesize a smaller history digest.

## Clean-Close Transaction

1. Freeze new admissions and configuration edits. Continue safety handling. For
   this bounded phase, reject busy requests rather than canceling work implicitly.
2. Require owned/nonrevoked run; no active/queued operation, ledger reservation,
   pending moisture/terminal state, recovery command/latch, inhibited hydraulic
   scope, unknown inventory or uncertain accounting; verify the exact profile.
3. Require scope-aware valid quiescence: qualified stop-flow evidence, or qualified
   bootstrap quiescence with proof of no dispatch since qualification. Idle phase,
   close ACK, profile flags and queue emptiness alone do not suffice. Invalidate
   certificates on dispatch, reset/session change, hazard or contradictory input.
4. Durably flush every configured policy's current state, including final pending
   reconciliation. Verify terminals/ledger/configuration are current, then recheck
   all frozen predicates and canonical bindings.
5. Commit CLOSE through the existing write/sync/readback barrier. Only after success
   relinquish ownership, disarm and remain frozen. Any ambiguous write stays fenced;
   do not unfreeze on the assumption that failure means no bytes reached storage.
6. Persist `desired_enable_on_restart` explicitly. STOP_ALL is not clean shutdown,
   and clean-close code must never clear its revocation to make this path succeed.

## Qualified Next OPEN

On valid CLOSED recovery, do not append ordinary REBASE/classification records
behind CLOSE. Restore diagnostics read-only and stage conservative ledger/policy
rebasing. Fresh identity/bus/clock/profile/configuration, qualification and target
session evidence are mandatory. Missing evidence yields a precise inhibit reason.

Commit v2 OPEN with conservative new-time basis atomically before publishing live
ownership or arming. Recheck and arm through the same owner; failure after OPEN
revokes/fences it, never falls back to its preceding CLOSE. Desired-enable false
never auto-enables. An explicit operator next-enable needs the same fresh checks.
Current operation correlation alone is not fresh target-session proof. Keep actual
automatic re-enable default-fenced where the producer lacks that evidence; test the
host protocol with explicitly qualified synthetic adapters without claiming target
wire or physical qualification.

After CLOSE, freeze normal configuration edits. A changed revision/profile/digest
on restart invalidates automatic eligibility without losing or restoring records.
Policy/profile migration and general fault/unknown-water recommissioning remain
separate; no format, inventory reset, new identity or unsafe marker is a repair.

## Verification

- Legacy unclean replay stays suspended; v1-first/v2-next compatibility and at least
  three clean cycles work under qualified fixtures. Compact before/after later v2
  guards without key/ID/debit/hazard loss or token reuse.
- Reject OPEN while OPEN, double/wrong CLOSE, skipped/backward/overflow token,
  revoked or uncertain state, pending work, stale/wrong-scope quiescence and missing
  fresh sessions. Desired intent false stays disarmed; true still requires checks.
- Inject partial write/sync/readback/crash at every final-policy, CLOSE and next
  OPEN barrier. Never resume remaining dose. A complete acknowledged CLOSE may
  restore only future eligibility; an unmatched OPEN never restores authority.
- Check configuration/profile changes, expiry/exhaustion/full storage and repeated
  unknown-downtime rebases. Retain IDs and reject capacity instead of wrapping.
- Add actual product/host acceptance after portable tests, independent review,
  Werror host, strict ASan/UBSan and fresh ELF resource gates. Update stable-ID
  evidence only for the exact verified contracts.

Independent run tokens are conditional on retained validated history, not immunity
to malicious replacement of the whole filesystem. Stronger rollback protection
needs an independent trusted anchor and is not silently claimed here.

## Executed Host Acceptance

`test_clean_control_http` verifies real host delivery, busy/idle CLOSE, three cold
process restarts with fresh explicitly qualified model sessions, v2 OPEN,
compaction between cycles, retained IDs/keys/ledger, desired-disabled restart,
explicit next-enable, durable CLOSED revocation and unqualified-profile refusal.
The compactor supplies canonical checkpoint binding validation for both images.
CLOSED cold ledger readiness remains false until OPEN commits its staged rebase;
inventory/charge/key preservation is checked separately from live readiness.
Revoked cold clean-open reports storage failure before a live store is attached.
Final firmware input hash:
`782c009159c30c390557083eb4f5d55b1d55f3e36979ae08618d3d4bb649ae08`.
The requested bounded step is complete; no subsequent batch was started.

Follow-up verification, 2026-11-16: the checkpoint acceptance passes again with the
subsequently authorized host/UI and node-safety batches integrated. Final Werror
199/199, ASan+UBSan195/195 (RTOS excluded), refreshed Arm ELF gates4/4. Current
source hash and remaining gates are recorded in `../docs/implementing.md`; the
original 2026-11-15 evidence above remains historical, not the current image hash.
