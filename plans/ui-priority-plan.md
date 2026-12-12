# UI Gap And Implementation Plan

Updated: 2026-12-06. **Execution has started with a partial baseline; no WUI
package has completed. Every WUI task remains P1 / first priority.** The task
register records partial progress, planned work, and blocked qualification.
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
7. Tasks remain incomplete until their full exit criteria are implemented and
   verified; Partial records narrower progress, and Blocked identifies unmet
   prerequisites. Do not mark an entire requirement complete because one component
   or host-only scenario passes.

## P1 Task Register

All rows are implementation work, including analysis,
contracts, integration and qualification needed for delivery. The task IDs are
plan-local and do not replace stable UI-F/UI-T, W/L or legacy GP identifiers.

| Task | P1 work package | Depends on | State |
| --- | --- | --- | --- |
| [WUI-01](#wui-01) | Baseline, element coverage and capability/gate register | None | Partial |
| [WUI-02](#wui-02) | Reproducible service/browser fixtures and regression baseline | WUI-01 | Partial |
| [WUI-03](#wui-03) | Typed projections, freshness and safe shared API contracts | WUI-01, WUI-02 | Partial |
| [WUI-04](#wui-04) | Global ABORT_ALL and explicit re-arm lifecycle | WUI-03 | Partial |
| [WUI-05](#wui-05) | Seven-screen shell and route migration | WUI-03, WUI-04 | Partial |
| [WUI-06](#wui-06) | Shared reviews, drafts, conflicts, localization and help | WUI-03, WUI-05 | Partial |
| [WUI-07](#wui-07) | Commissioned topology/group-binding service contracts | WUI-03 | Partial |
| [WUI-08](#wui-08) | Configuration tree and hierarchical effective enablement | WUI-04, WUI-06, WUI-07 | Partial |
| [WUI-09](#wui-09) | Independent manual-dose policy and bounded admission | WUI-03, WUI-07, WUI-08 | Partial |
| [WUI-10](#wui-10) | Common Configuration setup, network/time and arm review | WUI-04, WUI-06, WUI-08 | Partial |
| [WUI-11](#wui-11) | Complete schedule service and authoritative preview | WUI-03, WUI-07 | Partial |
| [WUI-12](#wui-12) | Automatic/manual policy and schedule editors | WUI-06, WUI-08, WUI-09, WUI-11 | Partial |
| [WUI-13](#wui-13) | Own-sensor calibration and bounded moisture campaigns | WUI-03, WUI-08, WUI-12 | Partial |
| [WUI-14](#wui-14) | Control IRG tree, lifecycle, queue and reconciliation | WUI-04, WUI-06, WUI-08, WUI-09 | Partial |
| [WUI-15](#wui-15) | Home status indices, weather and recent events | WUI-03, WUI-05, WUI-20 | Partial |
| [WUI-16](#wui-16) | Status component health and qualified metrics | WUI-03, WUI-05, WUI-07 | Partial |
| [WUI-17](#wui-17) | Detailed bounded checks on Status | WUI-04, WUI-06, WUI-07, WUI-16 | Blocked |
| [WUI-18](#wui-18) | Maintenance, tank reconciliation and safe shutdown | WUI-04, WUI-06, WUI-08, WUI-17 | Blocked |
| [WUI-19](#wui-19) | Advanced configuration, backup/import and reset | WUI-06, WUI-08, WUI-12 | Partial |
| [WUI-20](#wui-20) | Canonical retained/event evidence and Logs/usage | WUI-03, WUI-05, WUI-07 | Partial |
| [WUI-21](#wui-21) | History Operations filters and atomic export | WUI-06, WUI-20 | Partial |
| [WUI-22](#wui-22) | Typed retained-series catalog, ranges and bucket service | WUI-03, WUI-07 | Partial |
| [WUI-23](#wui-23) | History telemetry graph, tables and visible-scope downloads | WUI-06, WUI-22 | Partial |
| [WUI-24](#wui-24) | Debug diagnostics, fault inbox and retained-ID lookup | WUI-04, WUI-06, WUI-16, WUI-20 | Partial |
| [WUI-25](#wui-25) | Debug firmware contracts and complete update workflow | WUI-03, WUI-04, WUI-06, WUI-24 | Blocked |
| [WUI-26](#wui-26) | Offline packaging, asset budgets and security qualification | WUI-05, WUI-06, WUI-19, WUI-25 | Partial |
| [WUI-27](#wui-27) | Full browser/accessibility/localization acceptance | WUI-10 through WUI-26 | Blocked |
| [WUI-28](#wui-28) | Concurrency, failure, resource and target qualification | WUI-27 | Blocked |
| [WUI-29](#wui-29) | Fixed local-display implementation and qualification | WUI-03, WUI-04, WUI-10, WUI-13, WUI-17, WUI-18 | Blocked |
| [WUI-30](#wui-30) | Evidence, traceability, status and release closure | WUI-28, WUI-29, WUI-31 | Blocked |
| [WUI-31](#wui-31) | Separate simulator-workbench UI and fixture acceptance | WUI-02, WUI-03 | Partial |

WUI-27's range means every task from WUI-10 to WUI-26 inclusive, not a task ID.
WUI-28 may produce independent host and blocked target evidence packages; a
missing target lab does not prevent independent read-only/browser work. WUI-30
cannot claim full UI completion while required qualification remains blocked.

"Partial" means a concrete, scoped slice has evidence in this plan or its linked
coverage ledgers; that evidence may describe uncommitted working-tree changes.
No "Partial" task is complete, and its remaining safety/capability/physical
gates are not cleared by host-only evidence.

## Code Baseline And Integration Map

Read-only implementation assessment: 2026-12-06. These are existing reuse points
and observed limits, not new APIs, approved limit increases or executed-test results.
Revalidate them in WUI-01 before changing code. Paths in the next table are relative
to the repository root; browser test filenames are relative to `webui/tests/`.

| Work packages | Existing source areas / reuse | Required implementation or extension | Regression starting points |
| --- | --- | --- | --- |
| WUI-01, WUI-02 | `webui/tests/`, `tests/CMakeLists.txt`, `configs/`, `webui/playwright.config.js` | Element/API/test inventory; isolated commissioned-owner fixtures as well as current uncommissioned launcher; obsolete seeded browser assertions replaced | `acceptance.spec.js`, `boundary.spec.js`, `watering.spec.js`; existing actual-server native suites |
| WUI-03 | `webui/js/api.js`, `webui/js/state.js`, `controllers/wc/api/wc_api.{c,h}`, `controllers/wc/api/control_run_api.c` | Typed capabilities/observations and controller epoch/offset; preserve one-shot SSE resnapshots, monotonic expiry and generation guards | `api.node.cjs`, `live_status.node.cjs`, `evidence.node.cjs`; `test_wc_api`, `test_control_run_api` |
| WUI-04 | `webui/js/components/safety-controls.js`, `webui/js/sections/control.js`, `apps/control_owner.cpp` | Qualify shared footer abort, retaining strict empty body/deadlines/dedup/no replay; move clean-run/recovery review to Cfg; retain backend/local exact-stop semantics | `safety_controls.node.cjs`, `control.node.cjs`; `test_clean_control_http`, `test_idle_recovery_http` |
| WUI-05, WUI-06 | `webui/index.html`, `webui/style.css`, `webui/js/app.js`, `webui/js/components/header.js`, `webui/js/i18n.js`, `webui/js/components/help-popover.js` | Router/secondary-view lifecycle, bottom shell, readable compact time, W23 shared interaction/locale support | Shell browser routes/focus checks; `boundary.spec.js`, `live_status.node.cjs` |
| WUI-07, WUI-08 | `webui/js/sections/configuration.js`, `controllers/wc/api/configuration_api.c`, `shared/data/config_service.{c,h}`, owner/runtime configuration projections | Real discovery/binding/detachment, grouped-target and line-enable model; revision-safe tree editor; no simulator topology writes | `test_configuration_api`, `test_config_service`; `network.node.cjs`, `watering.node.cjs` |
| WUI-09, WUI-14 | `webui/js/sections/watering.js`, `webui/js/sections/control.js`, `webui/js/components/owner-queue.js`, `controllers/wc/api/operation_api.c`, `controllers/wc/ccu/ccu_runtime.cpp`, `apps/control_owner.cpp` | Extract reusable intent controller and queue, separate durable manual policy/admission from automatic mode; new read-only tree presentation | `watering.node.cjs`, `queue.node.cjs`, `watering.spec.js`; `test_operation_api`, `test_live_queue_http`, `test_host_owner_http` |
| WUI-10 | `webui/js/sections/configuration.js`, network/provisioning API, owner clean-open/recovery paths | Compose existing independently failing network/provisioning cards with disarmed setup/check/calibration/Arm flow | `network.node.cjs`, `control.node.cjs`; configuration/control/host-owner suites |
| WUI-11, WUI-12 | `shared/control/scheduler.c`, `shared/data/config_service.{c,h}`, `controllers/wc/ccu/ccu_runtime.cpp`, `controllers/wc/api/configuration_api.c`, `webui/js/sections/watering.js` | Extend current single recurrence/hour/minute representation; migrate structured policy/validation/explanation/preview into Cfg | `test_scheduler`, `test_config_service`, `test_ccu_runtime`, `test_watering_loop`, `watering.node.cjs` |
| WUI-13 | `shared/control/moisture.c`, `controllers/wc/ccu/watering_loop.cpp`, zone/configuration APIs and Cfg editor | Supported calibration/source binding, campaign limits, sensor validity/soak explanation and forms | `test_moisture`, `test_watering_loop`, `test_ccu_runtime`; new calibration browser cases |
| WUI-15 | `webui/js/sections/dashboard.js`, `webui/js/components/status-card.js`, `webui/js/components/log-list.js`, typed current/environment projections | Reuse independent reads/validity formatting; qualify estimates and ambient sources before rendering values | `evidence.node.cjs`, `test_wc_api`; new Home/unknown-source browser cases |
| WUI-16, WUI-17 | `webui/js/sections/diagnostics.js`, `webui/js/sections/system-checks.js`, `controllers/wc/ccu/check_coordinator.cpp`, `controllers/wc/ccu/check_run_c_api.cpp` | New Status composition; component health/metric metadata; actual owner-compatible bounded checks, not enabling currently blocked hydraulics | `diagnostics.node.cjs`, `system_checks.node.cjs`, `test_check_coordinator`, `test_wc_api` |
| WUI-18 | `webui/js/sections/maintenance.js`, `shared/control/maintenance.c`, owner/ledger and shutdown services | Relocate UI, then implement missing reviewed owner jobs/procedures with water/air accounting; current owner view is read-only | `test_host_control_service`, `test_ccu_runtime`; maintenance/ledger regression and new reviewed-job browser cases |
| WUI-19 | `webui/js/sections/configuration.js`, configuration service/API, existing zone JSON import and durable publication | Zone-set backup/import and scoped reset per the WUI-19 decision; do not describe it as a whole-system backup | `test_configuration_api`, `test_config_service`, `network.node.cjs`; new import/reset browser cases |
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

- The working-tree `/status` contract includes controller epoch/offset as well as
  clock validity/source/age. The header uses that anchor with monotonic freshness;
  WUI-03/05 still must qualify the complete clock and stale-presentation contract.
  The browser clock is not a substitute.
- The working-tree zone schema and API include independent manual dose/basis/runtime
  and bounded multiple start times, with older-schema recovery. WUI-08/09/11/12
  still need complete enablement, admission, editor, preview and migration
  qualification; these fields do not by themselves close those workflows.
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

These are recommended dependency-ready slices within P1, not three-task limits
or lower priorities.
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
**Baseline, element coverage and gate register. Priority: P1. State: Partial. Depends on: none.**

Inventory every S01-S07 element/feature, W00-W23 and L00-L08 against actual code,
API, persistence and tests; classify supported/partial/missing/blocked. Reconcile
historical nine-section evidence without deleting tests or falsely reopening
implemented static-server/CORS components. Record hardware/approval dependencies
with an owning service, exact missing contract, safe disabled state and exit test.
Outputs: traceability checklist and contract/gate list maintained with implementation
evidence. Exit: no screen button, required metric or secondary route lacks an owner.

### WUI-02
**Reproducible fixtures and test baseline. Priority: P1. State: Partial. Depends on: WUI-01.**

Create isolated uncommissioned, commissioned/disarmed, armed-eligible, active/
queued, faulted/stale/offline and retained-history browser fixtures. Include default
and maximum supported inventory, grouped PC outlets and a retired/replaced device.
Reuse existing Node/native fixtures and actual-server harnesses; no test grants
real physical authority or shares live persistent media. Capture current route,
request and rendering behavior before migration. Exit: deterministic seeds, bounded
cleanup/ports, a failure artifact and explicit distinction between mocks and live APIs.

### WUI-03
**Typed projections and shared API safety. Priority: P1. State: Partial. Depends on: WUI-01, WUI-02.**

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
**Global abort and re-arm. Priority: P1. State: Partial. Depends on: WUI-03.**

Reuse owner ABORT_ALL and reconciliation, independent of form validation/storage/
clock/ordinary readiness. Display dispatch pending, accepted, stopping, terminal,
isolation evidence and uncertainty without equating ACK to closure. Preserve same
abort intent on an ambiguous retry; clear owned queue and show suspension latch.
The identified web exact-operation stop affordances were removed; retain backend/
local semantics and guarded queued-only cancel, and qualify the global-only path.
Resolve the legacy checks cancel contract separately. Add Configuration's explicit
readiness-gated re-arm review; ON/close/reconnect/acknowledge cannot re-arm.
Exit: delayed ACK, offline, modal, dirty form, keyboard and queued/active race tests
show reachable global STOP and no automatic restart or mutation replay.

### WUI-05
**Shell and route migration. Priority: P1. State: Partial. Depends on: WUI-03, WUI-04.**

Change `webui/index.html`, `webui/style.css`, router/bootstrap and header to Home01
plus six bottom destinations and pinned global STOP. Only the brand is interactive
in the header. Compact controller time never becomes browser time; preserve full
accessible values and stale quality. Map actual historical Watering/Maintenance/
Checks/Updates/Diagnostics routes to approved secondary views without duplicate
authorities, losing target/query context or discarding dirty drafts. Exit: Back/
Forward/deep-link/invalid-route/reload and 320px tests, one active destination on
02-07 and none on Home, no hidden safety control or horizontal page scroll.

### WUI-06
**Shared interaction, localization and help. Priority: P1. State: Partial. Depends on: WUI-03, WUI-05.**

Extract/reuse W23 review/conflict/error/status patterns with default Cancel,
focus containment/restoration and explicit global safety exception. Preserve dirty
drafts across live refresh/language changes; whole-candidate validation, field
errors and authoritative CAS readback separate draft/accepted/durable/effective.
Every mutation has single-intent pending/uncertain reconciliation and no hidden
POST retry. Complete EN/RU dictionaries, safe fallback, local contextual help,
units, non-color status and screen-reader labels. Exit: two-client conflict,
hidden-tab delayed readback, missing-translation and keyboard tests pass.

Working-tree slice: the shared help helper cleans up listeners on replacement
and route exit, associates its description with the trigger, closes on focus
departure and keeps long text in document flow. Node and isolated Chromium tests
cover the helper; the browser fixture uses a stub safety control. Legacy
Watering now has localized mode, schedule and per-line descriptions, and the
owner editor has policy and recurrence help that distinguishes saved preview
from moisture-window forecasts. Mounted fixture tests cover locale changes and
draft preservation; broader screen-reader and real-device acceptance remain open.

### WUI-07
**Commissioned topology contracts. Priority: P1. State: Partial. Depends on: WUI-03.**

Audit/extend existing device discovery, zone config and binding APIs rather than
creating simulator devices. Represent four lines per actual PC, exclusive flower-
fed/VC-fed/empty use, unassigned/conflicting nodes and stable zones grouping PC
outlets. Define reviewed revision-safe bind/retype/replace/reassign/remove rules
with active/queued-work safeguards and preserved historic binding. Address is
mutable metadata, never identity; inventory does not imply multi-PC execution.
Exit: duplicate identities, same-address replacement, capacity boundaries and
grouped routes are explicit; no unqualified mapping admits work.

### WUI-08
**Configuration tree and effective enablement. Priority: P1. State: Partial. Depends on: WUI-04, WUI-06, WUI-07.**

Build S04 tree/editor including first flower on an empty line, counts, device
settings and consistent Valve/Settings children. Separate child configured ON
from parent-inherited effective OFF. Implement line/VC OFF transaction semantics
in owner/config services: reject new admissions, request affected active stop and
queue cancellation, retain pending/readback failure evidence. ON restores only
configured eligibility under existing armed policy. Exit: parent OFF/child ON,
grouped targets, last-flower removal, concurrent edit and running-work races;
no latch clearing, direct run or optimistic physical-stop claim.

### WUI-09
**Manual-dose policy and admission. Priority: P1. State: Partial. Depends on: WUI-03, WUI-07, WUI-08.**

Define a separately revisioned manual policy in existing zone/config services:
supported per-plant/total basis, positive amount, computed total, hard maximum
runtime, budgets, intervals and authority/binding guards. Reuse normal owner
reservation, queue, replay and settlement, not raw pump/valve routes. Persist and
read back using existing safe configuration contracts; format migration requires
an explicit version/capacity review. Exit: moisture-auto target still requests one
manual dose; absent/overflowed policy blocks Start; same request retries never
create a second operation or bypass OFF/shared budgets.

### WUI-10
**Common first-time setup and authority. Priority: P1. State: Partial. Depends on: WUI-04, WUI-06, WUI-08.**

Add resumable W01 checklist to S04 Common Configuration: local access URL/QR,
AP/station and masked credential preserve/replace/clear, controller time/quality/
fixed offset, discovery/mapping, tank/reserve and calibration links. Link detailed
checks to Status with return context; incomplete setup remains disarmed. Review
network/time apply and reconnect without secret echo/log/export; browser time is
only an explicitly reviewed draft. Include deliberate final Arm/re-arm gates.
Exit: fresh empty-cache/offline local access, partial setup/reboot, invalid time,
network conflict and missing prerequisite tests; Wi-Fi never implies ready.

Working-tree slice: Wi-Fi credentials receive UTF-8 byte-bound and Unicode/control
preflight without normalization; invalid clipboard plaintext is refused before
insertion when available. Preserve, replace and clear retain revision fencing;
malformed or inconsistent save acknowledgements remain ambiguous until reload.
Focused Node tests and Chromium clipboard/boundary tests pass. Other input methods,
browsers, real-device provisioning and the broader setup workflow remain unqualified.

Setup links to the existing partial checks view and can return focus to the
checklist. The scoped return path warns before discarding Configuration fields;
it does not restore positional drafts or secrets. Visit-fenced reads and legacy
save outcome markers reduce stale publication and uncertain replay in the current
tab. A VC `404` remains fenced in that tab because the current topology API does
not establish source availability; other tabs and clients are not fenced, and
the legacy writes have no CAS. A blocked post-reset policy refresh preserves the
legacy form while marking dependent checklist evidence unavailable. These are
working-tree slices, not durable setup or cross-client qualification.

### WUI-11
**Schedule service and preview. Priority: P1. State: Partial. Depends on: WUI-03, WUI-07.**

Extend/qualify the existing recurrence representation, scheduler and saved/draft
inspection for daily, weekdays, anchored every-N-days, monthly with explicit clamp
and multiple unique start times. Review persistent format/capacity before changing
bounded arrays; preserve occurrence identity, no catch-up/replay and schedule
boundaries across reboot/clock edits. Baseline uses fixed UTC offset, not implicit
DST. Preview uses the same service logic as admission and shows windows, scaling,
inhibits and reservations. Exit: month31/February/leap year/N-day anchor/multiple-
time/cross-midnight tests, saved versus draft parity and no duplicate occurrence.

### WUI-12
**Automatic and manual policy editors. Priority: P1. State: Partial. Depends on: WUI-06, WUI-08, WUI-09, WUI-11.**

Move legacy Watering editors into Configuration target Settings. Implement
automatic dose basis/amount, flower multiplier, service-computed total/uncertainty,
runtime/minimum interval/rolling caps, all recurrence fields and authoritative
preview. Keep automatic and manual policy editors independently explicit; neither
silently copies to the other or starts work. Review pending/durable/effective,
off-season/suspension/scale fields and two-browser CAS. Exit: valid recurrence
without amount cannot arm; all service limits/dirty refresh/conflicts are visible;
line cannot select moisture mode and VC-fed line owns no duplicate line policy.

### WUI-13
**Soil calibration and moisture campaigns. Priority: P1. State: Partial. Depends on: WUI-03, WUI-08, WUI-12.**

Implement own-VC soil-sensor selection/identity, dry/wet or actual supported
calibration refs, units/model revision, target and lower trigger validation. Expose
bounded subdose/soak/re-evaluation, campaign volume/runtime/cycle caps and explicit
supported fallback; do not infer soil moisture from ambient humidity or another
VC. Service owns warm-up/stale/quality admission and stops/faults. Exit: equal/
inverted refs, replacement, stale during soak, target never reached and cap/time
boundaries; no continuous-unbounded flow or implicit fallback/campaign from IRG.

### WUI-14
**Control tree, IRG, operation and queue. Priority: P1. State: Partial. Depends on: WUI-04, WUI-06, WUI-08, WUI-09.**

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
**Home indices, weather and events. Priority: P1. State: Partial. Depends on: WUI-03, WUI-05, WUI-20.**

Implement S01 status/weather/events panels using shared typed presenters. Uptime
is WC/CCU boot-monotonic; tank/accumulator fills distinguish unknown from empty.
Reserve/runtime/charge estimates need qualified model/coverage; zero consumption
is unavailable, external power is not charging. Air pressure, illuminance lux,
ambient relative humidity and temperature use declared range bounds/provenance,
not VC pressure or a fake weather forecast. Recent events use the canonical Logs
source and recorded consumption/outcomes. Exit: absent weather source, independent
source expiry, reboot/clock jump, unknown fill and stale evidence fixtures.

Working-tree slice: Home shows validated canonical event `time_us` verbatim with
the localized owner-monotonic, non-UTC basis. Last-known evidence is marked on
refresh, expiry or failure, with a bounded retry. Node and controlled browser
tests cover these paths; actual BFCache lifecycle ordering remains unqualified.
The event contract does not supply a
controller calendar timestamp, so this does not complete the recorded date/time
requirement or the remaining event, consumption and outcome fields.

Home's owner spendable-water figure converts the validated microlitre ledger
value exactly to millilitres and labels uncertainty and measurement limits.
Receipt age, transport and page lifecycle fence the display; Configuration uses
its own qualified budget read and revalidates controller-time evidence across
suspension. Node and controlled browser tests cover these slices, not physical
tank measurement, live-controller freshness or complete setup qualification.

### WUI-16
**Status components and qualified metrics. Priority: P1. State: Partial. Depends on: WUI-03, WUI-05, WUI-07.**

Working-tree checks slice: Diagnostics links to the existing partial checks view
and back with in-memory context and destination focus. Checks reads and mutations
have bounded, route-fenced responses; report validation, explicit retries and
stale indicators fail closed. Browser and Node tests cover navigation without
mutations. The legacy cancel endpoint has no exact-run precondition and request
uncertainty is lost on reload; fresh UI evidence cannot resolve either limitation.
Check review and start are additionally gated by a recent qualified report and
the same-page ABORT generation; hide, expiry, refresh and ABORT invalidate review.
These browser fences cannot order an already-dispatched or other-client start
against server ABORT. The legacy web Cancel remains a global-only STOP contract
gap: isolated tests show the legacy watering ABORT does not change check-run
state, and no physical stop or isolation is established by either response.

Build S03 indices and PC/VC/WC component lists with stable identity and declared
child aggregation FAIL > WRN > UNK > OK on fresh evidence. Keep freshness,
unsupported capability and last-known health separate; browser disconnect cannot
diagnose a new RS-485/Wi-Fi failure. Resource percentages require service source,
denominator/model and epoch; active time, uptime and cycle count are not merged.
Provide Debug fault/evidence links without extra header controls. Exit: warning-
child aggregate, stale/failed mixtures, missing metric support and replaced device.

### WUI-17
**Detailed checks on Status. Priority: P1. State: Blocked. Depends on: WUI-04, WUI-06, WUI-07, WUI-16.**

Complete existing check service contracts before enabling physical phases: presets
draft exact electronic/hydraulic target paths and bounded water/runtime, require
preparation acknowledgement, exclusive owner and fresh reviewed admission. Separate
discovery from physical tests. Show run/step identity, phase/reason and PASS/FAIL/
UNSUPPORTED/SKIPPED/INCOMPLETE, audit/history and reboot interruption. All physical
check stopping uses global STOP, not local browser Cancel. Exit: preset change,
stale consent, occupied owner, failed isolation, partial capability and power/link
loss produce bounded truthful results; setup/Scan links return to origin.

### WUI-18
**Maintenance, tank and shutdown. Priority: P1. State: Blocked. Depends on: WUI-04, WUI-06, WUI-08, WUI-17.**

Host priming, distinct water flushing, air blow-out, measured refill/reconciliation
and safe shutdown in Configuration. Implement missing exclusive owner jobs and
shared-ledger accounting only after physical procedure contracts and caps are
defined. Review actual route, effects and preparation; report phase/progress/
isolation/persistence separately. Air runtime is not irrigation water; no checkbox
clears unknown inventory. Shutdown ready requires actual isolation/storage/PSU
evidence; do not promise control of an externally powered PC. Exit: busy, overrun,
stale sensors, STOP, link/power/storage failure and unsupported procedure tests.

### WUI-19
**Advanced settings, backup/import and reset. Priority: P1. State: Partial. Depends on: WUI-06, WUI-08, WUI-12.**

Scope decision (2026-12-06): the supported backup/import contract is the
commissioned **zone set** only (`irr.config.export`, schema 1, `ul_us`). It
deliberately excludes network/provisioning credentials and settings, controller
time policy, retained history and operation records, tank/budget inventory, line
enable state and lifetime/service counters; those remain provisioned or
maintained separately. This is a scoping decision, not a whole-system backup
claim. The broader functional backup requirement and whether its scope needs a
separate decision remain unresolved; this decision does not close or override it.

Build role/capability-backed schema editors, whole-candidate validation, hard-limit
explanations and CAS review. Complete strict bounded JSON export/import with
identity/schema/unit/revision checks, full diff, no secrets/active state/history
replacement, atomic commit/disarm and honest durable outcome. Differentiate
network-only reset, irrigation reset, protected history/lifetime counters and
supported service counters. Exit: foreign/corrupt/oversize imports, unsupported
fields, two-browser edit, failed durable commit and reset with active work.

### WUI-20

Severity decision (2026-12-06): canonical events keep `severity: "unknown"`
until the fault/driver source declares a severity. No severity is inferred from
code names, and the UI states that unknown means no declared severity, not low
severity.
**Canonical event/retained source and Logs. Priority: P1. State: Partial. Depends on: WUI-03, WUI-05, WUI-07.**

Extend existing bounded retained operation/scalar adapters as needed, preserving
separate authority/pin/coverage guarantees. Define canonical event/operation/test/
step identity, ordering/tie-breaker, typed source/severity/outcome, requested versus
measured/estimated/unknown water and deduped contribution rules. Build S05 indices,
events, retained records/detail and qualified usage; known zero differs from
unavailable, partial-known subtotal is not total consumption. Bound loaded rows,
cursor retries and newest-event handling; query exhaustion is not complete history.
Exit: repeated lifecycle/cumulative rows never double count, invalid time/gaps/
replacement/eviction and malformed evidence remain visible; preserve historic paths.

Working-tree slice: Logs links to History using the existing URL scope without
mutations. An unavailable owner is distinguished from legacy scalar telemetry.
Commissioned-owner Chromium coverage exercises the handoff; identity-specific
event links and complete retained-record presentation remain open.
Logs also retains last-known rows with a localized stale marker and blocks
paging until deliberate refresh after disconnect, expiry or failed refresh;
event continuation validates the exclusive cursor. Node and controlled Chromium
tests cover these paths and simulated persisted page lifecycle events. Actual
back-forward cache navigation and a new-event marker remain unqualified.

### WUI-21
**History Operations filters/export. Priority: P1. State: Partial. Depends on: WUI-06, WUI-20.**

Add separate S06 Operations context using the same canonical dataset as Logs.
Supported range/zone/trigger/outcome filters produce one URL/query context and
return link to Logs; failure preserves prior scope visibly. Freeze filter plus
authority/generation/high-water when CSV/JSON is selected, validate every bounded
owner page before offering any file, preserve wide quantities/IDs as exact decimal
strings and formula-safe CSV. Discard failed/conflicting partial assembly. Explicit
retained gaps are different from a truncated download. Exit: maximum-ID export,
concurrent mutation/eviction/source switch, delayed page, bad schema and no false file.

Working-tree slice: filtered results use the unfiltered projection high-water
correctly, and pin scan count with authority, generation and other snapshot
metadata across continuation and CSV/JSON export. Failed browser-history scope
restoration can be explicitly retried. Export now offers a frozen scope review
before format selection, discloses bounded coverage and the unknown accepted-time
policy, and reports validated progress separately from the list. Focus, pending
queries, cancellation and budget reads are lifecycle-fenced. Focused Node tests
and an isolated commissioned-owner Chromium test cover two-page zone-filtered
CSV/JSON exports and a real generation conflict between pages with no download
offered. That test uses a temporary persistent simulator profile; other filters,
target hardware and the separate full Operations context remain unqualified.

### WUI-22
**Telemetry catalog and query service. Priority: P1. State: Partial. Depends on: WUI-03, WUI-07.**

Audit/extend typed current and retained telemetry to expose stable device/parameter
catalog including offline/retired devices, quantity kinds, canonical units,
supported conversion, calibration revisions, coverage and bounded bucket metadata.
Define common end anchor/half-open UTC bounds and declared rolling/calendar
ranges, min/mean/max/count, quality and gaps. Do not treat all percent/count values
as compatible or physical ring exhaustion as full history. Exit: mixed dimensions,
calibration replacement, unknown time, partial retention, maximum-range pages and
unsupported sources have exact typed outcomes and bounded CPU/memory.

### WUI-23
**History telemetry views and downloads. Priority: P1. State: Partial. Depends on: WUI-06, WUI-22.**

Implement S06 Telemetry Now/History, observation start/stop, scale, selected series
and graph/current Table modes without affecting watering. Add keyboard-readable
Chart Data matching the historical/recent query/buckets/precision/gaps; Current
Values never substitutes for it. Preserve selection on source loss and offer
offline/retired series for history. Freeze visible range/recent window/current
snapshot on format selection; label buckets versus raw samples, schema/quality/
coverage and safe bounded CSV/JSON. Exit: inaccessible or incompatible axes,
paused acquisition, query races, no selection, stale current and failed downloads.

### WUI-24
**Debug diagnostics and faults. Priority: P1. State: Partial. Depends on: WUI-04, WUI-06, WUI-16, WUI-20.**

Host advanced device/link/sensor/power/storage evidence, fault inbox/detail/
acknowledgement, explicit retained-operation-ID lookup and declared diagnostic
counter reset in S07. Status links here; settings link to Configuration and checks
to Status. Preserve active/acknowledged/cleared/requalified/armed distinctions.
No Debug permission bypass, raw unbounded actuator control, world editor or
synthetic truth; protected lifetime counters remain immutable. Exit: hidden-tab
late lookup, foreign authority, typed absence versus storage failure, active fault
acknowledgement and reset ambiguity show evidence without automatic recovery.

Working-tree slice: Diagnostics qualifies bounded sensor receipts without
claiming source measurement freshness, suppresses unqualified topology online
claims and presents acknowledgement-list entries as key-level observations,
not proof about a current fault occurrence. Ambiguous acknowledgement POSTs are
not automatically retried; their in-memory fence is lost on reload and is not
shared across tabs. Focused Node and controlled browser tests cover these paths.
The legacy `/network` GET still performs durable fault observation and pruning;
its unsafe false-clear and capacity behavior and the required owner-lifecycle
contract are recorded in `docs/blocked-features.md` and remain unresolved.

### WUI-25
**Debug firmware updates. Priority: P1. State: Blocked. Depends on: WUI-03, WUI-04, WUI-06, WUI-24.**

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
**Offline assets, security and deployment. Priority: P1. State: Partial. Depends on: WUI-05, WUI-06, WUI-19, WUI-25.**

Keep static/gzip serving and media/origin tests; package local fonts/icons/charts/
help/QR dependencies without required CDN access. Audit target flash/heap/stack,
response/file/chunk bounds and no unbounded DOM/event storage. Recheck trusted Host,
Origin, LAN opt-in, credentials, mutation/session/CSRF policy and upload/download
content sanitization against the actual deployment threat model. Do not label
loopback/Origin or a passwordless AP as authentication/TLS/Internet protection.
Exit: empty-cache no-Internet load, compressed/MIME serving, malformed/oversize
requests and hostile text/filenames, resource report and explicit deployment gates.

Working-tree slice: a fresh Chromium context loads the staged simulator UI for
a bounded initial-dashboard observation through a local GET-only test proxy.
Observed static responses match staged gzip bytes and decoded content; selected
external-origin, redirect, method, Host and body cases are blocked. The proxy
is not an OS network sandbox, request correlation is count-based, and later
routes, other transports, target resources and deployment security remain open.

### WUI-27
**Browser, accessibility and locale acceptance. Priority: P1. State: Blocked. Depends on: WUI-10 through WUI-26.**

Complete real-browser desktop/tablet/320px portrait/landscape, 200%/400% zoom,
onscreen keyboard, keyboard-only and screen-reader walkthroughs for every S/W
element and mutation review. Verify focus/restoration, errors, dialogs, tree/table,
contrast, non-color states, reduced motion and long EN/RU safety labels. Capture
durable screenshots/traces and console/network failures, not only mocked Node
DOM passes. Exit: all UI-AC-01..16 and UI-AC-19..24 have per-case evidence or
explicit blocked qualification; no missing browser dependency counts as success.

### WUI-28
**Concurrency and target qualification. Priority: P1. State: Blocked. Depends on: WUI-27.**

Run multi-client/browser-owner integration through real service paths: concurrent
policy/network edits, delayed SSE/poll/page/write, stop/start/OFF/queue races,
boot/reconnect, retained export generation changes, upload contention and media
failure. Run affected native Werror/sanitizer and unchanged firmware resource gates.
Measure target HTTP/storage/sensor/link/STOP behavior at supported capacity with
existing hardware; unsupported physical observations stay unknown. Exit: separate
host/model/browser/target evidence ledgers, no weakened budgets or fabricated closure,
and explicit blocked gate owners rather than a blanket implemented assertion.

### WUI-29
**Fixed local UI. Priority: P1. State: Blocked. Depends on: WUI-03, WUI-04, WUI-10, WUI-13, WUI-17, WUI-18.**

Implement L00-L08 against the same authoritative services: actual panel orientation,
existing seven keys, layout/fonts/QR, key debounce/repeat/idle, navigation/reviews,
local access, delivery, calibration, faults/checks, maintenance and safe shutdown.
Resolve the physical panel/pin and stop-mapping dependencies before enabling a
dependent feature, without adding hardware. Keep local exact-ID stop semantics
distinct from web-only global STOP choice. Exit: UI-AC-17/18 actual-panel, I2C-
failure, key-only, localization, memory and always-reachable protective-control
evidence; browser simulation is not panel/physical qualification.

### WUI-30
**Traceability and release closure. Priority: P1. State: Blocked. Depends on: WUI-28, WUI-29, WUI-31.**

Close the WUI-01 element/requirement matrix with source/test/evidence references,
docs/API changes, deployment caveats and `docs/implementing.md` entries. Promote
only requirements whose complete acceptance is met, preserving UI-F-004 historical
baseline and prior static-server/CORS evidence. Record remaining blocked gates in
the relevant requirements/blocked-feature documentation; update changelog and
regenerate STATUS. Exit: no unchecked required element, no unsupported metric
masquerading as qualified, all regression/acceptance artifacts linked and status
generator `--check` clean. Partial delivery is explicitly partial, not all-UI done.

### WUI-31
**Simulator-workbench companion. Priority: P1. State: Partial. Depends on: WUI-02, WUI-03.**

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

### Working-Tree Follow-Up: 2026-12-06

These are scoped software slices, not completed packages or physical qualification.
The source is an uncommitted working tree, and the original coverage ledgers remain
historical snapshots until each row is individually reconciled.

- An isolated Werror build at `/tmp/kilo/ui-audit-current` and its pre-follow-up
  CTest baseline passed 228/228, including the firmware size-report gate. The
  registered `test_browser_*` cases are Node tests, not browser acceptance.
- A later integrated build at `/tmp/kilo/ui-integrated-final` failed at the WC-CCU
  firmware link because the line store was absent from the firmware source list.
  The source list was corrected and an explicitly reconfigured target build passed
  its size checks. Clock skew remains; this is not physical target qualification
  or a clean integrated result for subsequent changes.
- The subsequent host-only CTest attempt reported 11 failures out of 231,
  including owner/Arm bootstrap and the fault-event bridge. The build overlapped
  source changes, so it is not a coherent final build; investigate and rerun from
  a fresh build after integration rather than treating those failures as resolved.
- Home scalar history now distinguishes failure from empty and suppresses stale
  responses; telemetry buckets show measured min/max and mean separately. The
  simulator UI identifies synthetic data and makes product-controlled fixture
  projections read-only. Independent review reported no actionable issues in
  these slices; 72 focused Node tests passed.
- Follow-up work added independent controller-clock freshness, safe scalar Logs
  paging and WC fault-array handling, correct weekday/local-time labels, update
  manifest integer bounds and owner refusal, and a bounded asset allowlist. These
  did not by themselves provide canonical events, complete localization, target update sessions,
  offline acceptance or deployment authentication.
- Shell and local ABORT now invalidate Control reviews and pending readbacks via
  a shared generation. Local ABORT has a whole-response deadline, preserves an
  unknown outcome without replay, and disables invalidated confirmations with an
  accessible explanation. Independent re-review passed 55 focused Node tests;
  actual browser assistive-technology and controller ordering remain unqualified.
- Status now presents explicit unavailable index placeholders and a read-only
  source-backed PC/WC/VC inventory without inferring component health. Owner
  History export is cancelled and its prepared URL revoked on tab hiding.
  Independent review found no actionable issues, with 80 Node tests and a mocked
  Chromium smoke check; native background-tab, live-owner and full WUI-16/21
  acceptance remain open.
- Line-store recovery and failed writes fence authorization; automatic policy
  and admission check configured/attached-line OFF, and OFF attempts stop and
  cancellation even after persistence failure. A v2 store binds masks to serials
  and requires explicit all-OFF reconciliation for legacy records. Runtime now
  uses serial APIs; six isolated Werror suites passed 364 cases including identity
  replacement and reordering. Independent review reproduced two P1 gaps: late
  attachment could leave admitted work dispatchable on an OFF line, and unmanaged
  manual admission could bypass the entry predicate or inherit another outlet's
  enabled entry. Both are fixed: attachment is refused while active, queued or
  recovery work exists, and admission authorizes the request's own PC serial and
  outlet before any entry lookup. Regressions in `test_ccu_runtime` cover attach
  busy, unmanaged/entry-mismatch lines, re-enable and fenced stores; a fresh
  isolated host build passed 232/232 CTest cases. An authorized reconciliation
  workflow remains missing; an unattached store remains a legacy mode, failed OFF
  is not durable OFF, and a stop request is not physical isolation evidence.
- WUI-13: configuration writes now fail closed unless a moisture zone's soil
  source is its own delivery VC; line-only moisture and neighboring-sensor
  bindings are rejected, while historic records still decode. API tests cover
  both rejections, runtime fixtures use own-sensor bindings, and the Watering
  inspector maps the new own-source/VC and multi-start validation reasons to
  their fields with Node regressions. Per-sensor operator calibration is now
  durable in the operation journal (16-sensor bound, monotonic per-sensor
  revision, unchanged capture is a no-append no-op, revision exhaustion/capacity
  bounded), exposed by strict POST/GET `/config/soil-calibrations`. Zone schema 5
  adds `soil_calibration_revision` (0 = explicitly uncalibrated; a nonzero value
  must match a stored calibration for that zone's soil serial and stale/foreign
  references are rejected; schemas 1–4 decode as 0). Export/import/diff and the
  Watering editor carry the field, and the editor loads the draft sensor's
  calibration, validates operator-entered dry/wet/gain/offset locally, captures
  after an explicit durable-change warning, sets the new revision as a dirty
  draft, and maps stale/foreign save rejections without clamping. Capture is
  own-sensor qualified: the API requires a known-soil-sensor callback and
  rejects zero/unknown/foreign serials (400 `unknown_soil_sensor`) or a missing
  qualifier (503) with zero journal append; the simulator qualifies only its
  exact nonzero moisture-sensor serial. Zone schema 6 adds
  `campaign_max_elapsed_s` (0 disabled; must be >= soak; < UINT32_MAX-1) and the
  policy blob v4 retains a per-zone civil campaign start. Safety review found
  civil-clock adjustments could extend the cap; the live admission check now
  uses a boot-monotonic first-dose anchor instead, and recovered active campaigns
  with enabled caps fail closed when their age is unknown. Expiry cannot bypass
  the required soak and qualifying post-soak sample through rearm; recovered
  limit states conservatively require another full soak. Focused native tests and
  an isolated 235/235 host run cover these changes. The cap fences subsequent
  admissions, not already queued or active physical delivery. No production
  operator rearm endpoint is exposed; durable limit-cause reporting, live
  monotonic explain evidence, persistence-boundary and hardware qualification,
  explicit fallback and browser acceptance remain open. Explain's civil-basis
  snapshot is not proof of a real-duration bound.
- WUI-11/WUI-19: offline compaction accepts exact v3/105-byte multi-start policy
  records only with an explicit `policy_v3_approved` opt-in, retaining v1/v2
  checks. Both compaction suites passed 32 cases under Werror and sanitizers.
- WUI-12: the Watering editor now exposes an accessible weekday selector for
  weekly schedules, bound exactly to backend bits 1=Monday..64=Sunday, with each
  box mirroring the numeric mask, disabling outside Weekly, and preserving the
  exact saved mask. Bounded Add/Remove start-time controls edit only
  start_count (1..4) and hide inactive extra-time fields. An anchored every-N-days
  date input converts a `YYYY-MM-DD` controller-local civil date to exact
  day-count epoch seconds with pure BigInt Gregorian math (no browser timezone or
  DST), reflects only whole-midnight anchors, shows an explicit non-midnight
  state instead of rounding, and never writes a guessed/zero value on invalid or
  empty input; the raw `anchor_epoch` field stays authoritative. Node tests
  cover weekday masking, start bounds/hidden extras, date mapping, whole-midnight
  reflection, non-midnight state, invalid no-mutation and kind switching.
  Moving the editor into Configuration target Settings, automatic/manual
  independence, service-computed totals/uncertainty, remaining limit fields,
  off-season/suspension/scale fields and broader CAS/dirty-refresh evidence
  remain open.
- WUI-14: Control now renders a read-only commissioned target list from
  revision-pinned owner pages (stable zone/PC/VC/outlet/plant identity), with
  explicit loading, empty and unavailable states, aborted on navigation. Each
  target also shows a canonical read-only IRG classified from supplied facts:
  eligible with the exact configured `manual_dose_ul`, basis, runtime and
  `volume_limit_ul` and explicit gates, ineligible for zero dose/runtime/ceiling
  or disabled targets, unavailable for missing or malformed projections, and
  grouped-unsupported for multi-outlet/shared-line/conflicting-ID groups. An
  absent enable flag is unavailable, never eligible. Duplicate lines and IDs
  collapse to one card. For eligible targets, a reviewed Start opens a
  Cancel-default dialog showing the exact configured dose×basis, manual runtime,
  ceiling and revision, generates one 32-hex idempotency key, posts exactly one
  `/operations/start`, and on transport/5xx/malformed ambiguity offers Retry
  with the SAME key to read back the retained operation. Accepted operations
  poll `GET /operations?id` on a bounded schedule and render queued/running/
  terminal outcomes with requested versus known/unknown measured volume. Web
  STOP is the shared global ABORT; queued-only cancellation uses the existing
  authority+id endpoint. Grouped/unsupported targets remain disabled. Manual
  intent persistence and STOP fencing now include zone-bound retained-operation
  presentation, terminal-regression guards, authority-checked retirement,
  bounded reads and mutations, ambiguous timeout handling and stale-response
  fencing. Focused Node regressions and independent review cover these slices.
  Chromium keyboard tests with synthetic owner data and intercepted mutations
  cover EN/RU Cancel, Escape, global ABORT access, persistence before START,
  and ABORT during an authority preflight. Local-storage compare-then-write is
  not an atomic cross-tab transaction, and cross-tab behavior still requires
  a safe coordination contract. Concurrent tabs can create distinct keys and
  dispatch distinct starts, or overwrite the only retained retry identity;
  server admission limits still apply. A cooperating-client transaction alone
  cannot fence older open clients, storage loss, other origins or authority
  replacement between preflight and START. Safe closure needs a versioned
  rollout fence and server-authoritative admission/identity design, plus
  cross-tab browser tests. The
  original modified Control test file was lost and reconstructed from HEAD; its
  prior uncommitted coverage cannot be proven recovered. Remaining also:
  grouped/multi-line actuation and real-controller/physical acceptance.
- WUI-10: Configuration now shows an honest local-access panel from readback
  state: the reported URL, a clipboard copy action when available, and any write
  fence, with no fabricated QR image. Non-http(s) or absent URLs fail closed and
  are never rendered as a link. A six-row setup checklist (local
  access, controller time, discovery, mapping, tank, calibration) states each
  prerequisite as complete/incomplete/unavailable, links to Status with a return
  hint, and shows a disarmed notice unless every row is complete. The
  controller-time row requires a fresh status receipt, not just a stale
  `time_valid` flag. Node tests cover all-complete, incomplete, unavailable,
  stale-time and masked-credential cases. Durable setup persistence, real QR
  rendering, a reviewed time/fixed-offset editor, discovery/mapping editing and
  complete Status composition and durable return/draft restoration remain open.
  A later in-memory checks handoff returns focus after an explicit discard warning;
  it does not restore positional drafts or secrets.
- WUI-26: the Web UI tree passes an automated offline-asset audit: no
  external http(s) or protocol-relative asset references in HTML/CSS/script
  loading, every referenced local HTML/CSS asset is emitted with a gzip
  sibling, and the static serve test rejects external/protocol-relative
  references. A fresh target build of the current tree (`/tmp/kilo/target-check`,
  arm-none-eabi presets target) passed its size gate: wc_ccu flash
  349,204/4,194,304 B (8%) and RAM 328,796/524,288 B (62%, 37% headroom). This is
  a build-time resource report, not physical or deployment qualification.
  Scope decision (2026-12-07): supported deployment is explicitly
  local/loopback/LAN-only with trusted Host allowlisting, Origin/Fetch-Metadata
  checks and LAN opt-in, but no authentication, sessions, CSRF token or TLS; the
  UI carries a persistent "no auth/TLS, do not expose to the Internet" notice.
  This is a scoping decision, not an authentication claim. MIME support beyond
  HTML/CSS/JS, a real empty-cache/offline browser run and a full
  DOM/event/storage audit remain unimplemented.
  The localization sweep grew `i18n.js` to ~165 KB raw (~40 KB gzip in the
  minified dist), so the static-serving test buffers were raised to 256 KB; the
  asset budget should be re-measured before release.
- WUI-21: owner operation history now accepts strict `offset`, `generation`,
  `zone_id`, `trigger`, `outcome`, `start` and `end` filters. Unknown, empty,
  duplicate, signed, fractional or out-of-range values fail as typed
  `invalid_query` before owner access; `start`/`end` are half-open on
  `accepted_us` and ordered. Filtered pages scan the same bounded owner
  projection, pin identity/generation/highwater across pages, validate page
  shape and ordering, and report `filters`, `range`, scan limits, retention gap
  and `complete:false`. A filtered empty result stays a 200 with `entries:[]`,
  distinct from 503, and the unfiltered path is unchanged. The response states
  `time_basis:"per_operation_monotonic_us_not_utc"` and `utc:false`, so the
  range never claims civil-UTC semantics. Native tests cover filtering,
  half-open bounds, paging/generation, strict validation, error-vs-empty and
  compatibility. History also has a filter form (zone/trigger/outcome/start/end)
  with strict local validation, one shared query builder, filter-echo and
  row-match validation, bounded-projection and non-UTC range disclosure,
  filtered-empty wording distinct from completeness, and failure paths that keep
  the prior rows/scope visible on 400/409/503. Apply reloads at offset 0 without
  a generation pin; continuation reuses the committed filters and pin. Export
  freezes the visible filter scope and matching total at selection, pins the
  generation on every page (including the first), validates each filtered page
  and filter echo before assembling, writes the frozen filters and non-UTC time
  basis into JSON/CSV metadata, and formula-escapes CSV cells while preserving
  empty null cells. Trigger/outcome options and the applied-filter summary use
  localized labels while queries, continuation and exports retain numeric values;
  Node tests cover English/Russian labels and locale reloads. URL/query
  persistence now stores committed owner-operation filters in namespaced URL
  parameters, validates them before querying, and blocks refresh, paging and
  export while the visited URL and committed scope disagree. Node regressions
  cover failed restoration, navigation and overlapping submissions. Subsequent
  working-tree slices add the Logs handoff and separate export review/progress;
  true civil operation timestamps, identity-specific links and broader browser
  navigation and locale acceptance remain open.
- WUI-31: the simulator workbench now fences fixture mutations on client-side
  stale/disconnected/in-flight/generation gates: a 3.5s topology freshness
  window, single-flight polling, post-submit readback requirement, late-response
  epoch rejection, engine-generation change invalidation, and gate notices that
  disable property/action controls until a fresh snapshot. Property projections
  label provenance/quality from supplied metadata (synthetic/model,
  captured/measured, explicit unknown) and model-only projections never claim a
  measurement; missing metadata renders unknown, not a fabricated source.
  `fencing_provenance.node.cjs` is registered as `test_simui_fencing_provenance`.
  `GET /topology` now carries a 16-hex content revision (FNV-1a over the
  canonical serialized topology); the client fails closed on missing/malformed
  revisions and rejects a late differing revision after a newer apply. Native
  tests cover revision stability/content tracking and the client covers
  identical/changed content, late older responses and malformed fail-closed.
  The digest is unordered and non-cryptographic, only topology carries it,
  mutation sub-responses do not, and there is no conditional GET or monotonic
  audit revision; `/engine` generation plus local freshness remain the primary
  reset fence. Browser, SIM-A01..08 and deterministic multi-client/out-of-order
  acceptance remain open.
- WUI-20: a durable canonical event stream now exists in the operation journal
  (upgrade-only CANONICAL_EVENT records, event id = journal sequence) with a
  64-entry ring and a 32-key replay-derived fault-presence map. Recovery rebuilds
  events/presence, tolerates them while the run is closed or a rebind is
  pending, and refuses malformed records as corruption. Unknown-online or
  malformed device evidence is never observed; `fault_raised`/`fault_cleared`
  are emitted only on presence change (no duplicates across reboot), and
  `fault_acknowledged` follows a durable ack without changing presence or
  severity. `GET /history/events` strictly pages newest-first with an exclusive
  event-id cursor and reports retained/truncated/`complete:false`; Logs adds a
  separate Canonical events view (distinct from scalar samples) with exact
  id/type/severity/source/device/code, explicit owner-monotonic time basis,
  duplicate/non-advancing-page rejection, typed failures and teardown guards.
  Severity stays `unknown` by explicit decision (the UI states it means
  unasserted, not low). Event payload v2 adds an entity link: successful owner
  operations emit admitted/started/terminal events linked to the operation id,
  and a successful atomic import/reset emits config_committed/config_reset
  linked to the committed revision; rejected/refused attempts emit nothing and
  recovery never emits. Audit append failure fences honestly without rolling
  back a durable operation/config generation. The events API emits canonical
  `link`/`link_kind` strings; Logs validates type↔link-kind consistency, renders
  operation/revision links, and shows owner events without a serial. Event
  payload v3 adds a measured-volume field: terminal events carry the committed
  qualified common-meter volume (zero is known zero; unqualified is unknown;
  estimates are never substituted), and `GET /history/usage/canonical` sums only
  deduplicated retained terminal events with a half-open owner-monotonic range,
  separate zero/unknown counts, overflow refusal and retained/truncated/
  `complete:false` metadata. History renders that as a separate canonical
  retained-usage panel that never mixes with scalar totals. Recovery does not
  emit terminal events, so recovered operations are absent from retained usage;
  check links, per-zone/per-plant contributions, capacity-overflow gap surfacing
  and browser acceptance remain unimplemented.
- WUI-20: the retained scalar usage panel now distinguishes an empty retained
  source from a known-zero in-range subtotal: with no retained watering scalars
  the total/mean show unavailable with an explicit note, while an empty covered
  range still shows a known zero and a partial subtotal is labeled as covering
  only selected-range retained records rather than total consumption. Node tests
  cover the empty-source and partial-subtotal cases. The panel remains a legacy
  scalar aggregation, not verified consumption. The separate canonical event
  and retained-usage slice above does not establish a complete Logs/History
  dataset or complete delivery accounting.
- WUI-22: the backend first exposed a typed `/telemetry/catalog` with declared
  rolling ranges (calendar ranges were then unsupported), and extended
  `/history/telemetry` with strict parameter validation (unknown/duplicate
  params and malformed offsets fail typed), end-anchored rolling ranges,
  half-open range metadata, coverage (hot ring versus rolling sensor ring,
  always `complete:false`), bucket bounds/truncation, per-bucket quality and
  typed unsupported outcomes. `bucket_offset` continuation shifts the page
  start, bounds offsets against the current total, reports `offset`/
  `next_offset` only on continuation pages, and returns an empty end page
  without claiming completeness. Native tests cover continuation, empty versus
  truncated, offset validation, unknown/duplicate parameters and sensor
  continuation. Continuation is stateless (no mismatch error when range/series
  changes) and retired identities/calibration revisions remain unsupported.
  Calendar Day/Week/Month/Year ranges now use a valid controller clock and fixed
  local offset: local midnight/Monday/period start to min(local now, next
  boundary), converted to UTC sample bounds by subtracting the offset (no DST).
  Invalid clock returns typed `clock_unavailable`; start/end with calendar is a
  `range_conflict`; metadata adds kind/range/anchor/local bounds/offset/time
  basis/end-exclusive and the catalog declares calendar ranges as requiring a
  valid clock. History scale buttons prefer calendar Day/Week/Month/Year with
  rolling Day/Week fallback only when undeclared, validate local/offset
  arithmetic, preserve the prior view on clock/conflict errors, and freeze
  calendar tokens (no start/end) for downloads. The simulator sensor source now reports a
  bounded rolling-ring `capacity`, matching-sample `retained` count and
  `ring_exhausted` wrap flag; the API emits numeric counters only when
  consistent (`retained <= capacity`), otherwise the explicit legacy unknown
  token. The handler zero-initializes the history struct and the UI accepts and
  range-checks both shapes, failing closed on missing/negative/over-capacity
  counters. Capacity is shared ring capacity, not per-device, and the wrapped
  true path is not exercised. A bounded multi-series endpoint
  (`/history/telemetry/series`) now accepts 1–4 unique device/sensor pairs over
  one shared rolling/calendar/caller range, bucket and continuation, returning
  aligned buckets, per-series identity/optional parameter+unit, per-bucket
  quality and per-series sensor-ring coverage; malformed/duplicate/too-many
  pairs and unavailable sources fail typed with no partial JSON. History adds a
  Single/Multi control with 1–4 pair add/remove/limit validation, strict
  shared-range/identity/slot/coverage validation, bounded multi-lane chart
  (per-lane y-scale, shared time axis) and per-series tables; mismatch or typed
  errors preserve the prior view, continuation keeps the pairs, late responses
  are ignored, and multi-series Chart Data is explicitly unavailable rather than
  partial. Retired identity classification, multi-series downloads and browser
  acceptance remain open.
- WUI-23: History telemetry loads the typed `/telemetry/catalog`; its initial
  rolling-only range support was extended to calendar ranges as described in
  WUI-22 above. Unsupported entries remain excluded. Responses are validated for half-open
  start-inclusive/end-exclusive range, anchor, bucket width, bucket totals and
  truncation, coverage shape (hot ring versus rolling sensor ring with unknown
  retention), series identity and per-bucket quality. The UI renders coverage
  (retained/capacity/evicted/gaps/wrapped/ring exhaustion/qualification),
  bucket bounds/truncation and empty-vs-truncated evidence, labels aggregated
  buckets versus raw samples, and shows unknown quality as unknown. Typed
  outcomes (`unsupported_range`, `range_conflict`, `device_sensor_pair_required`,
  `telemetry_source_unsupported`) render typed messages and preserve the prior
  valid chart/table; Chart Data uses the same returned buckets/range. History
  also has an ARIA History/Now/Table mode radiogroup (click plus arrow/Home/End)
  and catalog-gated scaling; calendar Day/Week/Month/Year support is described
  above. Now polls the smallest declared span
  (`rolling_300s`) on a bounded unref recursive timer with generation guards,
  latest-window anchor text, LIVE/PAUSED state, pause on interaction and explicit
  resume, and stops on mode switch, route exit, hidden document or failure.
  Table performs one `/telemetry/current` read plus manual refresh, preserves a
  last valid snapshot on failure, shows unknowns as `—`, and marks uptime
  unknown unless `valid.uptime` explicitly qualifies it. Chart Data can be
  prepared as frozen CSV/JSON from the committed query (range/bucket/device/
  sensor), paging bounded telemetry continuation (refused beyond 256 pages) and
  rejecting any page whose range/coverage/series evidence signature or bucket
  order changes, so a mutating ring fails instead of producing a mixed file;
  CSV cells are formula-escaped, and prepared data and its object URL are
  revoked on mode switch, hidden tab or route exit. There is no server-signed
  snapshot generation, so cross-page coherence is client-enforced only.
  A view-only graph interaction layer now provides bounded pan/zoom
  (buttons, keyboard +/-/arrows/0/Home, wheel, drag, two-pointer pinch), Reset
  to the full committed scale window and automatic value scaling, per-lane
  value scaling, and a text cursor readout of bucket time plus each lane value
  with explicit unknown/no-sample (cleared on leave/view change). It never
  refetches or mutates the committed query/evidence; downloads declare
  `view_scope:"committed_query_not_pan_zoom_view"` rather than silently
  narrowing. Chromium acceptance with mocked telemetry covers mouse, keyboard,
  wheel, scaled canvas geometry and multi-lane cursor interactions without
  extra telemetry requests or mutations; Node regressions cover gesture races.
  Single-series Chart Data follows the visible loaded bucket window. Mode and
  series transitions require an explicit load and preserve query drafts; Now
  view controls pause follow. Multi-series Chart Data remains a separate gap.
  Remaining gaps: no 60s Now source, multi-parameter catalog selection,
  per-reading timestamps, multi-series downloads, raw-sample or visible-window
  export, physical touch/pinch, non-axis-aligned transforms and screen-reader
  acceptance. Mocked browser evidence does not qualify the telemetry service.
- WUI-19: Configuration now serves a canonical read-only export document
  (`GET /config/owner/export`) with format/schema/units, source revision and
  highwater, expected revision, an unkeyed content identity, and zones sorted by
  ascending ID. Import validation now returns a bounded server-side diff
  (sorted added/removed IDs and per-zone changed field classes) only after the
  candidate validates, using a pure bounded diff API with no reservation,
  revision advance or media write. Export omits the derived moisture dose so
  the document is accepted verbatim by the strict parser. Configuration also
  has a read-only paste-review card: it refuses empty/oversize (>4096 UTF-8
  bytes)/malformed/foreign documents locally, forwards the exact pasted body to
  the validation endpoint, renders typed valid/invalid/stale/unavailable
  outcomes and the strict server diff, and marks a retained diff stale after a
  failed review. A valid review exposes a two-step Apply: a labelled modal
  summarises zone/added/removed/changed counts and IDs, expected revision,
  identity and a disarm/safety warning; Cancel is the initial/default focus,
  Escape cancels, focus is contained/restored, and confirming sends exactly one
  POST of the frozen validated document (editing the paste after validation
  marks the review stale and disables Apply). Success shows the committed
  revision/count/durability and keeps the diff; failures are typed, preserve the
  review, require revalidation, and never show committed. Teardown aborts and
  ignores late responses. Native tests cover round-trip
  identity, ordering, changed-field classification, detached/unready states,
  query rejection and a 36-zone export; Node tests cover valid diff, invalid/
  stale retention, oversize, malformed/foreign shape and no commit request. A
  staged-generation commit now exists in the configuration service:
  `import_commit` validates and preflights every prepare, appends one STAGE
  frame per final zone followed by a versioned COMMIT frame, publishes the new
  revision/zones only after COMMIT is durable, and recovery replays only a
  committed stage suffix while ignoring orphan stages. `POST
  /config/owner/import/apply` parses the same strict bounded document, checks
  attached/ready, revision CAS and identity, maps busy to 503, and returns 200
  only with a committed revision/count/durable flag. Native tests cover
  success/stale/invalid/busy/missing-callback/detached/unready/oversize plus
  transaction replay and orphan handling. The owner runtime and simulator now
  wire the commit: it refuses while active/queued/recovery/rebind is pending,
  validates and preflights every projection and watering-loop transaction,
  disarms old/new PC/VC scopes, writes one rebind WAL for the whole candidate,
  commits the staged generation, then publishes the preflighted removal/
  change/addition sequence in one owner step and resolves the rebind. A
  pre-commit refusal appends nothing; a post-commit publish/resolve failure
  freezes configuration authority, disarms the committed set and never rolls
  back the durable generation. Runtime tests cover refusal/no-frame,
  crash-before/after-COMMIT recovery, rebind WAL and remove/change/add apply.
  Irrigation reset is exposed as `POST /config/owner/import/reset` with strict
  `{expected_revision,confirm:"RESET_IRRIGATION"}` parsing, attached/ready and
  CAS checks, one empty-set atomic commit, and a 200 only with
  revision/count:0/committed/durable. It deletes every zone, disarms affected
  scopes and advances the revision while leaving network credentials, retained
  history, tank/budget inventory, operation store, highwater and counters
  untouched. The Configuration UI adds a separate destructive card with a
  revision-read gate, exact typed `RESET` phrase, Cancel-default contained
  dialog, one POST, stale-refresh, typed failures and a post-success projection
  reload. Remaining gaps: network/provisioning reset (no clear-credentials API),
  the unresolved broader functional backup requirement and its scope decision,
  two-browser CAS qualification and
  browser acceptance. The host/
  simulator body cap was raised to 32 KiB (target firmware does not compile this
  HTTP server); a full 36-zone export fits and a native test round-trips it
  through validate and atomic apply, while larger bodies still receive 413.
- WUI-15: the Status card now shows uptime only when the telemetry projection
  explicitly qualifies it (`valid.uptime`), never from the legacy uptime field,
  and adds a qualified spendable-water row sourced from the shared budget
  ledger when `tank_known` is set. Scope decision (2026-12-07): Home environment
  is local evidence only. Light/temperature render only when the selected online
  VC marks them valid, with an explicit VC serial source and receipt-age label;
  no online reading shows "unavailable" with no weather/forecast claim, and no
  external weather provider is integrated. Home also shows the five newest
  canonical events (type/source/device/code/severity) with retained-ring
  wording, an explicit empty state and unavailable-on-failure; raw scalar logs
  remain separate. External weather, forecasts, historical Home weather and
  browser acceptance remain out of scope/unimplemented.
- WUI-24: Diagnostics now renders a typed read-only fault detail list beside the
  existing summary: source (WC/PC/VC), offline versus fault-flag kind, raw code,
  and device identity or an explicit WC "identity unavailable" marker. Device
  rows are validated as objects with boolean online and string fault flags, and
  malformed/partial evidence stays unavailable rather than looking clean. The
  panel initially had no acknowledge/clear/reset action, and the retained
  event panel is titled as a generic log channel rather than error logs. Node
  tests cover typed details, offline/fault kinds, WC identity and malformed
  evidence. Durable informational acknowledgement now exists: bounded ACK/
  CLEAR record kinds in the existing operation journal rebuild a 32-entry table
  at recovery; `GET /diagnostics/fault-acks` and strict `POST
  /diagnostics/fault-acks/ack` expose/append exact source+serial+code keys; the
  WC API reports observed keys only from known-online devices with valid fault
  lists and durably prunes unobserved keys, while offline/unknown evidence never
  prunes. Acks never suppress or downgrade a fault, readiness, safety, disarm or
  control, and a reappearing fault needs a new ack. Diagnostics joins acks by
  exact key, keeps acknowledged faults fully visible with the owner-monotonic
  time, marks the ack list unavailable on failure, and sends one deduped ack POST
  with typed errors and teardown cancellation. Remaining: fault IDs/severity/age
  and historical cleared/requalified evidence, declared diagnostic counter
  reset, host-specific world-source registration and browser acceptance.
- WUI-17/WUI-16: check results now render PASS, FAIL, SKIPPED, UNSUPPORTED and
  UNKNOWN as distinct outcomes instead of labelling skipped/unsupported as FAIL.
  Each result also renders its stable id/name and any supplied typed
  source/severity/reason code, with observed/updated time and age accepted only
  from validated non-negative evidence and shown as unknown/unavailable
  otherwise; ISO timestamps are not given a unit suffix, uptime is never used as
  freshness, a typed outcome contradicting the boolean verdict is UNKNOWN, and
  bounded execution stays distinct from unsupported capability. Hydraulic
  execution remains disabled and `/check-runs` does not yet emit those typed
  fields; service-backed presets and reboot-retained history are still missing.
- Scheduler regression fixes address uninitialized self-check fields, pending
  same-day starts and bounded multi-start scan accounting. Live configuration
  comparison includes extra starts and rejects unsafe structural changes after
  evaluation. Versioned v3 retained policy binds extra starts and bootstrap tests
  pass in isolation; offline v3 compaction is now supported, but older software
  rejects v3 and an integrated firmware resource/recovery run is still required.

### Execution Baseline: 2026-12-06

Partial WUI-01 baseline at source revision `9557180`; this does not satisfy its
element-level inventory or close WUI-02. The working tree was clean before this
record. No requirement or work-package status is promoted by these results.

- `cmake --preset sim` and `cmake --build --preset sim` completed, but the
  existing build tree reported future timestamps and clock-skew warnings; do not
  rely on that incremental build as clean evidence.
- `cmake --preset sim -B /tmp/kilo/ui-priority-baseline` and
  `cmake --build /tmp/kilo/ui-priority-baseline -j 4` succeeded with warnings as
  errors. The firmware step reused an existing input-hash-matched build rather
  than rebuilding the target firmware in this run.
- `ctest --test-dir /tmp/kilo/ui-priority-baseline --output-on-failure` passed
  226/226 registered tests, including host HTTP, Node-based UI and firmware-size
  report tests. These are not a native-browser or physical acceptance run.
- `npm test -- --config=playwright.boundary.config.js` from `webui/` failed
  before running tests: `playwright: not found`. The required browser fixture
  matrix and browser acceptance remain open. Invoking the cached Playwright
  1.44 runner directly found four boundary cases, but all four failed to launch
  because its required Chromium revision 1117 is absent. No case executed.
- `python3 tools/requirements_status.py --check` passed. No requirement source
  was edited, and no existing safety, capability or physical gate was changed.

Partial source audit: W00-W23 each have a work-package owner above, but none is
fully established by the current UI. The nine legacy routes, browser-wall-clock
header, separate Watering exact-operation STOP, and missing approved bottom shell
need WUI-03/04/05. Existing abort, queued-only cancellation, CAS configuration,
and pinned all-page export protections must be retained. W01-W08 and W09-W23
have reusable partial services, not complete approved workflows; the per-package
contracts and code map above identify their owners. In particular, owner hydraulic
checks and maintenance mutations remain disabled until WUI-17/18 service and
physical gates close, and actual target firmware updates remain WUI-25 gated.
The portable `shared/control/local_ui.c` fault/LED model and `test_local_ui`
do not implement L00-L08 or qualify a panel: WUI-29 still needs approved panel,
pin and protective-key mapping and actual-panel evidence. This summary is not
the required individual element/API/persistence/test checklist; WUI-01 stays open.

Screen-level audit at `9557180` (source inspection, not acceptance): S01 is
partial, including browser-derived time and unqualified weather sources; S02 lacks
the commissioned tree and independent manual-dose contract; S03 lacks the approved
component composition and owner-compatible hydraulic checks; S04 lacks grouped
bindings, inherited enablement, complete setup and manual policy; S05 has no
canonical Logs composition; S06 has useful pinned exports but owner History and
telemetry do not coexist as approved contexts; S07 has useful diagnostic lookup
and a limited host update model, not the approved Debug/real-target workflow.
See the code map and WUI-03 through WUI-25 contracts above for responsible services
and tests. In particular, retain `webui/js/components/owner-queue.js`, the strict
abort and retained-evidence guards, and backend/local exact-operation STOP tests.
Existing `acceptance.spec.js` seeded/raw-control expectations and the exact web
STOP expectation in `watering.spec.js` require reconciliation, not treatment as
approved acceptance or removal of backend safety coverage. The default browser
launcher uses an uncommissioned ephemeral topology; it is not the WUI-02 owner
state matrix. This screen-level summary does not replace the required element rows.

### WUI-01 Traceability Deliverables (2026-12-06)

The element-level inventory is now produced as two structural ledgers, both
validated at HEAD `9557180` and whitespace-clean:

- [`ui-screen-coverage.md`](ui-screen-coverage.md) — S01-S07 element/feature
  checklist. Structural check passes exact ID-set equality against the seven
  drafts: 380 expanded elements + 129 features = 509 IDs, no missing/extra/
  duplicate rows, every row with classification, evidence profile and WUI owner.
- [`ui-workflow-coverage.md`](ui-workflow-coverage.md) — W00-W23 and L00-L08
  element checklist plus a 22-gate register and preserved-supported-baseline
  table. Structural check passes exact ID-set equality against
  `requirements/webui/screen-specification.md` (231 elements), with 17 evidence
  bundles, 22 gates and no unresolved bundle/gate/owner reference.

These ledgers are source inspection, not implementation acceptance: nearly all
rows remain Partial/Missing/Blocked, and the [ ] boxes stay open until their
owning task attaches implementation and acceptance evidence. They satisfy the
WUI-01 "traceability checklist and contract/gate list" output and the
"no element lacks an owner" condition, but WUI-01's full exit still needs the
ledgers reviewed for classification accuracy and the evidence attachments cited
there. No requirement or task status is promoted by these files.

### WUI-02 Browser Baseline And Assertion Reconciliation (2026-12-06)

The browser tooling prerequisite was provisioned locally and the legacy browser
baseline was reconciled. This is host/browser evidence only; it does not qualify
the WUI-02 commissioned-owner fixture matrix, target resource/security gates or
physical qualification.

- Chromium revision 1117 (Playwright 1.44) was installed by extracting the
  already-downloaded archive and setting the completion markers. Launch requires
  `LD_LIBRARY_PATH=/home/dmitry/.local/pw-deps/usr/lib/x86_64-linux-gnu` (the
  user-local dependency bundle) because the 15 required system libraries are not
  installed system-wide and passwordless sudo is unavailable. This is an
  environment provision, not a committed product change; CI does not provision it.
- The reproducible browser invocation is, from `webui/`:
  `NODE_PATH=<root>/build/tool-cache/node_modules LD_LIBRARY_PATH=...:<existing> node <root>/build/tool-cache/node_modules/@playwright/test/cli.js test`.
  `npm test` still fails (`playwright: not found`) because `webui/` has no
  `node_modules`; the tool-cache runner plus library path is the working path.
- The full default Playwright suite passes (36/36 now, 35/35 at reconciliation
  before the WUI-05 controller-clock test). Four obsolete assertions
  were reconciled against current behavior:
  1. `acceptance.spec.js` dashboard test no longer asserts seeded `68/750/92`;
     it asserts the status card renders its metric rows.
  2. `acceptance.spec.js` control test now asserts the raw mode radios are absent
     (owner lifecycle view), not that they round-trip.
  3. `acceptance.spec.js` diagnostics test now targets the `#system-checks`
     route where the check workflow lives.
  4. `watering.spec.js` zone-editor test: removed the summary click (the editor
     is auto-open) and added the `recurrence` object now serialized by the
     durable zone schema.
  The `watering.spec.js` exact web STOP expectations are intentionally left
  intact: they test current behavior and are reconciled in WUI-04, not here.
- The default launcher remains an uncommissioned ephemeral topology. The
  commissioned/disarmed/armed/active/queued/faulted/stale/offline and maximum/
  grouped/retired fixture matrix is still open; it is the remaining WUI-02
  deliverable before the browser baseline can claim the required owner states.
- A commissioned-owner (disarmed) browser fixture was added as
  `webui/playwright.owner.config.js` (persistent `--state-dir` under a fresh
  tempdir, `--control-profile configs/host-control.example.json` +
  `--provision-control`) and `webui/tests/owner.spec.js` (3/3 pass). It verifies
  the owner clean-run lifecycle on Control, the read-only owner zone notice on
  Configuration, and the manual operations entry on Watering against the real
  provisioned service.
- A commissioned-owner (armed) fixture was added as
  `webui/playwright.owner-armed.config.js` + `webui/tests/owner-armed.spec.js`
  (2/2 pass), which adds a zone and arms at revision 1 in `beforeAll`, then
  asserts `selected_zone.armed` and `global_ready` and the armed Watering view.
  Admission remains ineligible until flow observation is qualified, so no real
  hydraulic operation is started by this fixture.
- A commissioned-owner (active + queued) fixture was added as
  `webui/playwright.owner-active.config.js` +
  `configs/host-control.flow-observation.json` +
  `webui/tests/owner-active.spec.js` (2/2 pass). The profile qualifies a
  synthetic common meter and clean model session; the spec adds a zone, arms,
  and admits four operations so the queue reports one active and three waiting
  (`durable_live_count` 4). Synthetic qualification is algorithm verification,
  not installed-hardware or hydraulic proof. The fixture also asserts the
  retained owner operations render on History (owner-active 3/3).
- A faulted uncommissioned fixture was added as
  `configs/simui_topology.fault.json` + `webui/playwright.fault.config.js` +
  `webui/tests/fault.spec.js` (1/1): the topology carries WC/PC RS-485 fault
  flags and the Diagnostics fault list renders them. Host/browser fault-state
  evidence only, not physical-fault or safety qualification.
- `playwright.config.js` now ignores `owner*.spec.js` so the uncommissioned
  default suite (36/36) and boundary suite (4/4) remain green. Remaining
  fixture states (stale/offline, maximum/grouped/retired) build on this
  foundation and are still open.

### WUI-03 Clock Epoch/Offset Contract (2026-12-06)

The known `/status` gap (clock validity/source/age without authoritative
epoch/offset) is closed at the backend:

- `controllers/wc/api/wc_api.c` `handle_status` now serializes
  `time_epoch_s` (UTC epoch seconds, null when invalid), `time_offset_min`
  (configured fixed offset), `clock_generation` and `clock_boot_id`, using
  `irr_calendar_to_epoch` from `shared/control/scheduler.h`. Unavailable clock
  evidence is null, never a fabricated value or browser time.
- `tests/integration/test_wc_api.c` `test_status` asserts the four fields are
  present and null for a fixture without a registered clock source. Full
  CTest is 226/226 after the change.
- The browser already carries these fields through `state.status` (the
  dashboard merges the full `/status` response). Rendering a ticking controller
  clock in the header/footer instead of `new Date()` is WUI-05, not this change;
  no browser wall clock is introduced here.

Remaining WUI-03 breadth (typed device/zone/parameter identity, quantity/unit/
calibration, source age/quality across the observation boundary) is still open.

### WUI-05 Controller Clock Rendering (2026-12-06)

The header/footer now render the authoritative controller clock instead of the
browser wall clock:

- `webui/js/state.js` adds `recordStatus` (anchors the `/status` receipt on the
  client monotonic clock) and `statusClockNow` (UTC epoch + `time_offset_min`
  ticked by the monotonic delta, null when the snapshot is stale or the clock is
  unavailable). `webui/js/app.js` fetches `/status` at boot and every 30 s and
  renders with UTC getters so the browser timezone never affects the display;
  the unavailable placeholder is `--/--/-- --:--`.
- `webui/js/sections/dashboard.js` routes its `/status` merge through
  `recordStatus` so every fetch refreshes the clock anchor.
- Browser coverage: `tests/owner.spec.js` asserts the header renders a real
  `DD/MM/YY` + `HH:MM` from the commissioned clock; `tests/acceptance.spec.js`
  asserts the uncommissioned clock shows the unavailable placeholder. Owner
  disarmed 4/4, owner armed 2/2, default 36/36, boundary 4/4.
- The `build/host` binary was stale (pre-dating the clock change) and its link
  failed on a bad `bin/sim_wc_server` entry; removing that entry and rebuilding
  restored the normal tree. The clean `/tmp/kilo/ui-priority-baseline` build
  and its 226/226 CTest remain the authoritative native evidence.

### WUI-04 Global STOP Consolidation (2026-12-06, historical slice)

This historical slice removed the identified Watering and shell duplicate controls.
The later WUI-14 record above describes shared global ABORT, not an exact-operation
web STOP. Control also rendered a duplicate global abort at this historical slice;
the later working tree removes it. Backend and local exact-ID semantics remain
intact; global STOP reachability, behavior and physical isolation remain subject
to the open safety qualification, including the legacy checks cancel contract:

- `webui/js/components/safety-controls.js` no longer renders the disabled
  "STOP exact operation" affordance; the shell has one reachable "ABORT ALL"
  with the existing strict empty-body/deadline/dedup/no-replay behavior.
- `webui/js/sections/watering.js` no longer renders the exact-operation STOP
  (`/operations/stop`) or the duplicate `ABORT` (`/operations/abort`) buttons.
  The backend endpoints are unchanged and remain reachable for local/backend
  use; queued-only cancellation in `owner-queue.js` is untouched.
- Test migration: `watering.node.cjs` (158 pass), `watering.spec.js` (36 pass
  default), and `safety_controls.node.cjs` (9 pass) now assert the web
  STOP/ABORT buttons are absent; the actual-server subcase drives
  `/operations/stop` and `/operations/abort` directly via HTTP to retain
  backend exact-ID and global-abort coverage. Full CTest 226/226, browser
  owner 4/4, owner-armed 2/2, default 36/36, boundary 4/4.
- A readiness-gated re-arm review was added to Configuration
  (`webui/js/sections/configuration.js` `loadReArmReview`, new `config_arm_*`
  i18n keys): it shows global readiness and an "Arm this revision" action
  enabled only when `authority && global_ready`, posting the current revision.
  `owner.spec.js` asserts the card and button render. Owner 5/5; full CTest 227/227.
- At this slice, still open for WUI-04: move the Control clean-run/recovery lifecycle to
  Configuration and complete the readiness-gated re-arm review there. The Control
  section's own "Global ABORT" button is intentionally not removed in isolation:
  it fences the Control section's pending clean-run readback and recovery/close/
  open dialogs (sets `aborting`, invalidates the pending read), which the shell
  ABORT ALL does not. Relocating it requires moving that fencing together with
  the clean-run lifecycle to Configuration (WUI-10) so a shell abort still fences
  a pending local transition; removing only the button would leave a race where a
  pending readback could re-enable a transition after a shell abort.

### WUI-05 Shell (2026-12-06, in progress)

- `webui/index.html` makes the brand an interactive Home link
  (`<a class="brand" href="#dashboard">`, styled without link decoration),
  relabels the Dashboard destination to "Home", and `webui/js/app.js` marks no
  destination active on Home (`route !== "dashboard"`).
- The global STOP was relocated out of the header into a pinned bottom bar
  (`<footer class="bottom-bar">` holding `#safety-controls`), satisfying "only
  the brand is interactive in the header" and "pinned global STOP". The header
  now holds only the brand link and the status/clock facts. `safety_controls.node.cjs`
  now asserts the pinned STOP mounts outside `<main>` and before the footer clock.
- `tests/acceptance.spec.js` asserts the brand href, Home no-active state, the
  pinned ABORT ALL reachability, the seven bottom destinations, and the Logs
  scalar list. Full CTest 226/226; default 40/40, owner 4/4, owner-armed 2/2,
  owner-active 2/2, boundary 4/4.
- The bottom navigation now exposes the seven destinations (Home, Control,
  Status, Configuration, Logs, History, Debug) inside the pinned bottom bar.
  Historical routes (`watering`, `maintenance`, `updates`) remain deep-linkable
  secondary views; `app.js` `destinations` collapses their active marker onto
  Control/Configuration/Debug. A minimal `logs.js` section reuses the scalar
  log list so Logs is reachable before WUI-20 lands the canonical event model.

Still open for WUI-05: 320px/zoom/orientation acceptance and Back/Forward/
deep-link/invalid-route/reload coverage (WUI-27), and replacing the minimal
Logs section content with the canonical event model (WUI-20). The historical
route sections themselves are still present and will be demoted or removed as
their successors land.

### WUI-06 Localization Completeness (2026-12-06)

The EN/RU dictionaries are now complete and guarded by a regression test:

- `webui/js/i18n.js` gained an `Object.assign(I18N.ru, {...})` block with the
  222 missing Russian entries (owner queue, history/lookup/usage, policy editor
  fields/choices, control clean-run lifecycle, maintenance ledger, diagnostics,
  and log columns). `en` and `ru` now each hold 504 keys with no `t()` key
  falling back to the raw key.
- `webui/tests/i18n.node.cjs` (registered as `test_browser_i18n` in
  `tests/CMakeLists.txt`) asserts every `t()` key across `webui/js` resolves in
  both dictionaries and that the fallback is English-then-key without throwing.
- `tests/integration/test_webui_serve.c` `test_large_asset_not_truncated` buffer
  was raised 64 KiB → 128 KiB because `i18n.js` grew past the old bound.
- Full CTest 227/227 (new i18n test); default browser suite 40/40.
- `webui/tests/owner-armed.spec.js` adds a two-client conflict test: after
  arming, one client commits at revision 1 (→2) while a second client commits at
  the now-stale revision 1 and is rejected with 409. It also asserts the zone
  editor preserves an unsaved draft across a live refresh (Refresh queue does
  not reset the edited dose). Owner-armed suite 4/4.
- `webui/js/components/owner-queue.js` cancel review now focuses the Dismiss
  (Cancel) action on open and dismisses on Escape, satisfying the default-Cancel/
  focus-containment requirement for that review.

A later localization sweep replaced another 176 hardcoded UI strings (EN and
RU in the same edit) across safety controls, Status/checks, Control,
Configuration, History, Updates and Watering; the EN/RU dictionaries now hold
656 keys each with no `t()` key falling back to the raw key. HTTP/transport
wording, machine reason/fault/channel tokens, units, device roles and route/ID
values intentionally remain untranslated technical text. The full Node suite
passes 574/575 (one server-dependent skip) and the i18n coverage test remains
registered.

The Control clean-run/recovery and queue-cancel reviews now open with Cancel
focused, contain Tab/Shift+Tab, dismiss on Escape, and restore focus to the
invoker or a tabindex `-1` heading, including after ABORT invalidation; the help
popover restores its trigger. Inline (non-dialog) Configuration import/arm and
Updates reviews still have no modal Cancel semantics, and hidden-tab
delayed-readback plus browser/screen-reader qualification remain open.

### WUI-07 Binding Contract (2026-12-06, partial)

The existing commissioned-binding validation is now explicitly locked down by a
native regression test (no schema change):

- `tests/unit/test_configuration_api.cpp`
  `test_binding_contract_rejects_unbound_and_duplicate` verifies that after a
  valid zone commit (PC 100 / VC 1 / outlet 0), an unbound PC serial (101) is
  rejected with 400 and a duplicate destination on the same PC/VC/outlet is also
  rejected with 400 — "no unqualified mapping admits work" and "duplicate
  identities are explicit". Full CTest 227/227.

### WUI-07 Versioned Schema Migration Foundation (2026-12-06)

The G7 "versioned migration" foundation is in place without reinterpreting any
old byte:

- `shared/data/config_service.c` now writes schema 2 (`encode_version(..., 2)`)
  and accepts schema 1 on recovery (`decode` accepts version 1 and 2, re-encodes
  canonically in the decoded version). Schema 2 is byte-identical to schema 1
  except the schema byte; it is the migration base for the grouped-outlet field.
- `shared/data/config_service.h` documents schema 2 and the migration rule.
- `tests/unit/test_config_service.c` `test_corruption_and_order` now treats
  schema byte 3 as the unknown-schema corruption case, and a new
  `test_schema_1_records_recover_and_new_writes_use_schema_2` verifies a patched
  schema-1 record recovers (count/id/dose intact) and a subsequent commit writes
  schema 2 again. Full CTest 227/227.

### WUI-07 Grouped-Outlet Representation (2026-12-06)

The grouped-outlet bitmask is now represented in schema 2, with single-bit
admission only until grouped actuation lands (WUI-09):

- `irr_config_zone_t` gains `outlet_mask` (bit N = outlet N). `normalize_checked`
  derives `outlet_mask = 1<<outlet`; `encode` writes byte 6 as the mask for
  schema 2 and the single `outlet` for schema 1 (canonical per-version check);
  `decode` maps a schema-1 outlet to a single-bit mask and rejects any schema-2
  mask that is zero, wider than 4 bits, or multi-bit. Tombstone masks are
  skipped. `binding_conflict` now uses mask overlap.
- `tests/unit/test_config_service.c` adds
  `test_grouped_outlet_mask_rejected_until_actuation` (multi-bit mask -> recovery
  IO). Full CTest 227/227.

Remaining WUI-07: bind/retype/replace/reassign/remove rule coverage and the
grouped actuation itself (`ccu_runtime` still drives `valve_index = z.outlet`,
the single primary outlet), which belongs to WUI-09 bounded admission.

### WUI-08 Configured Enable Flag (2026-12-06, partial)

The per-zone configured ON/OFF flag is now durable and exposed, the foundation
for the inherited line/VC OFF hierarchy:

- `irr_config_zone_t` gains `enabled` (0 = off, 1 = on). Schema 2 byte 7 is now
  the enable flag; schema 1 recovery migrates `enabled=1`. `normalize_checked`
  preserves it, `encode_version`/`decode` handle it per version (schema 1 keeps
  byte 7 reserved zero).
- `configuration_api.c` parses an optional `enabled` (default 1) and serializes
  it; the nested-object branch was tightened from `i >= 12` to `i == 12 || i == 13`
  so the new field is not misread as a recurrence/moisture object.
- `test_config_service.c` adds `test_configured_enable_flag_round_trips` and
  updates the corruption case for byte 7. Full CTest 227/227.
- Configured OFF now stops admission: `ccu_runtime.cpp` readiness projection
  derives `enabled` from `policy != OFF && enabled != 0`, so a configured-off
  zone reports `ZONE_DISABLED` and is not admission-eligible.
  `test_ccu_runtime.cpp` `test_configured_off_disables_zone_readiness` verifies
  this. Fixture zone helpers (`shared_owner_fixture.cpp`, `test_ccu_runtime.cpp`,
  `test_host_control_owner.cpp`, `test_control_compaction.cpp`,
  `test_watering_loop.cpp`) now default `enabled = 1`.

Still open for WUI-08: line-level enable state and the effective-enable
inheritance, plus the OFF stop-and-cancel transaction semantics (reject new
admissions, request affected active stop and queue cancellation).

### WUI-09 Manual-Dose Policy (2026-12-06, partial)

The separately revisioned manual policy is durable and exposed:

- `irr_config_zone_t` gains `manual_dose_ul`, `manual_basis`,
  `manual_max_runtime_us`. Schema 3 extends the payload to 138 bytes (offsets
  121/129/130); `IRR_JOURNAL_MAX_PAYLOAD` raised 128 → 160. Recovery accepts
  schema 1/2 (121 bytes) and rewrites as schema 3; `encode_version`/`decode` are
  size- and version-aware via `payload_size(version)`.
- `normalize_checked` validates the manual basis and, when a manual dose is
  present, its scaled overflow and finite positive runtime; an absent dose
  normalizes the manual policy to zero (absent blocks a manual Start).
- `configuration_api.c` parses the optional `manual_*` fields (default absent)
  and serializes them.
- `test_config_service.c` adds `test_manual_policy_round_trips` and
  `test_absent_manual_policy_normalizes_to_zero`; `test_journal.c` capacity
  updated for the larger max payload. Full CTest 227/227.
- Manual Start now uses the manual policy and gates admission:
  `ccu_runtime.cpp` `startClientOperation` reads `manual_dose_ul`/`manual_basis`/
  `manual_max_runtime_us`, rejects an absent or overflowed manual policy with
  `IRR_OPERATION_STORE_ERR_ARGUMENT`, and enqueues the manual volume/runtime.
  `test_ccu_runtime.cpp` `test_absent_manual_policy_blocks_start` verifies this.
  Existing admission fixtures (shared_owner_fixture, host_owner/live_queue/
  clean_control/idle_recovery/control_compaction HTTP and the watering
  actual-server subcase) now set the manual fields.

Still open for WUI-09: independent manual trigger from the approved Control
tree and the no-duplicate/no-OFF-bypass retry semantics (the durable retry path
is already keyed and reused).

### WUI-11 Multiple Start Times (2026-12-06)

The schedule now supports multiple unique start times:

- `irr_recurrence_t` gains `start_count` (1..4) + `extra_hour[3]` +
  `extra_minute[3]` (hour:minute is the first). Schema 4 appends these at
  offsets 138..144 (145-byte payload); recovery accepts schema 1/2/3 and
  rewrites as schema 4.
- `normalize_checked` defaults `start_count` to 1, rejects invalid/duplicate
  start times, and zeroes unused slots. `irr_recurrence_valid` and the scheduler
  (`start_seconds`/`start_count` helpers, `irr_scheduler_next` and
  `irr_scheduler_advance`) evaluate every start time, so `due`/claim/missed-count
  cover multiple occurrences per day.
- `configuration_api.c` parses/serializes `start_count` and the flat
  `extra_hour_N`/`extra_minute_N` fields.
- `test_scheduler.c` adds `test_multiple_start_times`; scheduler tests use
  zero-initialized recurrences. Full CTest 227/227.

### WUI-12 Manual/Schedule Editor Fields (2026-12-06)

The structured zone editor now exposes the manual policy and multiple start
times so the WUI-09/WUI-11 backend fields are authorable:

- `webui/js/sections/watering.js` `wateringPolicyFields` adds `manual_dose_ul`,
  `manual_basis`, `manual_max_runtime_us` to the zone group and `start_count` +
  `extra_hour_1..3`/`extra_minute_1..3` to the recurrence group; the generic
  `loadDraft`/`readDraft` round-trips them. Fixtures in `watering.node.cjs` and
  `watering.spec.js` updated for the new defaults. Browser default 41/41;
  full CTest 227/227.

### WUI-08 Line-Enable Store And Inherited OFF (2026-12-06)

The durable line-enable store now provides the parent line OFF that a child
zone inherits:

- `shared/data/line_store.{h,c}` add a journal-backed per-PC line-enable store
  (4 lines per PC, up to 4 PCs; CHECKPOINT payload, defaults all enabled).
  `tests/unit/test_line_store.c` (2/2) covers default-enabled, disable+recover
  round-trip, and corruption.
- `ccu_runtime` gains `configureLineStore`/`disableLine`/`enableLine` and a
  `pcIndexOf` serial→index mapping; the readiness projection and
  `startClientOperation` now reject a configured-off zone or an inherited line
  OFF with `IRR_OPERATION_STORE_ERR_ARGUMENT`. `disableLine(pc, line, now_us)`
  also requests stop of the active operation and cancellation of queued
  operations on that line; `enableLine` re-enables the line without re-arming.
  `test_ccu_runtime.cpp` `test_line_off_blocks_manual_start` verifies a disabled
  line blocks the manual Start; `test_line_store.c` covers disable/enable
  round-trips. Full CTest 228/228.

This is a partial prototype, not completion of WUI-08. Subsequent source review
identified host-verifiable gaps in automatic admission, queued cancellation,
store failure handling, stable PC identity and service integration. Physical
stop/isolation evidence remains a separate WUI-28 qualification gate.

### WUI-15 Spendable Water Metric (2026-12-06)

Home now shows a qualified spendable-water row:

- `dashboard.js` adds `loadDashboardBudget` (fetches `/budget`, stores
  `state.budget`); `status-card.js` renders a "Spendable water" row from the
  shared ledger, unavailable when `tank_known` is false or the field is absent
  (never a LEVEL reading). New `status_spendable` EN/RU keys. Browser default
  41/41; full CTest 228/228.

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
