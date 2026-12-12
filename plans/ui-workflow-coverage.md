# UI Workflow Coverage

## Scope And Evidence

Source inspection: 2026-12-06. **Historical snapshot:** the working tree has
since changed; the individual rows and evidence bundles have not all been
revalidated. Consult the priority plan's later evidence and current code before
making decisions. This is the WUI-01 checklist required by
[ui-priority-plan.md](ui-priority-plan.md#wui-01), not implementation approval,
test execution evidence, a requirement-status promotion or physical qualification.
The authoritative element contracts are in
[screen-specification.md](../requirements/webui/screen-specification.md), including
its common R/N/E/A/C/S rules, approved reconciliation and failure policy. Each
element below includes its entire source row, not just its label. Example values
are illustrative, never commissioned defaults. All W01-W23 inherit W00.

Only this file is added. Pre-existing changes to `plans/ui-priority-plan.md` and
`requirements/STATUS.md` are outside this change. The earlier baseline's 226/226
host tests and unsuccessful browser launch are historical evidence in the plan,
not tests rerun for this checklist. No hardware, hydraulic, panel, production
authentication, firmware activation or full browser acceptance is claimed here.

Classification is relative to the **complete approved element contract**:

| Class | Meaning |
| --- | --- |
| Supported | Implementation and scoped regression exist for this exact contract; does not imply target qualification. |
| Partial | Concrete reusable implementation exists, but placement, semantics, persistence or acceptance is incomplete. |
| Missing | No implementation of the specified element found; nearby services are prerequisites, not coverage. |
| Blocked | Enablement needs a missing service/capability, physical qualification or explicit decision. Safe unavailable/read-only behavior is not completion. |

No complete W or L workflow is classified Supported. Existing narrower supported
components are identified separately below rather than falsely reopening them.
Checklist rows remain open until their owning task attaches implementation and
acceptance evidence. Cross-cutting owners for every web row: WUI-02 fixtures,
WUI-03 typed authority/freshness, WUI-06 interaction/localization, WUI-26 security/
assets, WUI-27 browser/accessibility, WUI-28 concurrency/target and WUI-30 closure.

## Evidence Bundles

Paths are repository-relative. `B-*` bundles are **historical source/API/persistence/
test starting points**, not promises that every test covers every element. Each
element row resolves through its bundle, plus the specific gap and gate in that
row. Test names without paths are registered native targets in
`tests/CMakeLists.txt`; JS test names are relative to `webui/tests/`. New required
cases are described in the row/gate, not represented as existing tests. All API
paths below have prefix `/api/v1`; an existing route does not mean owner-mode or
target support. No new endpoint names are assigned by this checklist.

| Bundle | Current code and API | Persistence / authority | Existing regression starting points and limits |
| --- | --- | --- | --- |
| B-Shell | `webui/index.html`, `webui/style.css`, `webui/js/app.js`, `webui/js/components/header.js`, `webui/js/state.js`, `webui/js/i18n.js`; GET `/status`, `/events` | Linked Home brand, bottom navigation including Logs, redundant status icons/text and controller epoch/offset clock with monotonic freshness; no durable router/commissioning authority | `live_status.node.cjs`, `api.node.cjs`, `boundary.spec.js`, `acceptance.spec.js`; scoped tests are not complete seven-screen or accessibility acceptance |
| B-Safety | `webui/js/components/safety-controls.js`, `webui/js/sections/control.js`, `webui/js/sections/watering.js`; `controllers/wc/api/operation_api.c`, `control_run_api.c`, `apps/control_owner.cpp`; POST `/operations/abort`, `/control/arm`, `/control/clean-open`, `/control/clean-close`, `/control/recover`; GET `/control/run`, `/control/readiness` | Owner/run/boot identity, suspension and owner storage fences; no browser action proves physical isolation | `safety_controls.node.cjs`, `control.node.cjs`, `test_clean_control_http`, `test_idle_recovery_http`, `test_control_run_api`; placement/re-arm composition incomplete |
| B-Net | `webui/js/sections/configuration.js:renderProvisioning`, `webui/js/sections/dashboard.js:loadDashboardWifi`; `controllers/wc/api/wc_api.c`; GET/POST `/config/network`, GET `/status`; `shared/net/provisioning.c`, `shared/data/clock_store.c` | Network expected-revision and saved-secret omission; configured persistence attachment matters; clock store is not a complete reviewed civil-time API; QR is a text placeholder | `network.node.cjs`, `test_wc_api`; missing genuine QR, byte-aware review, time editor and reconnection acceptance |
| B-Topology | `webui/js/sections/configuration.js:renderNetwork,renderOwnerConfiguration`, `webui/js/components/zone-config.js`; `controllers/wc/api/configuration_api.c`, `wc_api.c`; GET `/network`, `/devices`, `/config/zones`, `/config/owner`, `/config/owner/zones`; legacy POST `/config/zones` and add/remove/retype/vc replace/reassign routes | `shared/data/config_service.c`, `config_store.c`, `persist.c`; owner expected revision and stable zone IDs; legacy simulator mutation is not real-device commissioning authority | `network.node.cjs`, `watering.node.cjs`, `test_configuration_api`, `test_config_service`, `test_wc_api`; grouped commissioning and inherited OFF not established |
| B-Policy | `webui/js/sections/watering.js`, `webui/js/components/watering-mode.js`, `schedule.js`, `lane-control.js`; `controllers/wc/api/configuration_api.c`, `controllers/wc/ccu/ccu_runtime.cpp`; GET/POST `/config/owner/zones`, POST `/config/owner/validate`, GET `/config/owner/explain`, `/config/owner/preview`; legacy watering/schedule/lanes config routes | Owner configuration service/store, revision and durable/effective readback; working-tree schema and API include independent manual fields and bounded multiple starts with older-schema recovery. Complete admission, editors and migration qualification remain open | `watering.node.cjs`, `test_configuration_api`, `test_config_service`, `test_scheduler`, `test_ccu_runtime`, `test_watering_loop`; no complete multi-time/monthly editor acceptance |
| B-Soil | B-Policy plus `shared/control/moisture.c`, `controllers/wc/ccu/watering_loop.cpp`, `webui/js/components/vc-config.js`; GET `/telemetry/devices`, legacy GET/POST `/config/vc` | Own-sensor binding/calibration and bounded campaign need authoritative versioned configuration; legacy VC gain fields are not the complete calibration protocol | `test_moisture`, `test_watering_loop`, `test_ccu_runtime`, `watering.node.cjs`; capture/calibration/replacement browser cases missing |
| B-Operation | `webui/js/sections/watering.js`, `webui/js/components/owner-queue.js`; `controllers/wc/api/operation_api.c`, `controllers/wc/ccu/ccu_runtime.cpp`; POST `/operations/start`, `/operations/stop`, `/operations/cancel-queued`; GET `/operations`, `/operations/authority`, `/operations/queue`, `/budget` | `watering.owner.intent.v1` in localStorage preserves request identity, not controller truth; owner ledger and `shared/data/operation_store.c` retain authoritative evidence; queue is live, not history | `watering.node.cjs`, `queue.node.cjs`, `watering.spec.js`, `test_operation_api`, `test_live_queue_http`, `test_host_owner_http`; identified web exact-stop control and its old expectations were removed; backend/local exact-ID tests remain separate |
| B-Home | `webui/js/sections/dashboard.js`, `webui/js/components/status-card.js`, `log-list.js`, `debug-panel.js`; GET `/status`, `/telemetry/current`, `/telemetry/devices`, `/history/logs` | Live validity/receipt metadata; environment currently first online VC; scalar history not canonical operation consumption; no qualified reserve/charge/weather model | `evidence.node.cjs`, `live_status.node.cjs`, `test_wc_api`; no complete Home weather/index/event acceptance |
| B-Fault | `webui/js/sections/diagnostics.js`, `webui/js/components/debug-panel.js`; owner readiness and legacy diagnostics in `wc_api.c`; GET `/control/readiness`, `/network`, `/telemetry/devices`, `/operations/authority`, `/operations?id=...` | Scoped live health, retained exact-ID evidence; not a full durable fault registry/acknowledgement/requalification service | `diagnostics.node.cjs`, `evidence.node.cjs`, `test_control_run_api`, `test_ccu_runtime`; bounded polling, six-second expiry, hidden/disposal lookup guards exist |
| B-Maint | `webui/js/sections/maintenance.js`, `webui/js/sections/control.js`; `shared/control/maintenance.c`, `wc_api.c`, owner/runtime service; GET `/maintenance`, legacy POST `/maintenance/fill`, `/maintenance/blowout`, `/maintenance/load`, `/control/poweroff` | Owner maintenance projection is read-only budget evidence; legacy operation names do not establish reviewed owner jobs, measured refill or durable safe-off handshake | `test_maintenance`, `test_host_control_service`, `test_ccu_runtime`, `test_wc_api`; physical procedure/STOP/ledger qualification missing |
| B-Records | `webui/js/sections/history.js`, `webui/js/sections/logs.js`, `webui/js/components/log-list.js`; owner operation and retained history APIs | Bounded recent projection; service-backed zone/trigger/outcome and accepted-monotonic-time filters, URL scope handoff and pinned all-page export validation exist, not a complete lifetime archive | Focused Node and isolated commissioned-owner Chromium cover two-page zone-filtered export and generation conflict; canonical mixed usage, other filters and UTC qualification remain open |
| B-Series | `webui/js/sections/history.js`, `webui/js/components/chart.js`; GET `/history/telemetry`, `/telemetry/current`, `/telemetry/devices`; `shared/data/query.c`, `history.c`, `wc_api.c` | Retained scalar rings and bounded typed multi-series query/lanes exist as partial slices; no complete stable retired-series catalog; owner History currently replaces legacy telemetry view | `history.telemetry.node.cjs`, `history.node.cjs`, `test_wc_api`; full multi-lane Chart Data and visible-scope download acceptance remain open |
| B-Checks | `webui/js/sections/system-checks.js`; `controllers/wc/ccu/check_coordinator.cpp`, `check_run_c_api.cpp`, `wc_api.c`; GET/POST `/check-runs`, legacy POST `/check-runs/cancel` | Preset review and initially unchecked consent exist; owner starts and hydraulic Start remain blocked, even with consent. No qualified owner hydraulic run/step/audit/reboot contract | `system_checks.node.cjs`, `test_check_coordinator`, `test_wc_api`; model/native evidence is not water-path qualification |
| B-Update | `webui/js/sections/updates.js`; `shared/data/update.c`, `controllers/wc/api/wc_api.c`; POST `/updates/begin`, `/updates/chunk`, `/updates/activate` | 256-byte WC-CCU host recovery staging model; fixed limits, no negotiated target/session/cancel/resume or observed running-firmware proof; owner rejects updates | `updates.node.cjs`, `test_wc_api`; CRC integrity not authenticity, unsupported PC/VC/PSU choices disabled |
| B-Settings | `webui/js/sections/configuration.js`, `controllers/wc/api/configuration_api.c` and owner config service; legacy settings components also exist | Versioned zone-set export/import and scoped irrigation reset use revision-gated atomic publication; credentials, retained history and protected counters remain outside that scope. This is not whole-system backup | `network.node.cjs`, `watering.node.cjs`, `test_configuration_api`, `test_config_service`; two-browser CAS and browser acceptance remain open |
| B-Review | `webui/js/components/help-popover.js`, `webui/js/i18n.js`, section-specific reviews/errors in watering/control/updates/owner-queue | Local drafts and pending identity in selected flows only; no universal draft preservation, modal/focus/conflict/local-help family | `control.node.cjs`, `watering.node.cjs`, `queue.node.cjs`, `updates.node.cjs`, `api.node.cjs`; complete EN/RU/keyboard/screen-reader acceptance missing |
| B-Local | `shared/control/local_ui.c`, `local_ui.h`, `controllers/pc/main.c` portable fault/LED model call sites; `controllers/wc/ccu/main.c`, `controllers/wc/psu/main.c` are target integration boundaries, not screen renderers | No L00-L08 renderer, panel/key navigation, local draft/intent persistence or approved protective-key dispatcher found; shared services above are potential reuse, not local UI integration | `tests/unit/test_local_ui.c` / `test_local_ui` tests boolean fault/ack and LED priority only; no panel/font/QR/seven-key/I2C/STOP-latency acceptance |

## Gate Register

Every element references concrete exit gates here and, where needed, a narrower
row-specific test. Gate owners must supply actual evidence before enablement.
Unavailable capability is always explicit; no fake successful client substitute.

| Gate | Owner / service and exact missing contract | Safe interim state | Required exit evidence |
| --- | --- | --- | --- |
| G01 Shell | WUI-03/05; typed controller epoch/offset, seven-screen router and historical secondary/return contexts | Legacy routes remain usable; no browser time labeled controller time | UI-AC-02/19: brand Home, six bottom links, one/none active, pinned STOP; Back/Forward/reload/deep links/320px/zoom; controller stale freezes |
| G02 Observation | WUI-03/15/16; stable identity, boot/revision/source age/quantity/unit/quality and qualified model/denominator | Unknown/unsupported, never green or invented zero | UI-AC-10/21: independent source expiry, six monotonic seconds, delayed body, reboot, invalid clock, replacement and mixed FAIL > WRN > UNK > OK children |
| G03 Safety | WUI-04/14; global abort placement and Configuration re-arm review over existing owner service | Immediate abort available despite stale/dirty/modal/storage; ambiguous result stays uncertain/suspended | UI-AC-09: strict empty body, deadline/dedup, same-intent retry, queue clear/readback, observed isolation; no ACK-as-safe or automatic re-arm; retain backend/local exact stop |
| G04 Setup | WUI-10; owner durable resumable commissioning, civil-time/fixed-offset apply and local access contract | Incomplete setup disarmed; network unavailable separate from hydraulic readiness | UI-AC-04: empty-cache/no Internet, real QR/text URL agreement, masked preserve/replace/clear, byte limits, two-client CAS, interrupted setup/reboot, reviewed time/reconnect and final Arm |
| G05 Binding | WUI-07/08; configuration/owner real discovery, stable grouped zone/outlet binding, replacement/reassignment/removal impact | Unassigned/conflicting inventory inspectable, affected execution unavailable; no virtual device creation | UI-AC-05/20: four lines/PC, exclusive usage, duplicate/same-address replacement, max32 VC total, actual multi-PC capability, historical identity, first/last flower and grouped one-target IRG |
| G06 Enable | WUI-08; transactional configured versus inherited effective OFF, active stop/queue cancellation and readback | Pending/unknown OFF not physically stopped; ON cannot arm/start/clear latch | UI-AC-20: parent OFF/child ON retained, concurrent edit/run/queue promotion, grouped affected scopes, failed durable commit and stale readback |
| G07 Manual | WUI-09/14; durable independent dose basis/amount/runtime/revision and owner bounded admission | Missing/overflowed/stale policy blocks Start, no guessed default or amount editor | UI-AC-08/20: moisture-auto still one dose, checked per-plant product, caps/shared reservations/OFF, double press/lost reply/reload same ID, no START replay |
| G08 Schedule | WUI-11/12; config/scheduler/storage schema/capacity review, anchored N-day/monthly/multiple starts and same-service preview | Unsupported fields unavailable; invalid time/incomplete policy inhibits arming | UI-AC-06/15: leap February/day31 clamp, unique/last start, cross-midnight/equal endpoints, fixed offset, saved/draft parity, no catch-up/reboot duplicate, scale/cap and CAS |
| G09 Soil | WUI-13; own-sensor versioned calibration, valid raw capture, bounded campaign/fallback config and runtime | Missing/warm-up/stale/unqualified own sensor blocks moisture release | UI-AC-07: equal/inverted refs, replacement no copy, low/target/hysteresis, monotonic soak, stale mid-soak, never-reached target, volume/runtime/cycle caps, explicit bounded fallback |
| G10 Operation | WUI-14; reusable read-only target tree, intent controller, W10 detail and existing FIFO/cancel service | Unknown acceptance reconciles original intent; queued-only cancel cannot become active STOP | UI-AC-08/09: replaced/sorted row, queue promotion/cancel race, exact fresh row consent invalidation, hidden tab, pure FIFO/capacity, requested/observed/terminal/isolation separation |
| G11 Fault | WUI-24/16; durable fault identity/occurrence/scope/ack/clear/requalification and metric projections | Failed fetch not zero faults; acknowledgement never recovery or re-arm | UI-AC-09/21/24: shared-path impact, priority/filter preservation, active ack, stale source, typed retained absence vs storage error, foreign authority/late hidden lookup, protected counters |
| G12 Procedure | WUI-17/18; exclusive owner reviewed checks/prime/water flush/air purge/refill jobs, caps, ledger and stop/isolation; UI-D10 actual plumbing/procedure review | Owner physical mutations disabled, unsupported water flushing explicit, maintenance budget read-only | UI-AC-11/13: exact target/scope/preparation consent resets, owner busy, water vs air accounting, overrun/STOP/link/power/storage loss, incomplete reboot record, failed isolation never PASS |
| G13 Shutdown | WUI-18; owner/storage/PSU acknowledged isolation/persist/ready handshake with supply scope | No direct raw power cut; unknown readiness, external PC supply operator responsibility | UI-AC-11: stop before flush wait, failed persistence/isolation, external supply, lost ACK and status-only reconciliation; disconnect never safe-off proof |
| G14 Records | WUI-20/21; data/operation query canonical events/run/test/step contributions, historical binding, explicit time basis/coverage/filter support | Bounded recent records labeled partial; unsupported UTC filters unavailable | UI-AC-12/22: lifecycle/cumulative dedup, measured/estimated/unknown exclusions, zero vs unavailable, clock invalid/gaps/eviction/replacement, bounded rows/paging, Logs-History URL scope |
| G15 Atomic Export | WUI-21; preserve owner pinned all-pages-before-Blob validation while adding approved filters | Any failed/conflicting partial assembly discarded, no file | UI-AC-12/22: maximum decimal IDs/amounts, formula-safe CSV, frozen filters/authority/generation/high-water, mutation/eviction/source-switch/delayed/bad page and exact-schema JSON |
| G16 Series | WUI-22/23; data/API stable retained catalog, typed multi-series buckets and equivalent historical table/download | Unsupported sources explicit; no mixed quantity axes or current-table-as-Chart-Data | UI-AC-23: retired/offline source, calibration boundaries, one end anchor/half-open range, month/year policy, min/mean/max/count/gaps, bounded points/CPU, view pause not actuator stop, frozen visible-scope downloads |
| G17 Firmware | WUI-25; target bootloader/link actual device, manifest/trust/limits/session/cancel/recovery/power and running-version contract; UI-D12 | Only labeled 256-byte host model; owner/PC/VC/PSU refusals retained, no fictional cancel/rollback | UI-AC-14/24: role zero, mismatched hardware/image, lost ACK/two clients/interruption, ACK bytes vs integrity vs authenticity, separate activation, actual boot/version after reconnect, no auto re-arm |
| G18 Settings | WUI-19; service-backed role schema and zone-set backup/import plus scoped irrigation reset; approved capacity/version migration | Zone-set backup is not whole-system backup; the broader functional backup requirement and scope decision remain unresolved. Unsupported network reset/schema remain unavailable | UI-AC-15/16: foreign/corrupt/oversize/duplicate/unit/binding import, diff, no secrets/active state/history replacement, disarm/requalify, protected counters, concurrent edit/failed durable commit/active work reset |
| G19 Interaction | WUI-06/27; common review/error/conflict/draft/help and EN/RU accessibility | Cancel safe default; pending/uncertain no blind replay; prior effective distinct from draft | UI-AC-03/15: focus containment/restoration with STOP exception, dirty/live/language/route changes, two-client compare/reapply only known outcome, typed HTTP errors, local safe docs, keyboard/screen reader/zoom |
| G20 Deployment | WUI-26/28; packaging/security/resource and actual target service owners | Local trusted-network boundary explicit; Origin/Host not authentication/TLS, no Internet exposure claim | UI-AC-03/04: empty-cache local assets/MIME/gzip, hostile content/oversize requests, actual auth/session/CSRF policy, unchanged flash/heap/stack/media/latency budgets and target evidence |
| G21 Panel | WUI-29; WC panel/driver/key/I2C integration, UI-D01/05/06/07/11 approvals; no new hardware | L views unimplemented; do not advertise candidate Fn mapping as installed protection | UI-AC-17/18: actual approved panel/orientation/pins/fonts/EN-RU clipping/QR distance, seven-key debounce/repeat/idle/wake, I2C/display/key failure, approved immediate protective dispatch from every view/modal, measured latency/memory |
| G22 Indicators | WUI-29 with PC/VC/PSU controller owners; approved RDY/ACC/BUZ priority/cadence and source timing ambiguities | Portable LED enum not electrical/pattern proof; text never infers safety from LED | UI-AC-18: WiFi vs readiness, charged/charging evidence, ack silences not clears, loss/re-alert priority, PC/VC lamp timing/duty clarification and actual measured patterns |

## Web Element Checklist

Each row names the exact specified element ID. The contract column records the
element-specific delta; common validation, failure, accessibility and navigation
rules still apply. Owners below are primary delivery tasks, not new authorization.

### W00 Shell And Navigation

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W00.identity | Partial | B-Shell | Brand returns Home; stable serial/build/host-simulation provenance; mismatch fences writes | WUI-03/05 | G01/G02 |
| W00.link | Partial | B-Shell | Preserve transport/source distinction and age; warning/disconnected/stale acceptance | WUI-03/05 | G02 |
| W00.ready | Partial | B-Shell, B-Fault | Complete authoritative OK/WARN/ERR/IRR/UNK precedence without masking faults | WUI-03/16 | G02/G11 |
| W00.clock | Partial | B-Shell | Controller epoch/offset clock and freshness handling exist; qualify full stale, epoch and accessibility behavior | WUI-03/05 | G01/G02 |
| W00.language | Partial | B-Shell, B-Review | Secondary Cfg locale selector; retain drafts/identities/precision with fallback | WUI-06 | G19 |
| W00.faults | Partial | B-Fault | Secondary durable scoped/timed fault registry, failed read never zero | WUI-24 | G11 |
| W00.nav | Partial | B-Shell | Bottom destinations including Logs exist; qualify active states and historical context redirects | WUI-05 | G01 |
| W00.menu | Partial | B-Shell | Bottom layout exists; complete responsive, bounded wrapping and STOP reachability qualification remains open | WUI-05 | G01/G19 |
| W00.help | Partial | B-Review | Secondary local glossary/access notice, no header mutation/help button | WUI-06 | G19/G20 |
| W00.skip | Partial | B-Shell | Localized skip link targets the visible route heading; Node routing/focus and Chromium acceptance pass (2/2). Broader accessibility matrix remains open. | WUI-05 | G01/G19 |
| W00.abort | Partial | B-Safety | Shared footer ABORT_ALL exists and identified duplicate controls were removed; qualify reachability, same intent and legacy checks cancel against global-only STOP | WUI-04/05 | G03 |
| W00.active | Partial | B-Operation | Scoped content/detail with immutable op identity, no duplicate global stop strip | WUI-14 | G03/G10 |

### W01 Setup Checklist

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W01.steps | Partial | B-Net, B-Policy | Checklist exists; durable readback-driven resumable ordered commissioning and dependency qualification remain open | WUI-10 | G04 |
| W01.connect | Partial | B-Net | Setup links to provisioning and time; no-WiFi not hydraulic fault | WUI-10 | G04 |
| W01.discover | Missing | B-Topology | Capability-aware discovery/mapping entry retaining setup context | WUI-07/10 | G04/G05 |
| W01.resources | Missing | B-Soil, B-Maint | Explicit tank/calibration target links or picker | WUI-10/13/18 | G04/G09/G12 |
| W01.checks | Partial | B-Checks | Setup links to the existing partial checks view and returns focus to the checklist; complete Status composition and scoped return/draft handling remain open. No implicit physical run; owner and hydraulic starts remain blocked | WUI-10/17 | G04/G12 |
| W01.arm | Partial | B-Safety, B-Policy | Cfg scope/policy/water/time/fault/check review, current revision, no silent unqualified zones | WUI-04/10 | G03/G04 |
| W01.leave | Missing | B-Policy | Persist supported progress with durable readback and remain disarmed | WUI-10 | G04/G18 |

### W02 Network And Time

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W02.state | Partial | B-Net | Actual QR/copy local URL and full provisioning enum; text/QR same, unavailable URL no QR | WUI-10 | G04 |
| W02.ssid | Partial | B-Net | Local UTF-8 byte/control preflight matches service bounds; Chromium clipboard and boundary tests pass; other input methods and real-device provisioning remain unqualified | WUI-10 | G04 |
| W02.secret | Partial | B-Net | Preserve omission/explicit replacement; reveal review, masked default, empty or 8-64 schema, no secret fetch/log/export | WUI-10 | G04/G20 |
| W02.clear | Partial | B-Net | Existing explicit clear needs danger/open-network review and authoritative readback | WUI-10 | G04/G19 |
| W02.apply | Partial | B-Net | Reviewed save/connect and expected reconnect; unreachable after acceptance not proof failure | WUI-10 | G04/G19 |
| W02.time | Missing | B-Net | Calendar/time/fixed-offset draft and service schema/apply; duration safety stays monotonic | WUI-03/10 | G04/G08 |
| W02.quality | Partial | B-Net, B-Shell | Source/validity exist; expose actual sync/age/offset with no browser substitution | WUI-03/10 | G02/G04 |
| W02.browser | Missing | B-Net | Explicit unverified browser-time draft only, no automatic offset/apply | WUI-10 | G04/G19 |
| W02.apply-time | Missing | B-Net, B-Policy | Reviewed correction/readback/preview refresh, no occurrence replay | WUI-10/11 | G04/G08 |
| W02.back | Missing | B-Shell, B-Review | Setup return context with dirty draft decision | WUI-05/10 | G01/G19 |

### W03 Product Inventory And Topology

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W03.scan | Blocked | B-Topology, B-Checks | Real bounded discovery workflow separate from reviewed Status hydraulic effects; never auto-bind | WUI-07/17 | G05/G12 |
| W03.tree | Partial | B-Topology | Commissioned PC/four-line/VC/zone tree, exclusive usage, grouped paths, unknown/conflicts | WUI-07/08 | G05/G06 |
| W03.unassigned | Missing | B-Topology | Discovered uncommissioned identity list; duplicate serial inhibits qualification | WUI-07/08 | G05 |
| W03.detail | Partial | B-Topology | Actual capacity/plant/outlet/split qualification, max32 VC total, multi-PC execution gate | WUI-07/16 | G02/G05 |
| W03.add-edit | Partial | B-Topology | Real-device logical editor, no legacy simulator creation authority | WUI-07/08 | G05 |
| W03.replace-move | Partial | B-Topology | Reviewed old/new real identity, stop/disarm impact, preserve old admitted binding | WUI-07/08 | G05/G06 |
| W03.remove | Partial | B-Topology | Owner removal impact with active/queued safeguards and retained history | WUI-07/08 | G05/G06 |
| W03.check | Missing | B-Checks | Status scoped checks route, no implicit execution | WUI-05/17 | G01/G12 |

### W04 Zone Mapping And Identity Change

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W04.operation | Partial | B-Topology | Exactly one add/retype/replace/reassign/remove reviewed operation, unsupported reason | WUI-07/08 | G05/G19 |
| W04.identity | Partial | B-Topology, B-Policy | Immutable ID/name plus independent configured/effective enablement and pending OFF readback | WUI-08 | G05/G06 |
| W04.binding | Partial | B-Topology | Discovered PC/VC and supported 1-4 grouped outlets, no overlap/double binding or stale apply | WUI-07/08 | G05 |
| W04.plants | Partial | B-Topology, B-Policy | Positive count/checked product with commissioned split evidence, no equality claim | WUI-08/12 | G05/G07 |
| W04.replace | Partial | B-Topology | Verify new role/capability, retire old sensor identity, no arbitrary virtual serial | WUI-07/08 | G05/G09 |
| W04.impact | Missing | B-Topology | Server-derived queue/policy/history/shared-path diff; uncertain impact blocks | WUI-07/08 | G05/G06 |
| W04.validate | Partial | B-Policy | Full real mapping candidate validation, non-actuating and not arming | WUI-07/08 | G05/G18 |
| W04.review | Partial | B-Policy, B-Review | Mapping-specific revision-safe durable commit/readback and active-work refusal/staging | WUI-08 | G05/G06/G19 |
| W04.cancel | Partial | B-Review | Return inventory and retain dirty draft unless explicit discard | WUI-06/08 | G19 |

### W05 Home And Zone Secondary Content

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W05.auto | Partial | B-Safety, B-Policy | Move effective armed/suspended summary to Cfg; AUTO/ON is not armed | WUI-04/12 | G03/G08 |
| W05.gauges | Partial | B-Home | Three indices: boot-monotonic uptime, absolute/percent tank, one accumulator; qualify reserve/runtime/charge models; optional flow/pressure distinctly sourced | WUI-15/16 | G02 |
| W05.environment | Partial | B-Home | Replace first-online-VC selection with declared source; air barometer/RH/lux/temp bounds/provenance, no hydraulic-as-air pressure or fake forecast | WUI-03/15 | G02 |
| W05.zone | Partial | B-Policy, B-Operation | Cfg secondary stable path/count/policy/last/next/phase/queue detail, inhibits and volume basis | WUI-08/12/14 | G05/G08/G10 |
| W05.open | Missing | B-Shell, B-Topology | Stable target Cfg/W10 links survive sorting/replacement | WUI-05/08/14 | G01/G05/G10 |
| W05.run | Missing | B-Operation | Control target navigation only, fresh fixed-dose review after navigation | WUI-14 | G07/G10 |
| W05.log | Partial | B-Home, B-Records | Home shows canonical event monotonic time with non-UTC basis; Logs links to scoped History Operations; calendar time, irrigation consumption/outcome and row detail remain open | WUI-15/20 | G14 |
| W05.config-debug | Partial | B-Shell | Approved bottom destinations and scoped content, no extra Home actuator/debug controls | WUI-05 | G01/G11 |

### W06 Zone Policy And Dose

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W06.target | Partial | B-Policy | Selected Cfg target/revision/effective state, no global overwrite; active fields locked/staged | WUI-12 | G05/G18 |
| W06.policy | Partial | B-Policy | Cfg OFF/volume/moisture conditional schema; own sensor required, moisture schedule only eligibility | WUI-12/13 | G08/G09 |
| W06.dose | Partial | B-Policy | Explicit basis/amount/plants/units/quantization and checked multiplication; safe service ceilings | WUI-12 | G07/G08 |
| W06.total | Partial | B-Policy | Service-computed total/uncertainty/calculation, no equal plant-delivery guarantee | WUI-12 | G07/G08 |
| W06.limits | Partial | B-Policy | Complete max duration/rolling cap/min interval editor and cross-field feasibility | WUI-12 | G08/G18 |
| W06.budget | Partial | B-Operation | Explicit rolling24h/reservations/measured/uncertainty scope; uncertain water not free | WUI-12/14 | G02/G07 |
| W06.schedule-soil | Missing | B-Policy, B-Soil | Target/draft-preserving links and dirty navigation warning | WUI-06/12/13 | G08/G09/G19 |
| W06.help | Partial | B-Review | Context policy/basis/unit explanation in Cfg | WUI-06/12 | G19 |
| W06.save-cancel | Partial | B-Policy, B-Review | Reviewed diff/durable/effective readback; failure retains draft, no radio autosave | WUI-06/12 | G18/G19 |

### W07 Schedule, Suspension And Preview

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W07.time | Partial | B-Net, B-Policy | Controller fixed-offset quality/link; invalid time blocks schedules not STOP | WUI-03/11/12 | G02/G08 |
| W07.repeat | Partial | B-Policy | Daily/weekdays/anchoredN/monthly full schema; hidden fields not accidentally submitted | WUI-11/12 | G08 |
| W07.days | Partial | B-Policy | Localized named days with canonical mapping, at least one, no raw bitmask UI | WUI-12 | G08/G19 |
| W07.interval | Partial | B-Policy | Persistent valid anchor/N bounds, anchor not reset on save | WUI-11/12 | G08 |
| W07.month | Partial | B-Policy | Monthly recurrence fields exist; complete day 1-31 editor, explicit clamp, February preview and schema/acceptance review remain open | WUI-11/12 | G08 |
| W07.starts | Partial | B-Policy | Bounded multiple-start service fields exist; complete unique HH:MM entries/add/remove, last-time validation and editor acceptance remain open | WUI-11/12 | G08 |
| W07.window | Partial | B-Policy | Preset/explicit window, next-day cross-midnight, equal endpoints unambiguous | WUI-11/12 | G08 |
| W07.season | Partial | B-Policy | Complete season dates/scaling editor with immutable caps | WUI-11/12 | G08/G18 |
| W07.suspend | Partial | B-Safety, B-Policy | Scoped until/own-sensor wet-skip; unsupported weather with source/failure gate not fake switch | WUI-04/12/13 | G03/G08/G09 |
| W07.preview | Partial | B-Policy | Same service draft/saved preview for all occurrences/scale/conflicts/inhibits and stale horizon | WUI-11/12 | G08 |
| W07.save-cancel | Partial | B-Policy, B-Review | Cfg reviewed preview/revision/readback; no catch-up on save/resume | WUI-06/12 | G08/G19 |

### W08 Soil Calibration And Moisture Campaign

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W08.sensor | Partial | B-Soil | Commissioned own-VC source/substrate/calibration basis, no neighboring or ambient substitution | WUI-13 | G09 |
| W08.reading | Partial | B-Soil | Raw/normalized/warm-up/filter/age/quality projection, stale inhibits | WUI-03/13 | G02/G09 |
| W08.refs | Missing | B-Soil | Versioned dry/wet/substrate/direction schema, distinct span/plausibility, replacement no copy | WUI-13 | G09 |
| W08.capture | Missing | B-Soil | Operator reference confirmation plus valid stable raw snapshot into draft only | WUI-13 | G09/G19 |
| W08.cal-save | Blocked | B-Soil | Versioned review/commit/requalification, active campaign stop/stage contract | WUI-13 | G09/G18 |
| W08.thresholds | Partial | B-Soil | Low/target/hysteresis calibrated ordering and supported band validation | WUI-13 | G09 |
| W08.bounds | Partial | B-Soil | All quantized subdose/monotonic soak/campaign volume/runtime/cycle bounds and inline reasons | WUI-13 | G09 |
| W08.campaign | Partial | B-Soil, B-Operation | Real phase/next sample/remaining caps to W10, no client timer as release proof | WUI-13/14 | G09/G10 |
| W08.fallback | Missing | B-Soil | Separately enabled persistent bounded scheduled failure policy and visible badge | WUI-13 | G08/G09 |
| W08.save-help-back | Partial | B-Soil, B-Review | Complete revision-safe Cfg review/help/return; unsupported read-only | WUI-06/13 | G09/G19 |

### W09 Manual Control

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W09.authority | Partial | B-Safety, B-Operation | Read-only owner/mode context, advanced changes in Cfg, no Control raw editor | WUI-14 | G02/G10 |
| W09.target | Missing | B-Topology, B-Operation | Flower-bearing tree IRG only; inherited OFF and grouped one-target identity, not address/index | WUI-08/14 | G05/G06/G10 |
| W09.amount | Blocked | B-Policy, B-Operation | Independent configured manual basis/total/runtime/revision; no input/default invented | WUI-09/14 | G07 |
| W09.gates | Partial | B-Operation | Fresh manual policy/target/authority/effective ON and ledger review; fail/unknown blocks | WUI-09/14 | G02/G06/G07 |
| W09.start | Partial | B-Operation, B-Review | Control review has Node and EN/RU Chromium coverage with synthetic owner data and intercepted mutations; independent manual policy, real execution and cross-tab coordination remain open | WUI-09/14 | G07/G10/G19 |
| W09.service | Partial | B-Fault | Move service evidence to Debug, no extra Control-tree authority | WUI-05/24 | G01/G11 |
| W09.pump | Partial | B-Settings | Cfg supported bounded preference, requested/observed distinct, not raw pump run | WUI-19 | G02/G18 |
| W09.test | Blocked | B-Checks | Status exact reviewed bounded actuator path/exclusivity before enablement | WUI-17 | G12 |
| W09.stop | Partial | B-Safety, B-Operation | Watering web exact-stop affordance was removed; qualify shared ABORT_ALL and retain backend/local exact-ID semantics | WUI-04/14 | G03 |

### W10 Operation Detail And Queue

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W10.identity | Partial | B-Operation, B-Records | Canonical detail identity/trigger/request/binding revisions, historical replacement stable | WUI-14/20 | G10/G14 |
| W10.lifecycle | Partial | B-Operation | Acceptance/queue/running/stopping/terminal timestamps and bounded remaining limit, stale explicit | WUI-14 | G02/G10 |
| W10.volume | Partial | B-Operation, B-Records | Requested/meter/estimate/uncertainty units and basis; common meter not per-plant truth | WUI-14/20 | G10/G14 |
| W10.evidence | Partial | B-Operation, B-Fault | Intent/ACK/reported/electrical/hydraulic/isolation matrix, no mechanical closure from echo | WUI-14/24 | G02/G10/G11 |
| W10.stop-abort | Partial | B-Safety | Shared STOP only, queue/campaign/subdose cancellation and suspension observed | WUI-04/14 | G03 |
| W10.queue | Partial | B-Operation | Preserve pure FIFO/exact fresh-row unchecked cancel review, deadline provenance/no countdown; integrate detail links and active/capacity | WUI-14 | G10 |
| W10.fault | Missing | B-Fault | Exact-scope fault link with expired retention state | WUI-14/24 | G11/G14 |
| W10.result | Partial | B-Operation, B-Records | Terminal/isolation confidence detail to Logs; unknown isolation prominent | WUI-14/20 | G10/G14 |

### W11 Abort And Re-enable

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W11.abort-state | Partial | B-Safety, B-Operation | Requested/accepted/observed/queue/isolation each independently evidenced; transport loss not clear latch | WUI-04 | G03 |
| W11.guide | Partial | B-Safety, B-Review | Approved path-specific manual isolation/local-control guidance, power-off not siphon proof | WUI-04/18/24 | G03/G12/G19 |
| W11.retry | Partial | B-Safety | Shared STOP same abort intent regardless clock/draft/ordinary gates, explicit delivery failure | WUI-04 | G03 |
| W11.details | Partial | B-Operation, B-Fault | Scoped detail/fault links preserving stop context | WUI-04/14/24 | G10/G11 |
| W11.gates | Partial | B-Safety | Complete authoritative affected-zone re-enable checklist, unknown gate blocks | WUI-04/10 | G03/G04 |
| W11.enable | Partial | B-Safety, B-Review | Cfg explicit reviewed re-arm scope/next occurrence/current config; no unsupported simulated recovery | WUI-04/10 | G03/G08/G19 |
| W11.keep | Missing | B-Shell, B-Safety | Safe close to Home preserving suspension; back/reconnect/ON never enables | WUI-04/05 | G01/G03 |

### W12 Fault Inbox

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W12.filters | Missing | B-Fault | Durable registry active/unacked/all/scope/severity query and URL, critical state not hidden | WUI-24 | G11 |
| W12.rows | Partial | B-Fault | Stable priority/recency rows with first/last/active/ack/cleared and detail; failed read not zero | WUI-24 | G11 |
| W12.impact | Partial | B-Fault | Derived shared-path inhibited zones with source age/uncertain scope | WUI-16/24 | G02/G11 |
| W12.refresh | Partial | B-Fault | Bounded registry refresh, preserve stale on failure, never acknowledge | WUI-24 | G11 |

### W13 Fault Evidence And Recovery

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W13.header | Partial | B-Fault | Typed durable code/symptom/severity/timing/latch, no unsupported definitive diagnosis | WUI-24 | G11 |
| W13.evidence | Partial | B-Fault | Per-source timestamp/unit/quality and echo/measurement distinction, unknown not healthy | WUI-03/24 | G02/G11 |
| W13.scope | Partial | B-Fault, B-Operation | Stable affected path/operation links, historic binding | WUI-16/24 | G05/G11 |
| W13.action | Missing | B-Fault, B-Review | Approved fault-matrix instructions and bounded retry guidance | WUI-24 | G11/G19 |
| W13.ack | Blocked | B-Fault, B-Local | Exact durable acknowledgement/eligible BUZ silence service, no clear/arm side effect | WUI-24/29 | G11/G22 |
| W13.check | Blocked | B-Checks | Scoped qualified recheck with physical consent/caps, unsupported explicit | WUI-17/24 | G11/G12 |
| W13.rearm | Partial | B-Safety, B-Fault | Actual clearance/requalification then current-gated Cfg review, ack insufficient | WUI-04/24 | G03/G11 |
| W13.history-back | Missing | B-Records, B-Shell | Fault-filter Logs link and inbox return preserving filters | WUI-05/20/24 | G01/G11/G14 |

### W14 Tank And Maintenance Setup

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W14.tank | Partial | B-Maint, B-Operation | One ledger capacity/reserve/inventory/available/reserved/uncertainty with measurement basis | WUI-18 | G02/G12 |
| W14.reconcile | Missing | B-Maint | Durable dated refill/reconcile record, entered vs measured | WUI-18 | G12 |
| W14.choose | Blocked | B-Maint | Distinct prime/water flush/air/refill capability and owner workflow, no endpoint-name guess | WUI-18 | G12 |
| W14.target-limits | Blocked | B-Maint | Exact paths/water cap/air runtime and enforced compatible units | WUI-18 | G12 |
| W14.setup | Missing | B-Maint, B-Review | Applicable inlet/filter/drain/air preparation checklist, unchecked and not sensor proof | WUI-18 | G12/G19 |
| W14.refill | Blocked | B-Maint | Added-volume vs measured-current inventory service, capacity/uncertainty; no lifetime reset | WUI-18 | G12 |
| W14.power | Partial | B-Maint | Cfg safe-shutdown review link, never raw cut | WUI-18 | G13 |
| W14.review-cancel | Blocked | B-Maint, B-Review | Reviewed exclusive admission, 409 owner, immutable job ID for uncertain reconciliation | WUI-18 | G12/G19 |

### W15 Maintenance Progress And Power-off

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W15.operation | Blocked | B-Maint | Owner job ID/type/observed phase, no timeout-as-complete | WUI-18 | G12/G13 |
| W15.amount | Blocked | B-Maint | Separate water ledger/air runtime and remaining caps | WUI-18 | G12 |
| W15.evidence | Blocked | B-Maint | Independent pump/flow/isolation/durable flush, emergency stop not storage-gated | WUI-18 | G12/G13 |
| W15.ready | Blocked | B-Maint | Acknowledged safe-off/supply scope and manual external-PC responsibility | WUI-18 | G13 |
| W15.stop-abort | Blocked | B-Safety, B-Maint | Owner physical maintenance coverage under global abort must exist before start enablement | WUI-04/18 | G03/G12 |
| W15.retry-fault | Missing | B-Maint, B-Fault | Status-only same job reconciliation/fault link, no restart/cut on retry | WUI-18/24 | G11/G13 |
| W15.return | Missing | B-Shell, B-Maint | Home return retains nonterminal operation evidence and bounded job ownership | WUI-05/18 | G01/G12 |

### W16 Retained Records, Usage And Export

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W16.filters | Partial | B-Records | Service-backed zone/trigger/outcome and accepted-monotonic-time filters exist; UTC and full approved scope remain open, never silently relabel monotonic time | WUI-20/21 | G14 |
| W16.coverage | Partial | B-Records | Exact source/schema/storage range/gaps/pin/eviction/invalid-time; no100-day/lifetime promise | WUI-20/21 | G14 |
| W16.rows | Partial | B-Records | Logs canonical operations/events/check rows/detail preserving historical target and typed volume, no scalar fabrication | WUI-20 | G10/G14 |
| W16.more | Partial | B-Records | Logs bounded older pagination/loaded rows, stable order/dedup/retry/eviction restart | WUI-20 | G14 |
| W16.summary | Partial | B-Records | Canonical unique run/test contribution ledger, partial-known subtotal/exclusions not total or cumulative-event sum | WUI-20 | G14 |
| W16.export | Partial | B-Records | Frozen filter review and pinned all-page-before-file validation exist; real-server multipage filtered export and full Operations context remain unqualified | WUI-21 | G14/G15 |
| W16.chart | Partial | B-Series, B-Shell | Distinct Telemetry navigation retaining compatible scope/range, not owner-history replacement | WUI-05/21/23 | G01/G16 |

### W17 Diagnostics And Device Detail

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W17.select | Partial | B-Fault, B-Topology | Status inventory and Debug actual-role/device selection, offline inspectable | WUI-16/24 | G02/G05/G11 |
| W17.identity | Partial | B-Fault | Actual hardware/running firmware/reset/uptime/restart with boot identity, unsupported explicit | WUI-16/24 | G02/G11 |
| W17.link | Partial | B-Fault | Per-device UNKNOWN/ONLINE/SUSPECT/LOST/RECONCILING and CRC/retry/timeout/ACK/lease age | WUI-16/24 | G02/G11 |
| W17.sensor | Partial | B-Fault, B-Series | Typed sensor table/History context; no nonexistent VC pressure/simulator slider | WUI-16/23/24 | G02/G16 |
| W17.health | Partial | B-Fault | Full WC/CCU/PSU/peripheral/PC/VC evidence and fresh declared-child aggregation; requested rails not measured | WUI-16/24 | G02/G11 |
| W17.counters | Partial | B-Fault, B-Settings | Resource denominator/model/epoch; lifetime vs resettable interval, no invented resource percent | WUI-16/24 | G02/G11 |
| W17.reset | Blocked | B-Settings | Declared diagnostic-only audited reset with exact scope; protect lifetime/service counters | WUI-19/24 | G11/G18 |
| W17.settings-faults | Partial | B-Shell, B-Fault | Cfg advanced/Debug faults links preserving selected scope | WUI-05/19/24 | G01/G11 |
| W17.refresh | Partial | B-Fault | Preserve bounded hidden/disposed-safe current reads, no active bus load without check consent | WUI-24 | G02/G11/G12 |

### W18 Telemetry History

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W18.query | Partial | B-Series | Separate Now/History/acquisition and multi-series typed retained catalog incl offline/retired, selected sources retained | WUI-22/23 | G16 |
| W18.meta | Partial | B-Series | Canonical unit/calibration/bucket/count/quality/coverage boundaries, not smoothed calibration changes | WUI-22/23 | G02/G16 |
| W18.graph | Partial | B-Series | Accessible typed lanes/min-mean-max/count/gaps, non-color legends and empty vs failed | WUI-23 | G16/G19 |
| W18.range | Missing | B-Series | Keyboard zoom/reset bounded requery with common end anchor/explicit calendar vs rolling span | WUI-22/23 | G16/G19 |
| W18.table | Missing | B-Series | Distinct Current Values and exact historical/recent Chart Data with matching buckets/precision/gaps | WUI-23 | G16/G19 |
| W18.export | Partial | B-Series, B-Records | Separate visible telemetry range/recent/current snapshot freeze and typed metadata/safe bounded download; not operation export | WUI-23 | G16/G20 |

### W19 System Checks

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W19.preset | Partial | B-Checks | Status presets draft exact service IDs/effects, unsupported not implied PASS | WUI-17 | G12 |
| W19.list | Partial | B-Checks | Exact current-capability checklist/paths/water/runtime/timing warning and arbiter limits | WUI-17 | G12 |
| W19.consent | Partial | B-Checks, B-Review | Unchecked consent and review exist; scope-bound owner authorization and physical qualification remain absent, so hydraulic Start stays disabled | WUI-17 | G12/G19 |
| W19.run | Blocked | B-Checks | Reviewed owner-compatible exclusive bounded run ID/current gates/busy owner | WUI-17 | G12 |
| W19.cancel | Blocked | B-Checks, B-Safety | Physical check global-abort/isolation contract; no exact-run web cancel replacing STOP | WUI-04/17 | G03/G12 |
| W19.results | Partial | B-Checks | Persistent run/step reason/evidence and incomplete reboot; running/not-run/PASS/FAIL/UNSUPPORTED/SKIPPED distinct | WUI-17/20 | G12/G14 |
| W19.history | Missing | B-Records, B-Shell | Scoped Logs check records/History export link and origin return context | WUI-05/17/20 | G01/G14 |

### W20 Firmware Update

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W20.target | Blocked | B-Update | Actual WC-CCU/WC-PSU/PC/VC concrete serial/hardware session locking; safe model-only picker retained | WUI-25 | G17 |
| W20.image | Partial | B-Update | File bytes/CRC exist; actual manifest role/hardware/protocol/version/trust and negotiated capacity needed | WUI-25 | G17/G20 |
| W20.gates | Blocked | B-Update | Real power/safe outputs/exclusivity/recovery, no fictional rollback | WUI-25 | G17 |
| W20.upload | Partial | B-Update, B-Review | Host reviewed chunking only; actual negotiated session/chunk limits/contention/reconcile before target enablement | WUI-25 | G17/G19 |
| W20.progress | Partial | B-Update | ACK bytes vs complete staging vs integrity vs authenticity kept distinct for actual session | WUI-25 | G17 |
| W20.activate | Blocked | B-Update | Model activation not target boot; separate reviewed verified-image/power/exclusive commit | WUI-25 | G17/G19 |
| W20.cancel | Blocked | B-Update | No server cancel currently; must bind supported phases/session, never file-clear-as-cancel | WUI-25 | G17 |
| W20.result | Blocked | B-Update | Actual target boot/running-version/phase/session and incomplete/manual recovery; no auto re-arm | WUI-25 | G17 |
| W20.reconcile | Blocked | B-Update | Existing session/target read-only status contract; no upload/activate replay | WUI-25 | G17 |

### W21 Diagnostic Settings

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W21.target | Partial | B-Settings | Actual-role/device settings schema, unsupported fields explicit/no VC pressure inventions | WUI-19 | G18 |
| W21.mode | Missing | B-Settings | Reviewed/audited advanced-edit intent, never credential or hard-limit bypass | WUI-19 | G18/G20 |
| W21.fields | Partial | B-Settings | Complete typed gain/offset/tolerance/alarm/timing schema and whole-candidate schedulability/active locks | WUI-19 | G18 |
| W21.protected | Partial | B-Settings, B-Fault | Immutable lifetime counters/ceilings with real source or unknown | WUI-19/24 | G02/G18 |
| W21.revision | Partial | B-Policy | Cfg revision/durable/effective/write-fenced states for full settings; ambiguous commit blocks writes | WUI-19 | G18 |
| W21.validate | Partial | B-Policy | Complete non-actuating settings candidate and field/cross-field errors, no partial publish | WUI-19 | G18/G19 |
| W21.save | Partial | B-Policy, B-Review | Full schema atomic expected-revision review/readback, draft kept on conflict, reconcile uncertainty | WUI-19 | G18/G19 |
| W21.reload-cancel | Partial | B-Review, B-Net | Explicit dirty discard/reload pattern generalized; failed fetch keeps prior effective | WUI-06/19 | G19 |

### W22 Backup, Import And Reset

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W22.meta | Partial | B-Settings | Versioned zone-set manifest and exclusions exist; do not describe them as whole-system backup | WUI-19 | G18 |
| W22.export | Partial | B-Settings | Versioned bounded zone-set export exists; browser acceptance and the broader functional backup requirement/scope decision remain open | WUI-19 | G18/G20 |
| W22.history | Missing | B-Shell, B-Records | Separate retained Logs/History export link, no history-in-backup implication | WUI-05/19 | G01/G14 |
| W22.file | Partial | B-Settings | Zone-set staging and validation exist; qualify untrusted input and compatibility across the supported scope | WUI-19 | G18/G20 |
| W22.preview | Partial | B-Settings | Zone-set candidate review exists; qualify impact and device/revision conflicts, without creating devices | WUI-19 | G05/G18 |
| W22.import | Partial | B-Settings | Atomic revision-safe disarmed zone-set apply exists; browser/CAS and requalification acceptance remain open | WUI-19 | G18/G19 |
| W22.reset-scope | Partial | B-Settings | Irrigation reset excludes credentials and protected retained data; network reset remains unavailable | WUI-19 | G18 |
| W22.reset | Partial | B-Settings, B-Review | Reviewed irrigation-only reset exists; qualify browser/CAS and disarm behavior, never claim an all-data reset | WUI-19 | G03/G18/G19 |

### W23 Shared Secondary Windows

| Element | Class | Current evidence | Missing contract / concrete verification | Owner | Gates |
| --- | --- | --- | --- | --- | --- |
| W23.title-close | Partial | B-Review | Named exact action/target, Cancel focus/Escape/restoration, no click-through; dirty preserved | WUI-06 | G19 |
| W23.summary | Partial | B-Review, B-Policy | Complete server-backed diff/scope/limits/effects; target/revision change invalidates consent | WUI-06 | G19 |
| W23.confirm | Partial | B-Review, B-Operation | Explicit action label with reviewed identity/revision, one intent and pending/uncertain state | WUI-06 | G07/G19 |
| W23.reason | Partial | B-Review, B-Shell | Typed400/403/404/409/capacity/unsupported/offline/persistence states, IDs/draft-current diff | WUI-03/06 | G19 |
| W23.status | Partial | B-Review, B-Operation | Generalized operation/config/session readback only, no hidden mutation replay | WUI-06 | G19 |
| W23.reapply | Partial | B-Review, B-Policy | Compare preserved draft/fresh revision then new review only after known outcome, never force | WUI-06 | G18/G19 |
| W23.keep | Partial | B-Review | Keep draft/editing across refresh/locale/secondary routes; not durable/effective, reload warning | WUI-06 | G19 |
| W23.help | Partial | B-Review | Local meaning/units/examples/access/source-age and limitations, no external safety dependency | WUI-06 | G19/G20 |
| W23.docs | Partial | B-Review | Approved allowlisted local docs with fallback core guidance | WUI-06/26 | G19/G20 |
| W23.discard | Partial | B-Review | Explicit local-only draft discard follows original navigation, Cancel keeps editing | WUI-06 | G19 |

## Local Element Checklist

All local rows inherit B-Local and G21/G22. The listed shared bundle is a service
reuse candidate, **not an implemented panel path**. WUI-29 owns every local row;
listed co-owners supply missing service contracts. Every row is Blocked because
panel/driver/key approval and integration are absent, even where a portable model
or host API exists. No approved immediate Fn shortcut is inferred. Local exact-ID
STOP remains required and is not removed by the web-only STOP reconciliation.

| Element | Class | Current service/persistence/test starting point | Missing local contract / concrete verification | Owner | Additional gates |
| --- | --- | --- | --- | --- | --- |
| L00.band | Blocked | B-Local, B-Shell, B-Fault | Persistent identity/readiness/WiFi/fault band in both orientations; unknown authority not ready | WUI-29/03/16 | G02/G11 |
| L00.boot | Blocked | B-Local, B-Checks | Ordered electronic/storage/authority boot progress, PASS/FAIL/UNSUPPORTED/INCOMPLETE, no boot hydraulics; failure readable | WUI-29/17 | G12 |
| L00.details | Blocked | B-Local, B-Fault | Focused boot detail to L05/L07, never clears recovery by navigation | WUI-29/24 | G11 |
| L00.legend | Blocked | B-Local | Context legend matches actually approved/implemented keys; candidate Fn never advertised as installed | WUI-29 | G21 |
| L01.summary | Blocked | B-Local, B-Home, B-Policy | Tank/battery/next with units/quality; invalid clock no next, no duplicate reserve gauge | WUI-29/15 | G02/G08 |
| L01.access | Blocked | B-Local, B-Net | Real URL/QR/AP guidance same secret-free URL, actual quiet zone/scan distance | WUI-29/10 | G04 |
| L01.nav | Blocked | B-Local | Key-only Zones/Operations/Faults/Menu focus/scroll, selection never dispatches | WUI-29 | G19 |
| L02.list | Blocked | B-Local, B-Topology | Stable commissioned list/position/count, paged not tiny, unqualified inspectable | WUI-29/08 | G05 |
| L02.detail | Blocked | B-Local, B-Policy, B-Soil | Own sensor/path/dose basis/next/inhibit/effective quality, no raw masks | WUI-29/12/13 | G02/G08/G09 |
| L02.run | Blocked | B-Local, B-Operation | Selected target opens supported bounded L03, reason when inhibited | WUI-29/09/14 | G07/G10 |
| L02.schedule | Blocked | B-Local, B-Policy | Effective recurrence/preview read-only with web URL, no alternate global schedule | WUI-29/11/12 | G08 |
| L03.target | Blocked | B-Local, B-Operation | Fixed selected binding/path through review, stale identity prevents start | WUI-29/14 | G05/G10 |
| L03.fields | Blocked | B-Local, B-Policy | Approved local bounded volume/runtime editing scope UI-D11 over same manual policy/units; web remains no amount editor | WUI-29/09 | G07 |
| L03.gates | Blocked | B-Local, B-Operation | Current tank/budget/readiness, unknown never ready | WUI-29/14 | G02/G07 |
| L03.review | Blocked | B-Local, B-Operation | Key-only Cancel-default explicit start/same request identity/arbitration, timeout uncertain no replay | WUI-29/14 | G07/G10/G19 |
| L04.operation | Blocked | B-Local, B-Operation, B-Records | Stable ID/target/phase/timing and separate requested/metered/estimated/uncertain rows, stale visible | WUI-29/14 | G02/G10 |
| L04.isolation | Blocked | B-Local, B-Operation | Actual stop/flow confidence, no closure from ACK, unknown scope inhibited | WUI-29/14/18 | G03/G12 |
| L04.stop | Blocked | B-Local, B-Operation | Immediate exact-ID STOP without confirmation/edit/clock dependency; dispatch/stopping/result and latency measured | WUI-29/14 | G03/G10 |
| L04.queue | Blocked | B-Local, B-Operation | Bounded exact queue/cancel identity/expiry and unavailable state, no active retarget | WUI-29/14 | G10 |
| L05.fault | Blocked | B-Local, B-Fault | Prioritized paged durable fault code/severity/scope/condition/age/ack, not blink-only | WUI-29/24 | G11 |
| L05.action | Blocked | B-Local, B-Fault | Approved instructions paged/wrapped without safety truncation | WUI-29/24 | G11/G19 |
| L05.ack | Blocked | B-Local, B-Fault | Exact fault acknowledge/eligible silence only; no clear/re-arm | WUI-29/24 | G11/G22 |
| L05.details | Blocked | B-Local, B-Fault, B-Checks | Evidence pages/local web recheck URL, viewing never launches physical check | WUI-29/17/24 | G04/G11/G12 |
| L06.state | Blocked | B-Local, B-Safety | Abort/isolation/suspension evidence, dismiss/back retains latch | WUI-29/04 | G03 |
| L06.keep | Blocked | B-Local, B-Safety | Safe default Home return, no enable side effect | WUI-29/04 | G03/G19 |
| L06.enable | Blocked | B-Local, B-Safety | Fresh config/gates explicit supported local review or web guidance, acknowledgement insufficient | WUI-29/04/10 | G03/G04 |
| L07.menu | Blocked | B-Local, B-Net, B-Maint | WiFi/time/check summary/web advanced/power menu under approved local editing scope, no panel file upload | WUI-29/10/18 | G04/G13 |
| L07.editor | Blocked | B-Local, B-Net | Seven-key bounded character grid/digits, labels/masked reveal, same secret/time schema, no added keyboard | WUI-29/10 | G04/G19 |
| L07.apply | Blocked | B-Local, B-Net | Cancel-default reviewed network/time apply/readback; uncertain status not replay | WUI-29/10 | G04/G19 |
| L07.summary | Blocked | B-Local, B-Checks, B-Policy | Paged check/effective revision/URL; skipped/unsupported never hydraulic PASS | WUI-29/17 | G08/G12 |
| L08.review | Blocked | B-Local, B-Maint | Same safe-off service review/handshake, no direct self-cut, emergency stop before persistence | WUI-29/18 | G03/G13 |
| L08.result | Blocked | B-Local, B-Maint | Observed phase/isolation/persistence/supply/manual actions; complete evidence before safe-removal statement | WUI-29/18 | G13 |

## Screen And Contract Reconciliation

These are explicit delivery bindings for the seven drafts, including their feature
and example tables; the W/L row tables above are the individual workflow-element
inventory. S-family notation below includes all descendants and repeated stable
instances in that draft, not only the parent region. It does not assert those
descendants have independent implementation/test evidence today. WUI-27 must
attach per-S-element/feature/state browser artifacts, not just visit each W route.

| Draft and individual element/feature families | Workflow binding / owner | Present gaps and gate |
| --- | --- | --- |
| [S01 Home](../requirements/webui/01_main_draft.md): HDR brand/connection/system/date-time, NAV six links/STOP; STATUS uptime/tank/accumulator, WEATHER pressure/light/humidity/temperature, LOG rows/details/More and their features/examples | W00/W05/W10/W16; WUI-03/04/05/15/20 | B-Shell/B-Home/B-Records partial; controller clock, bottom shell and bounded canonical events exist, while complete qualification, weather/estimates and event fields remain open; G01/G02/G03/G14 |
| [S02 Control](../requirements/webui/02_control_draft.md): VIW, TREE PC/four lines/VC/name/address/mode/flowers/read-only ONOFF/IRG/IRRIGATING/STATE/EMPTY; IRG TARGET/FLOWERS/BASIS/AMOUNT/GATES/WARN/START/CANCEL/PROGRESS/RESULT/CLOSE/ERROR; TREE.F1-F8 and IRG.F1-F6 | W03/W09/W10/W23; WUI-07/08/09/14 | No approved tree or independent manual policy; preserve no-write selection, canonical grouped IRG, terminal/uncertain outcomes and default Cancel; G05/G06/G07/G10/G19 |
| [S03 Status](../requirements/webui/03_status_draft.md): quantitative indices, component hierarchy/health/resource evidence and detailed test selection/presets/consent/run/results/details/return features and examples | W05/W17/W19/W23; WUI-16/17 | Legacy Diagnostics/Checks not approved composition; denominator/model/epoch, fresh child aggregate and owner physical-check contracts incomplete; G02/G11/G12 |
| [S04 Configuration](../requirements/webui/04_cfg_draft.md): CFG COMMON setup/network/time/settings/Arm, MANUAL, AUTO dose/limits, TIME anchor/monthday/preview, HUMIDITY bounds; CTL Scan warning/consent/start/cancel/progress/result, import/file/review/export/file; TREE PC/line/VC/Valve/Settings/ONOFF/mode/time/humidity/flowers/add/delete; FLUSH mode/warning/prerequisite/consent/start/cancel/progress/result/close; CFG.F1-F14 and all field/example rows | W01-W08/W11/W14-W15/W21-W23; WUI-07/08/09/10/11/12/13/18/19 | Missing common setup/tree/independent manual policy/full schedule/calibration/procedure/backup contracts; parent OFF retains child flags; empty-line first flower and last removal reviewed; G03-G09/G12/G13/G18/G19 |
| [S05 Logs](../requirements/webui/05_logs_draft.md): indices, event list/filter/row/details/load states, retained records/detail/coverage/usage and History filter/export handoff features/examples | W05/W10/W16; WUI-20 | Partial Logs route and scoped History handoff exist; full composition and canonical consumption remain open, and scalar samples are not event consumption; G14/G15 |
| [S06 History](../requirements/webui/06_history_draft.md): CONTEXT Telemetry/Operations; OPS filter/apply/coverage/rows/detail/more/state/usage/export CSV/JSON; VIW toolbar/mode menu/History-Now-Table/scale Year-Month-Week-Day-Hour/params/download/display states; GRAPH lanes/axes/series/legend/cursor/reset/live/resume/empty/Chart Data/meta; TABLE header/row name-device-value-unit-quality-time/empty; PARAM title/close/dimension-device filters/list/item checkbox-name-device-dimension-value/unavailable/count/empty/apply/cancel; all feature/example rows | W16/W18/W23; WUI-20/21/22/23 | Existing owner and scalar views are alternatives, not independent contexts; bounded catalog, lanes and single-series visible Chart Data exist, while retired identities, full metadata, multi-series Chart Data and visible-window downloads remain open; G14/G15/G16/G19 |
| [S07 Debug](../requirements/webui/07_debug_draft.md): advanced device/link/sensor/power/storage diagnostics, faults/acknowledgement, exact retained-ID lookup, declared resettable counters, firmware target/file/review/upload/progress/activation/cancel/reconcile/result and feature/example rows | W12/W13/W17/W20/W21/W23; WUI-19/24/25 | Lookup has concrete guarded reuse; full fault registry, reset scope and actual-target firmware proof absent; no raw actuator/world editor or permission bypass; G11/G17/G18/G19 |

The approved fixed-offset baseline supersedes a draft's generic DST-preview
wording; do not invent automatic DST. Web IRG has no amount editor; L03's bounded
editor remains subject to UI-D11 approval. Web global STOP does not remove local
L04 exact-ID STOP. Legacy check-run cancellation/raw pump/valve routes are not
permission to expose additional web stop/start controls. Scan discovers, then any
hydraulic phase requires separate fresh reviewed bounded consent on Status.

### Non-table Contracts

| Required contract / scenario | Current state and owner | Concrete gates |
| --- | --- | --- |
| Stable repeated element IDs and historical identities; actual PC/outlet grouping/capacity; retired/replaced sources | Partial B-Topology/B-Records; WUI-03/07/08/20/22 | G02/G05/G14/G16; never use sorting index/address as identity |
| First setup through local access, mapping/tank/calibration/checks and final explicit Arm, leave/reopen/reboot disarmed | Missing orchestration over partial services; WUI-10/29 | G04/G05/G09/G12/G21 |
| Pyramid commissioning and unequal/unverified split, trunk calibration/campaign, manual IRG and queue races | Partial primitives, missing complete flows; WUI-08/09/13/14 | G05-G10; no equal-delivery or unbounded-flow assertion |
| Abort, fault recovery, link/source loss, retained query/export, firmware, import and shutdown normal/alternate scenarios | Partial or blocked as individual rows; WUI-04/18/19/20/21/24/25 | G03/G11-G19; readback not replay, no implicit recovery |
| Layout/interaction: 320px, orientation, tablet, 200%/400% zoom, onscreen keyboard, focus/tree/table/dialog, non-color/contrast/reduced motion and EN/RU | Not comprehensively qualified; WUI-05/06/27 | G01/G19; screen-reader walkthrough and durable browser traces required |
| Offline local fonts/icons/charts/help/QR, static serving/MIME/gzip, hostile text/import/download names, access/session and trusted LAN boundary | Serving/security primitives supported; full deployment partial; WUI-26/28 | G20; no Origin/loopback-as-authentication claim |
| Local Up/Down repeat bounded/no wrap/no repeated start; Left/Right field/page no implicit save; OK explicit review Cancel-default; Cancel back/dirty never overloaded stop; Fn protective mapping approval | No panel integration; WUI-29 | G21; UI-D06/07/11 approvals and actual key-only modal/failure tests |
| Local idle/dim/wake re-read, critical-state visibility, bounded character grid/masked secrets, font pagination/row counters and shared I2C failure | Missing/blocked; WUI-29 | G21; wake never starts/confirms, I2C failure cannot appear working safety input |
| Existing WC RDY smooth/abrupt/off, ACC on/smooth/abrupt/off, three CCU/four PSU debug LEDs; BUZ alert/ack/mute/re-alert | Portable model only, not qualified electrical patterns; WUI-29 and PSU controller owner | G22; UI-D05 readiness/WiFi and actual PSU charge source approval; no new indicators |
| Existing PC ready/wait/fail/watering/software-fail/power-removal/power-absent/startup two-LED patterns and SHARP/SOFT/SHORT/OFTEN timings | Source reference, no full acceptance claimed; WUI-24/29 and PC controller owner | G22; qualify 200/500ms, 1s rise/fall, 100/1000ms, 100/100ms and startup2s+2s; no local PC keys invented |
| Existing VC healthy/link-loss/valve-active/power-absent/startup/unserviceable indication | Source reference with unresolved duty/period wording; WUI-24/29 and VC controller owner | G22; resolve active200ms/period and fault1sON+1sOFF, no mechanical-valve-position inference |
| Separate simulator-workbench authority, fixtures/default/max/PC-only topology and scenario artifacts | Separate requirements, not W/L product screen completion; WUI-31/02 | SIM-A01..08 and `requirements/sim/test-ui.md`; no test-only product firmware editors |

## Preserved Supported Baseline

These are supported **subcontracts**, not Supported classifications for the
larger W/L elements. Maintain their tests while replacing presentation.

| Existing component | Source / regression | Preservation gate |
| --- | --- | --- |
| Same-origin API helpers preserve HTTP status and JSON failure without built-in POST retry | `webui/js/api.js`; `api.node.cjs` | G19/G20, do not add automatic mutation retries |
| Static local/gzip serving and HTTP Host/Origin access boundaries | `apps/static_files.c`, `shared/net/http.c`, `webui/CMakeLists.txt`; `test_webui_serve`, `test_http_access`, `test_wc_api`, `boundary.spec.js` | G20; preserve historical UI-T-003/004 evidence, not full production auth qualification |
| Monotonic client snapshot expiry and guarded diagnostics/retained-ID reads | `webui/js/state.js`, `webui/js/sections/diagnostics.js`; `live_status.node.cjs`, `diagnostics.node.cjs`, `evidence.node.cjs` | G02/G11; preserve six seconds and source age, disposal/hidden checks |
| Immediate owner abort service and strict abort safety UI boundary | B-Safety; `safety_controls.node.cjs`, owner HTTP tests | G03; relocation cannot add confirmation/storage/readiness dependency |
| Exact queued-only cancellation, freshness/identity review and active-promotion refusal | `webui/js/components/owner-queue.js`; `queue.node.cjs`, `test_live_queue_http` | G10; no active STOP fallback or ambiguous mutation replay |
| Revision-safe network writes and owner configuration durability fences | B-Net/B-Policy; `network.node.cjs`, `test_config_service`, `test_configuration_api` | G04/G18; retain secret omission and no stale rebase/retry |
| Exact retained-ID validators and owner export all-pages-before-Blob/pin checks | `webui/js/sections/history.js`; `history.node.cjs`, `test_operation_query`, `test_operation_api` | G14/G15; refactoring to Logs/Operations cannot weaken exact decimal/schema/pin validation |
| Portable fault acknowledgement does not clear the physical condition, LED priority model | `shared/control/local_ui.c`; `test_local_ui` | G21/G22; do not mistake portable boolean/enum tests for panel/key/LED/BUZ wiring or durable fault registry |

## Validation And Remaining Omissions

Validation for this document checks the set of exact W/L element IDs against the
normative table rows, verifies one classification/owner/gate mapping per element,
resolves bundle/gate references and checks cited repository paths. It is not a
runtime or acceptance test. Detailed results recorded 2026-12-06 at HEAD
`9557180`:

```text
spec W/L element count: 231
workflow W/L element count: 231
spec duplicates: []  workflow duplicates: []
missing (in spec, not in workflow): []
extra (in workflow, not in spec): []
defined bundles: 17  defined gates: 22  element rows: 231
structural problems: 0
```

The ID set matches the normative `screen-specification.md` W/L element rows
exactly with unique row ownership; every classification, `WUI-*` owner, `B-*`
bundle and `G*` gate reference resolves. No correction was required. `git diff
--check` is clean on both coverage ledgers.

Remaining implementation/qualification omissions are deliberately **not** erased
by completing this inventory: every Missing/Blocked row and every Partial delta
still needs its gate evidence. In particular, independent durable manual policy,
grouped commissioning/effective OFF, full recurrence/calibration, qualified
weather/resource estimates, canonical event/usage/filter/catalog contracts,
owner hydraulic jobs/safe shutdown, full backup/reset and actual firmware target
sessions remain open. No missing capability is made operational by this file.

WUI-01's release-quality exit also needs evidence attachments and review of the
seven drafts' individual S-element/feature/state acceptance beyond this workflow
mapping. The S crosswalk assigns ownership, but is not a fabricated per-S browser
test ledger. WUI-02's isolated owner-state fixture matrix, WUI-27's full native
browser/accessibility/localization cases, WUI-28's actual concurrency/resource/
target evidence and WUI-29's approved panel/pins/protective-key/indicator and
actual-panel results remain outstanding. Historical browser launch failures are
not passes. WUI-30 must not close full UI delivery while these remain open.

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
