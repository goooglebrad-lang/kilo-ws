# Configuration-to-Control Implementation Plan

Date: 2026-11-14. Status: implementation in progress. The original planning scope
is preserved below; execution evidence is recorded separately. Hardware remains
unchanged.

## Selected Requirements

| ID | Requirement | Reason for selection |
| --- | --- | --- |
| SYS-T-008 | Config versioning and validation | Establish one validated, revisioned configuration boundary before settings drive control |
| WC-F-001 | Zone definition and dose calculation | Make zone identity, plant count, dose basis, bindings and limits effective inputs |
| WC-F-002 | Zone policy selection | Apply exactly one automatic policy and the correct zone's soil sensor |

All three are planned in requirements/STATUS.md. They form one vertical slice:
validated configuration -> effective runtime entry -> correct bounded request.
This is more useful than adding disconnected controls while ownership is unfinished.

## Existing Building Blocks

- `shared/data/config_service.h/.c`: typed zone records, stable IDs, revision CAS, normalization, commissioning validation, prepare/disarm callback, durable append/recovery and explicit not-ready state after ambiguous writes.
- `controllers/wc/ccu/ccu_runtime.h/.cpp`: portable application owner, operation-store and clock-store attachment patterns; typed configuration is not yet its authoritative control input.
- `controllers/wc/ccu/watering_loop.h/.cpp`: entries, scheduler, moisture policy, explicit soil binding and useful policy-state restrictions.
- `controllers/wc/api/wc_api.c` and `sim/api/sim_api.cpp`: legacy settings/projection paths, including `explicit_schedule` coupling; these remain separate integration work until migrated.
- Existing tests: `test_config_service`, `test_ccu_runtime`, `test_watering_loop`, `test_moisture`, `test_scheduler`.

Cross-reference: GP-09 in `gpt_plan.md` and `gpt_remaining.md`; dependencies on
GP-07/GP-08 durable policy state and GP-18/GP-19 ownership integration remain open.

## Implementation Sequence

### 1. Establish Owner-Mediated Configuration (SYS-T-008)

Extend `CcuRuntime` with explicit configuration-region attachment/recovery and
owner-mediated create/update/delete/readback. Reuse `irr_config_service_t`, not a
second configuration schema or journal implementation.

- Require validated, non-overlapping media regions and caller-owned recovery staging; no guessed target memory layout.
- Require commissioned identity/capability validation before accepting a binding.
- Route mutations through mandatory expected-revision CAS; expose accepted/durable/effective revision separately where they differ.
- Prepare and validate the complete affected control projection before durable publication.
- Disarm the affected scope before change; reject active/queued/recovery-dependent edits rather than silently altering live work.
- Fail closed if commit/application becomes ambiguous; retain diagnostics but prevent affected admission until reconciliation.
- Preserve no-op behavior: no journal append, revision increase, re-arm or policy-state reset.

Acceptance: stale revisions, invalid units/ranges/bindings, queue/active conflicts,
capacity limits and storage failures cause explicit rejection without partial
effective configuration. Recovery uses persisted bytes, not retained test objects.
Configuration installation never arms watering by itself.

### 2. Project Zone Bindings and Dose (WC-F-001)

Implement one checked conversion from typed zone configuration to runtime entry.
Use stable zone identity and commissioned serial/outlet bindings, never discovery
order or array position as identity.

- Per-zone dose remains unchanged; per-plant dose is multiplied by plant count with overflow checks before narrowing.
- Carry network type, enabled state, allowed window, maximum duration and volume ceiling into the consuming control path.
- Reject unsupported shapes, overlapping assignments and unqualified physical split assumptions.
- Keep requested total, common-meter quantity and estimated destination allocation distinct; arithmetic correctness does not prove equal physical distribution.
- Apply permitted idle changes in place, preserving unrelated occurrence claims, cooldown, counters and state.

Acceptance: four plants at 50 ml per plant request a 200 ml total; a 50 ml per-zone
dose stays 50 ml. Boundary overflow and invalid binding never dispatch. A dose-only
edit affects the next eligible request without an unrelated schedule edit.
Commissioned uncertainty limits remain required inputs, not invented constants.

### 3. Apply Exactly One Policy (WC-F-002)

Centralize OFF/SCHEDULE/MOISTURE mapping between typed records and runtime entries.

- OFF creates no automatic request.
- SCHEDULE generates only its configured portion requests.
- MOISTURE uses recurrence as eligibility only, never a second unconditional scheduled dose.
- Resolve soil feedback using the configured `soil_serial`; preserve quality, age, calibration, warm-up, hysteresis and soak restrictions.
- Reject transitions that cannot preserve claims/campaign accounting safely; do not rebuild the owner or reset budgets to permit an edit.
- Optional wet-skip must be explicitly selected and capability-supported. If the current schema cannot represent it, reject/report unsupported rather than silently enabling or ignoring it; version the schema before adding that option.
- Do not introduce implicit sensor fallback or choose unresolved user preferences.

Acceptance: OFF never admits automatic work; schedule produces one occurrence;
moisture plus recurrence cannot double-dose. Two wet/dry zones remain independent,
including a soil sensor different from the delivery VC. Missing/stale input never
becomes another zone's reading or an automatic fallback.

## Verification Plan

Extend existing test targets, including integration tests that inspect the actual
runtime request/output rather than merely checking a saved field.

| Group | Required cases |
| --- | --- |
| Configuration | Initial recovery, CAS conflict, no-op, invalid candidate, active/queued edit, full journal, torn/failed commit, durable/effective ambiguity, restart |
| Zone projection | Per-zone/per-plant dose, overflow, boundary count, pyramid/trunk bindings, runtime/window/ceiling propagation, dose-only edit |
| Policy | OFF, schedule once, moisture eligibility only, independent soil binding, stale/missing/warming sensor, unsafe policy change refusal |
| State preservation | Unrelated-zone edits, claimed occurrence, active soak/campaign, suspension/abort state, configuration never arms |

For implementation, first verify the build parent exists and use an isolated host
build without the default ARM-toolchain dependency:

```bash
cmake -S . -B /tmp/kilo/config-control-host -DIRR_BUILD_TARGET=OFF -DIRR_BUILD_TESTS=ON
cmake --build /tmp/kilo/config-control-host --parallel --target test_config_service test_ccu_runtime test_watering_loop test_moisture test_scheduler
ctest --test-dir /tmp/kilo/config-control-host --output-on-failure -R '^(test_config_service|test_ccu_runtime|test_watering_loop|test_moisture|test_scheduler)$'
```

Then run the full host regression suite and applicable sanitizer/resource gates.
Target fit requires complete linked-image/stack measurements on the fixed hardware;
host success alone does not close those gates.

## Scope and Completion Gates

The first implementation milestone is the portable owner slice above, using
injected media and commissioned host fixtures. Do not expand it silently into a
new UI, protocol revision, discovery algorithm or simulator rewrite.

This milestone advances the selected requirements but does not justify marking
them fully implemented. Full closure also requires migrating actual product
configuration writers to the owner, removing conflicting legacy effectiveness
paths, demonstrating host/target integration, covering every exposed setting and
qualifying physical split/meter uncertainty. Until then keep the three statuses
planned and record partial evidence and remaining scope explicitly.

On implementation completion update requirement Verify/Evidence as warranted,
`docs/implementing.md`, `requirements/CHANGELOG.md` and the linked STATUS index.
Preserve existing user changes and stable IDs. No hardware modification, fallback
policy choice, battery-policy choice or automatic re-arm is authorized by this plan.

## Execution Record

- Baseline isolated host build: `/tmp/kilo/config-control-baseline`, configured
  with `IRR_BUILD_TARGET=OFF` and `IRR_BUILD_TESTS=ON`; full CTest passed 185/185
  (71 unit, 8 integration, 102 scenario, 4 RTOS entries) before implementation.
- Baseline cross-build: `/tmp/kilo/config-control-target`, existing local Arm GCC,
  `MinSizeRel`, `pico2_w`; all four configured resource gates passed. These are
  linked baseline images, not proof of complete-service or physical qualification.
- Portable owner milestone and independent-review fixes are verified. Final merged
  host CTest passes 186/186; ASan+UBSan passes 182/182 with RTOS excluded. Fresh
  cross-build gates pass for all four linked images. Exact commands, image sizes,
  review findings/fixes and remaining scope are in `docs/implementing.md`.
- Step 9 adds same-owner idle OFF enabling and advancing-time actual PC dispatch;
  typed permits shrink to the remaining original deadline/window only before
  dispatch, leaving legacy fixed permits and dispatched grants unchanged.
- Production inspection confirms legacy HTTP setters and the simulator's separate
  `WateringRuntime` remain independent effectiveness paths; firmware HTTP/PSU and
  actual durable backend attachment remain incomplete. Their closure must be
  demonstrated separately from the portable slice.
- `tools/requirements_status.py --check` reproduces the existing linked dashboard,
  preserving stable requirement links and GS/GP destinations for later updates.

The next selected three-requirement batch is documented in
`host-persistence-implementation-plan.md`: SYS-T-009, FLS-T-013 and FLS-T-014.
It is not yet implementation evidence and does not change this batch's completion
gates.

## Launched Host Integration Phase

Continue the selected configuration/persistence batches with one real launched
HTTP-to-actuator path; do not create another authority to preserve the old demo.

1. Borrow the existing C-bridge `CcuRuntime` singleton in the application and pass
   it to simulator and HTTP adapters. Remove the simulator's independently rebuilt
   watering owner. Reset/topology replacement cannot discard a borrowed owner's
   abort, operation or policy history.
2. Add a callback-only typed HTTP adapter for status, bounded zone pagination,
   upsert and delete, plus optional explicit revision-checked arm. All IDs,
   revisions and wide quantities use lossless decimal strings. GET never seeds
   configuration. Preserve stale/busy/invalid/capacity/I/O distinctions.
3. In attached-owner mode, refuse overlapping legacy effective writes and raw
   actuation/maintenance/update bypasses with an explicit unsupported response.
   A compatibility snapshot is not the configuration authority.
4. Use stable host paged-media instances and independently supplied operation
   identity. A strict bounded explicit `host-fram` test-commissioning profile
   supplies devices, stable zone bindings, shape/plant limits, caps/runtime and
   clock policy. Validate the whole profile before media side effects. Provision
   only on explicit intent with all required files absent; never recreate a lost
   or blank existing operation journal.
5. Verify actual simulated discovery serial/role/address and physical destination
   bindings, then record bus/identity evidence. Profile presence alone does not
   arm devices or establish bus readiness. Without a profile, remain inspectable
   but inhibited. Use one virtual monotonic domain for callbacks and stepping.
6. Prove the actual server path with explicit synthetic commissioning: HTTP CAS
   commit/no-op/rejection -> effective entry -> explicit arm -> real network PC
   start. Kill immediately after an acknowledged commit, restart from durable
   bytes and verify disarmed configuration. Separately kill an active run and
   ensure no automatic remaining-dose replay or guard-clearing re-arm.

Planned executables/tests: `test_configuration_api`, `test_host_control_owner`,
`test_host_owner_http`, adapted `test_config_apply`, `test_wc_sim_bridge` and
`test_moisture_dose`. Retain `test_host_persist_startup` namespace/refusal coverage.
Run merged full host, sanitizer and cross-resource gates after integration and
independent review. Qualify the simulator PC-feedback adapter honestly: it does
not yet establish fully correlated physical wire feedback or valve-position proof.

This phase advances production-host wiring only. Arbitrary legacy migration,
history-preserving structural policy changes, clean-run checkpoint/re-enable,
durable claim/budget/soak authority, journal compaction, target media/peripheral
adapters and physical qualification remain explicit requirements, not inferred
success from host test provisioning.
