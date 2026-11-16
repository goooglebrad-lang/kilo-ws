# Host Persistence Implementation Plan

Date: 2026-11-14. Status: adapter/refusal milestones verified; full batch incomplete.
Execute after the configuration-to-control portable slice has been verified.
Hardware and existing user changes remain unchanged.

## Selected Requirements

| Requirement | Concrete software gap | Closure boundary |
| --- | --- | --- |
| SYS-T-009 | Host handlers acknowledge RAM-backed changes before periodic snapshot publication; default persistent-state behavior is not explicit | Durable acceptance must be distinct from volatile/effective state; full product routing is required for complete closure |
| FLS-T-013 | file_media treats all fopen errors as missing and accepts oversized images; backend identity/geometry/namespace guarantees need verification | Host error/model fidelity can be tested without asserting physical memory behavior |
| FLS-T-014 | file_media ignores parent-directory sync failure; whole-image replacement can hide byte-journal tears | Required publication barriers and reopened-byte recovery must have independent fault tests |

## Existing Evidence and Constraints

Reuse `hal/host/file_media`, `paged_file_media`, `shared/data/layout_manifest`,
`media_region` and existing record/configuration/operation services. Do not invent a
second journal or equate host atomic rename with target power-loss behavior.
`start.sh` already supplies `--persist .run/wc_state.json`; `stop.sh` already has
TERM followed by bounded KILL escalation. Earlier claims that these script
features are absent are stale and must not drive duplicate work.

The current manifest byte-journal profile requires FRAM geometry; this does not
authorize adding FRAM to WC hardware. A host test fixture may use declared FRAM
semantics, but production WC NOR/SD routing needs its own feasible storage design.

## Sequence and Acceptance

1. Correct file-media load and publication boundaries. Return absent only for
   ENOENT, reject invalid backing/capacity and short/oversized/unreadable images
   without publishing partial data, and propagate required file/directory sync,
   close and rename failure. Preserve existing API consumers or explicitly adapt
   them; document post-rename uncertainty rather than promising rollback.
2. Add bounded deterministic fault tests for each publication stage and real
   filesystem reopen tests. Separately retain byte-level program/erase-tear tests,
   previous-valid-commit versus fenced-state results, and process-termination after
   acknowledged sync. No graceful-shutdown-only durability claim.
3. Integrate product acknowledgement with actual persistence, not a periodic
   timer. Define explicit persistent/default versus ephemeral launch behavior and
   isolate state by run/device. Preserve supported old snapshots with an explicit
   import/migration path, never silently format unknown or corrupt state.
4. Test product mutation acknowledgement followed by forced termination and fresh
   startup. Check effective revision, saved bindings and safe output initialization;
   no interrupted-dose replay. If actual control writers remain on legacy stores,
   retain planned status and record the exact incomplete routing instead of closing
   the requirement from an adapter-only improvement.

## Verification

Use isolated host build directories with `-DIRR_BUILD_TARGET=OFF`; extend
`test_file_media`, `test_paged_file_media`, `test_wc_persist`, configuration-store
and service tests as appropriate. Run focused tests, full CTest and applicable
sanitizers, plus cross-build resource gates when firmware composition changes.
Record commands and actual counts in `docs/implementing.md`; update requirement
Verify/remaining scope and linked STATUS without changing stable IDs. Do not mark
unavailable target durability, exact hardware geometry or measured isolation as
implemented using host simulation evidence.

## Execution Record and Remaining Work

The configuration portable milestone was verified before this adapter work.
Implemented ENOENT-only absent status, validated bindings, exact/nonpublishing image
loads, unique temporary publications and required file/directory barriers in
file_media/SD. Added deterministic adapter boundary tests. Host startup now refuses
invalid existing state without overwriting it. Legacy credentials stage/sync/read
back before publication and fence ambiguous retries; snapshot saving is read-only
with respect to credentials. These do not migrate the production durability owner.

Final merged host CTest: 186/186 passed; merged ASan+UBSan excluding RTOS: 182/182
passed. All four cross-linked resource gates passed; exact sizes/hash and commands
are in `docs/implementing.md`. No physical media durability is claimed.

Sequence steps 1-2 have verified adapter milestones, **not** complete FLS-T-013/014
closure. Steps 3-4 remain open: one production owner, effective/durable response
semantics, namespaced owner-attached media, safe legacy migration and real product
acknowledgement followed by kill/reopen verification. The five-second compatibility
snapshot is explicitly not a substitute. Keep all three statuses planned and full
Evidence fields empty until their full contracts are satisfied.
