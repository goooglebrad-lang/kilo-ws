# UI Gap And Implementation Plan

Updated: 2026-12-06. **Planning only; implementation has not started under this
plan. Every WUI implementation task below is P1 / first priority and Planned.**
Dependencies determine order within P1; they are not lower-priority optional work.
Safety, capability, approval and physical qualification gates cannot be bypassed.
Normative M/S/O requirement metadata and historical implementation evidence remain
unchanged. This is the current execution plan, superseding older UI execution
instructions; the 2026-12-05 audit at the end remains historical evidence only.

## Scope And Approved Target

Sources: [functional requirements](../requirements/webui/functional.md),
[technical requirements](../requirements/webui/technical.md),
[screen specification](../requirements/webui/screen-specification.md), and
the seven screen drafts linked below. Implement every applicable element contract,
feature, state and example, not merely a visual approximation of the sketches.

| Screen | Source | Required content |
| --- | --- | --- |
| 01 Home | [Main](../requirements/webui/01_main_draft.md) | Brand-only interactive header, uptime/tank/accumulator, local weather and recent irrigation events |
| 02 Control | [Control](../requirements/webui/02_control_draft.md) | Read-only commissioned tree and one canonical configured-dose IRG per eligible target |
| 03 Status | [Status](../requirements/webui/03_status_draft.md) | Quantitative indices, component evidence and detailed bounded system checks |
| 04 Configuration | [Configuration](../requirements/webui/04_cfg_draft.md) | Common first-time setup, tree/mappings/enablement, complete policies, maintenance, settings, backup/reset and reviewed re-arm |
| 05 Logs | [Logs](../requirements/webui/05_logs_draft.md) | Events, retained irrigation-operation records/details and qualified usage summaries |
| 06 History | [History](../requirements/webui/06_history_draft.md) | Telemetry graph/current values/chart data; separate operation filters and atomic CSV/JSON export |
| 07 Debug | [Debug](../requirements/webui/07_debug_draft.md) | Advanced diagnostics, fault evidence/acknowledgement, retained-ID lookup and firmware updates |

The brand returns Home; the six bottom destinations are Control, Status, Cfg,
Logs, History and Debug, followed by shared **STOP = ABORT_ALL**. Home has no
active bottom destination. STOP is the only web stop action; backend/local
exact-operation STOP remains unchanged. Guarded queued-only cancellation and
upload-session cancellation are not active-operation stop alternatives.

IRG uses a separate configured bounded manual dose, never an amount editor or
automatic moisture campaign. Parent line OFF forces effective OFF on every
connected VC while preserving its configured flag; OFF requests affected stop/
cancel with readback, and ON never clears an abort/fault latch or re-arms.
Preserve stable zones and grouped PC outlets with one canonical group IRG,
not independent starts on constituent lines. Multi-PC execution is capability-gated.

No framework migration is required: reuse the existing static HTML/CSS/classic-JS
application and tested owner/service boundaries. Introduce modules only where
they remove real duplication. Do not copy simulator world state into a second
product authority or expose test-only editors in product firmware.

Fixed local-display requirements UI-F-024/UI-T-010 are included explicitly because
they remain in the UI requirement set. Simulator-workbench UI remains P1 in its
separate authority domain; WUI-31 coordinates those existing requirements rather
than making the test UI a product screen. Host/browser completion is never
fixed-display, physical-hydraulic or production-authentication qualification.

## Delivery Rules

1. Establish contracts and fixtures before dependent screens. Read capability,
   owner/boot identity, revision and quality before exposing ordinary mutations.
2. Keep the existing app usable during migration. Add route adapters/redirects
   only for actual historical hash/deep-link entry points, not speculative aliases.
   Preserve target/query/return context and pending request identities.
3. Use current backend services and their idempotency/CAS/ledger/storage fences.
   Missing services become explicit P1 prerequisite work, not client-only guards.
   Do not assign new route names or protocol formats before contract review.
4. Unsupported physical capabilities remain clearly unavailable. This is a safe
   interim state, not completion of a required supported workflow. Track its
   service, approval and target-test gate separately with an owner and evidence.
5. Test each independently reviewable slice; implement tests with the feature,
   not only at the end. Never replay a mutation on reload, reconnect or timeout.
6. Preserve immutable hardware, firmware/media budgets, protected counters,
   stored historical identities and unapproved preferences. Backend changes
   require their affected native/resource regression gates before browser enablement.
7. All tasks remain Planned until implemented and verified. Do not mark an entire
   requirement complete because one component or host-only scenario passes.

## P1 Task Register

All rows are implementation work to be performed later, including analysis,
contracts, integration and qualification needed for delivery. The task IDs are
plan-local and do not replace stable UI-F/UI-T, W/L or legacy GP identifiers.

| Task | P1 work package | Depends on | State |
| --- | --- | --- | --- |
| [WUI-01](#wui-01) | Baseline, element coverage and capability/gate register | None | Planned |
| [WUI-02](#wui-02) | Reproducible service/browser fixtures and regression baseline | WUI-01 | Planned |
| [WUI-03](#wui-03) | Typed projections, freshness and safe shared API contracts | WUI-01, WUI-02 | Planned |
| [WUI-04](#wui-04) | Global ABORT_ALL and explicit re-arm lifecycle | WUI-03 | Planned |
| [WUI-05](#wui-05) | Seven-screen shell and route migration | WUI-03, WUI-04 | Planned |
| [WUI-06](#wui-06) | Shared reviews, drafts, conflicts, localization and help | WUI-03, WUI-05 | Planned |
| [WUI-07](#wui-07) | Commissioned topology/group-binding service contracts | WUI-03 | Planned |
| [WUI-08](#wui-08) | Configuration tree and hierarchical effective enablement | WUI-04, WUI-06, WUI-07 | Planned |
| [WUI-09](#wui-09) | Independent manual-dose policy and bounded admission | WUI-03, WUI-07, WUI-08 | Planned |
| [WUI-10](#wui-10) | Common Configuration setup, network/time and arm review | WUI-04, WUI-06, WUI-08 | Planned |
| [WUI-11](#wui-11) | Complete schedule service and authoritative preview | WUI-03, WUI-07 | Planned |
| [WUI-12](#wui-12) | Automatic/manual policy and schedule editors | WUI-06, WUI-08, WUI-09, WUI-11 | Planned |
| [WUI-13](#wui-13) | Own-sensor calibration and bounded moisture campaigns | WUI-03, WUI-08, WUI-12 | Planned |
| [WUI-14](#wui-14) | Control IRG tree, lifecycle, queue and reconciliation | WUI-04, WUI-06, WUI-08, WUI-09 | Planned |
| [WUI-15](#wui-15) | Home status indices, weather and recent events | WUI-03, WUI-05, WUI-20 | Planned |
| [WUI-16](#wui-16) | Status component health and qualified metrics | WUI-03, WUI-05, WUI-07 | Planned |
| [WUI-17](#wui-17) | Detailed bounded checks on Status | WUI-04, WUI-06, WUI-07, WUI-16 | Planned |
| [WUI-18](#wui-18) | Maintenance, tank reconciliation and safe shutdown | WUI-04, WUI-06, WUI-08, WUI-17 | Planned |
| [WUI-19](#wui-19) | Advanced configuration, backup/import and reset | WUI-06, WUI-08, WUI-12 | Planned |
| [WUI-20](#wui-20) | Canonical retained/event evidence and Logs/usage | WUI-03, WUI-05, WUI-07 | Planned |
| [WUI-21](#wui-21) | History Operations filters and atomic export | WUI-06, WUI-20 | Planned |
| [WUI-22](#wui-22) | Typed retained-series catalog, ranges and bucket service | WUI-03, WUI-07 | Planned |
| [WUI-23](#wui-23) | History telemetry graph, tables and visible-scope downloads | WUI-06, WUI-22 | Planned |
| [WUI-24](#wui-24) | Debug diagnostics, fault inbox and retained-ID lookup | WUI-04, WUI-06, WUI-16, WUI-20 | Planned |
| [WUI-25](#wui-25) | Debug firmware contracts and complete update workflow | WUI-03, WUI-04, WUI-06, WUI-24 | Planned |
| [WUI-26](#wui-26) | Offline packaging, asset budgets and security qualification | WUI-05, WUI-06, WUI-19, WUI-25 | Planned |
| [WUI-27](#wui-27) | Full browser/accessibility/localization acceptance | WUI-10 through WUI-26 | Planned |
| [WUI-28](#wui-28) | Concurrency, failure, resource and target qualification | WUI-27 | Planned |
| [WUI-29](#wui-29) | Fixed local-display implementation and qualification | WUI-03, WUI-04, WUI-10, WUI-13, WUI-17, WUI-18 | Planned |
| [WUI-30](#wui-30) | Evidence, traceability, status and release closure | WUI-28, WUI-29, WUI-31 | Planned |
| [WUI-31](#wui-31) | Separate simulator-workbench UI and fixture acceptance | WUI-02, WUI-03 | Planned |

WUI-27's range means every task from WUI-10 to WUI-26 inclusive, not a task ID.
WUI-28 may produce independent host and blocked target evidence packages; a
missing target lab does not prevent independent read-only/browser work. WUI-30
cannot claim full UI completion while required qualification remains blocked.

## Code Baseline And Integration Map

Read-only implementation assessment: 2026-12-06. These are existing reuse points
and observed limits, not new APIs, approved limit increases or executed-test results.
Revalidate them in WUI-01 before changing code. Paths in the next table are relative
to the repository root; browser test filenames are relative to `webui/tests/`.

| Work packages | Existing source areas / reuse | Required implementation or extension | Regression starting points |
| --- | --- | --- | --- |
| WUI-01, WUI-02 | `webui/tests/`, `tests/CMakeLists.txt`, `configs/`, `webui/playwright.config.js` | Element/API/test inventory; isolated commissioned-owner fixtures as well as current uncommissioned launcher; obsolete seeded browser assertions replaced | `acceptance.spec.js`, `boundary.spec.js`, `watering.spec.js`; existing actual-server native suites |
| WUI-03 | `webui/js/api.js`, `webui/js/state.js`, `controllers/wc/api/wc_api.{c,h}`, `controllers/wc/api/control_run_api.c` | Typed capabilities/observations and controller epoch/offset; preserve one-shot SSE resnapshots, monotonic expiry and generation guards | `api.node.cjs`, `live_status.node.cjs`, `evidence.node.cjs`; `test_wc_api`, `test_control_run_api` |
| WUI-04 | `webui/js/components/safety-controls.js`, `webui/js/sections/control.js`, `apps/control_owner.cpp` | Relocate global abort, retain strict empty body/deadlines/dedup/no replay; move clean-run/recovery review to Cfg; remove disabled web exact-stop affordance | `safety_controls.node.cjs`, `control.node.cjs`; `test_clean_control_http`, `test_idle_recovery_http` |
| WUI-05, WUI-06 | `webui/index.html`, `webui/style.css`, `webui/js/app.js`, `webui/js/components/header.js`, `webui/js/i18n.js`, `webui/js/components/help-popover.js` | Router/secondary-view lifecycle, bottom shell, readable compact time, W23 shared interaction/locale support | Shell browser routes/focus checks; `boundary.spec.js`, `live_status.node.cjs` |
| WUI-07, WUI-08 | `webui/js/sections/configuration.js`, `controllers/wc/api/configuration_api.c`, `shared/data/config_service.{c,h}`, owner/runtime configuration projections | Real discovery/binding/detachment, grouped-target and line-enable model; revision-safe tree editor; no simulator topology writes | `test_configuration_api`, `test_config_service`; `network.node.cjs`, `watering.node.cjs` |
| WUI-09, WUI-14 | `webui/js/sections/watering.js`, `webui/js/sections/control.js`, `webui/js/components/owner-queue.js`, `controllers/wc/api/operation_api.c`, `controllers/wc/ccu/ccu_runtime.cpp`, `apps/control_owner.cpp` | Extract reusable intent controller and queue, separate durable manual policy/admission from automatic mode; new read-only tree presentation | `watering.node.cjs`, `queue.node.cjs`, `watering.spec.js`; `test_operation_api`, `test_live_queue_http`, `test_host_owner_http` |
| WUI-10 | `webui/js/sections/configuration.js`, network/provisioning API, owner clean-open/recovery paths | Compose existing independently failing network/provisioning cards with disarmed setup/check/calibration/Arm flow | `network.node.cjs`, `control.node.cjs`; configuration/control/host-owner suites |
| WUI-11, WUI-12 | `shared/control/scheduler.c`, `shared/data/config_service.{c,h}`, `controllers/wc/ccu/ccu_runtime.cpp`, `controllers/wc/api/configuration_api.c`, `webui/js/sections/watering.js` | Extend current single recurrence/hour/minute representation; migrate structured policy/validation/explanation/preview into Cfg | `test_scheduler`, `test_config_service`, `test_ccu_runtime`, `test_watering_loop`, `watering.node.cjs` |
| WUI-13 | `shared/control/moisture.c`, `controllers/wc/ccu/watering_loop.cpp`, zone/configuration APIs and Cfg editor | Supported calibration/source binding, campaign limits, sensor validity/soak explanation and forms | `test_moisture`, `test_watering_loop`, `test_ccu_runtime`; new calibration browser cases |
| WUI-15 | `webui/js/sections/dashboard.js`, `webui/js/components/status-card.js`, `webui/js/components/log-list.js`, typed current/environment projections | Reuse independent reads/validity formatting; qualify estimates and ambient sources before rendering values | `evidence.node.cjs`, `test_wc_api`; new Home/unknown-source browser cases |
| WUI-16, WUI-17 | `webui/js/sections/diagnostics.js`, `webui/js/sections/system-checks.js`, `controllers/wc/ccu/check_coordinator.cpp`, `controllers/wc/ccu/check_run_c_api.cpp` | New Status composition; component health/metric metadata; actual owner-compatible bounded checks, not enabling currently blocked hydraulics | `diagnostics.node.cjs`, `system_checks.node.cjs`, `test_check_coordinator`, `test_wc_api` |
| WUI-18 | `webui/js/sections/maintenance.js`, `shared/control/maintenance.c`, owner/ledger and shutdown services | Relocate UI, then implement missing reviewed owner jobs/procedures with water/air accounting; current owner view is read-only | `test_host_control_service`, `test_ccu_runtime`; maintenance/ledger regression and new reviewed-job browser cases |
| WUI-19 | `webui/js/sections/configuration.js`, configuration service/API, existing zone JSON import and durable publication | Full system backup/import contract and scoped reset, not renaming current zone JSON import | `test_configuration_api`, `test_config_service`, `network.node.cjs`; new import/reset browser cases |
| WUI-20, WUI-21 | `webui/js/sections/history.js`, `webui/js/components/log-list.js`, `shared/data/operation_query.c`, `controllers/wc/api/operation_api.c` | Extract shared canonical records/query/usage for new Logs; implement operation filter service and History context; retain all-pages-before-Blob export | `history.node.cjs`, `test_operation_query`, `test_operation_api`, `test_host_owner_http` |
| WUI-22, WUI-23 | `shared/data/query.c`, current/history API, `webui/js/sections/history.js`, `webui/js/components/chart.js` | Stable retained catalog, bounded multi-series buckets, axis/lane metadata, current values, equivalent chart data and distinct telemetry download | `history.telemetry.node.cjs`, `history.node.cjs`, `test_wc_api`; new multi-series browser cases |
| WUI-24 | `webui/js/sections/diagnostics.js`, owner-readiness/fault projections, shared retained-evidence validators | New Debug composition; preserve bounded polling, source age, typed exact-ID lookup and hidden/disposal guards | `diagnostics.node.cjs`, `evidence.node.cjs`, `test_control_run_api`, `test_ccu_runtime` |
| WUI-25 | `webui/js/sections/updates.js`, `shared/data/update.c`, `controllers/wc/api/wc_api.c`, target-specific transport/bootloader ownership | Real target/session/cancel/recovery contracts before removing existing safe host-model limitations | `updates.node.cjs`, `test_wc_api`; new actual-target/session and Debug browser cases |
| WUI-26 | `webui/CMakeLists.txt`, `tools/minify.py`, `apps/static_files.c`, `shared/net/http.*`, existing trusted-Host/Origin checks | Plain and compressed local assets, copied asset/MIME support when needed, bounds/security/deployment review | `test_webui_serve`, `test_http_access`, `test_wc_api`, `boundary.spec.js` |
| WUI-27, WUI-28 | `webui/tests/`, both Playwright configurations, `tests/CMakeLists.txt`, current host/target CMake presets | Extend projects/fixtures/negative cases; preserve native, sanitizer, resource and actual-target evidence separation | Registered `test_browser_*`, full host suite, native-browser projects and target-resource gates |
| WUI-29 | Existing WC local-display/key/LED/BUZ adapters and shared owner services; inspect exact adapter/driver paths in WUI-01 | Implement L00-L08 only on approved existing hardware/pin/stop mapping | UI-AC-17/18 actual-panel/key/memory tests and shared service regressions |
| WUI-30 | `docs/API.md`, `docs/implementing.md`, requirement/changelog/status files, this plan | Evidence closure, unchanged IDs, explicit remaining blocks and status generation | Documentation coverage checks, `tools/requirements_status.py --check` |
| WUI-31 | `testui/`, `requirements/sim/test-ui.md`, existing scenario/job/fixture harnesses | Separate simulator UI contract completion and deterministic fixtures, not a product feature flag granting authority | Existing scenario tests, SIM-A01..08 and separate workbench browser acceptance |

Proposed new entry points are `webui/js/sections/status.js`, `logs.js` and
`debug.js`. A shared `device-tree.js`, metric presenter and operation-evidence
adapter may be extracted under `webui/js/components/` only where actual reuse
justifies them. These are planned modules, not claims that such files already exist.
Keep classic-script load order explicit in `index.html` and the asset build.

### Known Backend Gaps

- The current `/status` contract reports clock validity/source/age, not the full
  epoch/offset needed for the approved ticking controller clock. WUI-03 supplies
  the missing authoritative contract; the browser clock is not a substitute.
- Current zone policy has one recurrence/hour/minute and derives manual amount
  from automatic configuration; OFF may suppress that projection entirely.
  WUI-08/09/11 must implement independent enable/manual/multi-time semantics and
  safe persistent schema migration before the new forms expose them.
- Existing owner recent history is a bounded eight-record projection, four per
  page, with monotonic operation time rather than arbitrary UTC evidence. It is
  not a complete archive. WUI-20/21 must explicitly handle time bases and actual
  filter capability; never send civil-time filters and silently ignore them.
- The current update UI/service is a 256-byte WC-CCU host recovery model. It has
  no qualified PC/VC/PSU transport, negotiated session/resume/cancel or observed
  running-firmware proof, and owner updates are refused. WUI-25 is real service/
  target work, not permission to increase a browser constant.
- Qualified ambient barometer/humidity, PSU estimates, resource denominators,
  hydraulic tests and maintenance are not supplied merely by existing legacy
  scalar fields. Missing support stays unavailable until its listed gate closes.

### Route And State Migration

| Historical entry | Approved destination / context |
| --- | --- |
| Dashboard | Home01 |
| Control | Control02 IRG; owner lifecycle and supported mode settings move to Configuration04 |
| Watering | Manual intent/queue to Control02; policy/schedule/manual configuration and Arm to Configuration04 |
| Diagnostics | Component/readiness to Status03; advanced evidence/fault/retained-ID lookup to Debug07 |
| Configuration | Configuration04 selected target/Common Configuration |
| Maintenance | Configuration04 maintenance secondary view |
| History | History06 Telemetry/Operations; event/retained record/usage presentation in Logs05 |
| System Checks | Status03 detailed checks |
| Updates | Debug07 firmware updates |

Retain `watering.owner.intent.v1` unchanged or migrate its actual persisted
shape explicitly, including original request identity and ambiguous outcome.
Dispose subscriptions/timers/requests on secondary-context changes as well as
primary-route changes, with generation guards for late bodies. Redirects navigate
only; they never start, retry, arm, save or cancel work. Before removing an old
section, verify its approved successor, entry/return routes and regressions.

## Execution Batches

These are recommended dependency-ready slices within P1, not three-task limits,
lower priorities or authorization to implement while this request is planning-only.
Test negative/safety behavior in each slice; final qualification adds breadth.

| Batch | Work packages | Handoff / review gate |
| --- | --- | --- |
| A: baseline | WUI-01, WUI-02 | Exact inventory, reproducible fixtures, protected-state/storage migration risks recorded |
| B: contracts and shell | WUI-03, WUI-04, WUI-05, WUI-06 | Typed source/authority + reachable global STOP; historical routes still usable |
| C: configuration foundation | WUI-07, WUI-08, WUI-09, WUI-11, then WUI-12 | Durable topology/manual/schedule contracts before enabling editors or IRG |
| D: independent visible screens | WUI-14, WUI-16, WUI-20, WUI-22, WUI-31; then WUI-15, WUI-21, WUI-23, WUI-24 as ready | Read-only sources and lifecycle/exports verified against actual owner, not mock-only success |
| E: commissioning and service | WUI-10, WUI-13, WUI-17, WUI-18, WUI-19, WUI-25 following individual dependencies | Hardware-effect consent, service ownership and target support closed before start controls enable |
| F: qualification and closure | WUI-26, WUI-27, WUI-28; WUI-29 in parallel once ready; WUI-30 last | All applicable case evidence or explicit blocked gates, source-derived STATUS, no overclaimed completion |

Do not wait for an entire batch when a safe independent task is ready. Conversely,
batch placement never overrides an individual dependency. UI review findings feed
the owning package and regression suite rather than creating a second authority.

## Detailed Implementation Tasks

### WUI-01
**Baseline, element coverage and gate register. Priority: P1. State: Planned. Depends on: none.**

Inventory every S01-S07 element/feature, W00-W23 and L00-L08 against actual code,
API, persistence and tests; classify supported/partial/missing/blocked. Reconcile
historical nine-section evidence without deleting tests or falsely reopening
implemented static-server/CORS components. Record hardware/approval dependencies
with an owning service, exact missing contract, safe disabled state and exit test.
Outputs: traceability checklist and contract/gate list maintained with implementation
evidence. Exit: no screen button, required metric or secondary route lacks an owner.

### WUI-02
**Reproducible fixtures and test baseline. Priority: P1. State: Planned. Depends on: WUI-01.**

Create isolated uncommissioned, commissioned/disarmed, armed-eligible, active/
queued, faulted/stale/offline and retained-history browser fixtures. Include default
and maximum supported inventory, grouped PC outlets and a retired/replaced device.
Reuse existing Node/native fixtures and actual-server harnesses; no test grants
real physical authority or shares live persistent media. Capture current route,
request and rendering behavior before migration. Exit: deterministic seeds, bounded
cleanup/ports, a failure artifact and explicit distinction between mocks and live APIs.

### WUI-03
**Typed projections and shared API safety. Priority: P1. State: Planned. Depends on: WUI-01, WUI-02.**

Extend the existing observation/capability boundary and browser adapters to carry
stable device/zone/parameter identity, boot/authority/config/binding revisions,
source age/quality, quantity/unit/calibration and supported limits. Keep browser
transport, device links, peripheral health, activity, readiness, sample quality
and outcomes independent. Preserve the six-monotonic-second client expiry and
source-specific validity; use no browser-wall-clock safety arithmetic. Validate
exact wide values and bounded responses. In API/service code, preserve Origin/
Host policy, mutation authorization, request identity, CAS and parser bounds.
Exit: missing/invalid/stale/unsupported/conflicting evidence fixtures stay non-green;
duplicate, stale-authority and delayed responses cannot authorize writes.

### WUI-04
**Global abort and re-arm. Priority: P1. State: Planned. Depends on: WUI-03.**

Reuse owner ABORT_ALL and reconciliation, independent of form validation/storage/
clock/ordinary readiness. Display dispatch pending, accepted, stopping, terminal,
isolation evidence and uncertainty without equating ACK to closure. Preserve same
abort intent on an ambiguous retry; clear owned queue and show suspension latch.
Remove exact-operation stop affordances from the web target only; retain backend/
local semantics and guarded queued-only cancel. Add Configuration's explicit
readiness-gated re-arm review; ON/close/reconnect/acknowledge cannot re-arm.
Exit: delayed ACK, offline, modal, dirty form, keyboard and queued/active race tests
show reachable global STOP and no automatic restart or mutation replay.

### WUI-05
**Shell and route migration. Priority: P1. State: Planned. Depends on: WUI-03, WUI-04.**

Change `webui/index.html`, `webui/style.css`, router/bootstrap and header to Home01
plus six bottom destinations and pinned global STOP. Only the brand is interactive
in the header. Compact controller time never becomes browser time; preserve full
accessible values and stale quality. Map actual historical Watering/Maintenance/
Checks/Updates/Diagnostics routes to approved secondary views without duplicate
authorities, losing target/query context or discarding dirty drafts. Exit: Back/
Forward/deep-link/invalid-route/reload and 320px tests, one active destination on
02-07 and none on Home, no hidden safety control or horizontal page scroll.

### WUI-06
**Shared interaction, localization and help. Priority: P1. State: Planned. Depends on: WUI-03, WUI-05.**

Extract/reuse W23 review/conflict/error/status patterns with default Cancel,
focus containment/restoration and explicit global safety exception. Preserve dirty
drafts across live refresh/language changes; whole-candidate validation, field
errors and authoritative CAS readback separate draft/accepted/durable/effective.
Every mutation has single-intent pending/uncertain reconciliation and no hidden
POST retry. Complete EN/RU dictionaries, safe fallback, local contextual help,
units, non-color status and screen-reader labels. Exit: two-client conflict,
hidden-tab delayed readback, missing-translation and keyboard tests pass.

### WUI-07
**Commissioned topology contracts. Priority: P1. State: Planned. Depends on: WUI-03.**

Audit/extend existing device discovery, zone config and binding APIs rather than
creating simulator devices. Represent four lines per actual PC, exclusive flower-
fed/VC-fed/empty use, unassigned/conflicting nodes and stable zones grouping PC
outlets. Define reviewed revision-safe bind/retype/replace/reassign/remove rules
with active/queued-work safeguards and preserved historic binding. Address is
mutable metadata, never identity; inventory does not imply multi-PC execution.
Exit: duplicate identities, same-address replacement, capacity boundaries and
grouped routes are explicit; no unqualified mapping admits work.

### WUI-08
**Configuration tree and effective enablement. Priority: P1. State: Planned. Depends on: WUI-04, WUI-06, WUI-07.**

Build S04 tree/editor including first flower on an empty line, counts, device
settings and consistent Valve/Settings children. Separate child configured ON
from parent-inherited effective OFF. Implement line/VC OFF transaction semantics
in owner/config services: reject new admissions, request affected active stop and
queue cancellation, retain pending/readback failure evidence. ON restores only
configured eligibility under existing armed policy. Exit: parent OFF/child ON,
grouped targets, last-flower removal, concurrent edit and running-work races;
no latch clearing, direct run or optimistic physical-stop claim.

### WUI-09
**Manual-dose policy and admission. Priority: P1. State: Planned. Depends on: WUI-03, WUI-07, WUI-08.**

Define a separately revisioned manual policy in existing zone/config services:
supported per-plant/total basis, positive amount, computed total, hard maximum
runtime, budgets, intervals and authority/binding guards. Reuse normal owner
reservation, queue, replay and settlement, not raw pump/valve routes. Persist and
read back using existing safe configuration contracts; format migration requires
an explicit version/capacity review. Exit: moisture-auto target still requests one
manual dose; absent/overflowed policy blocks Start; same request retries never
create a second operation or bypass OFF/shared budgets.

### WUI-10
**Common first-time setup and authority. Priority: P1. State: Planned. Depends on: WUI-04, WUI-06, WUI-08.**

Add resumable W01 checklist to S04 Common Configuration: local access URL/QR,
AP/station and masked credential preserve/replace/clear, controller time/quality/
fixed offset, discovery/mapping, tank/reserve and calibration links. Link detailed
checks to Status with return context; incomplete setup remains disarmed. Review
network/time apply and reconnect without secret echo/log/export; browser time is
only an explicitly reviewed draft. Include deliberate final Arm/re-arm gates.
Exit: fresh empty-cache/offline local access, partial setup/reboot, invalid time,
network conflict and missing prerequisite tests; Wi-Fi never implies ready.

### WUI-11
**Schedule service and preview. Priority: P1. State: Planned. Depends on: WUI-03, WUI-07.**

Extend/qualify the existing recurrence representation, scheduler and saved/draft
inspection for daily, weekdays, anchored every-N-days, monthly with explicit clamp
and multiple unique start times. Review persistent format/capacity before changing
bounded arrays; preserve occurrence identity, no catch-up/replay and schedule
boundaries across reboot/clock edits. Baseline uses fixed UTC offset, not implicit
DST. Preview uses the same service logic as admission and shows windows, scaling,
inhibits and reservations. Exit: month31/February/leap year/N-day anchor/multiple-
time/cross-midnight tests, saved versus draft parity and no duplicate occurrence.

### WUI-12
**Automatic and manual policy editors. Priority: P1. State: Planned. Depends on: WUI-06, WUI-08, WUI-09, WUI-11.**

Move legacy Watering editors into Configuration target Settings. Implement
automatic dose basis/amount, flower multiplier, service-computed total/uncertainty,
runtime/minimum interval/rolling caps, all recurrence fields and authoritative
preview. Keep automatic and manual policy editors independently explicit; neither
silently copies to the other or starts work. Review pending/durable/effective,
off-season/suspension/scale fields and two-browser CAS. Exit: valid recurrence
without amount cannot arm; all service limits/dirty refresh/conflicts are visible;
line cannot select moisture mode and VC-fed line owns no duplicate line policy.

### WUI-13
**Soil calibration and moisture campaigns. Priority: P1. State: Planned. Depends on: WUI-03, WUI-08, WUI-12.**

Implement own-VC soil-sensor selection/identity, dry/wet or actual supported
calibration refs, units/model revision, target and lower trigger validation. Expose
bounded subdose/soak/re-evaluation, campaign volume/runtime/cycle caps and explicit
supported fallback; do not infer soil moisture from ambient humidity or another
VC. Service owns warm-up/stale/quality admission and stops/faults. Exit: equal/
inverted refs, replacement, stale during soak, target never reached and cap/time
boundaries; no continuous-unbounded flow or implicit fallback/campaign from IRG.

### WUI-14
**Control tree, IRG, operation and queue. Priority: P1. State: Planned. Depends on: WUI-04, WUI-06, WUI-08, WUI-09.**

Replace legacy raw controls with S02 read-only tree, no CFG toggles/editors. Offer
one canonical IRG only on eligible flower-bearing commissioned targets; grouped
lines refer to the full shared target, not individual starts. Review fixed manual
amount/runtime/binding/gates with Cancel default; failed/unknown dose blocks Start.
Show accepted/queued/running/stopping and all terminal/uncertain outcomes in W10,
full live FIFO and guarded fresh queued-only cancellation. Persist original intent
for reload/reconnect reconciliation; closing sheets does not stop or re-arm.
Exit: double click, lost START response, replaced row, queue promotion/cancel race,
OFF/unknown gate and grouped duplicate attempts, using actual owner APIs.

### WUI-15
**Home indices, weather and events. Priority: P1. State: Planned. Depends on: WUI-03, WUI-05, WUI-20.**

Implement S01 status/weather/events panels using shared typed presenters. Uptime
is WC/CCU boot-monotonic; tank/accumulator fills distinguish unknown from empty.
Reserve/runtime/charge estimates need qualified model/coverage; zero consumption
is unavailable, external power is not charging. Air pressure, illuminance lux,
ambient relative humidity and temperature use declared range bounds/provenance,
not VC pressure or a fake weather forecast. Recent events use the canonical Logs
source and recorded consumption/outcomes. Exit: absent weather source, independent
source expiry, reboot/clock jump, unknown fill and stale evidence fixtures.

### WUI-16
**Status components and qualified metrics. Priority: P1. State: Planned. Depends on: WUI-03, WUI-05, WUI-07.**

Build S03 indices and PC/VC/WC component lists with stable identity and declared
child aggregation FAIL > WRN > UNK > OK on fresh evidence. Keep freshness,
unsupported capability and last-known health separate; browser disconnect cannot
diagnose a new RS-485/Wi-Fi failure. Resource percentages require service source,
denominator/model and epoch; active time, uptime and cycle count are not merged.
Provide Debug fault/evidence links without extra header controls. Exit: warning-
child aggregate, stale/failed mixtures, missing metric support and replaced device.

### WUI-17
**Detailed checks on Status. Priority: P1. State: Planned. Depends on: WUI-04, WUI-06, WUI-07, WUI-16.**

Complete existing check service contracts before enabling physical phases: presets
draft exact electronic/hydraulic target paths and bounded water/runtime, require
preparation acknowledgement, exclusive owner and fresh reviewed admission. Separate
discovery from physical tests. Show run/step identity, phase/reason and PASS/FAIL/
UNSUPPORTED/SKIPPED/INCOMPLETE, audit/history and reboot interruption. All physical
check stopping uses global STOP, not local browser Cancel. Exit: preset change,
stale consent, occupied owner, failed isolation, partial capability and power/link
loss produce bounded truthful results; setup/Scan links return to origin.

### WUI-18
**Maintenance, tank and shutdown. Priority: P1. State: Planned. Depends on: WUI-04, WUI-06, WUI-08, WUI-17.**

Host priming, distinct water flushing, air blow-out, measured refill/reconciliation
and safe shutdown in Configuration. Implement missing exclusive owner jobs and
shared-ledger accounting only after physical procedure contracts and caps are
defined. Review actual route, effects and preparation; report phase/progress/
isolation/persistence separately. Air runtime is not irrigation water; no checkbox
clears unknown inventory. Shutdown ready requires actual isolation/storage/PSU
evidence; do not promise control of an externally powered PC. Exit: busy, overrun,
stale sensors, STOP, link/power/storage failure and unsupported procedure tests.

### WUI-19
**Advanced settings, backup/import and reset. Priority: P1. State: Planned. Depends on: WUI-06, WUI-08, WUI-12.**

Build role/capability-backed schema editors, whole-candidate validation, hard-limit
explanations and CAS review. Complete strict bounded JSON export/import with
identity/schema/unit/revision checks, full diff, no secrets/active state/history
replacement, atomic commit/disarm and honest durable outcome. Differentiate
network-only reset, irrigation reset, protected history/lifetime counters and
supported service counters. Exit: foreign/corrupt/oversize imports, unsupported
fields, two-browser edit, failed durable commit and reset with active work.

### WUI-20
**Canonical event/retained source and Logs. Priority: P1. State: Planned. Depends on: WUI-03, WUI-05, WUI-07.**

Extend existing bounded retained operation/scalar adapters as needed, preserving
separate authority/pin/coverage guarantees. Define canonical event/operation/test/
step identity, ordering/tie-breaker, typed source/severity/outcome, requested versus
measured/estimated/unknown water and deduped contribution rules. Build S05 indices,
events, retained records/detail and qualified usage; known zero differs from
unavailable, partial-known subtotal is not total consumption. Bound loaded rows,
cursor retries and newest-event handling; query exhaustion is not complete history.
Exit: repeated lifecycle/cumulative rows never double count, invalid time/gaps/
replacement/eviction and malformed evidence remain visible; preserve historic paths.

### WUI-21
**History Operations filters/export. Priority: P1. State: Planned. Depends on: WUI-06, WUI-20.**

Add separate S06 Operations context using the same canonical dataset as Logs.
Supported range/zone/trigger/outcome filters produce one URL/query context and
return link to Logs; failure preserves prior scope visibly. Freeze filter plus
authority/generation/high-water when CSV/JSON is selected, validate every bounded
owner page before offering any file, preserve wide quantities/IDs as exact decimal
strings and formula-safe CSV. Discard failed/conflicting partial assembly. Explicit
retained gaps are different from a truncated download. Exit: maximum-ID export,
concurrent mutation/eviction/source switch, delayed page, bad schema and no false file.

### WUI-22
**Telemetry catalog and query service. Priority: P1. State: Planned. Depends on: WUI-03, WUI-07.**

Audit/extend typed current and retained telemetry to expose stable device/parameter
catalog including offline/retired devices, quantity kinds, canonical units,
supported conversion, calibration revisions, coverage and bounded bucket metadata.
Define common end anchor/half-open UTC bounds and declared rolling/calendar
ranges, min/mean/max/count, quality and gaps. Do not treat all percent/count values
as compatible or physical ring exhaustion as full history. Exit: mixed dimensions,
calibration replacement, unknown time, partial retention, maximum-range pages and
unsupported sources have exact typed outcomes and bounded CPU/memory.

### WUI-23
**History telemetry views and downloads. Priority: P1. State: Planned. Depends on: WUI-06, WUI-22.**

Implement S06 Telemetry Now/History, observation start/stop, scale, selected series
and graph/current Table modes without affecting watering. Add keyboard-readable
Chart Data matching the historical/recent query/buckets/precision/gaps; Current
Values never substitutes for it. Preserve selection on source loss and offer
offline/retired series for history. Freeze visible range/recent window/current
snapshot on format selection; label buckets versus raw samples, schema/quality/
coverage and safe bounded CSV/JSON. Exit: inaccessible or incompatible axes,
paused acquisition, query races, no selection, stale current and failed downloads.

### WUI-24
**Debug diagnostics and faults. Priority: P1. State: Planned. Depends on: WUI-04, WUI-06, WUI-16, WUI-20.**

Host advanced device/link/sensor/power/storage evidence, fault inbox/detail/
acknowledgement, explicit retained-operation-ID lookup and declared diagnostic
counter reset in S07. Status links here; settings link to Configuration and checks
to Status. Preserve active/acknowledged/cleared/requalified/armed distinctions.
No Debug permission bypass, raw unbounded actuator control, world editor or
synthetic truth; protected lifetime counters remain immutable. Exit: hidden-tab
late lookup, foreign authority, typed absence versus storage failure, active fault
acknowledgement and reset ambiguity show evidence without automatic recovery.

### WUI-25
**Debug firmware updates. Priority: P1. State: Planned. Depends on: WUI-03, WUI-04, WUI-06, WUI-24.**

Move existing update code to S07 secondary view and retain current safe capability
refusals. Implement actual WC-CCU/WC-PSU/PC/VC target contracts only with supported
transport/capacity/recovery evidence. Validate manifest/role/hardware/protocol/
version/size, negotiate body/chunk/session limits, report acknowledged bytes and
integrity separate from authenticity. Review staging and activation independently;
supported staging cancel/reconcile is session-bound, never browser-only cleanup.
Observe actual target/boot/running version after reconnect; old/unknown version
is incomplete. Exit: role zero, mismatched image, lost ACK, second client, interrupted
transfer, unsupported PSU/cancel/rollback, power gate and no automatic re-arm.

### WUI-26
**Offline assets, security and deployment. Priority: P1. State: Planned. Depends on: WUI-05, WUI-06, WUI-19, WUI-25.**

Keep static/gzip serving and media/origin tests; package local fonts/icons/charts/
help/QR dependencies without required CDN access. Audit target flash/heap/stack,
response/file/chunk bounds and no unbounded DOM/event storage. Recheck trusted Host,
Origin, LAN opt-in, credentials, mutation/session/CSRF policy and upload/download
content sanitization against the actual deployment threat model. Do not label
loopback/Origin or a passwordless AP as authentication/TLS/Internet protection.
Exit: empty-cache no-Internet load, compressed/MIME serving, malformed/oversize
requests and hostile text/filenames, resource report and explicit deployment gates.

### WUI-27
**Browser, accessibility and locale acceptance. Priority: P1. State: Planned. Depends on: WUI-10 through WUI-26.**

Complete real-browser desktop/tablet/320px portrait/landscape, 200%/400% zoom,
onscreen keyboard, keyboard-only and screen-reader walkthroughs for every S/W
element and mutation review. Verify focus/restoration, errors, dialogs, tree/table,
contrast, non-color states, reduced motion and long EN/RU safety labels. Capture
durable screenshots/traces and console/network failures, not only mocked Node
DOM passes. Exit: all UI-AC-01..16 and UI-AC-19..24 have per-case evidence or
explicit blocked qualification; no missing browser dependency counts as success.

### WUI-28
**Concurrency and target qualification. Priority: P1. State: Planned. Depends on: WUI-27.**

Run multi-client/browser-owner integration through real service paths: concurrent
policy/network edits, delayed SSE/poll/page/write, stop/start/OFF/queue races,
boot/reconnect, retained export generation changes, upload contention and media
failure. Run affected native Werror/sanitizer and unchanged firmware resource gates.
Measure target HTTP/storage/sensor/link/STOP behavior at supported capacity with
existing hardware; unsupported physical observations stay unknown. Exit: separate
host/model/browser/target evidence ledgers, no weakened budgets or fabricated closure,
and explicit blocked gate owners rather than a blanket implemented assertion.

### WUI-29
**Fixed local UI. Priority: P1. State: Planned. Depends on: WUI-03, WUI-04, WUI-10, WUI-13, WUI-17, WUI-18.**

Implement L00-L08 against the same authoritative services: actual panel orientation,
existing seven keys, layout/fonts/QR, key debounce/repeat/idle, navigation/reviews,
local access, delivery, calibration, faults/checks, maintenance and safe shutdown.
Resolve the physical panel/pin and stop-mapping dependencies before enabling a
dependent feature, without adding hardware. Keep local exact-ID stop semantics
distinct from web-only global STOP choice. Exit: UI-AC-17/18 actual-panel, I2C-
failure, key-only, localization, memory and always-reachable protective-control
evidence; browser simulation is not panel/physical qualification.

### WUI-30
**Traceability and release closure. Priority: P1. State: Planned. Depends on: WUI-28, WUI-29, WUI-31.**

Close the WUI-01 element/requirement matrix with source/test/evidence references,
docs/API changes, deployment caveats and `docs/implementing.md` entries. Promote
only requirements whose complete acceptance is met, preserving UI-F-004 historical
baseline and prior static-server/CORS evidence. Record remaining blocked gates in
the relevant requirements/blocked-feature documentation; update changelog and
regenerate STATUS. Exit: no unchecked required element, no unsupported metric
masquerading as qualified, all regression/acceptance artifacts linked and status
generator `--check` clean. Partial delivery is explicitly partial, not all-UI done.

### WUI-31
**Simulator-workbench companion. Priority: P1. State: Planned. Depends on: WUI-02, WUI-03.**

Preserve separate `testui/` authority and the SIM-F-012..015/SIM-T-010..013 backlog.
Implement the existing test-ui window/field contracts, simulated provenance and
read-only/product-command boundaries, reusable deterministic fixtures, isolated
headless replay/artifacts and default/maximum/PC-only topology acceptance. Use
SIM-A01..08 and the required campaign allocation, not invented physical proof.
Product browser tests may use these fixtures but cannot depend on test controls
being compiled into firmware. Exit: independent workbench acceptance/evidence
register; unresolved simulation fidelity is not presented as product qualification.

## Requirement Coverage

These are delivery owners, not assertions that every requirement is unimplemented.
Cross-cutting WUI-02/03/06/26/27/28/30 also apply to every affected feature.

| Requirement | Primary task coverage |
| --- | --- |
| UI-F-001 | WUI-05, WUI-08, WUI-12, WUI-14, WUI-15 |
| UI-F-002 | WUI-03, WUI-04, WUI-14, WUI-16 |
| UI-F-003 | WUI-06, WUI-24 |
| UI-F-004 | Historical implemented baseline; preserve/regress in WUI-01, WUI-05, WUI-30 |
| UI-F-005 | WUI-15 |
| UI-F-006 | WUI-12, WUI-14, WUI-17, WUI-24 |
| UI-F-007 | WUI-09, WUI-11, WUI-12, WUI-13 |
| UI-F-008 | WUI-16, WUI-24 |
| UI-F-009 | WUI-07, WUI-08, WUI-10, WUI-19 |
| UI-F-010 | WUI-18 |
| UI-F-011 | WUI-20, WUI-21 |
| UI-F-012 | WUI-17 |
| UI-F-013 | WUI-25 |
| UI-F-014 | WUI-01, WUI-05, WUI-06, WUI-27 |
| UI-F-015 | WUI-07, WUI-08, WUI-10 |
| UI-F-016 | WUI-11, WUI-12 |
| UI-F-017 | WUI-13 |
| UI-F-018 | WUI-04, WUI-09, WUI-14 |
| UI-F-019 | WUI-04, WUI-24 |
| UI-F-020 | WUI-18 |
| UI-F-021 | WUI-16, WUI-20, WUI-21, WUI-22, WUI-23, WUI-24 |
| UI-F-022 | WUI-17, WUI-25 |
| UI-F-023 | WUI-19 |
| UI-F-024 | WUI-29 |
| UI-F-025 | WUI-05, WUI-06, WUI-27, WUI-29 |
| UI-F-026 | WUI-05, WUI-10, WUI-12, WUI-17, WUI-20, WUI-21, WUI-25 |
| UI-F-027 | WUI-07, WUI-08, WUI-09, WUI-14 |
| UI-T-001 | WUI-20, WUI-21, WUI-22, WUI-23 |
| UI-T-002 | WUI-03, WUI-10, WUI-26 |
| UI-T-003 | Preserve implemented serving; WUI-05, WUI-26 regression |
| UI-T-004 | Preserve implemented HTTP boundary; WUI-03, WUI-26 regression |
| UI-T-005 | WUI-02, WUI-27, WUI-28 |
| UI-T-006 | WUI-03, WUI-07, WUI-16, WUI-25 |
| UI-T-007 | WUI-03, WUI-06, WUI-08, WUI-09, WUI-19 |
| UI-T-008 | WUI-03, WUI-14, WUI-20, WUI-23 |
| UI-T-009 | WUI-19, WUI-21, WUI-23, WUI-25, WUI-26 |
| UI-T-010 | WUI-29 |
| UI-T-011 | WUI-07, WUI-08, WUI-09, WUI-14 |
| UI-T-012 | WUI-03, WUI-15, WUI-16, WUI-24 |
| UI-T-013 | WUI-22, WUI-23 |
| UI-T-014 | WUI-20, WUI-21 |

## Acceptance Ownership

| Acceptance case | Lead task / required evidence |
| --- | --- |
| UI-AC-01 | WUI-01/WUI-27: every W/S entry, element/state and return route |
| UI-AC-02 | WUI-05/WUI-27: responsive navigation and reachable global STOP |
| UI-AC-03 | WUI-06/WUI-27: keyboard/screen reader/EN-RU/local assets |
| UI-AC-04 | WUI-10/WUI-26: setup/network/time/secret and empty-cache access |
| UI-AC-05 | WUI-07/WUI-08: binding/replacement/reassignment and work guards |
| UI-AC-06 | WUI-11/WUI-12: recurrence boundary/preview/no-catch-up |
| UI-AC-07 | WUI-13: calibration/own sensor/campaign/fallback boundaries |
| UI-AC-08 | WUI-09/WUI-14: fixed manual dose/identity/admission/reconciliation |
| UI-AC-09 | WUI-04/WUI-18/WUI-24: observed stop/uncertainty/re-arm |
| UI-AC-10 | WUI-03/WUI-28: transport/source freshness/boot/delayed response |
| UI-AC-11 | WUI-18: physical maintenance/ledger/shutdown gates |
| UI-AC-12 | WUI-20/WUI-21/WUI-23: coverage/pins/typed retained data/export |
| UI-AC-13 | WUI-17: reviewed bounded checks and honest run results |
| UI-AC-14 | WUI-25: actual target/session/activation/running-version evidence |
| UI-AC-15 | WUI-06/WUI-12/WUI-19: schema/CAS/conflict/durable state |
| UI-AC-16 | WUI-19: import/reset/secret/protected history safety |
| UI-AC-17 | WUI-29: actual panel/keys/pins/memory/failure qualification |
| UI-AC-18 | WUI-29: all L00-L08/LED/buzzer/localization/protection |
| UI-AC-19 | WUI-05: approved shell/context/route/header/global STOP |
| UI-AC-20 | WUI-08/WUI-09/WUI-14: grouped topology/effective OFF/manual policy |
| UI-AC-21 | WUI-16/WUI-17: metric evidence/aggregation/detailed checks |
| UI-AC-22 | WUI-20/WUI-21: canonical usage/filter handoff/atomic export |
| UI-AC-23 | WUI-22/WUI-23: retained series/dimensions/equivalent chart data |
| UI-AC-24 | WUI-24/WUI-25: separate Debug authority and firmware proof |

## Service And Qualification Gates

| Gate | Owner task / prerequisite | Required before enablement |
| --- | --- | --- |
| Stable/grouped zone and effective OFF | WUI-07/WUI-08; SYS/WC/PC/VC configuration/owner contracts | Exact scope/revision, active/queued effects and durable readback |
| Manual dose policy | WUI-09; existing admission/budget/store services | Independently configured dose/runtime, stable identity and replay-safe bounded request |
| Multi-start/monthly recurrence | WUI-11; configuration/scheduler/storage | Capacity/version review, same authoritative preview and occurrence identity |
| Qualified peripheral/estimate metrics | WUI-03/WUI-16; actual source/model | Source/epoch/unit/quality and denominator/consumption coverage, or unavailable |
| Hydraulic checks/maintenance | WUI-17/WUI-18; owner/ledger/procedure/hardware | Reviewed paths/caps/exclusivity/STOP/isolation; no client-only consent substitute |
| Retained records and telemetry | WUI-20/WUI-22; FLS/data/API ownership | Exact source/pin/coverage contracts, no false complete archive |
| Device firmware, especially PSU | WUI-25; actual target bootloader/link | Supported transport/manifest/limits/power/recovery/observed version |
| Production access/session policy | WUI-03/WUI-26; deployment/security owners | Actual auth/session/CSRF/exposure policy, not Origin/loopback-as-auth |
| Physical local display | WUI-29; existing panel/pins/key mapping | Approved orientation/stop mapping/drivers and actual measurements |
| Target memory/latency/media | WUI-26/WUI-28/WUI-29; hardware/resource ledger | Existing immutable budgets and qualified limits, no hardware expansion |

## Verification Commands And Evidence

The commands below are implementation-time gates, **not commands executed for
this planning request**. Their entry points are taken from `CMakePresets.json`,
`tests/CMakeLists.txt`, `webui/package.json` and the Playwright configurations.
Check installed toolchain/browser dependencies and available isolated ports first.
Missing prerequisites or skipped required scenarios remain open gates, not passes.

From the repository root, configure/build the normal host/simulation preset, which
also invokes the firmware resource gate when target building is enabled:

```bash
cmake --preset sim
cmake --build --preset sim
ctest --test-dir build/host --output-on-failure
```

For focused frontend/service regressions after the build:

```bash
ctest --test-dir build/host -R 'test_browser_|test_webui_serve|test_wc_api|test_configuration_api|test_operation_api' --output-on-failure
ctest --test-dir build/host -R 'test_config_service|test_scheduler|test_moisture|test_ccu_runtime|test_watering_loop|test_check_coordinator|test_operation_query' --output-on-failure
```

Use the registered CTest commands for owner-backed Node cases: their configured
server path/environment matters. A direct `node --test` mocked-DOM pass alone
does not establish the corresponding actual-server/browser acceptance.

From `webui/`, after the existing development dependencies and browser are
available and obsolete assertions are corrected by WUI-02:

```bash
npm test
npm test -- --config=playwright.boundary.config.js
WEBUI_ISOLATED_TESTS=1 npm test -- tests/watering.spec.js
```

The ordinary Playwright launcher uses ephemeral storage and ports 18080/18081
by default, Chromium and a 1280x800 viewport. It is not the required commissioned-
owner or mobile matrix by itself. Extend fixtures/projects in WUI-02/WUI-27 for
actual owner, 320px/tablet, orientation, zoom, locale and failure scenarios. Respect
the isolated suite's own fixture/server lifecycle rather than pointing it at an
operator's running controller. `WEBUI_SERVER_BINARY`, `WEBUI_WC_PORT` and
`WEBUI_SIM_PORT` are existing launcher overrides; preserve bounded cleanup.

If the Arm toolchain is unavailable, an explicitly reported host-only configure
may use `cmake --preset sim -DIRR_BUILD_TARGET=OFF`. This is a separate limited
evidence lane, not a way to pass WUI-26/28/29 resource/target gates. Restore the
normal target-enabled configuration for final qualification. Use the existing
project sanitizer workflow for modified native services; capture exact flags,
excluded cases, failures and artifacts rather than repeating historical counts.

Debug normally serves source assets; non-Debug normally minifies/gzips via
`webui/CMakeLists.txt` and `tools/minify.py`. The current pipeline emits HTML/CSS/JS;
prefer inline SVG initially, or explicitly extend asset copying/MIME/gzip tests
before adding separate images/fonts. Qualify both source and compressed assets.

For each package, record requirement/element IDs, source revision, exact commands,
fixture/boot/authority context, expected versus actual results, screenshots/traces
and artifact locations. Record mocks, live host service, simulator model, actual
browser, actual panel and physical hydraulic evidence separately. Do not retain
secrets in artifacts or use temporary screenshots as the sole durable evidence.

For documentation/status closure from the repository root:

```bash
python3 tools/requirements_status.py
python3 tools/requirements_status.py --check
git diff --check
```

### Definition Of Done

Each WUI package needs its described deliverables, positive/negative/concurrency
regressions, evidence and exit criteria, plus every applicable source element
checked in WUI-01. Capability-disabled placeholders are interim delivery, not
completion of missing required service functionality. A blocked target subcase
is listed separately and cannot silently turn a complete requirement green.
Requirement completion also follows `requirements/README.md`: implementation
references, acceptance, `docs/implementing.md`, requirement evidence/status,
changelog and regenerated STATUS. Keep task P1 even while blocked; execute other
dependency-ready P1 tasks without relaxing the blocked gate.

## Historical Audit: 2026-12-05

The following sections preserve the earlier audit and verified slices. Their
nine-section names, proposed exact-operation web STOP and old execution order are
**historical, superseded instructions**, not the current backlog or requirements.

## Evidence And Limits

On 2026-12-05, the requested server on port 8080 was stopped. An isolated,
ephemeral simulator with `configs/simui_topology.json`, no control profile and
no persistent media was run on ports 18080/18081, then stopped. Chromium captured
full-page screenshots of all nine product sections at the browser's desktop
viewport. Files: `/tmp/kilo/ui-audit-{dashboard,control,watering,diagnostics,configuration,maintenance,history,system-checks,updates}.png`.
These temporary files are not durable project evidence. The comparison uses those
screens, current source, [screen specification](../requirements/webui/screen-specification.md)
and [UI requirements](../requirements/webui/functional.md). Data are simulator
observations, not physical measurements. No mutations, mobile, accessibility,
commissioned-owner or target hardware scenarios were exercised. An unavailable
owner, empty history, or disabled feature in this fixture is not itself proof of a
missing implementation; source and full acceptance criteria determine gaps.

## Gap Inventory

| Area and requirements | Observed state / remaining gap | Dependencies and acceptance |
| --- | --- | --- |
| Shell and Dashboard, W00/W05; UI-F-001/002/003/004/005/014/025, UI-T-002/003/004/005/006/008 | Nine sections and basic status render; no zone-centric overview or visible simulator provenance in captured dashboard. Durable notifications, localization selection, source-quality, stale/invalid/unsupported states and accessible responsive interaction need completion or qualification. | Capabilities and authoritative observations; verify W00/W05, UI-AC-01..04/10 across devices; do not invent reserve or VC pressure. |
| Setup, inventory and topology, W01-W04; UI-F-009/015 | Configuration shows WiFi, discovered network and unavailable owner zones; setup checklist, full time provisioning and real-device mapping/replacement/reassignment workflows are not complete. | Commissioned identity, capability, revision/CAS, disarm and active-work safeguards. UI-AC-04/05; never create virtual devices in product UI. |
| Policy and scheduling, W06-W08; UI-F-007/016/017 | Watering provides structured owner policy, draft inspection and saved preview, but required zone cards, complete schedule interaction, calibration/campaign explanation and contextual review remain incomplete. | Service projection, calibration and source-specific limits; UI-AC-06/07/15; no unapproved fallback. |
| Manual, queue and recovery, W09-W11; UI-F-006/018 | Existing controls, manual owner path, queue and STOP/ABORT are partial. Complete lifecycle, command identity and uncertainty, actionable inhibits, dirty-form-safe protective controls and deliberate audited re-enable. | Authoritative owner, persistent identity and qualified isolation; UI-AC-08..10. Acknowledgement is not physical closure. |
| Faults and diagnostics, W12/W13/W17; UI-F-008/019/021 | Captured diagnostics offers inventory, sensors and retained-ID lookup but not the complete fault inbox, device drill-down and scoped evidence/acknowledgement/recovery contract. | Fault service, trustworthy identity, source freshness and recovery policy; UI-AC-09/10. |
| Maintenance and power, W14/W15; UI-F-010/020 | The captured owner-mode page explicitly says fill/prime/blowout/load are unsupported and ledger unavailable. Complete bounded workflows, conservative tank accounting, progress and safe shutdown only when services support them. | Exclusive owner, qualified ledger, physical isolation and PSU/shutdown contracts; UI-AC-11. Unsupported actions stay disabled and explained. |
| History and telemetry, W16/W18; UI-F-011/021, UI-T-001/009 | Basic history, scalar usage and chart controls exist; complete typed owner evidence, accessible table/chart, source coverage, pinned multi-page/export and merged/archive semantics remain incomplete. | Bounded typed history, storage, clock/quality and export contracts; UI-AC-12; no inferred complete consumption. |
| Checks and updates, W19/W20; UI-F-012/013/022 | Captured pages expose simple check and upload/activate controls. Full scope, evidence, cancellation, target selection, actual observed version and recovery workflows require completion. | Check owner and explicit hydraulic authorization; update target/capability, image verification and recovery contracts. UI-AC-13/14; no invented authenticity or rollback. |
| Settings, backup and reset, W21-W23; UI-F-023/014 | Configuration lacks full capability-backed diagnostic settings and backup/import/reset review; shared confirmation, conflict, help and failure patterns need complete coverage. | Revision-safe service APIs, validated import, disarm, secret protection and scope-specific reset; UI-AC-15/16. |
| Fixed local UI, L00-L08; UI-F-024, UI-T-010 | Not observable in browser snapshots. Required seven-key/display workflows and target qualification remain planned. | Existing display/keys only, panel/stop-mapping decisions, driver, memory and hardware qualification; UI-AC-17/18. |
| Simulator UI; SIM-F-012..015, SIM-T-010..013 | Separate test workbench and scenarios exist, but full authority/provenance, fixture editing, campaign/artifact and fidelity acceptance remain open. Not audited by these product screenshots. | Simulator-only controls; isolated reproducible fixtures, trace oracles and provenance; never present synthetic values as product readings. |

The legacy UI-F-006/007/010/011/012 full statuses were corrected to planned on
2026-12-05: their owner-mode and typed-history acceptance exceeds demonstrated
legacy component slices. Source metadata and changelog retain the distinction;
existing verified slices remain useful but do not establish full compliance.

## First Safety Findings

Address and regression-test these source-confirmed hazards before enabling the
affected actions; the snapshot visit did not execute mutations.

1. **Firmware target identity:** `webui/js/sections/updates.js:3-6,127-129`
   maps PC to zero then uses `|| 2`, so selecting PC sends the WC-CCU role.
   Preserve zero explicitly, reject unknown roles, verify exact target/role and
   require review before upload/activation. UI-F-013/022; UI-AC-14.
2. **Update transfer and cancellation:** `updates.js:135-143,160-164` assumes
   32768-byte chunks and resets only browser state on Cancel; the HTTP body bound
   is 4096 bytes (`shared/net/http.h`). Negotiate supported limits, reject or
   disable unsupported cancellation, and report staged versus activated/observed
   versions without false success. UI-T-009; UI-AC-14.
3. **Hydraulic check consent:** the Maximum preset includes hydraulics and sends
   immediately (`webui/js/sections/system-checks.js:6-9,46-50,69-73`). Require
   explicit preparation and scoped authorization before any hydraulic check;
   unsupported owner/backend paths stay disabled. UI-F-022; UI-AC-13.
4. **Evidence labeling:** `webui/js/components/log-list.js:53-62` shows every
   scalar under volume and treats valid time as OK, although event and telemetry
   records are not delivery outcomes. Render typed value/channel/quality and
   unknown outcome honestly. Dashboard/diagnostic code can also render a VC
   pressure field if provided; enforce hardware-capability/provenance gating, not
   a presumed installed sensor. UI-F-005/008/021; UI-T-006; UI-AC-12.
5. **Global safety access:** the global shell in `webui/index.html:11-31` has no
   persistent operation/safety strip; STOP and ABORT are in the Watering section
   (`webui/js/sections/watering.js:487-518`). Add exact-target STOP and ABORT_ALL
   access from every section with honest stale/dispatch/uncertainty states. Never
   automatically retarget an operation when the queue advances. UI-F-014/018/025;
   UI-AC-02/08/09. Maintain availability through dirty forms and dialogs.

Further source-specific acceptance work includes explicit controller-clock source
and quality instead of unlabeled browser time (`webui/js/app.js:38-56`), reviewed
manual start/arm scope (`watering.js:446-485`), typed chart tables and distinct
query failures (`history.js:413-445,509-525`), actual locale selection and draft
preservation (`i18n.js`), and bounded, capability-gated legacy actuator controls
(`control.js`). Each depends on the corresponding authoritative service; an
unsupported path must not be made operational through client-only safeguards.

## Execution Plan

### Progress: 2026-12-05

- Firmware UI now restricts the host model to its supported WC-CCU target and
  256-byte image limit, validates byte acknowledgements, requires separate
  reviews, blocks uncertain replay and explicitly disables unsupported targets
  and cancellation. The begin/activate HTTP JSON lengths were also corrected and
  verified over a socket. Production updating, device targeting and recovery remain
  open; no authenticity, physical activation or running version is implied.
- Global ABORT is available from the shell; exact-target global STOP remains
  disabled until an atomic authority-and-operation fence exists. Check presets
  now create reviewed drafts and hydraulics stay disabled pending a scoped, bounded
  service. Legacy raw energizing controls are disabled without a qualified bounded
  capability; protective off paths remain available.
- Scalar logs distinguish time/sample quality from unknown delivery outcome; VC
  pressure is suppressed without a trustworthy capability/provenance contract.
  Telemetry distinguishes failed from empty and supplies a bucket table. These
  changes are slices, not full fault/history or accessibility acceptance.
- Werror native CTest passed 225/225, including the socket update regression and
  five newly registered UI suites; four target resource gates passed with unchanged
  image sizes. Browser smoke on an uncommissioned isolated simulator visited all
  nine sections; global ABORT was visible and global exact STOP disabled. No
  physical mutation was executed. A separate mocked browser check covered 320px
  and desktop; full mobile, screen-reader, localization and hardware acceptance
  remain open. New explanatory strings are English-only.

1. **Immediate safety containment and baseline.** Address the five findings above,
   or explicitly disable affected actions until safe, without weakening backend
   fences. Map each W00-W23, L00-L08 and applicable simulator
   window and UI-F/UI-T requirement to code, supported services, missing work,
   evidence and tests. Audit legacy implemented statuses. Capture reproducible
   commissioned and uncommissioned fixtures without seeding real authority.
2. **Safe common shell and interaction.** Implement provenance, capability and
   freshness states; accessible navigation, shared errors, draft/conflict/review
   patterns and visible protective controls. Test disconnect, stale, reconnect,
   keyboard, screen reader and supported locales before adding mutation workflows.
3. **Commission and operate.** Complete W01-W11: setup, real inventory/topology,
   zone configuration and schedule/moisture forms, manual lifecycle, queue,
   targeted STOP, ABORT and deliberate recovery. Build missing owner APIs and
   safety gates first; keep unsupported actions visibly unavailable.
4. **Explain and service.** Complete W12-W18 and W21-W23: fault inbox, diagnostics,
   maintenance/tank/power, qualified history/telemetry, settings and reviewed
   backup/import/reset. Preserve known/unknown and commanded/physical evidence.
5. **Checks and updates.** Complete W19/W20 only against supported check/update
   services, with actual scoped outcomes and failure/recovery evidence. Gate
   unimplemented target roles and do not infer authenticity from integrity alone.
6. **Local and simulator interfaces.** Implement and qualify L00-L08 on the
   existing hardware; complete test workbench UI against SIM requirements in a
   separate authority domain. Resolve documented decisions before dependent work.
7. **Acceptance and status.** Run UI-AC-01..18 as applicable: real-browser
   desktop/tablet/320px, orientation/zoom, keyboard/screen reader, EN/RU,
   offline/reconnect, multi-client concurrency, negative/safety and real-service
   integration. Run fixed-display/physical tests only on qualified hardware. Record
   evidence and remaining gaps against stable requirement IDs; update source
   statuses only when their complete acceptance is met, then regenerate STATUS.

Each phase may be split into independently tested slices. Prioritize safety and
available unblocking work within the UI backlog; no ordering here authorizes
hardware expansion, new sensors, unsafe fallback, automatic operation replay,
unapproved policy, or relaxation of existing storage and firmware budgets.
