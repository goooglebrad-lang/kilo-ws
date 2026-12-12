# S01-S07 Element Traceability Checklist

## Baseline And Scope

Source inspection: 2026-12-06, HEAD `95571801d3e0c5f8ed68a5435554a586f98a46ad`.
**Historical snapshot:** the working tree has since changed. Individual rows and
evidence profiles below have not all been revalidated against those changes; use
the priority plan's later evidence and current code before making decisions.
Required WUI-01 traceability output; companion to
[`ui-priority-plan.md`](ui-priority-plan.md), not a change to its approval,
dependencies, task status or requirement status. Only this file is changed by
this traceability task. Pre-existing modifications to `plans/ui-priority-plan.md`
and `requirements/STATUS.md` are outside this task.

Authority: `requirements/webui/01_main_draft.md` through `07_debug_draft.md`,
each identifier index and feature table, its detailed contracts and remaining
dependencies, and `requirements/webui/screen-specification.md`. Reconciliation
in that specification controls placement and behavior. Sketch values, source
comments, endpoint names and test filenames are not proof of installed support.
In particular, supported monthly/N-day scheduler fields are not missing simply
because the approved multi-start editor is missing.

This is an inventory/closure checklist, not implementation acceptance. Every
listed ID has a classification, evidence profile, responsible WUI package and
remaining check. Multiple explicitly spelled-out IDs share a row only when the
same evidence/classification/check applies to each. No wildcard or range stands
in for an indexed ID. `[ ]` means the approved end-to-end contract still needs
closure; it does not mean existing safeguards should be removed or reimplemented.

Classifications:

| Code | Meaning |
| --- | --- |
| S | Supported for the exact stated scope, with source and relevant regression evidence; not automatically physical/browser-qualified. |
| P | Partial: concrete reusable implementation exists, but placement, schema, lifecycle or acceptance is incomplete. |
| M | Missing: no matching approved element/workflow found in the inspected implementation; adjacent legacy functionality is only a starting point. |
| B | Blocked: required service/hardware/provenance/approval contract is not established; keep the affected action disabled or value unavailable. |

No complete approved screen is classified S. Some narrow safety/export/server
contracts are supported, as qualified below; that does not make their enclosing
screen complete. M and B describe different gaps, not permission to omit required
features. UI-F/UI-T/UI-AC ownership remains in the priority plan's requirement map.

## Evidence Profiles

All repository paths are relative to the root. API paths below omit `/api/v1`.
Each profile explicitly separates present code/API/persistence/tests from the
missing approved contract. A row inherits all four evidence columns of its
profile; its final column narrows the acceptance check. Tests are inspected
regression starting points, not newly executed acceptance results. Node mocked
DOM, actual host HTTP, browser and physical evidence remain separate lanes.

| Key | Actual UI / service source and API | Persistence / authority | Existing tests and evidence limits |
| --- | --- | --- | --- |
| SH | `webui/index.html`, `webui/js/app.js`, `webui/js/components/header.js`, `webui/js/state.js`. Brand links to Home; bottom navigation includes Logs. The header uses the controller epoch/offset anchor and monotonic freshness, not browser wall time. | Route hash and volatile state; complete-snapshot freshness uses monotonic age. No durable shell authority or approved shared draft/return-state model. | `webui/tests/live_status.node.cjs` covers startup unknown, six-second expiry, malformed/late snapshots, resume and independent telemetry age. Browser tests are scoped starting points, not complete seven-screen acceptance. |
| STOP | `webui/js/components/safety-controls.js`, `sections/control.js`; `controllers/wc/api/operation_api.c` and `apps/control_owner.cpp`; POST `/operations/abort` with strict empty object. The shared component is mounted in the footer outside route forms; the duplicate Control abort was present in the historical slice and is now removed. | Owner abort/suspension and operation/ledger evidence are authoritative. Dispatch ACK is not physical stop. No automatic replay/re-arm; browser storage failure must not block abort. Identified web exact-stop affordances are removed; backend/local exact-ID stop remains protected. | `safety_controls.node.cjs` covers stale/offline-safe dispatch, duplicate suppression, whole-body deadline, unknown outcome and disposal. `control.node.cjs`, `tests/test_operation_api.c`, native clean-control/idle-recovery HTTP suites protect owner lifecycle. Bottom STOP/modal/mobile reachability and legacy checks cancel remain unqualified. |
| MET | `sections/dashboard.js:15-64`, `components/status-card.js:3-72`; `controllers/wc/api/wc_api.c` current/device telemetry handlers. GET `/telemetry/current`, `/telemetry/devices`, `/status`. Validity-aware uptime/battery/flow/capacity/light/temp exist; environment picks first online VC. No qualified weather barometer/%RH/scales, tank forecast or charging/runtime estimate contract established. | Volatile observations with `performance.now()` receipt age, not durable browser readings. Owner `/budget` is separate ledger evidence; scalar capacity is not proof of commissioned inventory. Boot/epoch, unit/quality/model provenance must be projected for each approved metric. | `evidence.node.cjs`, `live_status.node.cjs`, `tests/test_wc_api.c`. Existing unavailable/validity guards are useful; they do not prove forecast models, per-peripheral counters, charging state or physical sensors. |
| EVT | `sections/dashboard.js`, `components/log-list.js`; Home reads bounded canonical fault/operation events from GET `/history/events?limit=5`, separately from legacy scalar history. Rows include type, source, code, severity and owner-monotonic time; last-known and retry states exist. | Retained event evidence is not a complete operation contribution store or a controller calendar timestamp. Record-time validity is distinct from live transport freshness; complete event continuity and consumption/outcome evidence remain open. | `evidence.node.cjs`, `tests/test_wc_api.c` and the priority plan's scoped Home evidence are starting points; no complete five-field Home or eight-field Logs/event-index acceptance is claimed. Do not map scalar sample validity to delivery OK. |
| TOP | `sections/configuration.js`; GET `/network`, `/config/owner`, revision-pinned `/config/owner/zones`. `controllers/wc/api/configuration_api.c`, `shared/data/config_service.{c,h}`, `controllers/wc/ccu/ccu_runtime.cpp`. Owner UI is read-only here; zone editing is in Watering. Existing serial/outlet/plant/network fields are not a complete commissioned four-line tree, grouped-outlet binding or independent parent/child enablement model. Legacy `/config/zones/*` mutations in `wc_api.c` must not become product simulator topology editing. | Append-only zone journal with stable ID/revision, CAS, disarm-before-commit and tombstones; later schemas add manual policy and multiple starts with older-schema recovery. Grouped outlets and inherited parent/child enablement still require service and capacity review. | `network.node.cjs` verifies attached-owner paging/no fallback; `watering.node.cjs`, `tests/test_configuration_api.c`, `tests/test_config_service.c`, `tests/test_ccu_runtime.cpp`. Need real discovery/binding/replacement/count-transition/inherited-OFF fixtures and target readback. |
| RUN | `sections/watering.js`, `components/owner-queue.js`, `sections/control.js`; owner readiness, configuration, operation and queue APIs. Control review and intent/reconciliation reuse exists; working-tree configuration includes independent manual policy fields, but the approved tree and complete admission workflow remain incomplete. | Preserve `localStorage` key `watering.owner.intent.v1`, exact original body/key/authority/ambiguous state; never silently assign a new authority or replay. Owner/ledger services supply authority; queued-only cancel never falls back to stop. | `watering.node.cjs`, `queue.node.cjs`, `control_intent_regression.node.cjs` and `control-review.spec.js`; the latter uses synthetic owner data and intercepted mutations for EN/RU keyboard and abort fences, not physical execution. Native owner/queue suites remain separate evidence; cross-tab coordination remains open. |
| CFG | `sections/watering.js`, `controllers/wc/api/configuration_api.c`, `shared/data/config_service.{c,h}`, `shared/control/scheduler.{c,h}`, `shared/control/moisture.{c,h}`, `controllers/wc/ccu/watering_loop.cpp`. Owner validate/explain/preview/upsert/delete and `/control/arm` exist. Working-tree recurrence includes bounded multiple starts and manual policy fields; the approved complete editor and preview remain open. | Revision-gated durable zone policy includes schema migration for manual policy and multiple starts; older records default manual policy to absent. Checked dose and bounded campaigns are reusable, but distinct inherited enablement, calibration capture and full common-setup state remain open. | `watering.node.cjs`, `test_configuration_api`, `test_config_service`, `test_scheduler`, `test_moisture`, `test_watering_loop`, `test_ccu_runtime`. C-core policy validation is not proof of full editor, multi-time semantics, sensor calibration or setup acceptance. |
| NET | `sections/configuration.js:154-263`, `wc_api.c` network handlers; GET/POST `/config/network`, expected uint32 revision. SSID/masked secret, preserve-by-omission and explicit clear exist; URL/`[QR]` placeholder, not a QR encoder. | `shared/data/config_store.{c,h}` and service-owned network revision. Secret is not read back. Lost/conflicting save inhibits replay until explicit reload. Full reviewed network reconnect flow and setup checkpoints are incomplete. | `network.node.cjs` covers revision binding, lost response, blocked replay, double submit, clear/replace conflict; `test_wc_api` covers API. Need real QR equality, UTF-8 byte bounds, credential redaction and reconnect/browser tests. |
| SET | `sections/configuration.js`, `sections/control.js` clean-open/recover reviews, Watering `/control/arm`; `controllers/wc/api/control_run_api.c`. A partial setup checklist links to checks and returns focus in memory after a discard warning; it does not restore positional drafts or secrets. Complete setup/time/settings/re-arm composition is absent. `/status` clock quality is not a full reviewed civil-time editing API. | Owner run/checkpoint/clock authority is separate from network and zone stores. Save/ON/import/check/ack/reconnect must not arm. Durable resumable commissioning checklist and complete reviewed time apply/readback need service integration. | `control.node.cjs`, `network.node.cjs`, native `test_clean_control_http`, `test_idle_recovery_http`, `test_control_run_api`; no complete setup checklist/network/time/Arm browser acceptance. |
| CHK | `sections/system-checks.js`, `controllers/wc/ccu/check_coordinator.cpp`, `check_run_c_api.cpp`, `wc_api.c` `/check-runs`. Preset review includes unchecked consent; owner starts are blocked and hydraulic Start remains disabled even with consent. Legacy cancel is a migration gap against global-only web stop. | Legacy run/result state is not a qualified retained owner check history. Service must own exact checklist, binding/revision, bounded water/runtime, exclusivity, identity reconciliation and retained incomplete results. | `system_checks.node.cjs`, `test_check_coordinator`, `test_wc_api`. Client consent alone never qualifies hydraulic execution; actual owner interruption/isolation and physical checks remain required. |
| MAINT | `sections/maintenance.js:5-60,96-120`, `shared/control/maintenance.{c,h}`, `wc_api.c`; GET `/maintenance`, legacy POST `/maintenance/fill`, `/blowout`, `/load`. Owner presentation is strictly read-only budget evidence. Legacy one-click operations with a 1000 ml input are not approved reviewed water flush/air blow-out jobs. | Owner tank/ledger authority distinct from legacy maintenance state. No qualified owner flush/air job, preparation consent, reconnectable job identity or safe-shutdown workflow established. Never alias fill/load to water flushing or invent air capability. | `test_host_control_service`, `test_ccu_runtime`, `test_wc_api`; new reviewed owner procedure/consent/readback/browser and hydraulic evidence required. |
| BACK | `sections/configuration.js`, `controllers/wc/api/configuration_api.c` and config service provide versioned zone-set export, validation/import and irrigation reset; this is not whole-system backup. | Atomic revision-gated zone-set publication and scoped reset preserve network credentials, history and protected counters; imported configuration remains disarmed. | `test_configuration_api`, `test_config_service`, `network.node.cjs` are scoped starting points; two-browser CAS and browser acceptance remain open. The broader functional backup requirement and its scope decision remain unresolved, not closed by the zone-set decision. |
| OPS | `sections/history.js`, `sections/logs.js`, `controllers/wc/api/operation_api.c`, `shared/data/operation_query.{c,h}`, `operation_store.{c,h}`. Owner recent records, exact-ID lookup, Logs-to-History scope handoff and filtered all-pages-before-Blob CSV/JSON assembly exist; the full separate Operations context remains open. | Bounded recent projection with generation/high-water/authority pins and incomplete-history metadata. Zone, trigger, outcome and accepted-monotonic-time filters exist; they are not civil UTC. No qualified complete canonical usage contribution query established. | Focused Node and isolated commissioned-owner Chromium cover two-page zone-filtered exports and a real generation conflict; other filters, complete archives and physical delivery remain unqualified. |
| TEL | `sections/history.js`, `components/chart.js`, `shared/data/query.{c,h}`, `wc_api.c`. Bounded typed catalog and multi-series lanes plus History/Now/Table presentation exist as partial slices; retained retired-device identities, full metadata and approved download scope remain open. | Retained scalar/sensor history, source ranges/epochs/calibration metadata incomplete for target contract. View variables are volatile; persistence of parameter selection is undecided. Current snapshots are not historical graph tables; legacy log export is not visible telemetry export. | Focused Node and controlled Chromium cover bucket tables, gaps and graph interactions; retired-device catalog, complete typed grouping, multi-series downloads and target qualification remain open. |
| DIAG | `sections/diagnostics.js`, `components/debug-panel.js`, `controllers/wc/api/control_run_api.c`, `wc_api.c`; owner `/control/readiness`, `/config/owner`, exact authority-bound `/operations` lookup, legacy `/devices`/telemetry diagnostic reads. Owner health/gates and lookup are reusable, not approved PC/WC/VC peripheral composition or fault inbox. Legacy reset/settings calls do not prove protected scoped reset/audit. | Observations/readiness are volatile and freshness-gated; retained lookup is read-only operation-store evidence. No complete durable fault acknowledgement/clearance/requalification registry or qualified peripheral service-life denominator supplied by these UI paths. | `diagnostics.node.cjs`, `evidence.node.cjs`, `test_control_run_api`, `test_ccu_runtime`, `test_wc_api`; need actual device metrics, fault registry, protected reset, return-context and source/epoch acceptance. |
| FW | `sections/updates.js:1-65,154-203`, `shared/data/update.{c,h}`, `wc_api.c`; `/updates/begin`, `/updates/chunk`, `/updates/activate`. Explicit 256-byte WC-CCU host recovery model, fixed body bounds, separate staging/activation review, ACK progress. PC/VC/PSU targets, individual selection, server cancellation and running-version proof unsupported; owner updates refused. | Volatile browser update state and limited service staging are not a durable target-bound resumable upload session or bootloader qualification. CRC is integrity, not authenticity. Local file clearing cannot cancel staged server bytes. | `updates.node.cjs`, `test_wc_api`; need actual target transport/manifest trust/power/exclusive ownership/session offset/cancel/recovery/observed boot tests. No increased constants, new hardware or automatic reactivation/re-arm authorized. |
| UX | `webui/js/i18n.js`, `components/help-popover.js`, per-view review code, `webui/style.css`, `index.html`; local assets exist but no complete shared W23 draft/conflict/focus/secondary router contract. `webui/CMakeLists.txt`, `tools/minify.py`, `apps/static_files.c`, `shared/net/http.*` preserve existing serving/access implementation. | Locale/view preferences are not controller state. Draft loss, unknown outcome and conflict require explicit treatment. Trusted Host/Origin checks are not authentication or a production session policy. | `boundary.spec.js`, `acceptance.spec.js`, `api.node.cjs`, `test_webui_serve`, `test_http_access`, `test_wc_api`; local/compressed assets and access checks are established reuse, not a reason to reopen implemented static serving/CORS. Full EN/RU/mobile/keyboard/STOP/layout/security qualification remains open. |

## S01 Home And Shared Shell

Source: `requirements/webui/01_main_draft.md` sections 3.1/3.2 and details.
Shell contracts apply on every screen and secondary view, not just Home.

| Check | Indexed ID(s) | Class / profile | WUI owner(s) | Remaining exact contract / check |
| --- | --- | --- | --- | --- |
| [ ] | `S01.HDR` | P / SH | WUI-03, WUI-05 | Four ordered clusters, only brand interactive; compact readable single-row EN/RU at 320px. |
| [ ] | `S01.HDR.BRAND`, `S01.HDR.BRAND.ICON`, `S01.HDR.BRAND.TEXT` | P / SH | WUI-05 | Linked text brand exists; leaf/TIS identity cluster and persistent simulated-host declaration remain open. |
| [ ] | `S01.HDR.BRAND.LINK` | P / SH | WUI-05, WUI-06 | Home link exists; qualify offline activation, return to top and dirty-draft handling without reload or silent loss. |
| [ ] | `S01.HDR.CONN`, `S01.HDR.CONN.STATE` | P / SH | WUI-03, WUI-05 | Map Connected/Warning/Disconnected from qualified transport/snapshot evidence, separate source age. |
| [ ] | `S01.HDR.CONN.ICON`, `S01.HDR.CONN.STATE.ICON` | P / SH | WUI-05, WUI-27 | Host and redundant state icons accompany current connection text; Chromium narrow-layout checks pass, but screen-reader qualification remains open. |
| [ ] | `S01.HDR.SYS`, `S01.HDR.SYS.STATE` | P / SH | WUI-03, WUI-05 | Typed OK/WARN/ERR/IRR/UNK; activity never masks faults, summary not admission. |
| [ ] | `S01.HDR.SYS.ICON`, `S01.HDR.SYS.STATE.ICON` | P / SH | WUI-05, WUI-27 | System and matching icons accompany existing OK/WARN/unknown text; authoritative ERR/IRR states and screen-reader qualification remain open. |
| [ ] | `S01.HDR.DATETIME`, `S01.HDR.DATETIME.TEXT` | P / SH | WUI-03, WUI-05 | Controller anchor/offset and monotonic ticking exist; qualify full stale, epoch and accessible presentation contract. |
| [ ] | `S01.HDR.DATETIME.ICON` | P / SH | WUI-05 | Decorative clock glyph and controlled Chromium layout checks exist; full accessible date/time/offset and screen-reader qualification remain open. |
| [ ] | `S01.STS` | P / MET | WUI-15 | Exactly uptime/tank/one accumulator in ordered read-only panel, not existing multi-metric list. |
| [ ] | `S01.STS.UPTIME` | P / MET | WUI-03, WUI-15 | Identified WC/CCU boot-monotonic anchor, D:HH:MM:SS and fresh-only interpolation. |
| [ ] | `S01.STS.TANK`, `S01.STS.TANK.PERCENT`, `S01.STS.TANK.LITERS` | P / MET | WUI-15 | One commissioned measured/estimated source; consistent liters/percent/basis and age, not scalar-to-ledger equivalence. |
| [ ] | `S01.STS.TANK.IMAGE` | M / MET | WUI-15 | Tank fill distinct from unknown/unsupported and measured zero. |
| [ ] | `S01.STS.TANK.FORECAST` | B / MET, OPS | WUI-15, WUI-20 | Qualified recent consumption/window/coverage; insufficient or zero history unavailable, never infinite reserve. |
| [ ] | `S01.STS.POWER`, `S01.STS.POWER.IMAGE`, `S01.STS.POWER.PERCENT` | P / MET | WUI-03, WUI-15 | Existing battery bar/validity is partial; qualify one PSU SOC source/model and unknown fill. |
| [ ] | `S01.STS.POWER.TIME`, `S01.STS.POWER.SOURCE` | B / MET | WUI-03, WUI-15 | Qualified supply/charging/discharging/full/idle state and estimate model; external power does not establish charging. |
| [ ] | `S01.WX` | M / MET | WUI-15 | Two-row local ambient dashboard, not arbitrary first-online VC values. |
| [ ] | `S01.WX.PRESSURE`, `S01.WX.PRESSURE.VALUE`, `S01.WX.PRESSURE.HIST` | B / MET | WUI-03, WUI-15 | Qualified barometer/unit/scales; never hydraulic/VC-inferred pressure or reliable forecast. |
| [ ] | `S01.WX.PRESSURE.ICON` | M / MET | WUI-15 | Ambient barometer icon, paired with explicit unavailable state when gated. |
| [ ] | `S01.WX.LIGHT`, `S01.WX.LIGHT.VALUE` | P / MET | WUI-03, WUI-15 | Lux exists; require commissioned ambient source, units, age and quality. |
| [ ] | `S01.WX.LIGHT.ICON`, `S01.WX.LIGHT.HIST` | M / MET | WUI-15 | Labeled current-position scale, not history; declared bounds, unknown not minimum. |
| [ ] | `S01.WX.HUMIDITY`, `S01.WX.HUMIDITY.VALUE`, `S01.WX.HUMIDITY.HIST` | B / MET | WUI-03, WUI-15 | Actual ambient %RH and bounds, never soil moisture substitution. |
| [ ] | `S01.WX.HUMIDITY.ICON` | M / MET | WUI-15 | Humidity icon plus value/quality text. |
| [ ] | `S01.WX.TEMP`, `S01.WX.TEMP.VALUE` | P / MET | WUI-03, WUI-15 | Existing VC temperature is not automatically local weather; qualify source/location/scale. |
| [ ] | `S01.WX.TEMP.ICON`, `S01.WX.TEMP.HIST` | M / MET | WUI-15 | Thermometer current-position scale with declared bounds and explicit unknown. |
| [ ] | `S01.NAV` | P / SH | WUI-05 | Six bottom destinations in approved order plus separated pinned STOP; retain old route redirects. |
| [ ] | `S01.NAV.CONTROL`, `S01.NAV.CFG`, `S01.NAV.HISTORY` | P / SH | WUI-05 | Existing hash destinations need new screen contexts, cached stale navigation and return state. |
| [ ] | `S01.NAV.STATUS`, `S01.NAV.LOGS`, `S01.NAV.DEBUG` | P / SH | WUI-05 | Destinations include Logs; complete approved compositions and return contexts remain open. |
| [ ] | `S01.NAV.STOP` | P / STOP | WUI-04, WUI-05 | Footer STOP exists; qualify it as the only web stop, with no confirmation/dirty/modal/clock block, unknown not stopped. |
| [ ] | `S01.NAV.ACTIVE` | P / SH | WUI-05 | None on Home, exactly one on 02-07 including secondary views, never STOP. |
| [ ] | `S01.EVT`, `S01.EVT.ROW` | P / EVT | WUI-15, WUI-20 | Typed newest-first recent events with stable IDs, bounded pages, failure distinct from empty. |
| [ ] | `S01.EVT.ROW.TIME` | P / EVT | WUI-15, WUI-20 | Home shows exact validated owner-monotonic microseconds and localized non-UTC basis; controller calendar time, validity and timezone remain unavailable from the event contract. |
| [ ] | `S01.EVT.ROW.TEXT`, `S01.EVT.ROW.TARGET`, `S01.EVT.ROW.WATER`, `S01.EVT.ROW.STATUS` | M / EVT, OPS | WUI-15, WUI-20 | Actual event type/historic binding/consumption/outcome; scalar/channel/validity cannot synthesize these. |

### S01 Feature Checks

| Check | Feature ID(s) | Class / profile | WUI owner(s) | Required behavior |
| --- | --- | --- | --- | --- |
| [ ] | `S01.HDR.F1`, `S01.HDR.F7` | P / SH | WUI-05, WUI-06 | Persistent linked brand, offline Home/top and reviewed dirty navigation. |
| [ ] | `S01.HDR.F2`, `S01.HDR.F3` | P / SH | WUI-03, WUI-05 | Qualified independent transport/system words, stale summary UNK. |
| [ ] | `S01.HDR.F4` | P / SH | WUI-05, WUI-27 | Redundant state icons and text exist; complete state mapping and screen-reader qualification remain open. |
| [ ] | `S01.HDR.F5` | P / SH, STOP | WUI-04, WUI-05 | Remove extra header controls after safe relocation; no safety interference. |
| [ ] | `S01.HDR.F6` | P / SH | WUI-03, WUI-05 | Controller-derived clock exists; qualify ticking and stale behavior across the full shell, without client substitution. |
| [ ] | `S01.STS.F1` | P / MET | WUI-03, WUI-15 | Boot-aware monotonic fresh-only formatted uptime. |
| [ ] | `S01.STS.F2`, `S01.STS.F3`, `S01.STS.F5` | P / MET | WUI-15 | Qualified tank/battery display, consistent units/unknowns and no writes. |
| [ ] | `S01.STS.F4`, `S01.STS.F6` | B / MET, OPS | WUI-15, WUI-20 | Actual charge/discharge model and qualified water forecast. |
| [ ] | `S01.WX.F1`, `S01.WX.F3`, `S01.WX.F4`, `S01.WX.F5`, `S01.WX.F7` | P / MET | WUI-03, WUI-15 | Local source selection, lux/temp scales, unknown/stale and no commands. |
| [ ] | `S01.WX.F2`, `S01.WX.F6` | B / MET | WUI-03, WUI-15 | Actual ambient pressure/%RH sources and bounds. |
| [ ] | `S01.NAV.F1`, `S01.NAV.F2`, `S01.NAV.F3`, `S01.NAV.F4` | P / SH | WUI-05, WUI-06 | Approved routes/active state/offline stale views; navigation sends no mutations. |
| [ ] | `S01.NAV.F5` | P / STOP | WUI-04, WUI-05, WUI-27 | Immediate global-only web STOP through every overlay/offline state, observed results only. |
| [ ] | `S01.EVT.F1`, `S01.EVT.F4`, `S01.EVT.F5` | P / EVT | WUI-15, WUI-20 | Typed ordered bounded list, record quality/unknowns, no mutations. |
| [ ] | `S01.EVT.F2`, `S01.EVT.F3` | M / EVT, OPS | WUI-15, WUI-20 | Five real event fields, outcome mapping preserves stopped/aborted/unknown detail. |

## S02 Control

Source: `02_control_draft.md` sections 3.1/3.2/3.5. Reuse shared shell rows;
Control owns no configuration controls. Independent manual policy is a gate,
not an automatic-policy dose fallback.

| Check | Indexed ID(s) | Class / profile | WUI owner(s) | Remaining exact contract / check |
| --- | --- | --- | --- | --- |
| [ ] | `S02.VIW`, `S02.TREE` | M / TOP, RUN | WUI-05, WUI-14 | Compose read-only independently scrolling commissioned tree and retain reachable STOP. |
| [ ] | `S02.TREE.PC`, `S02.TREE.LINE`, `S02.TREE.LINE.NAME` | P / TOP | WUI-07, WUI-14 | Actual PCs, exactly four lines each, stable IDs, no inferred multi-PC execution support. |
| [ ] | `S02.TREE.LINE.MODE`, `S02.TREE.LINE.FLOWERS` | P / TOP, CFG | WUI-08, WUI-14 | Flower-fed/VC-fed/empty exclusive; localized by-time summary/count not row-index identity. |
| [ ] | `S02.TREE.LINE.ONOFF`, `S02.TREE.VC.ONOFF` | B / TOP | WUI-07, WUI-08, WUI-14 | Read-only configured/effective flags, parent OFF reason while preserving child flag. |
| [ ] | `S02.TREE.LINE.IRG`, `S02.TREE.VC.IRG`, `S02.TREE.IRG` | B / RUN, TOP | WUI-09, WUI-14 | One canonical IRG per flower-bearing stable target/group, none on root/VC-fed parent/empty/count. |
| [ ] | `S02.TREE.VC`, `S02.TREE.VC.ADDR`, `S02.TREE.VC.MODE`, `S02.TREE.VC.FLOWERS` | P / TOP, CFG | WUI-07, WUI-14 | Real stable zone/binding identity, address only metadata; mode/options/count with unknown distinct from zero. |
| [ ] | `S02.TREE.IRRIGATING` | P / RUN | WUI-14 | Match observed operation target, never retarget on queue advance or invent phase. |
| [ ] | `S02.TREE.STATE`, `S02.TREE.EMPTY` | M / TOP, SH | WUI-14 | Explicit loading/no-PC/unknown/stale, preserve last tree, disable ordinary stale IRG. |
| [ ] | `S02.IRG`, `S02.IRG.TARGET`, `S02.IRG.FLOWERS` | P / RUN, UX | WUI-06, WUI-14 | Target review before dispatch, stable PC/zone/binding/revision and count, no amount editor. |
| [ ] | `S02.IRG.BASIS`, `S02.IRG.AMOUNT` | B / RUN, CFG | WUI-09, WUI-14 | Independent configured fixed dose/maximum runtime/service total, no automatic or moisture fallback. |
| [ ] | `S02.IRG.GATES` | P / RUN | WUI-03, WUI-09, WUI-14 | Fresh scope/policy/binding/authority/tank/budget/effective enablement; failed/unknown review explains inhibition. |
| [ ] | `S02.IRG.WARN`, `S02.IRG.START` | P / RUN, UX | WUI-06, WUI-09, WUI-14 | Reviewed one intent, persistence before send, acceptance may queue and schedule unchanged. |
| [ ] | `S02.IRG.CANCEL`, `S02.IRG.CLOSE` | M / RUN, UX | WUI-06, WUI-14 | Cancel default focus and dispatch-free; Close after start only dismisses, never stops. |
| [ ] | `S02.IRG.PROGRESS`, `S02.IRG.RESULT`, `S02.IRG.ERROR` | P / RUN | WUI-14 | All service outcomes/reasons; ambiguous remains pending across close/reload; reconcile original intent/authority, no automatic new run. |

### S02 Feature Checks

| Check | Feature ID(s) | Class / profile | WUI owner(s) | Required behavior |
| --- | --- | --- | --- | --- |
| [ ] | `S02.TREE.F1`, `S02.TREE.F3`, `S02.TREE.F4` | M / TOP, RUN | WUI-07, WUI-08, WUI-14 | Four-line exclusive hierarchy, only correct canonical IRG controls, no edits on Control. |
| [ ] | `S02.TREE.F2` | P / SH | WUI-05 | Shared shell, only Control destination active. |
| [ ] | `S02.TREE.F5`, `S02.TREE.F6`, `S02.TREE.F7`, `S02.TREE.F8` | P / RUN, TOP | WUI-09, WUI-14 | Review stable target without dispatch; stale/OFF/busy reasons; observed activity disables duplicate start. |
| [ ] | `S02.IRG.F1`, `S02.IRG.F2` | B / RUN, CFG | WUI-09, WUI-14 | Independent manual-dose summary plus all known-pass service admission gates. |
| [ ] | `S02.IRG.F3`, `S02.IRG.F4`, `S02.IRG.F6` | P / RUN | WUI-14 | Persist original request/reconcile all phases, never change configuration or replay a new identity. |
| [ ] | `S02.IRG.F5` | M / RUN, UX | WUI-06, WUI-14 | Cancel/Close dispatch-free; global STOP accessible outside focus containment. |

## S03 Status

Source: `03_status_draft.md` sections 3.1-3.5. In addition to literal index
rows, explicitly expand its mandated WC/VC RS-485 suffixes below. Peripheral
instances are the 15 PC, 9 WC and 6 VC source roles, not invented sensors.

| Check | Indexed ID(s) | Class / profile | WUI owner(s) | Remaining exact contract / check |
| --- | --- | --- | --- | --- |
| [ ] | `S03.IDX`, `S03.IDX.CARD` | M / MET | WUI-15, WUI-16 | Exactly three ordered compact read-only cards; 320px readability and unknown fills. |
| [ ] | `S03.IDX.UPTIME`, `S03.IDX.UPTIME.VALUE` | P / MET | WUI-03, WUI-16 | Same WC/CCU boot-monotonic source as Home; since-date only with valid clock. |
| [ ] | `S03.IDX.TANK`, `S03.IDX.TANK.VALUE`, `S03.IDX.TANK.AMOUNT` | P / MET | WUI-15, WUI-16 | Commissioned level, consistent percent/absolute units/source, stale not zero. |
| [ ] | `S03.IDX.TANK.BAR` | M / MET | WUI-16 | Known relative level versus explicitly unavailable, not a history plot. |
| [ ] | `S03.IDX.TANK.DAYS` | B / MET, OPS | WUI-15, WUI-20 | Same qualified forecast/window/coverage gate as Home. |
| [ ] | `S03.IDX.POWER`, `S03.IDX.POWER.VALUE`, `S03.IDX.POWER.BAR` | P / MET | WUI-03, WUI-16 | One qualified SOC source, no second battery, unknown not measured-empty. |
| [ ] | `S03.IDX.POWER.EXT`, `S03.IDX.POWER.CHARGE` | B / MET | WUI-03, WUI-16 | Report actual supply and charging state; qualified time-to-full only. |
| [ ] | `S03.CMP`, `S03.CMP.PC`, `S03.CMP.WC`, `S03.CMP.VC` | M / DIAG | WUI-07, WUI-16 | Actual PC then WC then VC blocks, source identities/retired evidence and separate empty/unknown. |
| [ ] | `S03.CMP.HDR`, `S03.CMP.HDR.ICON`, `S03.CMP.HDR.ADDR`, `S03.CMP.HDR.STATUS` | M / DIAG | WUI-03, WUI-16 | Stable source plus address/role; fresh declared-child aggregate FAIL > WRN > UNK > OK. |
| [ ] | `S03.CMP.PERIPH`, `S03.CMP.PERIPH.LABEL`, `S03.CMP.PERIPH.STATUS` | B / DIAG | WUI-03, WUI-16 | Typed per-peripheral capability/health source, absent unsupported versus stale unknown, no transport-implies-hardware-FAIL. |
| [ ] | `S03.CMP.PERIPH.ONTIME`, `S03.CMP.PERIPH.RESOURCE`, `S03.CMP.PERIPH.WRITES` | B / DIAG | WUI-03, WUI-16 | Powered/active/cumulative/service epochs; EEPROM writes not uptime; qualified denominator/rated limit, no invented life %. |
| [ ] | `S03.CMP.PC.RS485`, `S03.CMP.WC.RS485`, `S03.CMP.VC.RS485` | B / DIAG | WUI-03, WUI-16 | Device-scoped actual communication counters with reset/boot epochs, not browser transport. |
| [ ] | `S03.CMP.PC.RS485.RX_BYTES`, `S03.CMP.PC.RS485.TX_BYTES`, `S03.CMP.PC.RS485.RX_PACKETS`, `S03.CMP.PC.RS485.TX_PACKETS`, `S03.CMP.PC.RS485.RX_ERRORS`, `S03.CMP.PC.RS485.TIMEOUTS` | B / DIAG | WUI-03, WUI-16 | Qualify all six PC counter units/scope/epoch and decreases as discontinuities. |
| [ ] | `S03.CMP.WC.RS485.RX_BYTES`, `S03.CMP.WC.RS485.TX_BYTES`, `S03.CMP.WC.RS485.RX_PACKETS`, `S03.CMP.WC.RS485.TX_PACKETS`, `S03.CMP.WC.RS485.RX_ERRORS`, `S03.CMP.WC.RS485.TIMEOUTS` | B / DIAG | WUI-03, WUI-16 | Same six counters explicitly required by index prose, actual WC channel semantics to qualify. |
| [ ] | `S03.CMP.VC.RS485.RX_BYTES`, `S03.CMP.VC.RS485.TX_BYTES`, `S03.CMP.VC.RS485.RX_PACKETS`, `S03.CMP.VC.RS485.TX_PACKETS`, `S03.CMP.VC.RS485.RX_ERRORS`, `S03.CMP.VC.RS485.TIMEOUTS` | B / DIAG | WUI-03, WUI-16 | Same six counters explicitly required by index prose; per stable VC, no merging address reuse. |
| [ ] | `S03.CHECK`, `S03.CHECK.PRESET`, `S03.CHECK.LIST` | P / CHK | WUI-16, WUI-17 | Status composition and service-supported exact presets/custom checklist, not client preset assumptions. |
| [ ] | `S03.CHECK.PATH`, `S03.CHECK.VOLUME`, `S03.CHECK.RUNTIME` | B / CHK | WUI-07, WUI-17 | Fresh stable binding/revisions and server-owned physical-effect water/runtime bounds. |
| [ ] | `S03.CHECK.CONSENT`, `S03.CHECK.RUN` | B / CHK, UX | WUI-06, WUI-17 | Fresh unchecked consent invalidated by edits, explicit review and exclusive owner admission; retain hydraulic/owner disablement. |
| [ ] | `S03.CHECK.OPERATION`, `S03.CHECK.RESULTS` | P / CHK | WUI-17 | Request/check/operation IDs, typed observed results/reasons/readings/calibration provenance, unknown/INCOMPLETE not PASS. |
| [ ] | `S03.CHECK.HISTORY` | M / CHK, OPS | WUI-17, WUI-20 | Exact retained check result link and coverage, not fabricated from legacy transient report. |

Peripheral instance checklist (all inherit DIAG, classification B, WUI-03/16):

- [ ] PC: `main-software`, `pump-main`, `pump-second`, `valve-1`, `valve-2`, `valve-3`, `valve-4`, `flow`, `env`, `rs485`, `eeprom`, `leak`, `pressure`, `light`, `adc`.
- [ ] WC: `main-software`, `sd`, `power-1`, `power-2`, `adc`, `acc-temp`, `acc-temp-sensors`, `accumulator`, `wifi`.
- [ ] VC: `main-software`, `light`, `main-valve`, `temp`, `adc`, `power`.

For every actual peripheral instance verify source ID, installed capability,
typed health, counter meaning/unit/epoch, age/quality, and resource-model basis.
WC `acc-temp` versus `acc-temp-sensors` semantics remain unresolved; keep distinct
IDs and do not claim two supported health channels from one temperature value.

### S03 Feature Checks

| Check | Feature ID(s) | Class / profile | WUI owner(s) | Required behavior |
| --- | --- | --- | --- | --- |
| [ ] | `S03.IDX.F1`, `S03.IDX.F5`, `S03.IDX.F6` | P / SH, MET | WUI-05, WUI-16 | Three-card order/read-only composition and shared Status-active shell. |
| [ ] | `S03.IDX.F2`, `S03.IDX.F3` | P / MET | WUI-03, WUI-16 | Boot-scoped uptime; qualified level/absolute amount plus gated forecast. |
| [ ] | `S03.IDX.F4` | B / MET | WUI-03, WUI-16 | Qualified SOC/supply/charging model and unavailable states. |
| [ ] | `S03.CMP.F1`, `S03.CMP.F7` | M / DIAG | WUI-07, WUI-16 | Actual PC/WC/VC ordering, empty versus unknown, no mutations. |
| [ ] | `S03.CMP.F2`, `S03.CMP.F3`, `S03.CMP.F4`, `S03.CMP.F5`, `S03.CMP.F6` | B / DIAG | WUI-03, WUI-16 | Typed health worst-first, actual counter scopes/EEPROM writes/resource bases and six device counters. |
| [ ] | `S03.CHECK.F1`, `S03.CHECK.F2` | B / CHK | WUI-06, WUI-17 | Service exact scopes/bounds/consent/exclusive owner identity, not enabling blocked hydraulics. |
| [ ] | `S03.CHECK.F3`, `S03.CHECK.F4` | P / CHK, STOP | WUI-04, WUI-17, WUI-20 | Observed retained phase/results; global-only web STOP, interruption uncertainty and no local cancel-as-stop. |

## S04 Configuration

Source: `04_cfg_draft.md` sections 3.1/3.2 and normative section 3.8.
First/last flower transitions and grouped outlets are distinct: counts never
create individually controllable flowers or duplicate a shared-zone policy.

| Check | Indexed ID(s) | Class / profile | WUI owner(s) | Remaining exact contract / check |
| --- | --- | --- | --- | --- |
| [ ] | `S04.CFG`, `S04.CFG.COMMON` | P / TOP, SET | WUI-05, WUI-08, WUI-10 | Fixed control/common panels around independent tree scroll and secondary context lifecycle. |
| [ ] | `S04.CFG.COMMON.SETUP` | P / SET | WUI-10 | A checklist and in-memory checks handoff exist; durable resumable disarmed setup, draft restoration and complete qualification/readback remain open. |
| [ ] | `S04.CFG.COMMON.SETUP.NETWORK` | P / NET | WUI-06, WUI-10 | Actual AP/station/URL/QR, masked preserve/replace/clear credential review and reconnect; no secret logging/backup. |
| [ ] | `S04.CFG.COMMON.SETUP.TIME` | B / SET | WUI-03, WUI-10 | Authoritative clock/source/quality/offset and reviewed apply; browser time draft only, no schedule replay. |
| [ ] | `S04.CFG.COMMON.SETTINGS` | P / SET, CFG | WUI-10, WUI-19 | Real system tank/authority/budgets/calibration settings, not legacy VC/controller forms in owner mode. |
| [ ] | `S04.CFG.COMMON.SETUP.ARM` | P / SET | WUI-04, WUI-10 | Separate fresh revision/readiness-gated full review, never Save/ON/import/check-implied arm. |
| [ ] | `S04.CFG.MANUAL` | P / CFG, RUN | WUI-09, WUI-12 | Separate durable manual basis/dose/runtime fields exist; qualify the editor and admission independently from AUTO policy and OFF. |
| [ ] | `S04.CFG.AUTO.DOSE`, `S04.CFG.AUTO.LIMITS` | P / CFG | WUI-11, WUI-12 | Human-unit basis/count/checked total/uncertainty, runtime/interval/rolling cap; immutable hard ceilings and reservations. |
| [ ] | `S04.CFG.TIME.ANCHOR`, `S04.CFG.TIME.MONTHDAY` | P / CFG | WUI-11, WUI-12 | Existing anchor/day fields need local-calendar UX, 1..31 clamp and no drift; not missing core recurrence. |
| [ ] | `S04.CFG.TIME.PREVIEW` | P / CFG | WUI-11, WUI-12 | Extend one-occurrence preview to all distinct starts/current draft/offset, no catch-up; unsupported named-zone/DST not fabricated. |
| [ ] | `S04.CFG.HUMIDITY.BOUNDS` | P / CFG | WUI-12, WUI-13 | Own calibrated sensor, subdose/soak/runtime/volume/cycle caps and safe sample re-evaluation; not continuous watering. |
| [ ] | `S04.CFG.COMMON.FLUSH`, `S04.FLUSH`, `S04.FLUSH.TITLE` | B / MAINT | WUI-06, WUI-18 | Explicit owner-supported hydraulic maintenance entry/review, not legacy immediate fill/load/blowout. |
| [ ] | `S04.FLUSH.MODE`, `S04.FLUSH.MODE.FLUSHING`, `S04.FLUSH.MODE.BLOWOUT` | B / MAINT | WUI-18 | No default; water flush and air blow-out distinct actual procedures/capabilities. |
| [ ] | `S04.FLUSH.WARNING`, `S04.FLUSH.PREREQ`, `S04.FLUSH.CONSENT` | B / MAINT, UX | WUI-06, WUI-18 | Water/air inlet preparation, path/isolation/bounds; clear consent on every scope/procedure/bound/revision change. |
| [ ] | `S04.FLUSH.START` | B / MAINT | WUI-18 | Fresh gates/exclusive owner/limits and stable request identity, enforced without browser connection. |
| [ ] | `S04.FLUSH.CANCEL`, `S04.FLUSH.CLOSE` | M / MAINT, UX | WUI-06, WUI-18 | Cancel before send dispatch-free, Close after start dismisses only; no second web stop. |
| [ ] | `S04.FLUSH.PROGRESS`, `S04.FLUSH.RESULT` | B / MAINT | WUI-18, WUI-20 | Reconcile owner job; all actual outcomes with evidence, transport unknown not terminal or delivered. |
| [ ] | `S04.CFG.CTL` | M / TOP, BACK | WUI-08, WUI-19 | Fixed Scan/Import/Export with independent availability/progress/failure. |
| [ ] | `S04.CFG.CTL.SCAN` | B / TOP | WUI-07, WUI-08 | Real non-actuating discovery, no implicit bind/flowers/check or simulator mutation. |
| [ ] | `S04.CFG.CTL.SCAN.WARN`, `S04.CFG.CTL.SCAN.WARN.TEXT`, `S04.CFG.CTL.SCAN.CONSENT`, `S04.CFG.CTL.SCAN.START` | B / CHK | WUI-06, WUI-17 | Separate explicit bounded check review with fresh consent; Status executes/results, no automatic hydraulic phase. |
| [ ] | `S04.CFG.CTL.SCAN.CANCEL` | M / CHK, UX | WUI-06, WUI-08, WUI-17 | Close unsubmitted check review without actuation. |
| [ ] | `S04.CFG.CTL.SCAN.PROGRESS`, `S04.CFG.CTL.SCAN.RESULT` | P / TOP, CHK | WUI-07, WUI-08, WUI-17 | Actual new/known/missing discovery results separate from linked hydraulic results; no proof of plumbing from adjacency. |
| [ ] | `S04.CFG.CTL.IMPORT`, `S04.CFG.CTL.IMPORT.FILE`, `S04.CFG.CTL.IMPORT.REVIEW` | P / BACK | WUI-06, WUI-19 | Zone-set validation and disarmed atomic CAS apply exist; qualify review, compatibility and browser/CAS acceptance without claiming whole-system restore. |
| [ ] | `S04.CFG.CTL.EXPORT`, `S04.CFG.CTL.EXPORT.FILE` | P / BACK | WUI-19, WUI-26 | Versioned zone-set export exists; qualify its bounded transfer and exclusions, not a whole-system backup. |
| [ ] | `S04.CFG.TREE`, `S04.CFG.TREE.PC`, `S04.CFG.TREE.LINE`, `S04.CFG.TREE.LINE.VC` | P / TOP | WUI-07, WUI-08 | Stable actual-PC/four-line exclusive tree; grouped-outlet full binding and unassigned/conflict visibility. |
| [ ] | `S04.CFG.TREE.LINE.VC.ONOFF`, `S04.CFG.TREE.LINE.ONOFF`, `S04.CFG.TREE.ONOFF` | B / TOP | WUI-07, WUI-08 | Distinct configured/effective enablement, inherited OFF, affected active stop/queue cancel with readback, ON never re-arms. |
| [ ] | `S04.CFG.TREE.LINE.VALVE`, `S04.CFG.TREE.LINE.SETTINGS`, `S04.CFG.TREE.VC.VALVE`, `S04.CFG.TREE.VC.SETTINGS` | M / TOP, CFG | WUI-08, WUI-12 | Correct flower-fed children only; VC has Flowers/Valve/Settings, VC-fed parent has no line Valve/Settings. |
| [ ] | `S04.CFG.TREE.MODE`, `S04.CFG.TREE.LINE.MODE`, `S04.CFG.TREE.LINE.VC.MODE` | P / CFG | WUI-08, WUI-12, WUI-13 | Localized automatic modes; moisture only on own-sensor-capable VC, never line, policy not enablement. |
| [ ] | `S04.CFG.TREE.LINE.TIME`, `S04.CFG.TREE.LINE.TIME.KIND`, `S04.CFG.TREE.LINE.VC.TIME`, `S04.CFG.TREE.LINE.VC.TIME.KIND` | P / CFG | WUI-11, WUI-12 | All four recurrence kinds on appropriate target, complete validation and preview. |
| [ ] | `S04.CFG.TREE.LINE.TIME.AT`, `S04.CFG.TREE.LINE.VC.TIME.AT` | P / CFG | WUI-11, WUI-12 | Bounded multiple-start fields and schema migration exist; qualify distinct starts, occurrence identity and the complete editor. |
| [ ] | `S04.CFG.TREE.LINE.TIME.DAYS`, `S04.CFG.TREE.LINE.TIME.INTERVAL`, `S04.CFG.TREE.LINE.VC.TIME.DAYS`, `S04.CFG.TREE.LINE.VC.TIME.INTERVAL` | P / CFG | WUI-11, WUI-12 | Human weekday selection, positive N with persistent local anchor, no raw mask/maxima as UX. |
| [ ] | `S04.CFG.TREE.LINE.VC.HUMIDITY`, `S04.CFG.TREE.LINE.VC.HUMIDITY.TARGET`, `S04.CFG.TREE.LINE.VC.HUMIDITY.TOLERANCE` | P / CFG | WUI-12, WUI-13 | Own calibrated units/quality, trigger < target/hysteresis; bounded subdose/soak campaign and cap failure reason. |
| [ ] | `S04.CFG.TREE.LINE.FLOWERS`, `S04.CFG.TREE.LINE.FLOWERS.COUNT`, `S04.CFG.TREE.LINE.VC.FLOWERS`, `S04.CFG.TREE.LINE.VC.FLOWERS.COUNT` | P / TOP, CFG | WUI-08, WUI-12 | Counts only, service maxima, stable identity independent of count or outlet grouping. |
| [ ] | `S04.CFG.TREE.LINE.ADD-FLOWER`, `S04.CFG.TREE.LINE.DELETE-FLOWER`, `S04.CFG.TREE.LINE.VC.ADD-FLOWER`, `S04.CFG.TREE.LINE.VC.DELETE-FLOWER` | M / TOP | WUI-07, WUI-08 | Reviewed count edits; first/last line flower creates/removes proper children, VC delete stops at one; no implicit rebinding/start. |

### S04 Feature Checks

| Check | Feature ID(s) | Class / profile | WUI owner(s) | Required behavior |
| --- | --- | --- | --- | --- |
| [ ] | `S04.CFG.F1` | B / TOP, CHK | WUI-07, WUI-08, WUI-17 | Discovery separate from consented bounded Status checks, no implicit actuation/binding. |
| [ ] | `S04.CFG.F2`, `S04.CFG.F3` | P / BACK | WUI-19 | Qualify validated atomic disarmed zone-set import/diff/readback and secret-free versioned zone-set export. |
| [ ] | `S04.CFG.F4`, `S04.CFG.F5`, `S04.CFG.F7` | M / TOP | WUI-08 | Tree navigation does not write; reviewed counts and first/last transitions, no per-flower entities. |
| [ ] | `S04.CFG.F6`, `S04.CFG.F8` | P / CFG | WUI-11, WUI-12, WUI-13 | Complete time policy or VC-only qualified moisture editor at correct scope. |
| [ ] | `S04.CFG.F9` | P / TOP, UX | WUI-06, WUI-08 | Fresh CAS review, conflict-preserved drafts, no autosave, independent STOP through guards. |
| [ ] | `S04.CFG.F10` | P / TOP | WUI-07, WUI-08 | Service rejects mixed flower/VC line usage; reviewed detachment before switching, no silent data loss. |
| [ ] | `S04.CFG.F11` | B / TOP | WUI-07, WUI-08 | Parent OFF preserves child flags and stops/cancels affected work; ON not start/arm/clear. |
| [ ] | `S04.CFG.F12`, `S04.CFG.F13`, `S04.CFG.F14` | B / MAINT | WUI-06, WUI-18 | Real supported exclusive water/air procedure, explicit preparation/caps/consent and reconciled owner outcome. |

## S05 Logs

Source: `05_logs_draft.md` sections 3.1/3.2/3.7. A Logs route, retained
event presentation and scoped History handoff exist as partial slices, not proof
that all event fields or canonical usage are available.

| Check | Indexed ID(s) | Class / profile | WUI owner(s) | Remaining exact contract / check |
| --- | --- | --- | --- | --- |
| [ ] | `S05.LOG`, `S05.LOG.IDX`, `S05.LOG.IDX.CARD` | P / EVT | WUI-05, WUI-20 | Logs route exists; complete five-card composition and narrow 3+2 wrap remain open. |
| [ ] | `S05.LOG.IDX.EVENTS`, `S05.LOG.IDX.EVENTS.VALUE`, `S05.LOG.IDX.EVENTS.SECONDARY` | P / EVT | WUI-20 | Validated unique loaded-event count distinguishes unloaded or failed data from zero; recorded calendar coverage range and complete index composition remain open. |
| [ ] | `S05.LOG.IDX.IRRIGATION`, `S05.LOG.IDX.IRRIGATION.VALUE`, `S05.LOG.IDX.IRRIGATION.WATER` | B / OPS | WUI-20 | Canonical unique operations/contributions once; measured subtotal known/unknown coverage, never event-water sum. |
| [ ] | `S05.LOG.IDX.VALVES`, `S05.LOG.IDX.VALVES.VALUE`, `S05.LOG.IDX.VALVES.SECONDARY` | B / EVT | WUI-20 | Real unique valve action identities, opened/closed counts not live state or inferred command success. |
| [ ] | `S05.LOG.IDX.TESTS`, `S05.LOG.IDX.TESTS.VALUE`, `S05.LOG.IDX.TESTS.SECONDARY` | B / EVT, CHK | WUI-17, WUI-20 | Stable check-run/step identities, failed-step counts dedup progress/result copies. |
| [ ] | `S05.LOG.IDX.FAILURES`, `S05.LOG.IDX.FAILURES.VALUE`, `S05.LOG.IDX.FAILURES.SECONDARY` | B / EVT, DIAG | WUI-20, WUI-24 | Typed failed/warning event counts; fault/read errors never known zero. |
| [ ] | `S05.LOG.SCOPE` | M / EVT, OPS | WUI-20 | Loaded versus larger retained query scope, time basis/source and partial coverage explicit. |
| [ ] | `S05.LOG.LIST`, `S05.LOG.ROW`, `S05.LOG.ROW.TIME` | P / EVT | WUI-20 | Typed newest-first bounded stable event rows and authoritative record time/timezone. |
| [ ] | `S05.LOG.ROW.STATUS`, `S05.LOG.ROW.EVENT`, `S05.LOG.ROW.CATEGORY`, `S05.LOG.ROW.SOURCE`, `S05.LOG.ROW.TARGET`, `S05.LOG.ROW.DETAIL`, `S05.LOG.ROW.WATER` | M / EVT, OPS | WUI-20 | Actual service vocabulary/trigger/historic target/reason/consumption; preserve typed unmapped outcomes, no scalar fabrication. |
| [ ] | `S05.LOG.EMPTY`, `S05.LOG.LOADING`, `S05.LOG.LOAD-OLDER`, `S05.LOG.END`, `S05.LOG.ERROR` | P / EVT, OPS | WUI-20 | Successful empty versus failed query, cursor-pinned bounded paging, retryable failed page, end of query not complete history. |
| [ ] | `S05.LOG.NEW` | B / EVT | WUI-20 | New-event marker needs a source-generation-qualified arrival and catch-up/gap contract; current SSE is a state snapshot and the event API only pages older records. |
| [ ] | `S05.LOG.STALE` | P / EVT | WUI-20 | Last-known rows retain a localized stale marker and paging is fenced until deliberate refresh; actual BFCache navigation remains unqualified. |
| [ ] | `S05.LOG.ROW.OPERATION` | M / EVT, OPS | WUI-20 | Exact authoritative retained reference or explicit unavailable/verified absence, no fabricated record. |
| [ ] | `S05.LOG.OPERATIONS`, `S05.LOG.OPERATIONS.ROW`, `S05.LOG.OPERATIONS.DETAIL` | P / OPS | WUI-20 | Reuse strict owner recent records/detail in Logs; historical binding/revisions/evidence and incomplete source coverage preserved. |
| [ ] | `S05.LOG.USAGE` | B / OPS | WUI-20 | Qualified contribution/settlement scope, category/unknown-time policy and known/unknown counts, no scalar totals as owner usage. |
| [ ] | `S05.LOG.HISTORY` | P / OPS, SH | WUI-05, WUI-20, WUI-21 | URL scope handoff exists; identity-specific links and complete retained dataset context remain open. |

### S05 Feature Checks

| Check | Feature ID(s) | Class / profile | WUI owner(s) | Required behavior |
| --- | --- | --- | --- | --- |
| [ ] | `S05.LOG.IDX.F1`, `S05.LOG.IDX.F3`, `S05.LOG.IDX.F4` | M / EVT | WUI-20 | Five ordered read-only cards with real counts/units/unknowns and responsive layout. |
| [ ] | `S05.LOG.IDX.F2`, `S05.LOG.F12` | B / OPS | WUI-20 | Canonical dedup scope/contributions, partial-known subtotal not complete total; empty count 0 distinct from unknown volume. |
| [ ] | `S05.LOG.F1`, `S05.LOG.F5`, `S05.LOG.F6`, `S05.LOG.F8` | P / EVT, OPS | WUI-20 | Typed bounded newest-first list, cursor continuity, no writes, unknown not zero. |
| [ ] | `S05.LOG.F2`, `S05.LOG.F3`, `S05.LOG.F4` | M / EVT | WUI-20 | Actual eight fields with Home continuity, outcome mappings not health/sample-validity mappings. |
| [ ] | `S05.LOG.F7` | P / EVT | WUI-20 | Stale/offline rows and paging fence have Node and controlled Chromium coverage; actual BFCache navigation remains unqualified. |
| [ ] | `S05.LOG.F9` | B / EVT | WUI-20 | New-event marker without scroll jumps or silent refetch requires event arrival and continuity evidence unavailable in the current API. |
| [ ] | `S05.LOG.F10` | P / SH | WUI-05 | Logs destination exists in the shared shell; qualify the complete active-state contract. |
| [ ] | `S05.LOG.F11` | P / OPS | WUI-20 | Bounded exact retained read-only records/details, missing evidence not synthesized. |
| [ ] | `S05.LOG.F13` | P / OPS, SH | WUI-20, WUI-21 | Existing URL scope handoff does not yet provide identity-specific event links or full Operations context. |

## S06 History

Source: `06_history_draft.md` sections 3.1/3.2 and 1.5-1.10. Preserve the
currently supported atomic owner-export core. Its incomplete recent projection
is not a full archive or a qualified filter/usage service. Telemetry partial
output rules never permit an incomplete assembled owner-operation file.

| Check | Indexed ID(s) | Class / profile | WUI owner(s) | Remaining exact contract / check |
| --- | --- | --- | --- | --- |
| [ ] | `S06.CONTEXT`, `S06.CONTEXT.TELEMETRY`, `S06.CONTEXT.OPERATIONS` | M / OPS, TEL | WUI-05, WUI-21, WUI-23 | Coexisting distinct contexts with independent preserved queries/drafts and disposal, not owner-or-legacy branching. |
| [ ] | `S06.OPS` | P / OPS | WUI-21 | Compose existing exact owner records/paging/export into separate read-only Operations view. |
| [ ] | `S06.OPS.FILTER`, `S06.OPS.APPLY` | P / OPS | WUI-20, WUI-21 | Service-backed zone/trigger/outcome and accepted-monotonic range filters exist; UTC, channel, unknown-time and historic-target contracts remain open. |
| [ ] | `S06.OPS.COVERAGE`, `S06.OPS.ROWS`, `S06.OPS.DETAIL`, `S06.OPS.MORE`, `S06.OPS.STATE` | P / OPS | WUI-20, WUI-21 | Exact source/schema/authority/generation/high-water, bounded same-pin continuation, strict typed records, retry/conflict/empty/stale distinctions. |
| [ ] | `S06.OPS.USAGE` | B / OPS | WUI-20, WUI-21 | Same qualified canonical contributions and coverage as Logs, not repeated cumulative events or legacy scalar usage. |
| [ ] | `S06.OPS.EXPORT`, `S06.OPS.EXPORT.CSV`, `S06.OPS.EXPORT.JSON` | P / OPS | WUI-06, WUI-21 | Frozen filter scope review and pinned all-page validation exist; real-server multipage filtered export and full approved scope remain unqualified. |
| [ ] | `S06.VIW`, `S06.VIW.TOOLBAR` | P / TEL | WUI-23 | Mode, History-only scale, Parameters, Download order and bounded horizontal toolbar scroll. |
| [ ] | `S06.VIW.MODE`, `S06.VIW.MODE.ICON`, `S06.VIW.MODE.LABEL`, `S06.VIW.MODE.MENU`, `S06.VIW.MODE.HISTORY`, `S06.VIW.MODE.NOW`, `S06.VIW.MODE.TABLE` | M / TEL | WUI-23 | Exactly History/Now/current Table, retained selection, no confusion with Operations context. |
| [ ] | `S06.VIW.SCALE`, `S06.VIW.SCALE.YEAR`, `S06.VIW.SCALE.MONTH`, `S06.VIW.SCALE.WEEK`, `S06.VIW.SCALE.DAY`, `S06.VIW.SCALE.HOUR` | M / TEL | WUI-22, WUI-23 | Qualified ranges ending at latest retained evidence, one active; only History; no invented default range/data. |
| [ ] | `S06.VIW.PARAMS`, `S06.VIW.PARAMS.ICON`, `S06.VIW.PARAMS.COUNT` | M / TEL | WUI-22, WUI-23 | Retained catalog selection entry/count, not current free-text device/sensor fields. |
| [ ] | `S06.VIW.DOWNLOAD`, `S06.DOWNLOAD`, `S06.DOWNLOAD.SCOPE`, `S06.DOWNLOAD.RANGE` | M / TEL | WUI-06, WUI-23 | Telemetry-only menu with exact mode/visible window/series/bucket scope, not existing log export. |
| [ ] | `S06.DOWNLOAD.CSV`, `S06.DOWNLOAD.JSON`, `S06.DOWNLOAD.STATE`, `S06.DOWNLOAD.CANCEL` | B / TEL | WUI-22, WUI-23 | On format selection freeze visible representation/source/units/quality/epoch/gaps; label permitted partial telemetry, safe CSV/exact IDs/nulls; close not server cancel. |
| [ ] | `S06.VIW.DISPLAY`, `S06.VIW.EMPTY`, `S06.VIW.LOADING`, `S06.VIW.ERROR`, `S06.VIW.ERROR.RETRY` | P / TEL | WUI-23 | Explicit no selection/no data/failed query with prior data labeled prior; bounded retry/read lifecycle. |
| [ ] | `S06.VIW.STALE` | P / TEL, SH | WUI-03, WUI-23 | Cached series/catalog remain inspectable; live freshness distinct from recorded sample quality, no fresh offline query claim. |
| [ ] | `S06.GRAPH`, `S06.GRAPH.PLOT`, `S06.GRAPH.TIME-AXIS`, `S06.GRAPH.SERIES` | P / TEL | WUI-22, WUI-23 | Bounded typed multi-series with one authoritative time axis and source/epoch discontinuities; preserve existing timestamp spacing/gap breaks. |
| [ ] | `S06.GRAPH.LANE`, `S06.GRAPH.LANE.Y-AXIS`, `S06.GRAPH.META` | B / TEL | WUI-22, WUI-23 | Qualified quantity kind/unit conversion/calibration/scale/quality grouping, not same label/% merge; missing units stay unavailable. |
| [ ] | `S06.GRAPH.LEGEND` | M / TEL | WUI-23, WUI-27 | Parameter plus stable device labels and non-color series distinction. |
| [ ] | `S06.GRAPH.CURSOR`, `S06.GRAPH.RESET`, `S06.GRAPH.LIVE`, `S06.GRAPH.RESUME` | M / TEL | WUI-23 | Qualified optional cursor decision; reset/keyboard pan-zoom and explicit rolling Now pause/resume, no actuation. |
| [ ] | `S06.GRAPH.EMPTY` | P / TEL | WUI-23 | Successful empty/gap-only vs failed query; no interpolation/zero substitution. |
| [ ] | `S06.GRAPH.SHOW-DATA`, `S06.GRAPH.DATA` | P / TEL | WUI-22, WUI-23 | Existing keyboard-readable bucket table is real reuse; extend same-query/window/series/precision metadata, not current Table substitution. |
| [ ] | `S06.TABLE`, `S06.TABLE.HEADER`, `S06.TABLE.ROW` | M / TEL, MET | WUI-23 | Separate current-values table, stable order/identity, sticky headers and bounded two-direction scroll. |
| [ ] | `S06.TABLE.ROW.NAME`, `S06.TABLE.ROW.DEVICE`, `S06.TABLE.ROW.VALUE`, `S06.TABLE.ROW.UNIT`, `S06.TABLE.ROW.QUALITY`, `S06.TABLE.ROW.TIME`, `S06.TABLE.EMPTY` | M / TEL, MET | WUI-03, WUI-23 | Selected current source/value/unit/quality/update time, unknown not zero; no data vs query failure. |
| [ ] | `S06.PARAM`, `S06.PARAM.TITLE`, `S06.PARAM.CLOSE`, `S06.PARAM.FILTER` | M / TEL, UX | WUI-06, WUI-23 | Accessible scrollable draft modal, close discards selection, STOP remains reachable. |
| [ ] | `S06.PARAM.FILTER.DIM`, `S06.PARAM.FILTER.DEVICE`, `S06.PARAM.LIST`, `S06.PARAM.ITEM` | B / TEL | WUI-22, WUI-23 | Actual retained typed catalog including offline/retired devices; filters narrow list without clearing checks. |
| [ ] | `S06.PARAM.ITEM.CHECK`, `S06.PARAM.ITEM.NAME`, `S06.PARAM.ITEM.DEVICE`, `S06.PARAM.ITEM.DIM`, `S06.PARAM.ITEM.VALUE` | B / TEL | WUI-22, WUI-23 | Stable series/source/quantity identity and optional current reading; no current value required for historical selection. |
| [ ] | `S06.PARAM.UNAVAILABLE`, `S06.PARAM.EMPTY` | B / TEL | WUI-22, WUI-23 | Separate current absence/no matches/catalog unsupported; offline/retired retained series stay addable/uncheckable. |
| [ ] | `S06.PARAM.COUNT`, `S06.PARAM.APPLY`, `S06.PARAM.CANCEL` | M / TEL, UX | WUI-06, WUI-23 | Draft count persists across filters; Apply commits view preference, Cancel/Escape discards, neither changes controller. |

### S06 Feature Checks

| Check | Feature ID(s) | Class / profile | WUI owner(s) | Required behavior |
| --- | --- | --- | --- | --- |
| [ ] | `S06.VIW.F1`, `S06.VIW.F2`, `S06.VIW.F3` | P / SH, TEL | WUI-05, WUI-23 | Approved toolbar order/shared History-active shell; presentation/download never actuator commands. |
| [ ] | `S06.VIW.MODE.F1`, `S06.VIW.MODE.F2`, `S06.VIW.SCALE.F1`, `S06.VIW.SCALE.F2` | M / TEL | WUI-23 | Three exclusive telemetry modes, selection preserved, History-only qualified scale and window. |
| [ ] | `S06.VIW.PARAMS.F1`, `S06.VIW.PARAMS.F2`, `S06.VIW.DOWNLOAD.F1` | M / TEL, UX | WUI-06, WUI-23 | Parameter draft/count and scope menu; opening download does not export. |
| [ ] | `S06.DOWNLOAD.F1`, `S06.DOWNLOAD.F2`, `S06.DOWNLOAD.F3`, `S06.DOWNLOAD.F4` | B / TEL | WUI-22, WUI-23 | Frozen visible typed telemetry snapshot by mode; offline/empty gate, honest partial/failure, never partial owner export. |
| [ ] | `S06.GRAPH.F1`, `S06.GRAPH.F6`, `S06.GRAPH.F9` | P / TEL | WUI-22, WUI-23 | Extend existing retained buckets/gap breaks/equivalent table to exact multi-series scope/precision/provenance. |
| [ ] | `S06.GRAPH.F2`, `S06.GRAPH.F4`, `S06.GRAPH.F5`, `S06.GRAPH.F7`, `S06.GRAPH.F8` | M / TEL | WUI-23, WUI-27 | Rolling recent graph, keyboard/pointer pan-zoom/reset, non-color legend and pause/resume. |
| [ ] | `S06.GRAPH.F3` | B / TEL | WUI-22, WUI-23 | Typed compatible quantity/unit lanes, explicit conversion and epoch/calibration breaks. |
| [ ] | `S06.TABLE.F1`, `S06.TABLE.F2`, `S06.TABLE.F3` | M / TEL, MET | WUI-23 | Selected current-value rows, sticky scroll, quality text and unknown not zero. |
| [ ] | `S06.PARAM.F1`, `S06.PARAM.F6` | B / TEL | WUI-22, WUI-23 | Retained offline/retired catalog remains selectable independently of stale current values. |
| [ ] | `S06.PARAM.F2`, `S06.PARAM.F3`, `S06.PARAM.F4`, `S06.PARAM.F5` | M / TEL, UX | WUI-06, WUI-23 | Checkbox draft survives filters, Apply/Cancel/Escape semantics, view preference only. |
| [ ] | `S06.VIW.F4` | P / TEL | WUI-23 | No selection/no data/failure/stale are separate states across approved modes. |
| [ ] | `S06.CONTEXT.F1` | M / TEL, OPS | WUI-05, WUI-21, WUI-23 | Independent context state and lifecycle; no hidden exports or stale async publication. |
| [ ] | `S06.OPS.F1`, `S06.OPS.F2` | P / OPS | WUI-20, WUI-21 | Service filters and Logs scope handoff exist; civil-time scope, identity links and qualified canonical usage remain open. |
| [ ] | `S06.OPS.F3` | P / OPS | WUI-06, WUI-21 | Preserve atomic all-page validator/file core; qualify frozen approved query/pin and every invalidation path. |

## S07 Debug

Source: `07_debug_draft.md` section 3.1 (combined index and contracts).
There is no separate S07 feature-ID table; its acceptance cases are in sections
3.2/4. Diagnostics/updates remain different secondary views, neither a simulator
nor an authority bypass.

| Check | Indexed ID(s) | Class / profile | WUI owner(s) | Remaining exact contract / check |
| --- | --- | --- | --- | --- |
| [ ] | `S07.VIEW` | M / SH, DIAG, FW | WUI-05, WUI-24, WUI-25 | Debug secondary router preserving target/context/return and disposing hidden work. |
| [ ] | `S07.DIAG.TARGET`, `S07.DIAG.IDENTITY`, `S07.DIAG.EVIDENCE` | P / DIAG | WUI-03, WUI-16, WUI-24 | Actual WC-CCU/PSU/PC/VC stable target/hardware/boot/version, source units/quality/age/epochs; unsupported metrics explicit. |
| [ ] | `S07.DIAG.FAULT` | B / DIAG | WUI-24 | Scoped durable fault evidence/ack readback distinct from clear/requalification/re-arm. |
| [ ] | `S07.DIAG.LOOKUP` | P / DIAG, OPS | WUI-24 | Preserve strict authority pre/post read, typed absence/unavailable, wide IDs/evidence, hidden/input/disposal invalidation; no rerun/recovery. |
| [ ] | `S07.DIAG.RESET` | B / DIAG, UX | WUI-06, WUI-24 | Service-declared resettable scope, exact review/audit/identity reconciliation; protected lifetime/history counters immutable. |
| [ ] | `S07.DIAG.CFG` | M / SH, DIAG | WUI-06, WUI-19, WUI-24 | Selected stable device link to Configuration with return/draft context remains open. |
| [ ] | `S07.DIAG.CHECKS` | P / SH, DIAG | WUI-06, WUI-24 | Read-only link to existing partial checks view and in-memory return context; navigation does not launch tests. Full Status composition and reload-persistent context remain open. |
| [ ] | `S07.FW.TARGET` | B / FW | WUI-25 | Actual individual hardware identity/role locked to session; PSU/PC/VC remain unsupported until transports qualify. |
| [ ] | `S07.FW.IMAGE` | P / FW | WUI-25 | Bounded untrusted image; actual manifest/role/hardware/protocol/version compatibility, not extension or CRC authenticity. |
| [ ] | `S07.FW.GATES` | B / FW | WUI-03, WUI-25 | Actual sufficient power/safe outputs/exclusive ownership/recovery prerequisites; owner-mode refusal remains. |
| [ ] | `S07.FW.STAGE`, `S07.FW.PROGRESS`, `S07.FW.ACTIVATE` | P / FW | WUI-06, WUI-25 | Preserve separate staging/activation review and ACK progress; real negotiated session/bounds/verification before target activation. |
| [ ] | `S07.FW.CANCEL` | B / FW | WUI-25 | Actual supported upload-session cancellation phase/readback, not local file clearing or irrigation stop. |
| [ ] | `S07.FW.RECONCILE`, `S07.FW.RESULT` | B / FW | WUI-25 | Existing session/ack offset readback and matching post-reboot hardware/boot/running version; no blind resume/rollback/reactivate/re-arm promise. |

## Secondary Workflow Register

These are specification workflow IDs, not additional top-level routes. This
register prevents primary-screen indexes from hiding required secondary routes;
element-table details in `screen-specification.md` remain normative. It does not
claim a separate exhaustive W/L element audit or close the broader WUI-01 scope.

| Workflow | Host / profile / classification | WUI owner(s) | Remaining secondary-route contract |
| --- | --- | --- | --- |
| W00 | Shared / SH, STOP, UX / P | WUI-03, WUI-04, WUI-05, WUI-06 | Shell/skip/help/language/fault/readiness context, route return, only global web STOP. |
| W01 | Cfg / SET / M | WUI-10 | Resumable disarmed setup/check/calibration/readback and explicit Arm. |
| W02 | Cfg / NET, SET / P | WUI-03, WUI-10 | Provisioning/real QR/credential semantics and reviewed controller time/offset. |
| W03 | Cfg; Control read-only / TOP / P | WUI-07, WUI-08, WUI-14 | Real discovery, commissioned mappings/groups/unassigned conflicts and supported execution limits. |
| W04 | Cfg / TOP / P | WUI-07, WUI-08 | Add/edit/retype/replace/reassign/remove impact/CAS, stable history and no work retarget. |
| W05 | Home; Cfg zone details / MET, EVT, CFG / P | WUI-12, WUI-15, WUI-20 | Qualified indices/weather/recent events, contextual zone details not extra Home actuators. |
| W06 | Cfg / CFG / P | WUI-09, WUI-12 | Complete automatic dose/limits/budget plus independently configured manual policy. |
| W07 | Cfg / CFG / P | WUI-11, WUI-12 | Multi-start/anchor/month-clamp/window/season/suspension/server preview/no catch-up; weather optional and gated. |
| W08 | Cfg / CFG / P | WUI-13 | Own-source calibration/capture/revision, bounded campaigns/fallback review and observed soak/cap state. |
| W09 | Control / RUN / P | WUI-09, WUI-14 | Independent manual-dose review/admission, no amount editor/raw control or implicit moisture campaign. |
| W10 | Control/Logs detail / RUN, OPS / P | WUI-14, WUI-20 | Exact operation/evidence/queue continuity; queued-only guarded cancellation distinct from global stop. |
| W11 | Cfg; shared stop status / STOP, SET / P | WUI-04, WUI-10 | Abort/suspension result and deliberate readiness-gated re-enable, never dismiss/reconnect/ON-implied. |
| W12 | Debug / DIAG / B | WUI-24 | Actual scoped durable fault inbox, failed read not zero. |
| W13 | Debug / DIAG / B | WUI-24 | Fault evidence/ack/recovery lifecycle; acknowledgement never clears condition or arms. |
| W14 | Cfg / MAINT / P | WUI-18 | Tank reconciliation/calibration/refill and supported bounded maintenance owner jobs, no legacy rename. |
| W15 | Cfg / MAINT / B | WUI-18 | Observed progress/isolation, safe power-off and loss/reconnect reconciliation. |
| W16 | Logs; History Operations / OPS, EVT / P | WUI-20, WUI-21 | Shared typed retained source/filters/coverage/usage and atomic operation export, no full-history claim. |
| W17 | Status; advanced Debug / DIAG / P | WUI-16, WUI-24 | Qualified components/counters, advanced evidence and strict retained lookup. |
| W18 | History Telemetry / TEL / P | WUI-22, WUI-23 | Retained typed catalog/multi-series graph/current table/equivalent graph-data/visible-scope downloads. |
| W19 | Status / CHK / B | WUI-17 | Owner-compatible exact check scope/caps/consent/admission/retained physical evidence; legacy electronic reuse partial. |
| W20 | Debug / FW / B | WUI-25 | Actual target/session/manifest/transport/recovery/observed firmware, limited host model only partial reuse. |
| W21 | Cfg / DIAG, SET / P | WUI-19 | Actual supported device diagnostic settings with reviewed scope/CAS, no raw register bypass. |
| W22 | Cfg / BACK / P | WUI-19 | Compatible secret-free zone-set backup/atomic disarmed import and scoped irrigation reset, protected history retained; the broader functional backup requirement and scope decision remain unresolved. |
| W23 | Shared content / UX / P | WUI-06 | Reviews/default Cancel/conflicts/drafts/help/EN-RU/unknown outcomes and reachable global STOP. |

Local L00-L08 are outside this S01-S07 file's exhaustive index claim. The
portable `shared/control/local_ui.c` fault/LED model and `test_local_ui` do not
implement or qualify those views. WUI-29 owns the existing-panel/pins/driver/
orientation/protective-key mapping gate and actual panel/key/memory tests;
UI-D01/UI-D05/UI-D06/UI-D07/UI-D11 remain gates, not permission to add hardware
or silently implement an Fn emergency shortcut. WUI-31 owns the separate
simulator-workbench UI, never a product mutation capability.

## Contract And Gate Register

Each gate records the owning service, absent contract, safe interim state and
exit evidence. All remain open. Cross-cutting WUI-02/03/06/26/27/28/30 apply to
every affected feature; assignment here does not bypass package dependencies.

| Gate | Owner / service | Exact gap and safe interim behavior | Exit evidence required |
| --- | --- | --- | --- |
| G01 Shell/clock/typed observations | WUI-03/05; WC API/readiness/telemetry, actual PSU/PC/VC | Controller epoch/offset/boot-monotonic anchors, independent transport/health/activity/readiness/quality and source metadata. Do not use client civil time or healthy default; missing/stale summary UNK, unavailable metrics explicit. | Native contract tests, six-monotonic-second expiry/reboot/source-age/late-body cases; actual browser 1s tick/freeze and complete accessible time. |
| G02 Global safety and authority | WUI-04/10; owner abort/run/checkpoint/ledger | Shared footer abort exists; identified duplicate abort and web exact-operation controls were removed. Resolve legacy checks cancel and qualify reachability; retain backend/local exact stop. No optimistic physical stop or implicit re-arm. | Strict body/deadline/dedup/no-replay regressions; active+queued abort, latch, lost reply/offline/storage failure/modal/keyboard/dirty form and explicit re-arm tests; actual isolation/latency lane separately. |
| G03 Commissioned topology/grouped binding/enablement | WUI-07/08; config service, WC/PC/VC owner | Discovery/bind/detach/replace and multi-outlet stable binding, distinct line/child enable flags and affected work semantics. Read-only evidence available; new unsafe edits/starts unavailable, no virtual hardware creation. | Schema/capacity/migration and atomic failure review; grouped/retired/replaced devices, duplicate bindings, first/last flower, parent OFF preservation/active stop/queued cancel/reboot readback; multi-PC execution only reported supported. |
| G04 Independent manual policy | WUI-09/14; config/admission/budget/store | Distinct durable manual dose/runtime/basis revision, independent of automatic mode including AUTO OFF. Missing policy inhibits Start, never substitute automatic/moisture dose or enable flags. | CAS/migration and checked arithmetic/limits; review, identity persisted before send, double-click/lost response/reload/provenance swap; failed/unknown gates and queue races; no automatic replay/config mutation. |
| G05 Complete schedule and preview | WUI-11/12; scheduler/configuration/storage | Recurrence types and bounded persistent multi-start fields exist as partial foundations; occurrence identity, migration qualification and complete draft/revision preview remain open. Do not send unsupported fields to legacy schemas or invent browser preview. | Anchored N-day, monthly Feb/leap/short-month clamp, distinct starts/capacity, fixed offset, duplicate occurrence protection and no catch-up across clock/abort/off/reboot; same authoritative preview/runtime semantics. |
| G06 Own-sensor moisture/calibration | WUI-13; moisture/watering-loop/VC sensor/config | Calibrated source identity/revisions/capture contract and complete supported editor missing, despite bounded core reuse. Missing/stale/warm-up/invalid own sensor inhibits release; no sibling/ambient substitute. | Calibration span/direction/replacement/active-change guards, threshold/hysteresis, bounded subdose/soak/re-evaluate/cycle-volume-runtime caps, cap failure, OFF/abort/fault/loss and explicit bounded fallback tests. |
| G07 Setup/network/time/Arm | WUI-10; network config store/clock/owner qualification | Real QR, complete durable resumable setup state and reviewed time apply/readback missing. Keep disarmed; network save is not hydraulic qualification or Arm; never expose saved secret. | Preserve/replace/clear/redaction/UTF-8 byte-bound/conflict/reconnect/QR equality; setup prerequisites and Status return, invalid clock, imported/changed configuration, explicit fresh Arm/re-arm; no save/check/ON auto-arm. |
| G08 Metric/resource models | WUI-03/15/16; actual sensor/PSU/component services, WUI-20 usage | Qualified ambient pressure/%RH/scales, supply/charging/SOC/estimate, tank forecast coverage and per-peripheral counters/denominators are not established by legacy scalar fields. Display unsupported/unknown, not zeros/fill/guessed %. | Each metric's source/epoch/unit/quality/calibration/model/rated denominator; zero/insufficient consumption unavailable forecast, external power != charging, no invented second battery/VC pressure/closure sensor. Clarify WC temperature rows. |
| G09 Hydraulic checks | WUI-17; check coordinator/owner/arbiter/ledger/hardware | Legacy service lacks owner scoped physical-effects admission, water/runtime bounds and isolation evidence. Keep hydraulic Start disabled even after consent; non-actuating discovery and supported reads remain distinct. | Actual service presets/custom scope/revisions/fresh consent/exclusivity/idempotency and bounds enforced offline; PASS/FAIL/UNSUPPORTED/SKIPPED/INCOMPLETE evidence, stop/loss/reboot retained results, qualified physical effects and global STOP access. |
| G10 Maintenance/tank/shutdown | WUI-18; maintenance owner/ledger/routes/hardware/shutdown | Owner mutations are not implemented by read-only budget view. Water flush is not fill/load or air blow-out; unknown air source/routes/bounds inhibit Start, no invented supply. | Separate bounded procedures, path/preparation/pressure-flow/caps/consent invalidation, exclusive admission, canonical water accounting/reconciliation, autonomous limits on browser loss, observed isolation and safe-off evidence. |
| G11 Backup/import/reset/protected state | WUI-19; configuration/store/security | Versioned zone-set export, validation/import and scoped irrigation reset exist; compatibility, review and acceptance remain open. The broader functional backup requirement and its scope decision remain unresolved; the zone-set decision does not close it. Do not overwrite protected histories/epochs/lifetime counters or include secrets; imported configuration stays disarmed. | Untrusted oversized/foreign/duplicate/mixed-binding/malformed files, partial transfer/write failure, CAS conflict, unchanged prior effective state, readback/durability and explicit reset scope/protected-data tests. |
| G12 Canonical events/retained filters/usage | WUI-20/21; operation query/store/FLS/API | Typed retained events and IDs plus service-backed zone/trigger/outcome and accepted-monotonic-time filters exist as partial slices. Complete event identity, historical binding, contribution and coverage contracts and authoritative UTC/target semantics remain open; legacy scalar channels are separate and must not fabricate UTC/history/usage. | Typed historical binding/rejection 0..12/isolation 0..3/uint32 revision, unknown-time policy, bounded pin/eviction/restart/paging, canonical dedup/partial-known subtotals and same Logs/Operations scope; remaining filter API contract tests. |
| G13 Atomic operation export | WUI-21; existing owner history query/validator | Supported core assembles/validates all pinned pages before Blob, with incomplete-history metadata. Extend scope review only with G12 contracts; never publish partial owner file or merge legacy telemetry. | Every page/pin/schema/identity/order/limit/cursor validated; nulls/wide decimal strings/formula-safe CSV; refresh/nav/hidden/disposal/error/authority/source change discards assembly; scope metadata never implies full archive/media authenticity/delivery. |
| G14 Typed telemetry catalog/ranges | WUI-22/23; query/FLS/API/source owners | Bounded typed catalog and multi-series range/bucket query exist as partial slices; complete historic/offline/retired identity, dimensions, units, calibration and epoch contracts remain open. No invented sensors/units/interpolation. | Replaced/retired selection without current value; compatible quantity conversions vs unrelated % types; source/boot/calibration gaps, bounded Year-to-Hour/Now windows, exact same-query chart/table precision and failure states. |
| G15 Telemetry display/download | WUI-23; shared query/view/export adapter | Three modes, modal selection, typed lanes and visible-scope downloads missing. Keep download unavailable without qualified scope/data; preferences never controller configuration. | Keyboard/pointer zoom/pan/reset/live pause-resume; draft filters preserve checks, current Table distinct from graph-data; format click freezes representation/Now window, units/quality/gaps/nulls/exact IDs, permitted partial output labeled, never partial owner file. |
| G16 Debug faults/reset/lookup | WUI-24; readiness/fault registry/diagnostic owners | Full scoped fault ack/clear/requalify and declared reset/audit contract not established. Existing strict retained lookup stays read-only; unsupported reset/metrics unavailable; no raw actuator/API bypass. | Active/ack/cleared/disarmed distinctions, protected lifetime counters, exact reviewed reset scope/ambiguous reconciliation; lookup typed absence/unavailable/authority pre-post/malformed/late/hidden/disposed/input-change guards, no rerun/recovery. |
| G17 Actual firmware transport/session/trust | WUI-25; target bootloaders/link/CCU/PSU/PC/VC | Only 256-byte host WC-CCU recovery model; actual targets, manifest trust, negotiated session/limits/resume/cancel/recovery/version proof absent. Keep unsupported targets and owner mode blocked, no constant inflation or CRC-as-authenticity. | Wrong role/hardware/image/size, power/safe-output/exclusive-owner gates, ACK/offset/loss/reconcile/cancel phases, distinct activation review and matching post-reboot identity/boot/version; PSU transport/recovery specifically qualified, no auto-arm/reactivate. |
| G18 Shared UX/access/offline/security | WUI-06/26/27; router/assets/HTTP/deployment owners | W23 drafts/conflicts/focus/locale/return model and production access/session policy incomplete. Preserve implemented static-server/Host/Origin checks; local trusted HTTP isn't hostile-network security or login. | EN/RU local/compressed assets, 320px/tablet/orientation/zoom/long labels/keyboard/screen-reader/STOP target separation and modal access, escaping/untrusted CSV/files, Host/Origin/CSRF/exposure policy, no secrets in artifacts. |
| G19 Fixtures/resource/physical qualification | WUI-02/26/27/28/29; test harness/target/resource owners | Default ephemeral uncommissioned launcher and mock DOM are not full owner/browser/physical evidence. No new hardware/limit increases; local panel/pins/orientation/STOP-key choices need approval. | Isolated commissioned/disarmed/armed/active/queued/fault/stale/offline/retained/max/grouped/retired fixtures, actual browsers/target memory-latency-media/physical panel and hydraulic lanes with exact limits and artifacts. |

## Validation Method And Results

Validation is source-index coverage, not a claim that checklist boxes passed.
Extract the first backticked ID in each Markdown table row inside each draft's
`### 3.1` block (until `### 3.2`). Separately extract first-cell feature IDs
inside `### 3.2` (until `### 3.3`); S07 has no feature table. Match canonical
`S0[1-7].[A-Z0-9_.-]+`, not example instance IDs inside Notes or arbitrary prose.
Expand the S03 index's explicit instruction that WC and VC use the six PC
RS-485 suffixes, adding those twelve implied element IDs. Compare these source
sets with IDs in the checklist table ID cells in sections S01-S07 only, not this
method text, the workflow register or a casual mention elsewhere. Require no
missing IDs, no extra IDs, no duplicated checklist ownership of an ID, and an
unchecked box, valid classification/profile and WUI owner on every row.

The exact read-only validation command is recorded below. It creates no script,
cache or output file. `python3 -c` is used for validation only; all document edits
use `apply_patch`.

```bash
python3 -c '
import collections, pathlib, re
root = pathlib.Path.cwd()
doc = (root / "plans/ui-screen-coverage.md").read_text()
sections = doc.split("## S01 Home And Shared Shell", 1)[1].split("## Secondary Workflow Register", 1)[0]
rows = [line for line in sections.splitlines() if line.startswith("| [ ] |")]
actual = []
for line in rows:
    ids = re.findall(r"`(S0[1-7]\.[A-Z0-9_.-]+)`", line.split("|")[2])
    assert ids and re.search(r"\| [SPMB] / [A-Z, ]+ \| WUI-", line), line
    actual.extend(ids)
elements, features = set(), set()
for path in sorted((root / "requirements/webui").glob("0[1-7]_*_draft.md")):
    text = path.read_text()
    counts = []
    for heading, target in [("### 3.1", elements), ("### 3.2", features)]:
        block = text.split(heading, 1)[1].split("### 3.", 1)[0]
        ids = re.findall(r"^\| `(S0[1-7]\.[A-Z0-9_.-]+)` \|", block, re.M)
        target.update(ids)
        counts.append(len(ids))
    print(path.name, "literal elements/features:", *counts)
suffixes = ["RX_BYTES", "TX_BYTES", "RX_PACKETS", "TX_PACKETS", "RX_ERRORS", "TIMEOUTS"]
elements.update("S03.CMP." + role + ".RS485." + suffix for role in ["WC", "VC"] for suffix in suffixes)
expected, found = elements | features, set(actual)
duplicates = sorted(k for k, v in collections.Counter(actual).items() if v != 1)
missing, extra = sorted(expected - found), sorted(found - expected)
print("expanded elements", len(elements), "features", len(features), "total", len(expected))
print("missing", missing, "extra", extra, "duplicates", duplicates)
assert not missing and not extra and not duplicates
print("PASS: exact ID-set equality, unique row ownership, classifications and WUI owners")
'
git diff --check -- plans/ui-screen-coverage.md
```

Execution recorded 2026-12-06 at HEAD `9557180`:

```text
01_main_draft.md literal elements/features: 61 30
02_control_draft.md literal elements/features: 32 14
03_status_draft.md literal elements/features: 48 17
04_cfg_draft.md literal elements/features: 77 14
05_logs_draft.md literal elements/features: 42 17
06_history_draft.md literal elements/features: 90 37
07_debug_draft.md literal elements/features: 18 0
expanded elements 380 features 129 total 509
missing [] extra [] duplicates []
PASS: exact ID-set equality, unique row ownership, classifications and WUI owners
```

No correction was required: the checklist already matched the source indexes.
Only this documentation's structural validation is newly executed in this task.
The earlier priority-plan 226/226 CTest baseline, missing Playwright executable/
Chromium revision and target-input-cache caveats remain historical evidence;
they are not rerun or upgraded here. Test references above do not assert a new
pass. Full browser/commissioned-owner/native/physical acceptance remains gated.

Coverage gaps versus implementation gaps are distinct: exhaustive S-ID inventory
can pass while almost all approved workflows remain P/M/B. WUI-01 as a whole
also requires the separately exhaustive W00-W23/L00-L08 audit and any remaining
baseline/gate outputs; this file alone does not close it, WUI-02 or WUI-30.

## Historical Reconciliation: 2026-12-06 Working Tree

The rows above are historical source-inspection evidence. The uncommitted
working tree additionally contains: independent controller-clock freshness and
dashboard race guards; scalar Logs channel/paging/failure states and WC fault
arrays; truthful invalid-time fault events; multi-start scheduler fixes with
versioned v3 policy binding, bootstrap and offline compaction; own-VC soil
source validation; serial-bound line store with request-keyed OFF admission and
safe attachment; update manifest bounds; bounded asset packaging; a read-only
Commissioned target tree in Control; truthful Status indices/inventory and check
outcomes; honest local-access panel; simulator authority and mutation fencing.
A fresh isolated host build passed 232/232 CTest cases. At that snapshot, still absent: canonical
events/usage, authoritative Operations filters, calibration capture, reviewed
IRG/manual start, maintenance/check/shutdown services, backup/import/reset,
firmware target sessions, responsive/assistive-technology acceptance, fixed
local display, and all physical/target qualification.

## Later Working-Tree Reconciliation

The inventory and previous reconciliation are historical, not current row-by-row
classifications. See `ui-priority-plan.md` for scoped evidence and task ownership.
Later recorded slices include reviewed configured-dose manual IRG for eligible
targets; zone-set export, atomic CAS import/disarm and irrigation reset; canonical
retained events and deduplicated retained terminal-event usage; calendar ranges,
bounded multi-series and graph interaction; soil calibration capture; and durable
informational fault acknowledgement. These are partial implementations, not full
contracts: grouped IRG and uncertain outcomes, broader reset and qualification,
complete event/usage coverage, retired/calibration series identity and multi-series
downloads, calibration lifecycle and fault clearance/requalification remain open.
The supported backup scope is the zone set, not a whole-system backup; the broader
functional backup requirement and its scope decision remain unresolved.

Global STOP safety qualification and the legacy checks cancel contract, maintenance/check/shutdown and target update
services, real-browser/accessibility acceptance, fixed local display and physical/
target qualification remain open until verified. Earlier records report an isolated
234/234 host CTest run and 677/678 Web UI/testui Node tests with one skip; these
are historical scoped results, not tests run for this reconciliation or browser
acceptance. The deployment scope does not claim authentication or TLS.
