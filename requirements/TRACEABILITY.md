# Requirements Traceability

Maps every legacy/planning identifier to its new requirement ID, or marks it
"retired". Old IDs are never deleted; they remain as `Trace:`/origin metadata on
the new blocks.

- `GR-*` proposed requirements → redistributed new IDs (normative text moved).
- `GS-*` acceptance scenarios → the new IDs they verify (kept as evidence).
- `D-*` decisions → new ID, or "retired" (frozen in `docs/capability-matrix.md`).
- `CP-*` commissioning parameters → "retired" (register; referenced as gates).
- `GP-*` modernization items → new IDs (the `Task:` owner).
- `Task N` executable tasks → new IDs.
- `F-*` audit findings → new IDs (the `blocked`/`planned` owner).

## Link Loss, Scalar Pages And Diagnostic Lookup (2026-12-03)

Exactly three verified software features: Werror219/219, ASan/UBSan215/215
(RTOS excluded), Node335/335 and clean Arm ELF4/4 passed. Independent scoped
review found no actionable defects; firmware hash/totals are unchanged and VC
margin remains 80 B. Requirement IDs/statuses, hardware, formats, limits and
unapproved preferences remain unchanged.

| Feature | Requirements / Tasks | Actual Code And Regression References | Qualification Boundary |
| --- | --- | --- | --- |
| Headless per-device link isolation | WC-T-007 / VC-T-001 / SIM-T-010; GP-04/19/23 | `sim/scenario/runtime.cpp` feedback/command mask; `test_scenario` active-VC-loss, PC-loss and runtime-reinit tests; SC074 | Local cores/leases still step; feedback and reached-core command counters are harness evidence, not wire timing or physical closure. SC074 proves an active operation/running pump before loss and one START/OPEN across reconnect; drops may be zero if no downlink command is emitted. |
| Content-pinned scalar pages | FLS-T-007 / UI-T-001; GP-28 | `wc_api.c` GET `/api/v1/history/pages`; six `test_history_pages_*` cases in `tests/integration/test_wc_api.c` | Stateless SHA-256 over selectors/metadata/all logical slots and read statuses, verified before output. Two O(capacity) scans/page; selected source only, incomplete coverage, no byte-media authentication or target-latency qualification. |
| Explicit Diagnostics retained-ID evidence | UI-F-008 / UI-F-021 / SYS-T-010; GP-25/27/29 | `diagnostics.js` GET authority/record/authority; shared `history.js` strict helpers; `webui/tests/diagnostics.node.cjs` and `history.node.cjs` | Typed absence versus unknown, stable authority, exact rejection/isolation/revision, bounded reads and generation/hidden/disposal guards. No automatic ID query, mutation, readiness promotion or physical-closure claim. |

See `../docs/API.md` and `../docs/TESTING.md` for contracts and exact regression
names. Full typed/merged history, native-browser and target/physical qualification
remain open.

## Pressure And History Evidence Slice (2026-12-03)

Exactly three bounded software features refine existing planned requirements:

| Feature | Requirements / Tasks | Code And Checks | Qualification Boundary |
| --- | --- | --- | --- |
| Model-only VC pressure | SIM-F-010 / SIM-T-012; GP-22 | `rs485_network.cpp` nested/flat product snapshots, `sim_api.cpp` sensor recorder, test-UI labels; `test_simui_wc_projection`, `test_sim_api_provenance`, `test_wc_sim_bridge` | No valid product VC pressure/fault or VC pressure history; supported PC pressure remains. Host separation is not full simulator/physical fidelity. |
| Separate qualified scalar export | FLS-T-007 / UI-T-001; GP-28 | `wc_api.c` GET `/api/v1/history/export/qualified`; `test_wc_api` strict bounds, full-capacity recovered-hole traversal, source-change and transport-failure cases | Schema 1; SD else hot, not merged; invalid flags, excluded unknown-time counts, null unit. Metadata-guarded `scan_complete` is not byte-pinned media or complete history; `complete:false` always. Shipped legacy CSV/JSON unchanged. |
| Recorded operation evidence | SYS-T-010 / UI-F-021; GP-27/29 | `history.js`; `webui/tests/history.node.cjs` recent/retained/CSV/JSON strict rejection 0..12, isolation 0..3, canonical uint32 revision string | Recorded electrical evidence is not hydraulic isolation, mechanical closure or current safety permission. |

Full Werror219/219, ASan/UBSan215/215 (RTOS excluded), Node324/324 and clean Arm
ELF4/4 passed. Firmware input hash and all image totals are unchanged; VC margin
remains 80 B. Independent scoped review found no actionable defects. The prior
queue slice's counts below remain historical. IDs/statuses,
hardware, persisted formats, limits and unapproved preferences remain unchanged.
Full merged/typed history, target sensing/media/transport and native-browser/physical
qualification remain open; see `../docs/API.md` and `../plans/gpt_remaining.md`.

## Live FIFO And Queued Cancellation Slice (2026-12-02)

SYS-T-002, UI-F-018 and FLS-T-014 refine three verified software features under
GP-18/25/29: pure ordered live active/waiting snapshots, original deadline/window
evidence at observation with explicit monotonic/local-civil bases, and atomic
authority-bound queued-only cancellation. Live positions are not historical fields;
reset domains invalidate comparisons, and reads never expire or dispatch work.
Cancellation revalidates retained media/ledger and current waiting membership,
commits terminal/release once and preserves survivor order; active races refuse
without STOP fallback. Ambiguous writes remain fenced, not isolated or resumed.
Stable-intent browser review, freshness/visibility/disposal and no-replay guards are
covered by `test_ccu_runtime`, `test_wc_coordinator`, `test_operation_api`,
`test_host_control_owner` and `webui/tests/queue.node.cjs`; actual HTTP coverage is
executed in `test_live_queue_http`. Werror218/218, ASan/UBSan214/214 (RTOS
excluded), Node320/320 and clean Arm ELF4/4 pass, including the two independent
UI-review regressions. IDs/statuses and limits stay unchanged; VC margin is 80 B.
Physical isolation/timing, native
browser/offline/mobile, target HTTP/media and authenticated persistent authority
remain qualification gates; PREF-01..03 remain unapproved. See `../docs/API.md`
and `../plans/gpt_remaining.md`.

## Policy Inspection And Retained Lookup Milestone (2026-12-01)

SYS-T-008/010 and UI-F-007/011 advance exactly three bounded software features
under GP-09/25/27: pure unsaved draft validation sharing save semantics, saved
control-projection explanation with honest current classifications, and typed
retained-ID lookup beyond the RAM view with absence/error separation. Inspection
never prepares/commits/disarms/reserves or grants permission; exact draft/CAS,
selection/revision/response and owner-identity guards preserve observation scope.
Tests prove byte-for-byte nonmutation during active work/retained soak and lookup
of twelve keyed/unkeyed operations with corruption detected after a found record.
Actual HTTP inspection leaves model pumping, configuration and reservation intact.
Werror216/216, ASan/UBSan212/212 (RTOS excluded), Node289/289 and clean Arm ELF4/4
pass; final JUnit has zero failures/skips. Independent backend/frontend reviews
have no confirmed material findings. All full statuses and fixed limits remain
unchanged; schema-1 historical presence, full archive browsing, native-browser and
physical/target/authentication qualification remain gates. VC margin80 B. See
`../docs/implementing.md`, `../docs/API.md` and `../docs/resource-budgets.md`.

## Manual FIFO And Replay Safety Milestone (2026-12-01)

SYS-T-002, PC-T-005 and COM-T-008 advance three bounded software features under
GP-18/GP-14: durable concurrent-client FIFO admission with distinct capacity and
retained safety guards, proactive waiting expiry/atomic release, and eight-entry
volatile PC historical acceptance with validated ingress scope. HTTP/model tests
cover queued retry/cancel without active interruption, crash classification and
serial completion/combined settlement; failure cases cover durable cancellation
prefixes. PC tests cover old retries/newer work, changed intent, local rearm, cache
eviction/session separation and protective backpressure correlation. Werror216/216,
ASan/UBSan212/212 (RTOS excluded), Node219/219 and clean Arm ELF4/4 pass with zero
final JUnit failures/skips. Independent source review has no confirmed findings.
Full statuses stay unchanged; persistent authenticated authority, target media/
timing/stack/actuation and remaining draw classes remain gates. VC has 80 B flash
headroom within unchanged limits. See `../docs/implementing.md`, `../docs/API.md`
and `../docs/resource-budgets.md`.

## Scoped Diagnostics And History Evidence Milestone (2026-12-01)

UI-F-008, UI-F-011 and FLS-T-007 advance exactly three bounded software features
under GP-25/27/28/29: revision/zone/freshness-bound read-only owner Diagnostics,
atomic recent-operation CSV/JSON export, and strict UTC-range hot-only signed-scalar
usage with explicit retention/unknown/gap coverage. Independent review identified
an export/ledger loading race and hidden-tab follow-up reads; both are fixed and
regression-tested, with no other material findings reported. Werror216/216,
ASan/UBSan212/212 (RTOS excluded), Node214/214 and clean Arm ELF4/4 pass; both final
JUnit reports show zero failures/skips. Actual HTTP-backed owner export is covered
alongside 46 API cases. Full statuses and hardware limits are unchanged: full typed
journal/merged history, fault lifecycle/source age, target HTTP/media and native
download/layout/mobile qualification remain gates. See `../docs/implementing.md`,
`../docs/API.md` and `../docs/resource-budgets.md`.

## Restart Safety And Live Truth Milestone (2026-12-01)

SYS-T-005 and UI-T-008 advance exactly three software slices under GP-07/11/18/25/
26/29: disabled audited idle recovery with durable configuration rebind and pristine
policy bootstrap, recurrence-bound durable occurrence claims/exclusions with v1/v2
compatibility, and truthful full-owner health/freshness/resnapshot/read-generation
fencing plus sticky HTTP transport failure. Unit fault loops cover 115 bootstrap
and 141 rebind failure prefixes. Actual HTTP verifies idle edit/SIGKILL/recovery/
retry/compaction/restart/explicit OPEN and refusal after a wet crash. Werror215/215,
ASan/UBSan211/211 (RTOS excluded), Node171/171 and clean Arm ELF4/4 pass, with zero
JUnit failures/skips. Independent final source review has no confirmed findings.
Full statuses remain unchanged: physical media/RTC/actuation, unknown-water clear,
authenticated sessions/rollback protection and native-browser layout remain gates.
See `../docs/implementing.md`, `../docs/API.md` and `../docs/resource-budgets.md`.

## Target Time And Evidence Safety Milestone (2026-11-30)

SYS-T-016, PC-T-004/011, COM-T-010 and GP-14/16/17/20 gain exactly three verified
software slices: rollover-safe PC/VC task time, positive known dose admission with
finite-valid metering/completion evidence, and semantic role/address/provisioning
validation. `test_time`, `test_rs485_runtime`, `test_pc_node`, `test_node_identity`,
`test_node_runtime` and new `test_node_id_builder` cover the contracts. Final-phase
fixture cleanup retains transport assertions and provides ephemeral ports, one
owner thread, bounded waits and joined cleanup. Werror213/213, ASan+UBSan209/209
(RTOS excluded), Node142/142 and clean Arm ELF4/4 pass. Final JUnit reports show
zero failures/skips. VC headroom144 B under unchanged limits. Full statuses remain
unchanged; these are not physical timing, authenticated fleet, or reboot-authority
qualification. See `../docs/implementing.md` and `../docs/resource-budgets.md`.

## Configuration Safety Milestone (2026-11-23)

SYS-T-008/SYS-T-009/WC-F-001/PC-F-002 and GP-01/03/09/33 gain three verified slices:
commissioned effective-dose feasibility, strict network revision CAS with
per-response host snapshot publication, and standalone semantic/authority guards.
`test_config_service`, `test_host_control_owner`, `test_standalone`, `test_wc_api`,
`test_wc_config_faults`, `test_host_persist_startup` and `test_browser_network`
cover the contracts. Actual successful POST followed immediately by SIGKILL and
restart preserves network revision/secret and refuses stale clearing. Werror212/212,
ASan+UBSan208/208 (RTOS excluded), Node142/142 and clean Arm ELF4/4 pass.
Budgets/full statuses unchanged. Host process-crash evidence is not power-loss,
target-media, authenticated or physical acceptance; standalone target composition
remains open. See `../docs/implementing.md`, `../docs/API.md`, `../docs/MODULES.md`.

## Node Command Safety Milestone (2026-11-23)

COM-T-017 and GP-13/14/16 gain three verified software slices: PC idle scoped-STOP
cancellation high-water, pre-dispatch request/source/token/unicast validation,
and immutable PC START/renewal retries with nonwrapping renewal sequence.
`test_pc_node` (24 cases) and `test_node_runtime` (18 cases) cover exact expiry,
changed/clamped intent, terminal/fault/measurement preservation, invalid ingress,
and protective dispatch with occupied/faulted TX. Twelve new cases extend existing
CTest executables. Werror211/211, ASan+UBSan207/207 (RTOS excluded), Node137/137
and clean reconfigured Arm ELF4/4 pass. VC retains212 B flash headroom under
unchanged limits. No full requirement status promoted: volatile protocol checks
are not authentication, reboot authority, result caching or physical completion.
See `../docs/implementing.md`, `../docs/API.md`, `../docs/resource-budgets.md`.

## Requested Scenario Evidence Milestone (2026-11-22)

SIM-F-002 and GP-24/31/32 now have a bounded opt-in host-tool slice: exact
registered/pinned fixtures, isolated finite child execution, verified structured
verdicts, scoped status/cancellation and truthful Simulator UI. The built-in
substitute is removed. `test_scenario_catalog`, `test_scenario_jobs`,
`test_scenario_jobs_http`, `test_sim_api`, `test_scenario` and
`webui/tests/scenario_jobs.node.cjs` cover the contract. Werror211/211,
ASan+UBSan207/207 (RTOS excluded), Node137/137 and clean Arm ELF4/4 pass.
Live parent HAL/run/budget/clock/arming remain unchanged by isolated execution;
owned control is refused, never automatically stopped/re-enabled. Results are
headless-model assertion evidence, not live-owner or physical acceptance. Full
fault/oracle/seed-bundle/browser/target qualification remains open; no full
requirement status was promoted. See `../docs/implementing.md` and `../docs/API.md`.

## Master Safety Milestone (2026-11-22)

COM-T-018 and GP-13/14/16/19 now have bounded master RX, invalid-count fencing,
finite fresh tokens, explicit service-fault cancellation reasons and same-step
producer revocation evidence. See `test_master_safety`, `test_sim_bus_fence`,
`test_rs485_network`, `test_bus_service`, `test_wc_bus_adapter` and
`../docs/implementing.md`. Werror207/207, ASan+UBSan203/203 (RTOS excluded),
Node125/125 and clean Arm ELF4/4 pass. Fresh capacity is 65,535 tokens per context;
exhaustion halts rather than authorizing re-session. Persistent/physical session
authority, driver timing and full deployment qualification remain open. No full
requirement status was promoted.

## Host Access And Retry Milestone (2026-11-16)

COM-T-013, UI-T-004/007, SYS-T-003 and GP-26 have verified host software
contributions: bounded trusted-host/LAN configuration, actual-port and API
origin/metadata guards before dispatch, and retained ambiguity through later
transport/actor refusals. Qualified same-key readback can bind a lost operation ID;
no new START or watering/recovery grant follows from a transport denial.
See `../docs/implementing.md`, `../docs/API.md`, `../README.md`,
`test_http_access`, `test_host_access`, `test_http`, `test_wc_api`,
`test_host_control_service` and `webui/tests/watering.node.cjs`.
Final Werror205/205, ASan+UBSan201/201 (RTOS excluded), Node125/125 and clean Arm
ELF4/4 pass. Native clients can forge headers: authentication/session/TLS, target
transport, browser/layout, physical qualification and audited reconciliation remain
open. Full statuses remain unchanged. The bounded three-step batch is complete.

## Recent Outcome History Milestone (2026-11-16)

UI-F-021/FLS-T-006/FLS-T-008 and GP-25/27/28/29 now also have a bounded read-only
software slice: pure recent
operation-slot projection, identity/content-bound paged HTTP and owner history
with a separately identified shared ledger. Explicit incomplete coverage prevents
claiming complete journal/lifetime history, calendar chronology, measured lifetime
usage or per-plant receipts. No new persistence schema or wet authority exists.
See `../docs/implementing.md`, `../docs/API.md`, `test_operation_query`,
`test_operation_api`, `test_host_owner_http`, `webui/tests/history.node.cjs` and
the actual-server case in `webui/tests/watering.node.cjs`. Final Werror203/203,
ASan+UBSan199/199 (RTOS excluded), Node118/118 and clean Arm ELF4/4 pass.
SIGKILL/restart retains the uncertain result and rejects the old generation.
Full requirement statuses remain unchanged; full historical storage, independent
authority, target/physical and browser-layout qualification remain open.

## Policy And Service Milestones (2026-11-16)

UI-F-016/018/019 and related WC policy/service views now have verified software
contributions: structured existing-schema CAS editing, pure owner saved-policy
preview, deliberate clean-close/open UI, consistent owner control/SSE and read-only
shared-ledger maintenance with unsupported wet jobs refused. Preview is not an
admission or occurrence claim, and moisture windows are not scheduled doses.
Actor qualification and revocation are unchanged; no automatic enable/recovery.
See `../docs/implementing.md`, `../docs/API.md`, `test_ccu_runtime`,
`test_watering_loop`, `test_configuration_api`, `test_control_run_api`,
`test_wc_api_json`, `test_clean_control_http`, `webui/tests/watering.node.cjs`
and `webui/tests/control.node.cjs`. Final Werror201/201, ASan+UBSan197/197
(RTOS excluded), Node103/103 including actual owner HTTP and clean Arm ELF4/4 pass.
Full statuses remain unchanged: target composition, physical qualification, wet
service jobs, audited recovery and browser/layout execution remain gated.

## Feedback And Readiness Milestones (2026-11-16)

COM-T-017/018, SYS-T-004/007/018, WC-T-010/013 and WC-F-007 now also have verified
bounded software contributions: WC bus adapter/command-operation correlation,
wire-only simulator PC status, current owner clock projection, truthful unsupported
target PC inputs, zero-calibration refusal and pure scoped readiness diagnostics
with browser inhibits that preserve safety controls and retained identity.
See `../docs/implementing.md`, `../docs/API.md`, `test_wc_bus_adapter`,
`test_bus_service`, `test_rs485_network`, `test_rs485_driver_faults`,
`test_ccu_runtime`, `test_control_run_api`, `test_wc_api_json`, `test_pc`,
`test_config_apply`, `test_host_owner_http` and `webui/tests/watering.node.cjs`.
Final Werror200/200, ASan+UBSan196/196 (RTOS excluded), Node48/48 including real
server and clean Arm ELF4/4 pass. Readiness does not claim complete eligibility.
Full statuses remain unchanged; target drivers/media, persistent session authority,
measured timing, hydraulic proof and actual browser execution remain open. This
supersedes historical direct-core simulator feedback and cached clock-status
evidence, not the remaining physical qualification gates.

## Configuration Implementation Milestones (2026-11-14)

| Requirement | Code and focused verification | Remaining closure |
| --- | --- | --- |
| SYS-T-008 | Typed owner plus launched configuration HTTP/paged media/CAS, guarded legacy paths; `test_configuration_api`, `test_host_control_owner`, `test_host_owner_http` | Arbitrary legacy migration, every exposed setting consumer, full typed UI and target composition |
| WC-F-001 | Typed group/basis projection; 35-zone and four/eight-plant arithmetic; launched HTTP actual network PC outputs | Complete product editor/migration and physical split/meter qualification |
| WC-F-002 | Exactly one policy, explicit soil binding, retained state and same-owner OFF enable; launched single-owner simulator | Final policy review fixes, full policy epochs/recovery and target qualification |
| SYS-T-009 | Required file/SD barriers, network candidate fencing, explicit launch modes, per-response typed owner media and actual SIGKILL/reopen | Remaining non-zone settings/history owners, complete checkpoint/settlement and target geometry/durability |
| FLS-T-013 | Strict image load, namespace alias checks, actual-inode locks and isolated process state | Complete per-medium fidelity and target-profile qualification |
| FLS-T-014 | Required publication barriers, reopened bytes and launched typed HTTP commit/SIGKILL recovery | Complete policy/journal maintenance recovery and physical target media qualification |
| SYS-T-003 | V4 retained keys, owner-first lookup, verified two-zone global revision and actual keyed HTTP retries | Complete protocol/client/session integration and remaining full contract |
| SYS-T-005 | Same-writer claim/moisture/V5 shared-reservation records, durable settlement/rebase and safe restriction-edit refusal | Full clean checkpoints, remaining wet-operation/target contracts and coordinated restriction changes |
| WC-T-003 | V5 normal-irrigation shared reservation, caps/intervals, all16-slot replay and actual HTTP settlement/no-double-charge | Wet maintenance/self-test paths and complete qualification |
| WC-T-004 | Explicit initial inventory/protected reserve, unknown-water fence, no automatic refill on normal reopen | Qualified level/geometry, measured refill and audited unknown-water reconciliation |
| SYS-T-006 | Electrical-only VC ACK, qualified fresh post-stop quiet Hall observation and preserved unknown terminal evidence | Full sensor/communication fault scope and installed hydraulic qualification |
| FLS-T-005 | Implemented host-simulation journal contract: keyed/V5 ledger/policy replay, retained IDs, guards, bounded export and verified offline atomic publication | Broader GP-11 clean-close/re-enable tasks and physical/target storage qualification are not claimed by this scoped status |

Executed intermediate commands/results and limits are recorded in
`../docs/implementing.md`. These are **partial milestones**: requirement status
remains planned, and Evidence remains empty. The launched configuration milestone
passed 190/190 host tests before the operation batch; earlier 186/182/resource
results are historical. After review corrections, final merged host 191/191,
ASan+UBSan 187/187 and clean ELF-remeasured firmware gates 4/4 passed. Subsequent
ledger/isolation/export correction gates pass host192/192, ASan+UBSan188/188 and
fresh ELF-remeasured firmware4/4. Subsequent verified offline publication gates pass
host194/194, ASan+UBSan190/190 and fresh firmware4/4. Exact input
hash/commands/sizes are in implementing log. Counts and bounded review do not prove
complete requirement closure.
The original completion gates in
`../plans/configuration-control-implementation-plan.md` still apply. Follow-on
SYS-T-009/FLS-T-013/FLS-T-014 work is scoped in
`../plans/host-persistence-implementation-plan.md`; no full closure is implied.

### Verified MVP And Node Safety Milestone (2026-11-16)

COM-T-017/018, VC-T-007, VC-F-002/004, PC-T-005/007 and SYS-T-019/020 now have
portable/host-model evidence for bounded RX, retained partial TX, protective STOP
under backpressure, identified finite VC permits, replay fencing and correlated
wire acceptance/refusal. Target producers compile with the new catalog but do not
consume unqualified status as progress. No persistent boot-session or physical
isolation claim is made. Tests: `test_codec`, `test_node_runtime`,
`test_rs485_runtime`, `test_pc_node`, `test_vc`, `test_rs485_network`,
`test_rs485_driver_faults` and SC06 exercises.

The same final matrix reverified prior COM-T-013/WC-F-008/SIM-T-011,
SYS-F-001/008/SYS-T-003, UI-F-016/018/UI-T-007 host milestones and clean checkpoints:
Werror199/199, ASan+UBSan195/195 (RTOS excluded), current-source Arm ELF gates4/4.
Registered Node coverage is 37/37 with zero skipped, including actual owner HTTP.
See `../docs/implementing.md` for scope, source hash and the VC 276-byte flash
headroom. Playwright/layout and target/physical/session authority gates remain
open. Full requirement statuses are unchanged; the bounded batch is complete.

### Qualified Clean Checkpoint Milestone (2026-11-15)

SYS-T-005/SYS-T-009/FLS-T-005 now also have verified portable and explicitly
qualified host-model CLOSE/cold OPEN, canonical configuration/qualification binding,
session-bound quiescence, durable CLOSED revocation and v2 compaction compatibility.
`test_clean_control_http` checks three cold cycles with actual delivery, retained
IDs/keys/ledger, desired-disabled explicit enable and unqualified-profile refusal.
Final Werror197/197, ASan+UBSan193/193 (RTOS excluded), clean Arm ELF gates4/4 pass.
See `../plans/clean-control-checkpoint-plan.md` and `../docs/implementing.md`.
The older remaining-closure entries above are historical for this host slice;
complete target/physical qualification, other state domains and migration remain
open. Full requirement statuses are unchanged.

## Source-Driven Expansion (2026-11-14)

Legacy mappings below are preserved. [SOURCE-COVERAGE.md](SOURCE-COVERAGE.md)
adds the original-input mapping, including `SRC-SYS`, `SRC-WC`, `SRC-PC`,
`SRC-VC`, `SRC-UI`, `SRC-SIM` and `SRC-SIMUI`. These are source keys, not retired
implementation tasks. `DEC-*` identifies source contradictions; `PREF-*` identifies
unapproved user choices in [DECISIONS.md](DECISIONS.md).

| Requirement family | Source/derivation | Acceptance context |
| --- | --- | --- |
| SYS-F-006..SYS-F-011 | System source profiles, setup, watering, maintenance, development, service | system/acceptance.md SA-01..SA-14 |
| SYS-T-018..SYS-T-021 | Fixed hardware, explicit ownership, measurable gates, passwordless local boundary | system/acceptance.md; system/fault-matrix.md |
| SYS-T-017 (refined) | Complete-service fit not established by existing component size gates | SA-11; docs/resource-budgets.md; DEC-12 |
| WC-F-007..WC-F-012; WC-T-017..WC-T-022 | WC/system commissioning, CCU/PSU boundaries, power, replacement, retention | wc/design-context.md and each Verify field |
| PC-F-004..PC-F-009; PC-T-009..PC-T-015 | PC source hydraulics, modes, regulation, sensing and FRAM | pc/design-context.md PC-A01..PC-A09 |
| VC-F-002..VC-F-005; VC-T-005..VC-T-009 | VC source actuation, sensors, identity, indications and detectability | vc/design-context.md detectability/acceptance matrix |
| VC-F-001 (deprecated by VC-F-004) | Sensed-position claim unsupported by fixed hardware | VC-F-004; DEC-06; legacy test_vc reference retained |
| COM-F-002..COM-F-003; COM-T-015..COM-T-018 | System/controller communication, identity, authority and private PSU link | comm/design-context.md; COM-A01..COM-A06 in Verify fields |
| COM-F-001; COM-T-007 (status refined) | Component discovery tests do not prove collision-safe physical discovery | COM-T-016; COM-A04; DEC-03 |
| SIM-F-012..SIM-F-015; SIM-T-010..SIM-T-013 | sim/system/simui sources and production/model boundary | sim/design-context.md; sim/test-ui.md; SIM-A01..SIM-A08 |
| SIM-F-006; SIM-F-007; SIM-F-010 (refined) | Fixed VC has no pressure sensor; pressure at VC location is model-only truth | SIM-F-012; SIM-T-012; UI-S01/UI-S05/UI-S11 |
| FLT-F-001..FLT-F-002; FLT-T-005..FLT-T-006 | Fault injection provenance, scenario lifecycle and observability | fault-sim/design-context.md; FLT-A01..FLT-A04 |
| FLS-F-001; FLS-T-013..FLS-T-015 | File-backed media geometry, durability and error modeling | flash-sim/design-context.md; FLS-A01..FLS-A04 |
| UI-F-014..UI-F-025; UI-T-006..UI-T-010 | Consolidated UI source, original sketches, fixed display/keys, source system functions | webui/screen-specification.md W00..W23, L00..L08, UI-AC-01..UI-AC-18 |
| UI-F-005; UI-F-008; UI-F-009; UI-F-013 (refined) | Truthful gauges/sensor capability, real topology commissioning, distinct WC-CCU/PSU update targets | UI-F-015; UI-F-021; UI-F-022; DEC-04..DEC-07 |

Subsystem additions retain their own source `Origin`, stable-ID `Trace` and
specified `Verify` targets. `Verify` denotes the intended test/procedure; only
`Evidence` on an implemented requirement denotes existing supporting results.
Analogue references (`OS-*`, `ESP-*`, `SIP-*`, `AR-V*`) are research-local evidence
and candidate tests, not implemented requirements or authorization to change scope.

## GR-01…GR-48 → new ID

| Old | New ID | | Old | New ID |
| --- | --- | --- | --- | --- |
| GR-01 | SYS-T-001 | | GR-25 | SYS-T-007 |
| GR-02 | SYS-T-002 | | GR-26 | WC-T-005 |
| GR-03 | COM-T-001 | | GR-27 | WC-T-006 |
| GR-04 | COM-T-002 | | GR-28 | PC-F-001 |
| GR-05 | SYS-F-001 | | GR-29 | SYS-F-003 |
| GR-06 | SYS-T-003 | | GR-30 | SYS-F-004 |
| GR-07 | COM-T-003 | | GR-31 | SYS-T-008 |
| GR-08 | COM-T-004 | | GR-32 | SYS-T-009 |
| GR-09 | WC-F-001 | | GR-33 | SYS-T-010 |
| GR-10 | WC-F-002 | | GR-34 | SYS-T-011 |
| GR-11 | WC-T-001 | | GR-35 | UI-T-001 |
| GR-12 | WC-T-002 | | GR-36 | SYS-T-012 |
| GR-13 | WC-T-003 | | GR-37 | UI-F-001 |
| GR-14 | WC-F-003 | | GR-38 | UI-F-002 |
| GR-15 | SYS-T-004 | | GR-39 | UI-T-002 |
| GR-16 | SYS-F-002 | | GR-40 | UI-F-003 |
| GR-17 | SYS-T-005 | | GR-41 | SYS-F-005 |
| GR-18 | WC-F-004 | | GR-42 | SIM-T-001 |
| GR-19 | WC-F-005 | | GR-43 | SIM-T-002 |
| GR-20 | PC-T-001 | | GR-44 | SIM-T-003 |
| GR-21 | WC-T-004 | | GR-45 | FLT-T-001 |
| GR-22 | SYS-T-006 | | GR-46 | SIM-T-004 |
| GR-23 | PC-T-002 | | GR-47 | SYS-T-014 |
| GR-24 | PC-T-003 | | GR-48 | SYS-T-013 |

## GS-01…GS-46 → verified new IDs

| Old | New IDs | | Old | New IDs |
| --- | --- | --- | --- | --- |
| GS-01 | SYS-T-001, SYS-F-002 | | GS-24 | SYS-F-001, SYS-T-006, SYS-T-007 |
| GS-02 | SYS-T-001, SYS-T-002 | | GS-25 | PC-T-002, SYS-T-007 |
| GS-03 | COM-T-001, COM-T-003, COM-T-004 | | GS-26 | PC-T-003, SYS-T-009 |
| GS-04 | COM-T-002, SYS-T-008 | | GS-27 | WC-T-005 |
| GS-05 | SYS-T-003, PC-T-001, SYS-T-010 | | GS-28 | WC-T-005, WC-T-006 |
| GS-06 | SYS-T-003, COM-T-003 | | GS-29 | SYS-T-002, PC-F-001 |
| GS-07 | SYS-T-002, SYS-F-001, UI-F-002 | | GS-30 | SYS-T-007, SYS-F-003 |
| GS-08 | COM-T-003, COM-T-004, SYS-T-006 | | GS-31 | SYS-F-004, SYS-T-009 |
| GS-09 | WC-F-001, PC-T-001, SYS-T-010 | | GS-32 | SYS-T-008, UI-T-002 |
| GS-10 | WC-F-002, WC-T-001 | | GS-33 | SYS-T-009 |
| GS-11 | WC-F-002, WC-T-003 | | GS-34 | SYS-T-010, UI-T-001 |
| GS-12 | SYS-T-002, WC-T-003 | | GS-35 | SYS-T-011, UI-T-001 |
| GS-13 | WC-T-002, WC-T-003, SYS-T-004, SYS-T-005 | | GS-36 | SYS-T-011, UI-T-001 |
| GS-14 | WC-T-001, WC-T-002, SYS-T-007 | | GS-37 | SYS-T-002, SYS-T-012 |
| GS-15 | WC-F-003, SYS-T-004 | | GS-38 | UI-F-001, UI-F-003 |
| GS-16 | SYS-T-004, SYS-F-002 | | GS-39 | UI-F-002 |
| GS-17 | WC-F-003, SYS-T-013 | | GS-40 | COM-T-004, SYS-F-002, UI-T-002, SIM-T-001 |
| GS-18 | COM-T-002, SYS-T-005, SYS-T-008 | | GS-41 | COM-T-002, SYS-F-005 |
| GS-19 | SYS-T-005, SYS-T-009 | | GS-42 | SIM-T-002 |
| GS-20 | WC-F-004, WC-F-005 | | GS-43 | SIM-T-003 |
| GS-21 | WC-T-003, WC-T-004 | | GS-44 | FLT-T-001 |
| GS-22 | PC-T-001, SYS-T-010 | | GS-45 | SIM-T-004 |
| GS-23 | PC-T-001, SYS-T-006, PC-T-002, PC-T-003, SYS-T-007 | | GS-46 | SYS-T-014 |

## D01…D15 → new ID / retired

| Old | Destination |
| --- | --- |
| D01 | SYS-T-001 (role selection) |
| D02 | SYS-F-003 (four self-test domains) |
| D03 | WC-F-002, WC-T-001 (soil-sensor binding only) |
| D04 | WC-T-005 (PC=PWR1, VC=PWR2 verified before rail control) |
| D05 | retired — `docs/capability-matrix.md` + CP-01 (pin map) |
| D06 | WC-T-001 (1-Wire soil sensor feasibility) |
| D07 | SYS-T-007, VC-F-001 (advertise only supported diagnoses) |
| D08 | PC-T-002 (agreement check vs hydraulic anomaly) |
| D09 | PC-T-003 (bounded reserve attempt) |
| D10 | WC-F-001 (group target from plant count) |
| D11 | PC-F-001 (separate refill/prime/drain) |
| D12 | SYS-T-011 (≥100-day retention budget) |
| D13 | WC-T-006 (honest charge-state reporting) |
| D14 | SYS-F-002 (separate readiness/reachability/UI connectivity) |
| D15 | SYS-T-008 (WC owns commissioned revision; PC owns standalone) |

## CP-01…CP-20 → retired (commissioning register)

All CP items remain the commissioning register (`docs/capability-matrix.md`
§"Frozen decisions"); they are verification gates referenced by the relevant
`T` requirements, not standalone requirements. They are collectively retired.

## GP-01…GP-40 → new ID

| Old | New ID(s) | | Old | New ID(s) |
| --- | --- | --- | --- | --- |
| GP-01 | SYS-T-001, SYS-T-008 | | GP-21 | WC-T-013 |
| GP-02 | SIM-T-004 | | GP-22 | SIM-T-002 |
| GP-03 | SYS-T-003 | | GP-23 | SIM-T-003 |
| GP-04 | WC-T-007 | | GP-24 | FLT-T-001 |
| GP-05 | UI-T-003 | | GP-25 | WC-T-014 |
| GP-06 | SYS-T-004 | | GP-26 | COM-T-013 |
| GP-07 | WC-F-003 | | GP-27 | FLS-T-006 |
| GP-08 | WC-T-001 | | GP-28 | FLS-T-007 |
| GP-09 | FLS-T-003 | | GP-29 | UI-F-001 |
| GP-10 | FLS-T-004 | | GP-30 | WC-F-006 |
| GP-11 | FLS-T-005 | | GP-31 | WC-T-015 |
| GP-12 | WC-T-003 | | GP-32 | SYS-T-012 |
| GP-13 | COM-T-006 | | GP-33 | PC-T-008 |
| GP-14 | VC-T-004 | | GP-34 | SYS-T-013 |
| GP-15 | COM-T-004 | | GP-35 | UI-T-005 |
| GP-16 | COM-T-003 | | GP-36 | SIM-T-004 |
| GP-17 | COM-T-001 | | GP-37 | SYS-T-014 |
| GP-18 | SYS-T-002 | | GP-38 | SYS-T-014 |
| GP-19 | WC-T-010 | | GP-39 | WC-F-004 |
| GP-20 | PC-T-001 | | GP-40 | WC-F-005 |

## Task N → new ID

| Task | New ID | | Task | New ID |
| --- | --- | --- | --- | --- |
| Task-1 | UI-T-003 | | Task-11 | WC-F-001 |
| Task-2 | SYS-T-017 | | Task-12 | FLS-T-012 |
| Task-3 | COM-T-014 | | Task-22 | WC-T-016 |
| Task-6 | SYS-T-017 | | Task-23 | FLS-T-011 |
| Task-7 | WC-T-010 | | Task-25 | PC-T-007 |
| Task-8 | FLT-T-003 | | Task-27 | SYS-T-014 |
| Task-9 | COM-T-011 | | | |
| Task-10 | WC-F-003 | | | |

## F01…F45 (audit findings) → new ID

| Finding | New ID | | Finding | New ID |
| --- | --- | --- | --- | --- |
| F01 | SYS-F-001 | | F24 | SIM-T-004 |
| F02 | SYS-T-003 | | F25 | SIM-T-003, FLT-T-004 |
| F03 | COM-T-003 | | F26 | SYS-T-014 |
| F04 | COM-T-004 | | F27 | PC-T-003, SYS-T-013 |
| F05 | COM-T-003 | | F28 | PC-T-003 |
| F06 | SYS-T-001 | | F29 | WC-F-003 |
| F07 | WC-T-001, WC-F-002 | | F30 | SYS-T-004 |
| F08 | SYS-T-005 | | F31 | WC-T-002, WC-T-003 |
| F09 | SYS-T-001 | | F32 | SYS-T-008 |
| F10 | PC-T-001 | | F33 | WC-F-001 |
| F11 | SYS-T-010 | | F34 | COM-T-001, COM-T-002 |
| F12 | SYS-F-003, WC-F-006 | | F35 | WC-T-005 |
| F13 | SIM-T-003 | | F36 | SYS-T-002, WC-F-006, PC-F-001 |
| F14 | UI-F-001, UI-T-003 | | F37 | WC-T-003, WC-T-004 |
| F15 | UI-F-001 | | F38 | UI-F-002 |
| F16 | UI-T-002 | | F39 | FLS-T-006, SYS-T-010 |
| F17 | SYS-T-012 | | F40 | FLS-T-007 |
| F18 | UI-T-001 | | F41 | SIM-T-002 |
| F19 | SYS-T-009 | | F42 | FLT-T-004 |
| F20 | FLS-T-007 | | F43 | FLT-T-004, SYS-T-006 |
| F21 | SYS-T-008 | | F44 | SYS-T-009 |
| F22 | WC-T-014 | | F45 | SIM-T-004 |
| F23 | SIM-T-001 | | | |
