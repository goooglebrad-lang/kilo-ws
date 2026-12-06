# Product UI Screen Specification

Status: **planned design, not implementation evidence**. Normative ownership:
UI-F-014 through UI-F-025 and UI-T-006 through UI-T-010. Existing IDs UI-F-001
through UI-F-013 and UI-T-001 through UI-T-005 remain stable historical requirements.
The seven screen drafts and approved reconciliation below define the current
general Web UI requirements. Historical IDs remain traceability anchors, not
navigation numbers or evidence that the revised UI has been implemented.
All sketches are schematics, not pixel-perfect artwork. Example identities,
values and dates are illustrative, never defaults or fabricated live readings.

## 1. Scope And Source Reconciliation

The product is a passwordless, local irrigation interface for the actual WC and its
commissioned devices. It requires no account, cloud login or Internet connection.
The WiFi passphrase is a network credential, not a product login password. Plain
HTTP is allowed only within the declared trusted local-network boundary; it does
not protect traffic or secrets from local observers. No router port forwarding or
Internet exposure is supported. Confirmation dialogs prevent mistakes, not hostile
access. Origin/CSRF/Host controls remain required by UI-T-002.

The simulator is a separate developer/test application, historically `testui/` on
port 8081, versus host product `webui/` on 8080. Target firmware need not use those
host ports. See `../sim/test-ui.md` and SIM-F-012 onward for simulator screens.
Product configuration binds real discovered hardware to logical zones; simulator
editing creates virtual hardware/world inputs. Fault injection, synthetic sensor
values, pause/step/speed/reset-world and scenario execution never appear as product
controls. A host build shall visibly identify simulated observations and shall not
prove physical operation merely because the host model changed.

### Source Coverage

Current general screen requirements: `01_main_draft.md`, `02_control_draft.md`,
`03_status_draft.md`, `04_cfg_draft.md`, `05_logs_draft.md`,
`06_history_draft.md` and `07_debug_draft.md`. The approved decisions dated
2026-12-06 supersede older presentation/placement and Web UI stop choices, not
controller hard limits, qualified capabilities, evidence or protected history.

| Screen / navigation | Owned content / interaction contracts |
| --- | --- |
| 01 Home, brand link | Shared header, three status indices, local weather, recent irrigation events; W00/W05 |
| 02 Control | Read-only topology with fixed configured-dose IRG review/progress; W03/W09/W10/W23 |
| 03 Status | Three indices, component evidence and detailed system checks; W17/W19 |
| 04 Configuration | Common Configuration including first-time setup/network/time, tree/mappings, enablement, complete policy/schedule/moisture editors, calibration, maintenance, backup/reset and reviewed re-arm; W01-W08/W11/W14-W15/W21-W23 |
| 05 Logs | Event list, retained irrigation-operation records/details and qualified usage summaries; W10/W16 |
| 06 History | Telemetry graph/current values/chart data and downloads; separate operation-record filters and CSV/JSON export; W16/W18 |
| 07 Debug | Advanced diagnostics/faults/retained-ID lookup and firmware staging/activation; W12-W13/W17/W20 |

Home has no active bottom destination. Screens 02-07 have exactly one. The
bottom order is Control, Status, Configuration, Logs, History, Debug, STOP.
STOP is not navigation. Existing W00-W23 identify reusable workflows hosted by
these screens, never 24 independent top-level screens. No legacy feature is
removed merely because its old section is no longer a top-level destination.

### Approved Behavioral Reconciliation

- Global shared STOP dispatches `ABORT_ALL` immediately, clears owned queued
  delivery work and latches automatic watering suspended. It is the only Web UI
  stop action. No operation-specific Stop buttons or second Abort button appear
  in web details, progress sheets, checks or maintenance. Exact-ID backend and
  fixed-hardware local STOP contracts remain intact. Queued-only cancellation
  and upload-staging cancellation are separate scoped operations, never stop
  fallbacks or permission to interrupt active delivery.
- IRG requests one configured bounded manual dose, independent of automatic
  time/moisture mode. No manual amount editor and no implicit moisture campaign
  are offered. The service supplies basis, total, maximum runtime, policy/binding
  revision and gates; missing policy inhibits Start, not an invented dose.
- Line OFF makes every connected VC effectively OFF. Preserve each child's
  configured enable flag separately; show inherited OFF. OFF rejects new work
  and requests stop/cancellation of affected active/queued work, subject to
  controller readback. ON is not a manual start, fault clearance or re-arm;
  automatic eligibility resumes only under an already armed effective policy.
- Preserve stable commissioned zones and grouped-outlet bindings. Show four
  hydraulic lines per actual PC, consistent flower-fed/VC-fed/empty ownership,
  and unassigned/conflicting mappings. Grouped outlets do not gain independent
  IRG actions; one reviewed stable target prevents duplicate/group-split starts.
  Multiple-PC execution remains capability-gated, not promised by inventory.
- Configuration includes anchored every-N-days, monthly with explicit month-end
  clamp, multiple unique start times, server preview, no catch-up and bounded
  own-sensor moisture campaigns. Setup remains disarmed through qualification.
- Detailed checks on Status require reviewed scope, physical-effects consent,
  bounded water/runtime, exclusive admission and observed results. Discovery
  during Configuration Scan is distinct from any authorized hydraulic phase.
- Logs records/usage and History operation filters/exports share one typed
  retained-record source, historic binding, filter semantics and coverage. They
  are distinct from telemetry and from a sum of arbitrary loaded event rows.

The hardware/API dependencies in the decision table remain qualification gates;
tentative alternatives contradicted by these approved rules are superseded.

| Source read in full | Coverage and disposition |
| --- | --- |
| `input_documents/webui.md` | Desktop/mobile/tablet, status/control/diagnostics/config/history, real-time accessibility: W00, W05, W09, W12, W16-W18, sections 4 and 8. |
| `input_documents/webui2.md` §§1-9 | Nine sections and all product function matrix rows 1-26: W00-W23; simulator row 27 is excluded and linked above. Existing v1 routes are contextual, not invented target APIs. |
| `input_documents/ui_draft.md` Screen A | Status card, connection/device distinction, log, separate debug/settings links: W00, W05, W12, W16. |
| `input_documents/ui_draft.md` Screen B | Soil target versus per-plant portion, period/time/frequency, per-line VC cards, plant count and contextual help: W05-W08, W23. |
| `input_documents/web ui draft.pdf`, page 1 | Actual drawing reviewed: double-arrow connectivity, OK/Wrn/Err, two ambiguous reserve/battery pairs, pressure/light/temperature/tank, log, settings/debug navigation. W00/W05 retain purpose, not ambiguous gauge claims. |
| Same PDF, page 2 | Actual drawing reviewed: moisture and portion illustrations, day/night/all-day, clock, 1/N cadence, line with multiple VC subcards and 4/8 plant markers: W05-W08. |
| `input_documents/simui.md`, points 1-13 | Separate tree/property, simulated devices/readings/faults and hydraulic world. Boundary above; product W03/W04 are real commissioning, not fixture generation. |
| `input_documents/wc.md` §§2-5 | Seven keys, OLED/display conflict, buzzer, two front-panel LEDs, debug LEDs, URL/QR, calibration/resources/counters/settings, WiFi credentials, power: W01-W04, W17, W21-W22, L00-L08. |
| `input_documents/pc.md` §5 and `vc.md` §4 (indicator excerpts) | Existing PC two-LED and VC one-LED source patterns, timing ambiguities and user interpretation in section 7; controller owners retain implementation/qualification responsibility. |
| `input_documents/system.md` §§1-8 | Pyramid/trunk, standalone PC limitation, setup/discovery/topology editing, diagnostics/checks, volume/moisture, timing/update, simulation separation: W01-W23 and workflows. |
| `../wc/{functional,technical}.md` and `../system/{functional,technical}.md` | Read as behavior/safety constraints: stable zones, policies, schedule, ledger, authority, isolation, revisions, stop, faults, history, updates, backup. New concurrently added subsystem requirements may refine these contracts. |
| `docs/API.md`; `webui/js/api.js`, `components/{header,zone-config}.js`, `sections/updates.js` | Implementation context only. Existing v1 responses lack full lifecycle/CAS/evidence; UI displays raw weekday mask; update code has assumed chunking/local-only cancel. These are gaps, not approved target UX. |

### Conflicts And Open Decisions

These local decision labels are references for integration, not new subsystem IDs.
No tentative candidate below is user approval or an instruction to add hardware.

| Label | Conflict or decision | Planned treatment / tentative candidate |
| --- | --- | --- |
| UI-D01 | WC component table says 320x240 OLED; WC macros say width 240, height 320 and describe LCD. | Same existing panel, no added touch hardware. Evaluate both landscape and portrait; final panel technology/orientation/driver and font sizes require confirmation. |
| UI-D02 | `webui2.md` §4.5 makes product topology read-only; `system.md` §4.4 requires full product editing, and v1/code already forward topology mutations to simulation. | Planned product commissioning edits mappings/type/replace/reassign of real discovered devices; virtual creation remains simulator-only. Confirm final product logical network operations and multi-PC support limits. |
| UI-D03 | Draft ambiguous 15d/68% and 7d/98% pairs, pressure interpretation differs from `ui_draft.md` flow. | Separate labeled uptime, battery and tank; reserve only if commissioned estimate with basis. Flow in ml/min and pressure in kPa are separate quantities. Never duplicate one battery reading or invent a second battery. Confirm optional displayed pressure unit. |
| UI-D04 | Sources/UI/API show VC pressure but fixed VC hardware may not provide it. | Capability-gated unsupported; no added sensor. Show PC pressure or explicitly identified inferred pressure only if service supplies it; never label inference VC measurement. |
| UI-D05 | Source RDY depends on WiFi; local-autonomy requirement separates connectivity from watering readiness. | Show WiFi separately. Candidate RDY interpretation follows authoritative safety readiness, with exact PSU LED codes to confirm with controller owner. Existing source meanings listed in section 7. |
| UI-D06 | Seven keys have no specified emergency shortcut. | Candidate Fn immediately issues ABORT_ALL from any view, Cancel is navigation only. Requires user approval and accidental-press/hardware review; do not implement silently. No additional switch or safety-rated E-stop claim. |
| UI-D07 | Numeric freshness/refresh, key timing, LED cadence and local idle behavior | Preserve UI-T-008's six-monotonic-second snapshot expiry, independent of source quality/age. Other candidates: observation display within 1 s of publication; debounce 30 ms, repeat 500/150 ms. Source timing, hardware and STOP latency remain separately qualified; no hold for stop. |
| UI-D08 | Preview horizon, form text limits and mobile breakpoints unspecified. | Candidates: next 7 occurrences; names 1-48 Unicode characters, note 256; mobile <768 CSS px, wide layout >=1024. Capacity/schema limits from service always win; confirm numbers before implementation. |
| UI-D09 | Original day/night windows fixed; monthly/time/DST and missed events have later requirements. | Show effective configured civil-time policy and server preview. Night 22:00-06:00/day 06:00-22:00 are visible source presets, not astronomical sunrise/sunset. Fixed UTC offset baseline; month-end clamp and no catch-up follow WC/SYS requirements, not an invented UI clock. |
| UI-D10 | Fill/load naming ambiguous between prime and tank refill. | Use explicit labels "Prime lines", "Record tank refill", "Air blow-out"; confirm actual operation semantics and mapping before enabling. No firmware endpoint is invented to resolve the naming. |
| UI-D11 | Local editing breadth, manual run approval, network reset physical presence unspecified. | Candidate local UI offers status, bounded existing-zone manual delivery, stop, faults, basic WiFi/time and power-off; advanced topology/calibration/backup/firmware file selection stays web-only with guidance. Confirm physical-presence rules and key shortcut. |
| UI-D12 | Update authenticity, rollback/resume, individual target addressing and backup schema/support not fully defined. WC includes separate CCU and PSU images. | Show WC-CCU and WC-PSU distinctly, capability-gate actual update transport; no promise from a CRC match. Confirm PSU delivery/recovery, manifest trust and backup compatibility; unsupported PSU path remains explicit. |

## 2. Common Interaction Contract

Every element uses the ID printed in its table. Repeated instances append stable
identity, e.g. `W05.zone[z-17]`, not a changing list index. Text, borders, decorative
dividers and units are part of their associated element, not hidden controls.
All W01-W23 views inherit W00 shell elements, except the first-connection bootstrap
which may use the same shell with unknown values. No undocumented modal is implied.

Element tables use these common rules to specify availability/failure succinctly:

| Token | Exact meaning |
| --- | --- |
| R | Read-only sourced value. Initial loading is explicit; no sample data. Missing = "Unknown", absent capability = "Unsupported", invalid = "Invalid", old = "Stale: last seen ...". Retain last value only with its age/quality; never green when stale. |
| E | Editable local draft, never an immediate actuator command. Labeled units/range/help. Required field and cross-field errors inline and in focusable summary. Save disabled for invalid/unchanged draft, missing capability or no fresh revision; server revalidates. |
| A | Mutation needs current supported capability, authoritative identity/readiness and service limits. Pending command prevents duplicate submission. Rejection preserves draft/reason. Timeout = "Outcome unknown", reconciled by request/operation identity, not replayed. |
| S | Safety command is not blocked by dirty forms, invalid civil clock, ordinary busy state or an open dialog. Send using last authoritative scope/identity if available; report dispatch failure/unknown honestly. Offline cannot promise delivery. Retry uses same safe command identity/scope. |
| N | Navigation only; works while read-only/offline for cached views, which stay visibly stale. Preserve return target/filter/scroll. Dirty drafts open W23 discard review. |
| C | W23 explicit review for hazardous non-emergency change, with target/effect/limits. Cancel is default focus; no outside-click confirmation or Enter on an unrelated field. |

All elements also inherit text escaping, keyboard names, unit labels, no color-only
meaning and localized safe fallback. "Enabled" never means guaranteed success;
the service remains final authority. Unsupported control remains visibly explained
or is absent with an explicit capability notice, not a clickable no-op.

### State And Evidence

```text
Draft -> Sending -> Accepted(request, operation ID) -> Queued -> Starting
       -> Rejected             |                         |
                              +----> Running -> Stopping -> Terminal
Network loss / missing evidence --------> Uncertain -> Reconcile by ID
Terminal: Completed | Stopped | Aborted | Failed | Expired | Incomplete
```

This is the user-facing lifecycle; actual service phases can be more detailed.
"Accepted" is not "running"; "stop accepted" is not "pump off"; "pump off" is not
"no residual water flow"; "valve close commanded" is not mechanically verified
closure. Show each available evidence layer with timestamp/source. Never invent a
mechanical sensor. If only command echo is available, say "Commanded closed;
physical closure unverified". Unknown shared-path isolation blocks new release
under the controller's fault scope. Command acknowledgements persist in an operation
panel/inbox, not only a short toast.

Configuration lifecycle is `Draft -> Validated -> Accepted -> Durable -> Effective`
with rejected/conflicting/pending/write-fenced branches. Only expose stages actually
reported; unavailable durability/effectiveness is "Not verified". The web UI must not
send a proposed v2 field to legacy v1 and imply compare-and-swap support. Read-only
legacy views may remain available, with mutations disabled when required safe
semantics are unsupported.

### Typed Vocabulary And Metric Provenance

| Domain | Presentation / meaning | Not equivalent to |
| --- | --- | --- |
| Browser transport | Connected / Warning / Disconnected, complete-snapshot age | Device link, source freshness or hydraulic readiness |
| System summary | OK / WARN / ERR / IRR / UNK; service projects health/activity without masking faults | Permission to start or physical stop evidence |
| Peripheral health | OK / WRN / FAIL / UNK; declared-child worst-first FAIL > WRN > UNK > OK | Timestamp validity, unsupported capability or link enum |
| Device link | UNKNOWN / ONLINE / SUSPECT / LOST / RECONCILING | Hydraulic mapping or healthy sensor |
| Operation lifecycle/outcome | Accepted, queued, starting, running, stopping and typed terminal outcomes | Event severity or inferred physical isolation |
| Event presentation | OK / WARN / FAILED where supported, plus explicit unknown/unmapped typed outcome | Converting stopped/aborted/expired/incomplete into success/failure blindly |
| Sensor quality | Valid, invalid, warm-up, stale, unknown and supported source flags | Device-wide health or ambient humidity as soil moisture |
| Readiness | Scoped gates, armed/suspended authority and reasons | ON flag, AUTO selection or HTTP success |

Metric projections identify device/parameter, boot/service/reset epoch, unit,
quantity kind, source timestamps, monotonic receive age, quality and schema/
calibration revision. Cumulative uptime, active time, cycles, diagnostic counters
and modeled resource percentages are distinct quantities. Percentages require
qualified denominators/models; not every peripheral has one. Unknown/unsupported
fills never look like a known zero. WC/CCU boot-scoped uptime is the system
index; PC/VC uptime belongs to each device. Browser wall-clock changes do not
advance uptime, freshness, controller budgets or safety permissions.

## 3. Screen Inventory And Schematics

| Screen | Window / entry point | Requirement |
| --- | --- | --- |
| W00 | Global desktop/mobile shell, navigation and connection | UI-F-014, UI-F-025 |
| W01 | First connection / setup checklist | UI-F-015 |
| W02 | WiFi and time provisioning | UI-F-015 |
| W03 | Discovered inventory and hydraulic topology | UI-F-015 |
| W04 | Zone add/edit/retype/replace/reassign review | UI-F-015 |
| W05 | Home 01 status/weather/events; zone details hosted in Configuration | UI-F-001, UI-F-014, UI-F-026 |
| W06 | Zone policy and volume editor | UI-F-016 |
| W07 | Schedule, suspension and effective preview | UI-F-016 |
| W08 | Soil sensor calibration and moisture campaign | UI-F-017 |
| W09 | Control 02 tree and configured manual-dose review | UI-F-018, UI-F-027 |
| W10 | Operation detail, queue and stop | UI-F-018 |
| W11 | Abort/suspension status and deliberate re-enable | UI-F-018 |
| W12 | Fault inbox | UI-F-019 |
| W13 | Fault evidence, acknowledgement and recovery | UI-F-019 |
| W14 | Maintenance and tank inventory | UI-F-020 |
| W15 | Maintenance progress and safe power-off | UI-F-020 |
| W16 | Logs 05 retained records/usage; History 06 operation filters/export | UI-F-021, UI-F-026 |
| W17 | Status 03 component health; Debug 07 advanced evidence | UI-F-021 |
| W18 | History 06 telemetry graph, current values and equivalent chart data | UI-F-021 |
| W19 | Status 03 detailed system checks | UI-F-022 |
| W20 | Debug 07 firmware staging/activation/recovery | UI-F-022 |
| W21 | Controller/VC diagnostic settings | UI-F-023 |
| W22 | Backup/import/reset | UI-F-023 |
| W23 | Shared review, conflict, help and failure window | UI-F-014, UI-F-023 |
| L00-L08 | Fixed display views, defined in section 7 | UI-F-024 |

### W00. Shell And Navigation

Desktop and mobile use the same persistent `S01.HDR` and bottom `S01.NAV`.
Only the brand is interactive in the header. Language/help, detailed readiness,
fault and connection evidence are reachable through secondary views rather
than header buttons. Host simulation identity stays visibly declared.

```text
+-----------------------------------------------------------------------+
| TIS | Browser: Connected | System: WARN | controller date/time           |
+-----------------------------------------------------------------------+
| Current screen: home / control / status / cfg / logs / history / debug  |
| Screen content and explicit secondary views                            |
| Operation identity/phase and stale warnings when applicable             |
+-----------------------------------------------------------------------+
| control | status | cfg | logs | history | debug | STOP                  |
+-----------------------------------------------------------------------+
```

The header's four clusters retain their order. Narrow layouts may use compact
localized labels/time with full accessible values and complete time/offset in
content; do not make a full timestamp and seven labels fit by unreadable text.
Bottom destinations may wrap in a bounded panel, with STOP pinned and visually
separated. Never require horizontal page scroll or hide STOP behind overflow.

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W00.identity / TIS, WC identity, environment | Text/link | S01.HDR.BRAND returns Home 01; host simulation badge persistent | Stable serial/build context, not hostname alone | R/N; identity mismatch reconciles and blocks writes |
| W00.link / Browser link | Read-only status | S01.HDR.CONN: Connected / Warning / Disconnected, snapshot age | SSE receipt alone does not validate every source | R; source staleness separate from transport loss |
| W00.ready / System summary | Read-only status | S01.HDR.SYS: OK / WARN / ERR / IRR / UNK from authoritative health/activity evidence | Errors/warnings not masked by IRR; detailed readiness remains independently scoped | R; absent fresh evidence UNK, never permission to actuate |
| W00.clock / Controller date and time | Read-only text | S01.HDR.DATETIME, controller anchor/quality | Offset and full date available in content; fresh monotonic interpolation only | R; stale freezes, no browser wall-clock substitution |
| W00.language / EN, RU | Secondary Configuration selector | Changes labels, retains identities/data/drafts | Supported locales and safe English fallback | Offline local assets; not a header control |
| W00.faults / Fault evidence | Secondary Status/Debug content | Durable scoped registry -> W12-W13 in Debug | Scoped/timestamped counts, no zero on failed fetch | R/N; no interactive header fault badge |
| W00.nav / Six destination links | Bottom navigation | S01.NAV; Control02 Status03 Configuration04 Logs05 History06 Debug07 | One active destination, none on Home01; stable URL targets | N; Back/Forward and cached stale views work |
| W00.menu / Responsive navigation layout | Layout contract | Compact/wrapped equivalent of the same bottom destinations | No extra top-level sections, no hidden STOP | N; accessible labels/focus order preserved |
| W00.help / Help | Secondary context button | W23 local glossary/access notice in content | Context/language retained | N; no mutation or extra header button |
| W00.skip / Skip to main content | Keyboard-visible link | Moves focus past persistent navigation to the current page title/main | Valid current main anchor | N; no controller action |
| W00.abort / Shared STOP | Safety button | S01.NAV.STOP immediately dispatches ABORT_ALL then W11 | No pre-confirmation; owned deliveries/queue, automatic suspension latch | S; only web stop action; unknown dispatch gives manual guidance |
| W00.active / Operation evidence | Content status/detail | Operation identity/phase in relevant content and W10 details, not a second global strip with Stop | Never retarget identity on queue advance | R/N; no exact-operation Stop button in web views |

### W01. Setup Checklist

Entry: Configuration 04 > Common Configuration > First-time setup. Home may
show an incomplete-setup notice linking here, without replacing the home route.
Readiness-gated arm/re-arm is explicit; leaving setup remains disarmed.

```text
+-----------------------------------------------------------+
| Initial setup - system DISARMED                            |
| [1 Connect] -> [2 Discover] -> [3 Map] -> [4 Check] -> [5 Arm] |
| WiFi: AP mode [Configure]  Time: invalid [Set time]          |
| Hardware: PC 1 / VC 2 [Discover and map]                     |
| Tank/calibration: incomplete [Configure]                    |
| Checks: not run [Open checks]                              |
| Review: 0 qualified zones / 2 unqualified [Review and arm]   |
| [Save progress and leave disarmed]                         |
+-----------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W01.steps / Setup progress | Ordered status | Commissioning state, durable completed steps | Reopened setup uses readback, not browser storage as authority | R; failed dependencies remain incomplete |
| W01.connect / Configure WiFi, Set time | Links | W02 for provisioning and civil-clock prerequisites | No password login | N; no-WiFi is not hydraulic fault |
| W01.discover / Discover and map | Link | W03 inventory/topology | Capability supported | N; unsupported shows reason |
| W01.resources / Configure tank/calibration | Links | W14/W08 appropriate resource | Target explicitly selected | N; incomplete context prompts target picker |
| W01.checks / Open checks | Link | W19 electronic/hydraulic qualification in Status 03 | No implicit hydraulic start; preserve setup return context | N |
| W01.arm / Review and arm | Review/action | W23 lists zones, policy, available water, clock, faults and checks, then explicit arm | Current revision and required gates; unchecked zones not silently armed | A/C; rejected gate links to remedy |
| W01.leave / Save progress and leave disarmed | Button | Persist supported setup draft/progress; no outputs | Readback of actual saved state | A; not-durable result explained |

### W02. Network And Time

```text
+------------------------------------------------------------+
| Local connection: AP_MODE | URL http://... [Copy link]       |
| [QR with identical URL]   | WiFi disconnected != device fault|
| SSID [................]  Passphrase [********] [Show]        |
| Secret: saved / unchanged | [Replace] [Clear network secret] |
| [Apply network settings]  Expected reconnect instructions    |
| Controller time [date] [time] Offset [UTC+03:00]              |
| Source/quality/last sync ... [Use browser time as draft]      |
| [Apply time] [Back to setup]                                 |
+------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W02.state / Connection, URL, QR, Copy link | Status/image/button | Provisioning state NO_WIFI/CONNECTING/CONNECTED/AP_MODE/CREDENTIALS_SET and service-published URL | QR and text exactly agree; no secret in URL; valid local destination only | R; copy failure leaves selectable URL; no QR when URL unavailable |
| W02.ssid / SSID | Text input | WiFi network to join, `config/network` context | Existing API: 1-32 bytes; distinguish bytes from characters; authoritative schema rules | E; connection failure retains SSID without echoing secret |
| W02.secret / Passphrase, Show, Replace | Secret input/buttons | Omission preserves saved secret; replace explicit, never fetch saved password | Existing contract empty or 8-64; final WiFi encoding policy service-owned | E; masked by default, never logs/ordinary backup; unsupported disabled |
| W02.clear / Clear network secret | Destructive action | Explicit empty-secret change reviewed W23 | Explain open-network effect, no confusion with untouched empty field | A/C; rejected leaves saved secret status unchanged |
| W02.apply / Apply network settings | Action | Save/connect and show expected disconnect/rejoin path | SSID/secret valid; no optimistic connected badge | A/C; accepted but unreachable = reconnect pending, not failure proof |
| W02.time / Date, time, offset | Inputs | Draft controller civil time/offset | Valid calendar/offset under SYS time policy; no duration control by civil time | E; invalid current time clearly shown |
| W02.quality / Source, quality, last sync | Text | RTC/holdover/sync evidence | Source timestamp and validity | R; browser clock never substitutes |
| W02.browser / Use browser time as draft | Button | Copies browser date/time and labels unverified source | Review before apply, no automatic timezone change | E; no network/actuator side effect |
| W02.apply-time / Apply time | Action | Reviewed correction warns preview/eligibility may change, no replay | Server re-evaluates schedules; active safety time unaffected | A/C; refresh preview after readback |
| W02.back / Back to setup | Link | W01 | Dirty draft rule | N |

### W03. Product Inventory And Topology

```text
+----------------------------------------------------------------+
| Configuration > Networks | discovered 1 PC / 2 VC [Refresh scan] |
| Real devices / link age         | Selected hydraulic mapping     |
| WC-01                          | Line 1: Pyramid, zone z-01      |
|  PC-01                         | Count 8 / 1 outlet / no VC      |
|   Outlet 1 -> Pyramid          | Physical split unverified       |
|   Outlet 2 -> Trunk            | [Add zone] [Edit mapping]        |
|     VC-A -> zone z-17          | [Replace VC] [Reassign]          |
| Unassigned: VC-B               | [Remove logical zone] [Checks] |
+----------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W03.scan / Scan | Reviewed workflow | Discovery progress/results, followed only by explicitly authorized bounded W19 hydraulic checks hosted in Status | Exact discovered targets, water/runtime bounds and fresh consent before physical effects; no bus flooding | A/C; discovery never auto-binds or proves plumbing; unsupported/incomplete explicit |
| W03.tree / PC, four lines, VC, zones | Tree | S04 configuration hierarchy and S02 read-only counterpart; flower-fed, VC-fed or empty, never mixed | Stable commissioned zone/binding identity; grouped outlets explicit; adjacency not plumbing proof | R/N; unassigned/unknown/offline/capacity conflicts visible |
| W03.unassigned / Unassigned devices | Selectable list | Discovered but uncommissioned identities | No fabricated serial entry or unknown binding | R/N; duplicate/colliding serial disables qualification |
| W03.detail / Selected mapping, capability, limits | Text | Network type, outlets, plant count, supported capacity and qualification | Source max32 total VCs versus sim 30/line not silently combined | R; unsupported multi-PC topology inhibits affected execution |
| W03.add-edit / Add zone, Edit mapping | Buttons | W04 logical network/mapping editor, not virtual-device creation | Existing real devices/outlets, controller topology rules | N; cannot add nonexistent hardware |
| W03.replace-move / Replace VC, Reassign | Buttons | W04 explicit old/new identity/path review | Stop/disarm impacted path; history remains stable | N/A/C; old admitted work cannot be retargeted |
| W03.remove / Remove logical zone | Button | W04 removal impact review | No active/queued target loss; historical rows retained | N/A/C; no physical delete claim |
| W03.check / Checks | Link | W19 scoped qualification | No implicit run | N |

### W04. Zone Mapping And Identity Change

```text
+--------------------------------------------------------------+
| Edit zone / Add / Retype / Replace / Reassign / Remove         |
| Stable ID z-17 [read-only]  Name [Basil]  Enabled [off]         |
| Type [Trunk v] PC [PC-01 v] Outlets [2] VC [VC-A v]            |
| Plants [4]  Split/basis [commissioned evidence ...]            |
| Replacement: Old VC-A -> discovered VC-B [select]              |
| Impact: pending runs cancelled; history kept; re-arm required  |
| Revision 12 -> draft | [Validate mapping] [Review change]       |
| [Cancel]                                                      |
+--------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W04.operation / Mapping operation title | Text | Explicit action selected in W03; removal shows read-only impact rather than editor | Exactly one operation per reviewed change | R; capability unsupported explains why |
| W04.identity / Stable zone ID, name, configured/effective enablement | Text/input/toggle | Logical zone identity; parent line OFF forces effective OFF for connected VCs while preserving child flags | ID immutable; ON not manual start, re-arm or latch clear; OFF stops/cancels affected work with readback | R/E/A/C; unknown commit reconciled; history retained |
| W04.binding / Type, PC, outlets, VC | Selects/multi-select | Commissioned binding to discovered hardware | Pyramid requires valid distribution/count; trunk VC ownership; no double binding/shared unsafe overlap; valid 1-4 outlet grouping as supported | E; stale inventory prevents apply |
| W04.plants / Plants, split evidence | Number/text | Dose basis independent of number of VCs | Positive integer, checked multiplication; unsupported unequal split not claimed equal | E; missing commissioning evidence blocks qualification |
| W04.replace / Old/new discovered identity | Read-only/select | Preserve stable zone, retire old device, map actual replacement | New serial role/capability verified; old active work stopped, no ID reuse | E; no arbitrary new virtual serial |
| W04.impact / Queue, policy, history impact | Diff | Server-derived removal/retype/reassignment consequences and impacted shared paths | Fresh revision; no silent schedule migration or sensor calibration copy | R; uncertain impact blocks commit |
| W04.validate / Validate mapping | Button | Non-actuating validation and qualification prerequisites | Full candidate validated server-side | A; not an arm command |
| W04.review / Review change | Button | W23 before revision-safe durable commit, then readback | Relevant active operation rejects or explicitly stages per service | A/C; conflict preserves draft and offers compare |
| W04.cancel / Cancel | Button | Return W03 | Dirty draft review | N |

### W05. Dashboard And Zone Cards

Current placement: Home 01. The historical zone-card editor contract is
retained in Configuration secondary views, not added as extra home controls.
Home contains three quantitative indices (WC/CCU monotonic uptime, tank,
one accumulator), local weather (air pressure, illuminance, ambient relative
humidity, temperature), and recent irrigation events. Weather pressure is not
hydraulic pressure; current-position bars are not reliable weather forecasts.
Unknown is distinct from known zero and unsupported. A qualified tank reserve
forecast declares consumption window/coverage; insufficient/zero history yields
unavailable. External power alone does not establish charging or time-to-full.

```text
+----------------------------------------------------------------+
| Home: uptime D:HH:MM:SS | tank L/%/qualified reserve | battery   |
| Weather: air pressure hPa | illuminance lx | humidity % | temp C |
| Each source: identity, age/quality or unsupported/unknown        |
| Recent irrigation events: time / event / path / water / outcome |
| Stable historic target; recorded consumption basis, not request |
| Secondary destination content owns policy/queue/fault details   |
+----------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W05.auto / Automatic state, Review | Secondary Configuration status/link | Effective armed/suspended state, reason/expiry -> W11/W07 | Do not infer armed from selected AUTO mode or ON | R/N; no extra header control |
| W05.gauges / Uptime, battery, tank, flow, pressure | Labeled values/gauges | Status/telemetry/tank ledger with source/quality; absolute amount beside percent | Real capability only; battery percent/reserve estimate not inferred from voltage without model | R; unsupported pressure/second battery not duplicated |
| W05.environment / Temperature, light | Values | Explicit sensor device/location picker if multiple sources | No arbitrary averaging or air humidity as soil moisture | R; age per sensor |
| W05.zone / Zone identity, path, plants, policy, last/next, phase, queue | Configuration secondary detail | Zone projection/effective preview, not additional home cards | Dose/requested/metered/estimated distinct | R; incomplete setup and inhibit reason explicit |
| W05.open / Open | Configuration target navigation | W06 stable zone; phase detail W10 | Stable target survives sorting/replacement | N |
| W05.run / IRG entry | Control target navigation | W09 selected stable target, then explicit configured-dose review | Latest binding/policy revalidated | N; no automatic start by navigation |
| W05.log / Recent log, More | Table/link | Retained recent operations/events -> W16, row -> W10 | Clock-invalid records labeled; no fabricated demo entries | R/N; empty versus failed query distinct |
| W05.config-debug / Configuration, Debug | Shared bottom destinations | W03 in Configuration04 / W17 in Debug07 | Preserve context; no duplicate home actuator controls | N; debug not simulator access |

### W06. Zone Policy And Dose

Hosted by Configuration 04, selected flower-fed line or VC Settings; this is
automatic-policy editing, not the fixed-dose IRG review. A separate configured
manual-dose policy defines supported dose basis/total and hard maximum runtime.
Editing it is revision-safe, never a manual start or automatic moisture campaign.

```text
+------------------------------------------------------------+
| Configuration > Policy [Zone Basil z-17] Revision12 effective |
| [Off] [Scheduled volume] [Moisture campaign] [Help]           |
| Dose basis [Per plant v] Dose [50] ml Plants [4]              |
| Computed requested total 200 ml / uncertainty ...            |
| Max duration [60] s | Rolling 24h cap [...] ml               |
| Min interval [...] | Remaining budget [...] ml              |
| [Schedule/preview] [Soil calibration] [Review/save] [Cancel]  |
+------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W06.target / Zone picker, revision/effective state | Select/text | Single commissioned zone; explicitly identifies edit scope | No global overwrite from editing one card | E/R; active-dependent fields locked or staged with reason |
| W06.policy / Off, Scheduled volume, Moisture campaign | Radio group | Exactly one zone policy; conditional fields show meaning | OFF disables triggers; moisture schedule is eligibility only | E; missing commissioned sensor prevents moisture enable |
| W06.dose / Basis, dose, plants | Select/numbers | Total-zone versus per-plant request, editable where schema permits | Positive bounded amount/count; exact units, checked product, precision/quantization shown | E; no raw uint maximum as user-safe default |
| W06.total / Computed total, uncertainty | Output | Service-calculated dose and meter/pipe uncertainty | Show source and calculation; not guaranteed equal plant delivery | R; invalid arithmetic prevents save |
| W06.limits / Max duration, cap, minimum interval | Number/duration inputs | Controller safety-bounded zone policy | Within immutable hard ceilings; consistent dose/time/budget | E; server reason for impossible dose |
| W06.budget / Remaining rolling budget | Text | Reservations, measured use and uncertainty from ledger | Window explicitly rolling 24h versus optional stricter civil-day cap | R; uncertain reserved water not shown free |
| W06.schedule-soil / Schedule/preview, Soil calibration | Links | W07/W08 retaining target and draft scope | Warn if navigation would discard unsaved policy | N |
| W06.help / Help | Button | W23 policy/basis explanation | Context/units correct | N |
| W06.save-cancel / Review/save, Cancel | Buttons | W23 diff -> commit/readback; return W05 | E/A/C or N; no autosave on radio change | Error preserves draft and effective prior policy |

### W07. Schedule, Suspension And Preview

```text
+----------------------------------------------------------------+
| Zone z-17 | Scheduled volume | Controller time ... UTC+03 fixed  |
| Repeat [Daily / Weekdays / Every N days / Monthly]               |
| Weekdays [Mon][Tue][Wed][Thu][Fri][Sat][Sun]                      |
| Every [2] days, anchor [2026-11-14] | Monthly day [31]            |
| Start times [18:05] [Add time] [Remove]                          |
| Window [Night 22:00-06:00 v] or [start] [end]                     |
| Season [start date] [end date] Scale [100]%                      |
| Suspend until [date/time] | Wet-skip [off] | Weather [unsupported]|
| Preview: occurrence / adjusted dose / queue conflict / skip      |
| [Refresh preview] [Review/save] [Cancel]                         |
+----------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W07.time / Clock, offset, policy | Text/link | Controller civil time quality -> W02 | Fixed offset/no automatic DST baseline explicitly labeled | R/N; invalid time blocks schedule effectiveness, not STOP |
| W07.repeat / Recurrence | Select | Daily, weekdays, anchored N-day, monthly | Exactly one recurrence type; hidden draft fields not accidentally submitted | E; unsupported backend mode explicitly unavailable |
| W07.days / Mon-Sun | Checkbox group | Human-readable weekday selection, mapped internally | At least one when weekdays selected; no raw 0-127 UI | E; names localized, canonical weekdays stable |
| W07.interval / N, anchor date | Number/date | Persistent every-N-days basis | Positive N within service bounds, valid anchor; no reset to save date | E |
| W07.month / Day of month | Number/select | Monthly recurrence with displayed month-end clamp | Integer 1-31; preview February and short months | E; clamp text not hidden in help |
| W07.starts / Times, Add time, Remove | Repeated time inputs/buttons | Explicit multiple starts | HH:MM, unique, bounded count, no implicit evenly spaced frequency | E; removing last required time invalid |
| W07.window / Preset or explicit start/end | Select/time pair | Eligibility window, especially moisture campaigns | Cross-midnight shown next-day; day/night source presets labeled; equal endpoints not ambiguous | E; incompatible fields explained |
| W07.season / Season dates, scaling | Date/number inputs | Zone enable season and bounded dose percentage | Valid date order; approved seasonal bounds/cap still applied | E; scaling cannot defeat hard cap |
| W07.suspend / Suspend until, wet-skip, weather | Inputs/capability panel | Explicit scoped suspension/optional sensor/weather policy | Show resume time; wet-skip own sensor; weather source/exposure/age/failure policy required | E/A/C; unsupported weather not a fake working switch |
| W07.preview / Preview, Refresh preview | Table/button | Server-derived occurrences, effective scaled volumes, conflicts, inhibits and skipped missed windows | Uses current draft/revision/time; stale preview labeled; candidate horizon UI-D08 | R/A; preview failure never means schedule saved |
| W07.save-cancel / Review/save, Cancel | Buttons | W23 then readback effectiveness; back W06 | Current preview/revision and complete constraints | A/C/N; no catch-up burst after save/resume |

### W08. Soil Calibration And Moisture Campaign

```text
+---------------------------------------------------------------+
| Basil z-17 -> soil sensor VC-A / calibrated relative moisture   |
| Raw 1234 ADC | Relative 34% | sample age 0.8s | valid/warm-up     |
| Calibration rev 3: substrate [...] dry [...] wet [...] direction|
| [Capture dry] [Capture wet] [Review calibration]                 |
| Trigger low [...]% Target [...]% Hysteresis [...]                |
| Subdose [...]ml Soak [...]min Max campaign [...]ml/[...]min      |
| Campaign: soaking / next sample ... / cap remaining ...         |
| Fallback [Disabled v] bounded schedule [...] [Review/save]       |
| [Help] [Back]                                                  |
+---------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W08.sensor / Soil sensor identity and measurement basis | Text/select | Zone's commissioned soil source and substrate | Never neighboring zone or ambient humidity; no volumetric label without valid calibration | R/E; missing own sensor inhibits policy |
| W08.reading / Raw, normalized, age, quality, warm-up | Values | Sensor observations and filtering metadata | Plausible range/freshness/warm-up from service | R; stale/failed blocks moisture release |
| W08.refs / Substrate, dry/wet references, direction | Inputs/select | Draft sensor-specific calibration and revision | Distinct references, sufficient span, plausible ADC/range/direction; service schema | E; no silent copy from replaced sensor |
| W08.capture / Capture dry, Capture wet | Buttons | Snapshot current valid raw reading into draft after operator setup guidance | Explicit reference condition confirmation, not "dry plant now" actuator command | E; stale/unstable reading unavailable |
| W08.cal-save / Review calibration | Button | W23 impact -> versioned commit/requalification | No active campaign calibration mutation without stop/stage | A/C; old effective calibration remains visible |
| W08.thresholds / Low trigger, target, hysteresis | Number inputs | Moisture campaign thresholds | Calibrated range, correct ordering, no oscillating zero-band policy unless supported | E |
| W08.bounds / Subdose, soak, campaign volume/time caps | Number/duration inputs | Bounded releases and infiltration delay | Positive supported quantized dose; caps within zone/shared limits; monotonic soak | E; failure reason inline |
| W08.campaign / Phase, next sample, remaining allowance | Status | Actual operation campaign/soak projection -> W10 | Not a client countdown proving release | R/N; missing phase = unknown |
| W08.fallback / Disabled, bounded scheduled fallback | Select/conditional fields | Explicit sensor-failure alternative, source and cap | Requires separate enable and schedule/cap review; cannot bypass hard limits | E/A/C; enabled fallback persistent badge |
| W08.save-help-back / Review/save, Help, Back | Buttons | W23 commit/explanation, W06 return | Revision and complete calibration/policy | A/C/N; unsupported editor read-only |

### W09. Manual Control

```text
+---------------------------------------------------------------+
| Control tree: PC -> four lines -> direct flowers or VCs         |
| Flower-fed line / VC: mode, count, effective ON/OFF [IRG]        |
| Review: stable target z-17 / PC-01:2 / VC-A / binding revision    |
| Manual policy: configured dose 200 ml | maximum runtime 60 s    |
| Remaining tank/budget ... | current admission gates ...         |
| Requests one dose; may start or queue, not change auto policy   |
| [Cancel] [Start configured dose] -> accepted / queue / result   |
| Global STOP remains in the shared bottom bar                   |
+---------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W09.authority / Authority and automatic mode | Read-only context | Owning controller/mode, with advanced changes hosted in Configuration | Role capability, no safety bypass | R; no mode/actuator editor on Control |
| W09.target / Flower-bearing target | Tree IRG | Only flower-fed line or VC owning flowers; stable zone/device/binding revision | No IRG on root, VC-fed parent, empty/count row; grouped mapping not independent starts | R/N; inherited OFF and pending work explained |
| W09.amount / Manual dose, maximum runtime | Read-only outputs | Configured manual policy, independently of automatic mode; service computed basis/total | Positive bounded amount/runtime, checked arithmetic, qualified policy revision | R; missing/unsupported policy blocks Start; no input/default invented |
| W09.gates / Tank/budget/readiness | Summary | Current ledger and scoped admission reasons | Fresh target/policy/authority; effective enablement and safety caps | R; failed/unknown blocks Start, review explains reason |
| W09.start / Start configured dose | Reviewed action | W23 fixed-dose review, one request identity -> W10 | No policy mutation or implicit moisture campaign; double-click safe | A/C; accepted/queued != running, uncertain reconciles same intent |
| W09.service / Service diagnostics | Relocated contract | Advanced evidence in Debug07, not extra Control-tree controls | Read-only evidence distinct from actuation permission | N/R |
| W09.pump / Pump preference | Relocated Configuration schema | Supported configuration preference with requested/observed states separate | Bounded actual capability and hard limits | E/A/C only where supported, never direct raw pump run |
| W09.test / Bounded actuator test | Relocated Status03 workflow | W19 reviewed check targets and maximum effects | Explicit consent, arbiter and bounds | A/C; no test control on Control tree |
| W09.stop / Web stop contract | Shared STOP only | W00.abort ABORT_ALL -> W11 | No exact-operation Stop button in web views | S; backend/local exact-ID semantics unchanged |

### W10. Operation Detail And Queue

```text
+----------------------------------------------------------------+
| Operation #812 / manual / z-17 / binding rev12 / request key ...  |
| Accepted 11:30:01 | Queued 11:30:01 | Running observed 11:30:02   |
| Phase: Delivering | Max remaining runtime ...                   |
| Requested 200ml | Common meter 120ml | Destination estimate ...  |
| Uncertain volume ... | Subdose 1/3 | Soak ... | reservations ...  |
| Pump requested ON / reported ON / flow evidence ...             |
| Valve requested OPEN / closure not verified                     |
| [View associated fault] | global STOP remains in shared shell   |
| Queue: #813 target... / reason / expiry [Open] [Cancel #813]      |
| Timeline / terminal result / isolation evidence                  |
+----------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W10.identity / Operation, trigger, target, revisions, request key | Text | Durable authoritative operation record | Never infer operation ID from current card index | R; historic binding retained after replacement |
| W10.lifecycle / Acceptance, phase, timestamps, remaining limit | Timeline/status | Service phase and monotonic bounded remaining time | Observed timestamp distinct from receipt/acceptance | R; stale phase marked; no fake smooth progress proving flow |
| W10.volume / Requested, meter, estimate, uncertainty | Values | Ledger/operation evidence, basis and units | Common meter not exact per-plant volume; missing values unknown | R; retained reservation uncertainty explicit |
| W10.evidence / Pump, valve, electrical/hydraulic state | Matrix | Intent/ACK/reported state/sensor quality/isolation | No mechanical verification without capability/evidence | R; mismatch/unknown links W13 |
| W10.stop-abort / Shared STOP | Shell safety action | ABORT_ALL -> W11, no exact-operation web Stop or duplicate Abort | Cancels owned campaigns/subdoses/queue, automatic suspension latch | S; pending then observed terminal/isolation, never ACK as physical proof |
| W10.queue / Queue rows, Open, Cancel #ID | List/links/buttons | Pure live FIFO, separate active row/capacity, original deadline/window and observation provenance; no countdown | Explicit queued-only review binds unchecked acknowledgement to exact fresh row/authority/run/boot | R/N/S; stale/hidden/changed row invalidates review; active race refused without STOP fallback; ambiguous commit blocks queued mutations, reads only |
| W10.fault / Associated fault | Link | W13 exact scope/evidence | Valid reference | N; unavailable record says retention expired |
| W10.result / Terminal and isolation result | Text/link | End outcome, residual-flow confidence -> W16 evidence | Distinguish stopped command versus verified path safe | R; unknown isolation remains prominent |

### W11. Abort And Re-enable

Abort status opens immediately after shared STOP; deliberate re-enable is
hosted in Configuration Common Configuration. Closing this status, setting ON,
acknowledging a fault, reconnecting or successful firmware update never re-arms.

```text
+-------------------------------------------------------------+
| ABORT_ALL requested at ... / accepted ... / observed ...      |
| Automatic watering SUSPENDED - explicit re-enable required    |
| Active #812: stopping | Queue cleared: verified / unknown     |
| Isolation: unverified | Follow manual isolation guidance      |
| Shared STOP retries same abort intent; [Operation detail]     |
| [Fault evidence]                                             |
| Re-enable readiness checklist: time/tank/path/config/faults    |
| [Review and re-enable automatic watering] [Keep suspended]     |
+-------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W11.abort-state / Requested, accepted, observed, queue, isolation | Status | Global stop and suspension projection | Each item needs own evidence; transport loss does not clear latch | R; unsafe/uncertain never "all safe" |
| W11.guide / Manual isolation guidance | Text | Fault/path-specific operator instructions | Never claim power removal prevents siphon; no invented hardware | R; lack of browser connectivity points to local controls |
| W11.retry / Retry same global intent | Shared STOP | Reuses global stop scope/identity, no second web stop button | Independent of clock/draft/readiness | S; failed delivery remains explicit |
| W11.details / Operation detail, Fault evidence | Links | W10/W13 | Preserve stop context | N |
| W11.gates / Re-enable checklist | Status list | Authoritative prerequisites and prior affected zones | Acknowledgement alone is insufficient | R; missing gate blocks re-enable |
| W11.enable / Review and re-enable automatic watering | Action | W23 scope/next-occurrence review, explicit re-arm | Current verified gates/config, no replay of aborted work | A/C; unsupported recovery endpoint cannot be simulated |
| W11.keep / Keep suspended | Button | Close to Dashboard, preserves suspension | No hidden enable on dismiss/back | N |

### W12. Fault Inbox

```text
+---------------------------------------------------------------+
| Debug > Faults | Active [x] Unacknowledged [x] All [ ]           |
| Scope [All v] Severity [All v]                                 |
| Critical | Shared line2 | residual flow | active / unack [Open] |
| Warning  | VC-A sensor  | stale reading | active / ack   [Open] |
| Cleared  | WiFi        | link restored| cleared / ack   [Open] |
| Inhibited zones z-17,z-18 | last snapshot ... [Refresh]          |
+---------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W12.filters / Active, unacknowledged, all, scope, severity | Filters | Fault registry query; URL preserves filter | Known enum/scope; cleared != acknowledged | E; filter cannot suppress global critical banner |
| W12.rows / Fault rows, Open | Table/links | Severity, code, symptom, scope, first/last, active/ack/cleared states -> W13 | Sort critical first then recency with stable identity | R/N; no fault count from failed read |
| W12.impact / Inhibited zones and snapshot age | Text/links | Derived readiness scope and fault dependency | Shared trunk effects visible, not only named failing VC | R/N; uncertain scope conservative |
| W12.refresh / Refresh | Button | Fresh fault snapshot | Bounded query; does not acknowledge | A; failed read retains stale warning |

### W13. Fault Evidence And Recovery

```text
+---------------------------------------------------------------+
| Fault f-91: Residual flow observed / CRITICAL / line2           |
| First ... Last ... Active YES | Acknowledged NO | Latched YES  |
| Evidence: flow... age... pump report... closure unverified     |
| Affected: PC-01:2, z-17, z-18 | Operation #812                 |
| Required action: inspect/isolate path; requalification needed  |
| [Acknowledge / silence] [Run authorized recheck]                |
| Condition cleared? NO | [Review re-arm] disabled: ...          |
| [History] [Back to faults]                                    |
+---------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W13.header / Code, symptom, severity, timing, latch | Text | Typed registry/evidence | Symptom not unsupported definitive component diagnosis | R |
| W13.evidence / Source readings, state, quality | Evidence table | Sensor/link/electrical/hydraulic observations | Each timestamp/unit/quality; command echo distinguished | R; unknown not zero/healthy |
| W13.scope / Affected paths, operation link | Links | Derived inhibition -> W03/W10 | Stable binding and operation identity | R/N |
| W13.action / Required operator action | Text | Approved fault matrix instructions | No hazardous automatic retry recommendation without limits | R |
| W13.ack / Acknowledge / silence | Action | Records awareness, silences eligible buzzer pattern | Current fault identity; no clearance/arm implication | A; remains active/latched when condition persists |
| W13.check / Run authorized recheck | Action/link | W19 scoped qualified check | Consent if physical outputs/water; no unlimited retry | A/C; unsupported shown |
| W13.rearm / Condition clearance, Review re-arm | Status/action | Explicit clearance then gated re-arm W23/W11 | Clear evidence and current prerequisites; acknowledge insufficient | R/A/C; rejected reason preserved |
| W13.history-back / History, Back to faults | Links | W16 fault filter / W12 | Preserve inbox filters | N |

### W14. Tank And Maintenance Setup

Hosted by Configuration04 Common Configuration/maintenance. Water flushing is
a distinct supported procedure from priming and from air blow-out; labels do
not invent equivalent endpoints. Review exact paths, maximum water/runtime,
physical preparation and accounting before any hydraulic effect. Unsupported
flushing stays unavailable with a reason. Air runtime is never irrigation water.

```text
+---------------------------------------------------------------+
| Maintenance | Tank capacity 5 L | usable reserve ...           |
| Measured/entered inventory ... | available to reserve ...      |
| Reserved ... | uncertainty ... | last reconcile ...            |
| [Prime lines] [Air blow-out] [Record tank refill] [Power off]    |
| Selected operation: [target paths] [water ml / max air seconds] |
| Setup checklist: inlet/filter/hoses/drain/air source confirmed  |
| Refilling: [Added volume / Measured current inventory] [value] |
| [Review operation] [Cancel]                                   |
+---------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W14.tank / Capacity, reserve, inventory, available, reserved, uncertainty | Values | One authoritative tank ledger and measurement basis | Exact volume units; estimated vs measured; not lifetime consumption | R; unknown inventory not full on reboot |
| W14.reconcile / Last reconcile and source | Text/link | Confirmed refill/reconcile record | Date validity, entered versus sensor-measured labeled | R/N |
| W14.choose / Prime lines, Water flushing, Air blow-out, Record tank refill | Action selectors | Choose distinct exclusive supported workflow; no name-to-endpoint guess | Capability/actual plumbing, bounds and stop contract; no pump command yet | E; unsupported/busy reason/current owner visible |
| W14.target-limits / Paths, water volume, air runtime | Selects/numbers | Explicit scope and bounds of chosen operation | Compatible units; water budget for prime; air not water dose | E; service enforces maximums |
| W14.setup / Inlet, filter, hose/drain/air checklist | Checkboxes | Operator physical preparation acknowledgement | Required applicable checklist items, not preselected | E; not evidence that hardware sensed preparation |
| W14.refill / Added amount versus measured inventory, value | Radio/number | Explicit reconciliation basis | Positive added amount or valid measured current inventory; capacity/uncertainty checked | E; never reset lifetime use |
| W14.power / Power off | Link | W15 safe shutdown checklist | Does not directly cut power | N |
| W14.review-cancel / Review operation, Cancel | Buttons | W23 effects -> W15 observed progress | Exclusive service admission; 409/busy explains owner | A/C/N; ambiguous acceptance reconciled by ID |

### W15. Maintenance Progress And Power-off

```text
+---------------------------------------------------------------+
| Operation m-8: Prime lines / Blow-out / Refill / Safe power-off |
| Phase: stopping -> isolate -> verify -> persist -> ready        |
| Water used ... ml | Air runtime ... s | limit ...               |
| Pump off evidence ... | residual flow ... | state commit ...    |
| Ready for power-off: NOT VERIFIED / reason ...                 |
| External PC supply remains operator responsibility             |
| [Retry status] [Fault detail] | shared global STOP available    |
| If verified: "Safe to remove applicable power" [Return]         |
+---------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W15.operation / ID, type, phase | Status/timeline | Exclusive maintenance/shutdown owner | Observed phase, not UI timeout as completion | R |
| W15.amount / Water, air runtime, bounds | Values | Maintenance ledger separate water/air accounting | Correct quantity/unit and remaining bound | R; no air volume counted as irrigation water |
| W15.evidence / Pump, flow/isolation, commit | Matrix | Actual stop/isolation and durable flush evidence | Independent states; no storage wait before emergency stop | R; failed commit != safe power-off |
| W15.ready / Ready for power-off and supply scope | Prominent text | Acknowledged handshake and manual actions | External PC source cannot be switched by WC assertion | R; disconnect alone never proves readiness |
| W15.stop-abort / Shared STOP | Shell safety action | Global ABORT_ALL covers owned maintenance/delivery effects according to service safety contract | No separate maintenance Stop button; retain observed isolation/persistence distinction | S; cancellation remains stopping until verified |
| W15.retry-fault / Retry status, Fault detail | Button/link | Read/reconcile existing ID; W13 | Does not restart maintenance or cut power | A/N; unsupported status no invented ready |
| W15.return / Return | Link | Dashboard with retained operation banner if nonterminal | No effect on ongoing bounded job | N |

### W16. History, Usage And Export

This retained-record contract spans two approved screens: **Logs 05** owns
events, retained irrigation-operation records/details and qualified usage;
**History 06 > Operations** owns operation filters and CSV/JSON export.
History's Telemetry view remains separate. Switching between Logs records and
History Operations preserves canonical filter/query scope and return context,
not an unbounded client copy. No export button is added to the Logs event list.

```text
+----------------------------------------------------------------+
| Logs05: [Events] [Retained irrigation records / usage]           |
| Coverage/source/gaps | time/op/old target/requested/meter/outcome |
| [Open record] [Load older] [Filters / export -> History]          |
| Known usage subtotal ... | unknown/excluded contributions ...    |
| History06 > Operations: range/zone/trigger/outcome [Apply]        |
| Matched count/coverage [View records in Logs] [CSV] [JSON]        |
+----------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W16.filters / Operation range, zone, trigger, outcome, Apply | History06 Operations filters | Canonical retained-record query shared with Logs, URL/return context retained | Ordered half-open UTC bounds, explicit display offset, supported filters, unknown-time inclusion explicit | E/A; failed query preserves previous evidence labeled prior scope |
| W16.coverage / Coverage, gaps, retention, timezone | Text | Actual storage range/truncation/snapshot/eviction | No promised 100 days without proven storage; clocks invalid labeled | R; degraded SD/hot ring explicit |
| W16.rows / Records, Open record | Table/links | Typed operation/event/check records -> W10/W13/W19 detail | Requested/metered/estimated/uncertain volumes and historic bindings retained | R/N; scalar legacy record not fabricated into full operation |
| W16.more / Load older | Logs button | Cursor continuation under UI-T-001; bounded loaded-row retention | Query exhaustion != complete lifetime history; source/ring order and clock-invalid tie-breaks explicit | A; no duplicate/drop; eviction offers restart, failed retry safe |
| W16.summary / Usage summary | Logs values | Canonical retained operation contribution ledger, distinct known run/test IDs | Never count lifecycle events as separate runs or sum repeated cumulative values; unknown amounts excluded with visible incompleteness | R; scope/coverage/excluded maintenance explicit, no lifetime claim |
| W16.export / Operation CSV, JSON | History06 Operations download | Freeze applied filter, authority/generation/high-water when format selected; validate all pages before offering file | Exact decimal-string wide IDs/amounts, canonical schema/units, formula-safe CSV, safe names | A; conflict/failed/partial assembly discarded, no file; legitimate retained gaps disclosed |
| W16.chart / Telemetry chart | Link | W18 with current scope/range | Units/sensor compatibility | N |

### W17. Diagnostics And Device Detail

Status03 owns the normal component inventory and its peripheral health list;
Debug07 owns advanced evidence, fault/retained-ID inspection and resettable
diagnostic statistics. Components use OK/WRN/FAIL/UNK with fresh declared-child
aggregation FAIL > WRN > UNK > OK. Freshness/unsupported capability are separate
dimensions: disconnect never diagnoses a device failure and last-known values
are explicitly stale, not current aggregate evidence. No resource percentage
is invented without source, unit, denominator/model and service/reset epoch.

```text
+----------------------------------------------------------------+
| Debug > Advanced evidence [Inventory] [Device PC-01] [Refresh]     |
| Role / serial / hardware / firmware / reset reason / restart count|
| Link: RECONCILING | last valid response ... | address ...         |
| Frames ... CRC ... retries ... timeout ... lease/ACK ...         |
| Sensor | value | unit | quality | age | source | [History]        |
| WC: CCU/PSU/peripherals | PC/VC: supported faults/resources        |
| Rails: commanded / measured V,A / unavailable                     |
| Counters: lifetime cycles/open duration | diag since reset        |
| [Advanced settings] [Reset diagnostic statistics...] [Faults]     |
+----------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W17.select / Inventory, device | Select/tree | Role-aware WC/CCU/PSU/PC/VC inventory | Stable identity; counts not configured max | E/R; offline device still inspectable as stale |
| W17.identity / Hardware, firmware, reset, uptime/restart | Values | Actual device diagnostic report | Version not activation request; reboot identity retained | R; unsupported fields explicit |
| W17.link / Link, address, timing, exchange statistics | Table | UNKNOWN/ONLINE/SUSPECT/LOST/RECONCILING and CRC/retries/timeouts/ACK/lease evidence | Freshness per device; no ONLINE from transport alone | R; online != hydraulic ready |
| W17.sensor / Sensor table, History | Table/links | Supported sensor values/units/quality/age -> W18 | VC pressure unsupported under fixed capability; source IDs explicit | R/N; no simulator-only slider |
| W17.health / Peripherals, power rails, faults | Evidence table | CCU/PSU link, flash, SD, display, buzzer, keyboard, PC/VC capabilities | Rail command != measured voltage; externally powered source explicit | R; unavailable hardware not invented fault-free |
| W17.counters / Lifetime and resettable statistics | Values | Service/pump/valve resource counters and diagnostic interval | Units and reset epoch; protected lifetime counters immutable here | R |
| W17.reset / Reset diagnostic statistics | Action | W23 scoped reset with audit | Only declared resettable diagnostics, not lifetime safety/service counters | A/C; no blanket stats/all bypass |
| W17.settings-faults / Advanced settings, Faults | Links | W21/W12 for selected scope | Context retained | N |
| W17.refresh / Refresh | Button | Bounded current diagnostic snapshot | No active bus load test without W19 consent | A; stale on failure |

### W18. Telemetry History

History06 offers separate Telemetry and Operations contexts. Within Telemetry,
the view panel retains Now/History, start/stop display acquisition, range scale,
series selection and visible-scope download. These affect observation only,
never irrigation. Graph/Table selects graph versus current-values table; a
separate equivalent **Chart Data** representation preserves historical buckets
and gaps. Current Values is not a substitute for historical chart accessibility.

```text
+---------------------------------------------------------------+
| History [Telemetry] [Operations]                               |
| Telemetry [Now / History] [Start/stop display] [Graph / Table]   |
| Scale ... | selected series ... [Add / remove] [Download]       |
| Unit relative % | calibration rev... | bucket width...         |
|  value                                                       |
|    |  ..__     GAP      __..   (invalid samples not connected)  |
|    +------------------------ time                             |
| [Zoom range] [Reset range] [Chart Data]                         |
| Time/bucket | min | mean | max | valid count | quality/gaps     |
+---------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W18.query / View, range/scale, series, acquisition | View controls | Now vs retained History, Start/stop display, multiple stable device/parameter series; retained catalog includes offline/retired devices | Exact quantity dimension and canonical unit; conversion declared, percentages/counts not automatically compatible | E/A; no actuation, unsupported series explained |
| W18.meta / Unit, calibration, bucket, quality | Text | Retention/query metadata | Revision changes marked rather than smoothed into one calibrated curve | R |
| W18.graph / History graph | Accessible chart | Bucketed min/mean/max and sample counts; visible gaps | No interpolation over invalid/missing readings; scales labeled, no color-only legends | R; empty/no data vs query failure distinct |
| W18.range / Zoom range, Reset range | Buttons/keyboard controls | Requery visible range; pointer not required | Bounded points/requests; keep query scope | E/A; range unavailable explained |
| W18.table / Current Values and Chart Data | Distinct table presentations | Current Values shows one latest observation per series; Chart Data mirrors visible historical/recent buckets including min/mean/max/count/quality/gaps | Same historical query/precision for Chart Data, calibration boundaries retained | N/R; keyboard access, current snapshots never presented as historical equivalent |
| W18.export / Telemetry download | CSV/JSON menu | Format selection freezes visible historical range, Now recent window or current snapshot, series/query revision and known data | Declare buckets vs raw, schema/unit/calibration/source/time/coverage; bounded, formula-safe CSV | A; failed/incomplete transfer not complete file; distinct from atomic W16 operation export |

Rolling ranges use declared durations (for example Day = trailing 24 hours),
one end anchor across selected series and half-open UTC bounds, with controller
offset for display. Calendar Month/Year policy must be explicit, not silently
treated as fixed duration. Requested extent and actual retained coverage are
distinct; gaps/eviction never move the requested start without disclosure.

### W19. System Checks

Hosted by Status03 > Detailed system checks, including return context from
Configuration setup/Scan or Debug. A check preset is selection, not execution.

```text
+---------------------------------------------------------------+
| Status > Detailed checks | [Minimal] [Medium] [Maximum] [Custom] |
| Selected checks: WC electronics [x], sensors [x], bus [x],      |
| hydraulics [ ] | target paths [...] | maximum water ...        |
| [ ] I prepared the physical system for hydraulic effects       |
| [Review and run] | global STOP remains in shared shell         |
| Run c-9: Electronics/power PASS | sensors UNSUPPORTED           |
| Communication RUNNING | hydraulics NOT RUN                    |
| Evidence / timing / affected paths [Open detail] [History]     |
+---------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W19.preset / Minimal, medium, maximum, custom | Select/radio | Scope maps to service check IDs and physical effects | Presets not automatic starts; unsupported checks labeled | E; maximum does not imply all PASS |
| W19.list / Check selection, path and water bound | Checkboxes/select/number | Exact checklist/targets and water/runtime limits | Current capability/inventory, cap/arbiter constraints; bus load has timing warning | E; no hidden hydraulic side effects |
| W19.consent / Hydraulic preparation acknowledgement | Checkbox | Explicit authorization for output/water use | Unchecked each new hazardous request; not required for pure reads | E; boot never starts hydraulics |
| W19.run / Review and run | Action | W23 -> bounded exclusive check-run ID | Current gates, consent, safe setup | A/C; busy identifies existing owner |
| W19.cancel / Stop running checks | Shared STOP contract | Global ABORT_ALL handles owned physical check effects; no exact-run web stop button | Service must provide bounded stop/isolation evidence, not browser cancellation | S; stopping/uncertain until observed; unsupported safety contract blocks hydraulic start |
| W19.results / Stage result matrix, Open detail | Table/disclosure | PASS/FAIL/UNSUPPORTED/SKIPPED/INCOMPLETE, running/not-run distinct; reason/evidence | Persisted incomplete across reboot; skipped not PASS | R/N; link loss does not complete test |
| W19.history / Check records | Link | W16 records in Logs05, filter/export controls in History06 | Run/scope context preserved | N |

### W20. Firmware Update

Hosted by Debug07 > Firmware updates, with separate WC-CCU and WC-PSU actual
targets. Not a Configuration item or an additional bottom destination.

```text
+----------------------------------------------------------------+
| Updates | Target role [WC-CCU/WC-PSU/PC/VC] Device [serial]      |
| Current running version ... | hardware/protocol ...              |
| [Choose firmware file] Manifest role/hardware/version/size/hash   |
| Power/recovery support ... | safety/exclusivity readiness ...     |
| [Review upload] Bytes ACKed 2048/4096 | integrity not yet verified|
| [Activate verified image] [Cancel staging if supported]          |
| Phase: staged / activating / reconnecting / version observed     |
| Session ID ... [Reconcile] Recovery instructions ...             |
+----------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W20.target / Role, actual device | Selects | WC-CCU, WC-PSU, PC or VC concrete target, hardware and current firmware | WC role is not both WC images; unsupported PSU transport/recovery explicit; role alone not enough for multiple PCs/VCs | E; lock to update session once staging begins |
| W20.image / Choose file, manifest summary | File input/text | Actual bytes/manifest, declared compatibility/integrity/authenticity support | Nonempty, exact bounded size, hardware/role/protocol/version policy; file extension not proof | E/R; mismatch explains rejection |
| W20.gates / Power, exclusivity, recovery | Checklist/status | Service readiness, safe outputs and sufficient power; recovery capabilities | No "rollback available" unless actually supported | R; missing mandatory recovery/gate blocks upload/activation |
| W20.upload / Review upload | Action | W23 expected interruption/target -> staging session | Negotiated bounded chunks; ACK bytes, no fixed oversized chunk assumption | A/C; second session rejected/reconciled, not overwrite silently |
| W20.progress / Bytes ACKed, integrity | Progress/text | Server acknowledged offset/size and verified image result | 100% uploaded != integrity verified; CRC != signature/authenticity | R; failed chunk preserves session/outcome unknown |
| W20.activate / Activate verified image | Action | W23 separate activation review | Complete verified compatible staged image, safe power/exclusive owner | A/C; accepted != new firmware running |
| W20.cancel / Cancel staging if supported | Action | Actual service cancel/abandon contract | Not promised during flash commit; warn exact cancellable phases | A/C; browser file clear is never labeled server cancel |
| W20.result / Phase, observed version, session, recovery | Status/text | Activation ACK, reboot/lost link, reconnect and actual role/hardware/version report | Old version/deadline mismatch => incomplete/recovery, not success | R; no auto reactivation or fictional rollback |
| W20.reconcile / Reconcile | Button | Status query by existing session/target | No upload/start replay | A; unsupported status shows limitation/manual recovery |

### W21. Diagnostic Settings

```text
+----------------------------------------------------------------+
| Configuration > Advanced | target [CCU/PSU/PC/VC serial v]        |
| Diagnostic edit mode [off] (does not bypass safety)               |
| Sensor/settings group [v] | revision ... effective ...            |
| Field | value [input] | unit | allowed range | immutable ceiling  |
| Gain/offset, plausible limits, warning/alarm, poll/timeouts        |
| Protected cycles/open-time [read-only] | writes fenced: NO        |
| [Validate] [Review/save] [Reload effective] [Cancel]               |
+----------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W21.target / Target, settings group | Selects | Actual CCU/PSU/PC/VC settings/capability schema | No pressure settings for nonexistent VC pressure sensor | E/R; unsupported fields read-only or explained |
| W21.mode / Diagnostic edit mode | Toggle/review | Explicit advanced edit intent with audit, not security credential | Does not unlock electrical/time/volume hard limits | A/C; passwordless not unauthorized hard-limit bypass |
| W21.fields / Setting values, units, limits | Dynamic typed inputs | Service-declared calibration, tolerances, alarms, plausibility and timing schema | Finite bounded values, gain/direction schema, low<high, warn/alarm ordering, poll/timeout/lease schedulability; cross-field whole candidate | E; active dependencies locked/staged explicitly |
| W21.protected / Lifetime counters and hard ceilings | Read-only values | Resource/safety record | Never ordinary editable counter reset | R; source absent unknown |
| W21.revision / Revision, durable/effective, write-fenced | Status | Configuration owner readback | Fenced/ambiguous persistence prevents more writes | R; save success not equivalent to effective |
| W21.validate / Validate | Action | Non-actuating full candidate check | No partial publication | A; field and cross-field errors linked |
| W21.save / Review/save | Action | W23 before versioned atomic commit | Fresh expected revision; conflicts preserve draft | A/C; failed write may be ambiguous, reconcile before retry |
| W21.reload-cancel / Reload effective, Cancel | Buttons | Explicit discard/reload with W23 when dirty | Do not silently overwrite edits on live refresh | N; preserve prior effective view on fetch failure |

### W22. Backup, Import And Reset

```text
+----------------------------------------------------------------+
| Configuration > Backup and reset                                |
| Schema/version/identity/revision ... WiFi secrets excluded        |
| [Export configuration backup]  Logs are separate [History]        |
| [Choose backup] Validation ... [Preview differences]               |
| Import scope: mappings/policies/calibration/limits                |
| Changed devices/calibration need validation; remains DISARMED      |
| [Review import]                                                  |
| Reset [Network only v / Irrigation configuration] [Review reset]  |
| Protected lifetime/service counters and historical records kept   |
+----------------------------------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W22.meta / Schema, revision, secret/counter exclusions | Text | Backup service capabilities and included categories | Explicit excluded WiFi secrets/logs/protected identity | R; unavailable backup not simulated by downloading page state |
| W22.export / Export configuration backup | Action | Validated config snapshot download | Schema/unit/version manifest; safe bounded serialization, no secrets | A; partial file clearly incomplete |
| W22.history / History | Link | W16 separate logs/export | No implied backup of retained history | N |
| W22.file / Choose backup | File input | Untrusted local file staged for validation | Size/schema/units/ranges, integrity, duplicate IDs, target compatibility and mapping collisions | E; invalid import cannot affect live config |
| W22.preview / Preview differences | Action/diff | Server-side complete validation and import consequences | Target hardware binding checked, missing devices explicit, revisions retained | A/R; no implicit physical device creation |
| W22.import / Review import | Action | W23 diff -> atomic application while disarmed, readback/requalification | No active impacted work; confirmed current revision; no immediate auto-arm | A/C; failure preserves prior effective or marks uncertain commit |
| W22.reset-scope / Network only, Irrigation configuration | Select | Separate reset categories and exact retained/removed content | No default all-data wipe; credentials distinction explicit | E; history/counters not silently deleted |
| W22.reset / Review reset | Action | W23 explicit scope + second deliberate confirmation; reconnect guidance | Disarm/stop appropriate scope, immutable protected counters | A/C; network-only reset must not imply irrigation reset |

### W23. Shared Secondary Windows

The following are variants of one explicit secondary-window family; each has its
own schematic and table rows. Desktop uses a modal with bounded scroll; mobile
uses a full-height dialog/sheet with identical content. Global safety actions remain
available. No overlay traps the user away from STOP.

```text
REVIEW / DANGER                     CONFLICT / UNCERTAIN
+-------------------------------+  +--------------------------------+
| Review: Start/Apply/... [Close]|  | Not applied / outcome unknown  |
| Target + old -> new + revision |  | Reason / request ID / revision |
| Water/outputs/network effect  |  | Your draft | current effective |
| Prerequisites / consequences  |  | [Read current status]          |
| [Cancel] [Explicit action]    |  | [Compare/reapply] [Keep draft] |
+-------------------------------+  +--------------------------------+

HELP / CONNECTION                  DISCARD DRAFT
+-------------------------------+  +--------------------------------+
| Context help [Close]          |  | Leave with unsaved edits?      |
| Meaning / units / examples    |  | Draft not applied to controller|
| Link age / source / retry ... |  | [Keep editing] [Discard draft] |
| [Related documentation]       |  |                                |
+-------------------------------+  +--------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| W23.title-close / Title, Close, Cancel | Dialog heading/buttons | Names exact action/target; closes without mutation | Cancel/default focus; Escape restores invoker; dirty state retained unless explicit discard | N; no click-through/background activation |
| W23.summary / Diff, scope, limits, prerequisites, consequence | Read-only review | Server validation plus draft request | No stale/preselected review after target/revision changes | R; changed precondition blocks confirm |
| W23.confirm / Explicit action label | Button | "Start 200 ml on Basil", "Import and keep disarmed", etc.; not generic OK | A/C with same reviewed identity/revision; double-click safe | Pending disables duplicate; rejected/uncertain maps to conflict variant |
| W23.reason / Error or uncertainty, IDs, draft/current diff | Alert/table | Typed server/transport error and reconciliation context | Distinguish 400 invalid, 403 origin policy, 404 gone, 409 busy/conflict, capacity/unsupported, timeout/offline and persistence uncertainty | R; not all errors "unreachable" |
| W23.status / Read current status | Action | Read/reconcile current operation/session/config revision | No mutation replay or retry-new-start | A; unresolved outcome stays uncertain |
| W23.reapply / Compare/reapply | Button | Revalidate preserved draft against fresh revision, then new review | Only when outcome known and operation semantics permit; never blind force overwrite | E/A/C; conflict repeat preserves data |
| W23.keep / Keep draft, Keep editing | Button | Close while preserving local unsaved state | Draft not shown as durable/effective | N; reload-loss warning where applicable |
| W23.help / Meaning, examples, connection/source details | Text | Context glossary; source age and limitation | Example values explicitly illustrative; no external dependency for safety guidance | R |
| W23.docs / Related documentation | Link | Local approved help/reference | Allowlisted safe local destinations | N; missing help preserves core guidance |
| W23.discard / Discard draft | Button | Explicitly discard local form edits, follow original navigation | No service reset/delete | N; cancel remains editing |

## 4. Navigation, Layout And Accessibility

Top-level destinations are the six approved bottom links, with Home01 reached
through the brand. Setup is under Configuration Common Configuration; an
uncommissioned notice links there without replacing Home. Status owns detailed
checks; Debug owns faults/advanced diagnostics and firmware; Logs owns retained
operations/usage; History owns operation filters/export as well as telemetry.
Configuration owns topology, enablement, policy/schedule/moisture, maintenance,
advanced settings, backup and explicit re-arm. There is no hidden global schedule
that overrides a zone policy. Deep links, Back/Forward, target and return context
work across these secondary workflows. Historical W IDs are not navigation tabs.

Wide layouts use the source's bordered industrial status cards, sans-serif text,
clear units and restrained green/yellow/red/non-green-unknown status accents.
Home uses status/weather/events panels; topology uses tree/detail columns;
history/diagnostics uses tables. Tablet wraps cards without hiding labels. Mobile
uses compact readable panels, persistent bottom navigation, full-height detail/review views and labeled
stacked table rows or a clearly scrollable data region. Device path and critical
numbers are not ellipsized without a full accessible label. No mandatory horizontal
page scroll at 320 CSS px; wide data tables get their own named scroll region and
equivalent compact detail rows. Orientation and zoom changes preserve state.

Planned web acceptance target is WCAG 2.2 AA, verified rather than claimed complete:

- All actions reachable by keyboard, logical DOM/focus order, visible focus and skip
  link to main content. Tree: arrows navigate, Enter selects, no key trap.
- Text contrast at least 4.5:1 (large text 3:1), non-text control/focus contrast 3:1;
  names/symbols accompany color. "OK/Warn/Error/Unknown/Stale" have distinct text.
- Touch targets meet WCAG minimum 24x24 CSS px or applicable spacing; proposed
  primary/safety target size 44x44 CSS px. Safety actions remain reachable with zoom
  and an onscreen keyboard, without covering form errors or target identity.
- Semantic headings/landmarks, programmatic labels/descriptions/units, error links,
  correctly named dialogs, table headers and progress values. Notifications announce
  critical transitions without reading each telemetry tick or stealing focus.
- Focus enters review at the safe Cancel action, stays within modal controls plus
  available safety controls, and returns to invoker. Screen change focuses its title.
  Live updates never rebuild an actively edited input or reorder the focused row.
- No drag-only/hover-only help, no required animation; reduced-motion supported.
  Charts have equivalent tables. Icons never carry the only meaning.
- Language changes retain form values, stable IDs, number precision and time meaning;
  parse/display locale separately from canonical wire units. Both translations cover
  safety messages; fallback English is visible, never blank. Four-digit years avoid
  date ambiguity; controller offset and clock quality remain visible.

## 5. Dangerous Actions And Failure Policy

| Action | Before dispatch | After dispatch / failure |
| --- | --- | --- |
| Manual IRG or actuator/hydraulic check | Stable target/binding, configured manual dose/runtime or explicit check bounds, gates and effects review W23 | Accepted/queued != running; request ID retained; no implicit moisture campaign or START replay. |
| Shared Web UI STOP | No confirmation, form or storage prerequisite; dispatch ABORT_ALL | Global owned work/queue stopped or stopping with automatic suspension; show observed results/isolation. No operation-specific Web UI Stop. |
| Queued-only cancel | Separate exact fresh-row review and unchecked acknowledgement; never blocks shared STOP | Not an active-operation stop; active race refuses without converting to scoped STOP. Ambiguous outcome reconciles by reads, no POST replay. |
| ABORT_ALL | Immediate, no blocking modal | Show W11 suspension latch and observation. Re-enable separate reviewed action. No safety-rated hardware E-stop claim. |
| Topology retype/replace/reassign/remove | Explicit impact diff, stop/disarm impacted path, revision validation | Keep history/old admitted identity; requalification/re-arm required. Unknown commit is reconciled before retry. |
| Mode/power/advanced setting change | Explicit authority/supply/affected scopes; hard limits immutable | No casual raw rail switch while running. Unsupported safe-power contract means read-only, not direct raw write. |
| Prime/blow-out/refill/shutdown | Physical setup acknowledgement, units, caps, external supply notice | Exclusive bounded operation, stop accessible, actual safe-off handshake required. |
| Firmware activation | Separate review from upload, target/version/power/recovery | Activation acceptance != observed running version; loss of contact is expected but never proof of success. |
| Backup import/reset | Validated diff, exact categories, exclusions and disarmed result | Atomic readback/requalification; protected counters/history not erased. No auto-arm imported mapping. |
| Diagnostic counter reset | Exact resettable scope with audit | Never zero lifetime safety/service counters by generic reset. |

Browser disconnection does not stop autonomous controller algorithms or grant a new
start. The UI declares stale/unknown, disables ordinary writes needing fresh state
and retains last evidence with age. It may attempt safety dispatch but must report
when transport cannot deliver. It advises the existing local controls and approved
manual isolation instructions, not "close the browser to stop watering". On
reconnect, establish actual WC identity/boot, obtain complete current snapshot,
reconcile pending IDs and revisions, then restore supported ordinary controls.

Fault messages are durable, deduplicated/rate-limited with occurrence counts;
toasts are supplemental. Acknowledgement silences eligible alerts and records
awareness, not condition clearance. Remote notification delivery is optional and
never blocks stop or local operation. Clock invalidity inhibits scheduled eligibility
but not STOP or monotonic limits. Storage degraded/fenced states distinguish readable
history from actuation authority and durable configuration certainty.

## 6. End-to-end Interaction Scenarios

Each scenario specifies normal and alternate behavior; tests are planned, not run.

| Workflow | User actions and expected response | Alternate / recovery |
| --- | --- | --- |
| First setup | Physical connection -> L00 boot checks -> L01 URL/QR -> W01 -> W02 local WiFi/time -> W03 discover -> W04 map -> W14 tank -> W08 calibration -> W19 checks -> W01 reviewed arm -> W05 next occurrence. Outputs remain disarmed through setup. | No WiFi still allows local status and safety; invalid time blocks schedules; missing optional device reported unsupported/degraded by scope, not invented healthy. Leave/reopen resumes verified progress. |
| Pyramid commissioning | Select PC/outlet(s), Pyramid, actual plant count and commissioned equal-split assumptions; per-plant dose converted to total; W04 validates mapping and W19 bounded hydraulic check. | Unequal/unverified branches do not claim equal plant delivery. No soil sensor assumed from VC count. Unsupported count/capacity rejected visibly. |
| Trunk commissioning | Discover VC identities; bind each zone/group to real PC line and VC; assign names/counts; select own soil sensor where present. | Device selection does not prove hydraulic placement. Duplicate serial, lost identity or capacity overflow inhibits affected qualification. No arbitrary synthetic VC creation. |
| Replace or move VC | W03 selects old binding -> W04 stops/disarms affected scope, selects discovered replacement/new line -> reviews history/schedule/calibration consequences -> commits/readback -> rechecks/re-arms. | Pending work stays bound to old admitted identity and is cancelled safely, never retargeted. History retains old serial. Missing new sensor calibration prevents moisture policy. |
| Daily/weekday/N-day/monthly schedule | W06 target/policy/basis -> W07 recurrence and explicit times -> server preview -> W23 reviewed save -> durable/effective readback. | No weekday selected, invalid date/time/overflow or conflict prevents save. Preview includes midnight window, short February, anchor and queue conflict. Missing clock shows no valid next occurrence rather than browser guess. |
| Suspend/season/weather | W07 sets scoped expiry, season/percentage or separately enabled outdoor weather policy, reviews effect and resulting next event. | Queued affected events cancel without catch-up; resumption is future-only and readiness-gated. Stale weather follows explicit chosen policy, never automatic blow-out. |
| Moisture campaign | W08 calibrates own sensor with known references, thresholds, bounded subdose/soak/campaign -> W07 eligibility window -> reviewed save; W10 shows deliver/soak/re-evaluate and cap. | Stale/failed/warming sensor blocks release; fallback only if explicitly commissioned. Midnight or browser disconnect does not erase soak or cap. Abort cancels remaining subdoses. |
| Manual delivery | Control02 target IRG -> configured manual basis/total/runtime review -> acceptance/queue ID -> W10 observed lifecycle -> Logs05 record; History06 filters/export. | Missing manual policy blocks Start even in moisture mode; no invented dose/campaign. Double-click/timeout reconcile same key; caps/busy/unsupported explicit. |
| Global web stop | Shared STOP dispatches ABORT_ALL, stops owned work/clears queue and latches suspension; W11 shows evidence. Exact-ID stop remains backend/local only. | Lost ACK is uncertain, not stopped. ON, dismiss, acknowledge, reconnect and firmware update never clear latch; Configuration explicit reviewed re-arm. |
| Fault handling | W12 priority inbox -> W13 evidence/scope -> acknowledge if appropriate -> perform physical remedy -> authorized recheck -> confirmed clearance -> explicit re-arm. | Persisting condition cannot be cleared by repeated acknowledgement; uncertain residual flow inhibits shared path. Unsupported checks remain UNSUPPORTED, not PASS. |
| History investigation | History06 Operations filters -> Logs05 matched retained records/usage -> W10 historic detail; Operations CSV/JSON uses same pinned scope. Telemetry W18 offers graph/Chart Data/current values and separate download. | Invalid time/gaps/coverage explicit; replacement preserves old identity. Failed operation export assembly offers no file; retained subset is not lifetime completeness. |
| Advanced configuration | W21 selects real device/setting group -> diagnostic edit intent -> bounded draft -> validate -> review -> commit/readback effective revision. | Second browser change yields conflict with draft preserved; active-run dependencies reject/stage. Write-fenced storage shows uncertainty, blocks blind retry. |
| Maintenance/shutdown | W14 choose explicit prime/refill/air workflow and acknowledge setup -> review -> W15 bounded progress; safe power-off stops/isolates/flushes then displays readiness only on evidence. | Busy current owner identified; water vs air accounting distinct. Persistence/isolation failure shows not-ready/manual action; externally powered PC supply not falsely switched. |
| Firmware update | Debug07 W20 actual target/image -> gate/recovery -> bounded ACKed staging -> integrity -> separate activation review -> reconnect -> observed running version. | Wrong role/oversize rejects; session reconciles, cancellation only supported staging phases. Old version is incomplete/recovery, not success or automatic re-arm. |
| Backup/import/reset | W22 export config without secrets/logs; choose backup -> full validation/diff -> import while disarmed -> verify mapping/calibration -> explicit re-arm. Network-only reset uses separate reviewed scope. | Corrupt/foreign/incompatible backup never partially publishes. Lifetime counters/history preserved. Network reset gives reconnect guidance, not irrigation wipe. |
| Mobile/keyboard/local fallback | Access same stable route with stacked cards or keyboard; review returns focus, edits retained; local L03/L04 operates supported bounded run/stop independent of browser. | Browser suspension invalidates freshness on resume; display fault not hidden by stale green; physical local controls are not claimed if drivers not qualified. |

## 7. Existing Hardware Local Interface

### Hardware Boundary And Key Contract

Only the existing WC display, seven keys (Up, Down, Right, Left, OK, Cancel, Fn),
BUZ, RDY/ACC front LEDs and existing debug indicators may be used. No touchscreen,
rotary encoder, new pressure sensor, second battery or extra emergency key is assumed.
The physical drivers are still qualification gates; specifying views does not mark
WC-T-016 physical integration complete. A standalone PC without WC has no WC screen.

Candidate layout budget for landscape 320x240: persistent top status band, 5-7
readable content rows, bottom key legend; use paginated content rather than tiny
fonts. Portrait 240x320 uses a narrower single-column list, wrapped values and more
rows. Actual font metrics, QR quiet zone/scan distance and clipping must be tested
on the fixed panel, including Russian text. The local UI is not the website scaled
down. It presents the same service meaning through a bounded list/menu projection.

| Existing key | Normal behavior | Edit/review behavior | Safety / failure |
| --- | --- | --- | --- |
| Up / Down | Move focus/row; scroll selected list, explicit position marker | Increment/decrement selected bounded value or character | No actuator start on auto-repeat; no wrap from max to min silently. |
| Left / Right | Move page/tab or enter/leave selected hierarchy where indicated | Move digit/field, select choices; text keyboard navigation | No implicit save; a value cannot change merely by viewing a page. |
| OK | Open focused entry | Commit local draft step; final review has explicit action label and Cancel selected first | Never acknowledges every fault or arms globally by generic OK on status page. |
| Cancel | Back one level, dismiss nonhazardous overlay | Cancel edit; dirty draft prompt, retain effective config | Not silently overloaded as global stop. In operation view, dedicated visible Stop row remains available. |
| Fn | Context/safety key; candidate immediate ABORT_ALL globally (UI-D06) | Same proposed safety behavior in every edit/modal, no long hold | Exact policy requires approval. No combination of keys is required by the planned immediate-stop path; if Fn reserved differently, explicit equally accessible approved mapping needed. |

Debounce/repeat timings in UI-D07 are tentative. Long holds and chords are not
needed for emergency dispatch. Brightness/idle dimming, if supported, must not hide
active critical state; a wake key does not accidentally start or confirm an action.
On return from idle, re-read state; local cached values obey freshness too. Character
entry uses an on-display bounded character grid with the seven keys, or web setup;
no added keyboard hardware. Secrets remain masked with an explicit reveal choice.

### Local Screen Inventory And Wireframes

Every local view inherits L00 status band and bottom key legend. `>` is the focused
row, page/row counters appear when content overflows. Numeric examples are not live
values. Each schematic is a separate local screen; no touch targets are implied.

#### L00. Boot And Persistent Status

```text
+--------------------------------------+
| WC-01 | DISARMED | WiFi -- | ! 0      |
| Starting / check 2 of 5               |
| CCU PASS   PSU checking               |
| Storage readable / authority pending  |
| Hydraulics NOT RUN on boot            |
| > Details                            |
| UP/DN select OK open  FN Abort All*   |
+--------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| L00.band / Identity, readiness, WiFi, fault count | Persistent text | Same authoritative projections as W00, WiFi independent | Fits both orientations; fault priority not connectivity green | R; missing controller evidence unknown |
| L00.boot / Check progress/results, storage/authority | Text/list | Dependency-ordered boot result, no hydraulic boot test | PASS/FAIL/UNSUPPORTED/INCOMPLETE distinct | R; failed boot remains readable if possible |
| L00.details / Details | Focusable row | Boot check detail -> L05/L07 | No silent recovery-clear | N |
| L00.legend / Key hints | Text | Exact currently approved mapping, context-aware | Fn legend candidate marked `*` here only until decision | R; firmware must not advertise unimplemented mapping |

#### L01. Home And Local Access

```text
+--------------------------------------+
| WC-01 | READY | WiFi online | ! 0     |
| Tank 4.2L available | Battery unknown |
| Next: Basil 18:05 / 200ml             |
| URL http://local-address              |
| [ QR for same URL ]                  |
| > Zones   Operations   Faults   Menu  |
| UP/DN select OK open  FN Abort All*   |
+--------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| L01.summary / Tank, battery, next occurrence | Values | W05 same units/quality/preview | No ambiguous duplicate reserve gauge | R; invalid clock => no valid next event |
| L01.access / URL, QR, connectivity instructions | Text/image | Provisioned local service address or AP instructions | Same URL, no credentials in QR, actual panel scan qualification | R; offline URL labeled unavailable, not a fault assertion |
| L01.nav / Zones, Operations, Faults, Menu | Focusable list | L02/L04/L05/L07 | Scroll if necessary, focused entry explicit | N; no operation on selection alone |

#### L02. Zone List And Detail

```text
+--------------------------------------+
| Zones 1/4 | > Basil z-17              |
| PC-01:2 / VC-A / Trunk / Plants 4     |
| Policy volume 50ml/plant = 200ml      |
| Soil 34% relative, age 1s             |
| Next 18:05 | inhibit: none            |
| > Run manually   Schedule summary    |
| OK open   CANCEL back   FN Abort All*|
+--------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| L02.list / Zone selection and position | List | Commissioned stable zone IDs/names | Scroll not tiny font; source count actual | R/N; unqualified zone still inspectable |
| L02.detail / Path, basis, policy, sensor/next/inhibit | Values | W05/W06/W08 effective projections | Correct own soil source and quality, no raw masks | R |
| L02.run / Run manually | Focusable row | L03 with selected target | Only supported/gated bounded run | N; missing gate explains why disabled |
| L02.schedule / Schedule summary | Focusable row | Read-only effective recurrence/preview, web URL for full W07 editor | Not hidden alternate global schedule | R/N; not editable unless approved local scope |

#### L03. Bounded Manual Run And Review

```text
+--------------------------------------+
| Manual run / Basil z-17               |
| Volume total [ 200 ] ml               |
| Max runtime  [ 60  ] s                |
| Available/budget ... | gates READY    |
| Review: PC-01:2 VC-A / 200ml / 60s    |
| > Cancel     Start reviewed run       |
| LR field UP/DN edit OK choose         |
+--------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| L03.target / Target/path | Read-only text | Explicit L02 target binding | Cannot silently advance selected zone | R; stale identity blocks START |
| L03.fields / Volume, max runtime | Bounded numeric editor | Same manual policy as W09 | Checked limits/units/precision; no unlimited pump run | E; invalid input highlights row/reason |
| L03.gates / Tank/budget/readiness | Text | Current service gates | Unknown not ready | R |
| L03.review / Review summary, Cancel, Start | Focused choices | Explicit final review, safe Cancel default -> request then L04 | Same idempotent request and service arbitration as web | A/C/N; timeout uncertain, no auto replay |

#### L04. Active Operation And Stop

```text
+--------------------------------------+
| #812 Basil / RUNNING / phase Deliver  |
| Accepted ... Observed ... age 0.4s    |
| 120ml meter / 200ml requested         |
| Destination estimate / unknown       |
| Isolation not yet verified           |
| > STOP #812       Queue details      |
| OK Stop now   CANCEL back   FN Abort*|
+--------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| L04.operation / ID, target, phase, timing, volumes | Status rows | W10 same lifecycle and evidence | Distinct requested/metered/estimated/uncertain | R; stale visibly marked |
| L04.isolation / Isolation | Text | Actual stop/flow confidence | Never infer closed from command | R; unknown remains unsafe/inhibited by scope |
| L04.stop / STOP #ID | Focusable row | Immediate exact-ID STOP, no confirmation | Not coupled to active edit or valid clock | S; after dispatch show accepted/stopping/observed result |
| L04.queue / Queue details | List row | Bounded queue IDs/expiry and exact queued cancel | Cancel scoped to selected operation | R/N/S; unavailable details explicit |

#### L05. Fault List And Evidence

```text
+--------------------------------------+
| Fault 1/2 CRITICAL f-91 line2         |
| Residual flow observed / active       |
| Affected z-17,z-18 | age ...          |
| Required: inspect/isolate path        |
| > Acknowledge / silence              |
|   Evidence    Recheck via Web         |
| CANCEL back   FN Abort All*           |
+--------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| L05.fault / Severity, code, scope, condition, age | List/detail rows | W12/W13 same durable registry | Priority sort, page count; acknowledgement state shown | R; not compressed to ambiguous blink only |
| L05.action / Required manual action | Text | Approved fault matrix guidance | Wrap/page without truncating safety instruction | R |
| L05.ack / Acknowledge / silence | Focusable row | Awareness only, no auto-clear/re-arm | Exact fault scope | A; active fault remains visible |
| L05.details / Evidence, Recheck via Web | Focusable rows | Detail pages and W19 local URL guidance | Physical recheck not launched by viewing URL | N; unsupported local recheck explained |

#### L06. Suspension And Re-enable

```text
+--------------------------------------+
| AUTOMATIC WATERING SUSPENDED          |
| Abort All accepted ... observed ...  |
| Pump off / flow UNKNOWN              |
| Re-enable gates: time OK path FAIL    |
| > Keep suspended                     |
|   Review re-enable (unavailable)      |
| OK choose CANCEL back FN Abort All*  |
+--------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| L06.state / Abort, isolation, suspension | Status | W11 latch and evidence | Dismiss/back never re-enables | R |
| L06.keep / Keep suspended | Focusable row | Return Home | Safe default | N |
| L06.enable / Gates, Review re-enable | Status/row | Same explicit W11 review/readiness if supported locally | No unresolved gates, fresh config, not acknowledgement | R/A/C; unsupported points to local web URL |

#### L07. Menu, Provisioning And Settings Summary

```text
+--------------------------------------+
| Menu 1/6                             |
| > WiFi / local URL                   |
|   Controller time / offset           |
|   Checks and diagnostics summary     |
|   Advanced setup: use local Web UI    |
|   Safe power-off                     |
| UP/DN select OK open CANCEL back      |
+--------------------------------------+
```

```text
+--------------------------------------+
| WiFi setup / time editor             |
| SSID [........] Secret [masked]       |
| or Date [....] Time [..] Offset [..]  |
| Character grid / digit cursor         |
| > Cancel      Review/apply            |
| Effect: reconnect / new clock preview|
| LR move UP/DN choose OK select        |
+--------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| L07.menu / WiFi, time, diagnostics, advanced setup, power-off | Focusable list | L01/W02-semantic editor, boot/check summary, local web URL, L08 | UI-D11 local editing scope; no file upload on panel | N; unsupported feature explained |
| L07.editor / SSID/secret or date/time/offset and character grid | Bounded editor | Same W02 schema/secret/time semantics using existing keys | Explicit field labels and mask/reveal choice; no added physical keyboard | E; invalid condition inline, no implicit apply |
| L07.apply / Cancel, Review/apply | Focusable choices | W02-equivalent deliberate commit and readback | Default Cancel, exact disconnect/time consequences | A/C/N; ambiguous result prompts status not replay |
| L07.summary / Checks/configuration diagnostic summary | Read-only paged rows | W17/W19 result/effective revision and service URL | Never claim hydraulic test ran if skipped/unsupported | R/N |

#### L08. Safe Power-off And Result

```text
+--------------------------------------+
| Safe power-off                       |
| Stops outputs, verifies isolation,   |
| commits required state               |
| > Cancel       Request shutdown      |
| Result: NOT READY / isolation unknown|
| External PC supply not controlled    |
| OK choose  CANCEL back  FN Abort All*|
+--------------------------------------+
```

| ID / label | Type | Source / action / purpose | Validation | Enabled / failure |
| --- | --- | --- | --- | --- |
| L08.review / Effects, Cancel, Request shutdown | Text/choices | W15 same handshake using current service state | Deliberate review; no direct CCU self-cut from menu | A/C/N; emergency stop never waits for commit |
| L08.result / Phase, readiness, supply scope, manual action | Text | Observed isolation/persistence and acknowledged readiness | Display "safe to remove applicable power" only with complete evidence | R; unresponsive display/offline not proof ready |

### Existing LEDs And Buzzer

These are **source patterns**, not new LEDs or approved replacement firmware codes:

| Existing indicator | Source meaning (`wc.md` §5.2) | Required UI clarification / open qualification |
| --- | --- | --- |
| Green RDY, smooth blink | Full readiness with WiFi connected, heartbeat visible | Candidate safety-readiness mapping must separate WiFi per UI-D05. Local text shows exact readiness and connectivity independently. |
| Green RDY, abrupt blink | Partial readiness with WiFi connected | Show affected scope/reason on display, never infer critical safety clearance from blink. |
| RDY off | Not started / hardware failure | Off is not proof power safely removed; display/bus failure may also prevent indication. |
| Green ACC on | Charged, externally supplied 12V | Only if PSU evidence supports charged state; no speculative battery chemistry/charging profile. |
| ACC smooth blink | Charging | Source status from PSU, not UI-computed battery percentage. |
| ACC abrupt blink | Discharging / battery supply | Exact cadence and low-reserve priority remain to qualify. |
| ACC off | Not started / hardware failure | Do not conflate with healthy zero charge reading. |
| CCU three DLED, PSU four debug LEDs | Debug-only instrumentation | Not additional required front-panel UX or safety channels; meanings remain engineering diagnostics. |

BUZ is the existing audible annunciator. Candidate policy: brief advisory on new
warning, repeated rate-limited alert for active critical fault, acknowledgement
silences audible output but leaves the condition/latch visible. Exact patterns,
volume capability, mute duration, escalation/re-alert and PSU-loss priority require
approval; do not assume speech, variable volume or a second sounder. Audible output
is never the sole fault signal. Failed buzzer/display/keys are independently reported
where remaining interfaces permit; a shared PCF8575/I2C failure can affect several
local controls and must not be represented as a working safety input.

### PC And VC Indicator Reference

W17 and contextual help shall explain existing device indicators without adding
hardware or treating their pattern as physical actuation proof. These source
patterns are retained as design input; final fault-priority rules remain controller
qualification, not a browser-defined LED driver.

| Device/source state | Existing indication | Operator meaning / limitation |
| --- | --- | --- |
| PC ready | Green SOFT FLASH; red OFF if no warning, SOFT FLASH with warning | In SLAVE, link present; in standalone AUTO, valid program present. WC/WiFi absence alone does not make a commissioned autonomous PC unavailable. |
| PC waiting | Green SHARP FLASH; red OFF or SOFT warning | SLAVE lacks link or AUTO lacks program; actual reason available in diagnostics when reachable. |
| PC failed, including empty-tank ledger fault | Green OFF, red SHARP FLASH | Watering unavailable, inspect scoped fault evidence. |
| PC watering | Green OFTEN FLASH; red OFF or SOFT warning | Controller-reported activity, not per-plant delivered-volume proof. |
| PC software failure | Red ON; green unspecified by source | Diagnose; do not invent green behavior. |
| PC ready for power removal | Green SHORT FLASH; red OFF or SOFT warning | UI still requires real isolation/persistence handshake; a raw source mode code is not sufficient qualification. |
| PC power absent/failure | Both OFF | Could also be indicator failure; not proof hydraulic isolation. |
| PC startup lamp check | Both ON 2 s then fade OFF 2 s, once | Lamp function check, not hydraulic self-test. |
| VC healthy and linked | Smooth blink | No claim of pressure/flow/position sensor. |
| VC no RS-485 link | Sharp 200 ms flash once per 2 s | Connectivity loss; actual safety readiness is controller-derived. |
| VC valve active/normal | Source says 200 ms flash with 200 ms period | Ambiguous duty/period: confirm whether 200 ms ON + 200 ms OFF; label as commanded/voltage-evidenced activity, not sensed mechanical opening. |
| VC power absent | OFF | Cannot distinguish absent power from failed indicator by observation alone. |
| VC startup lamp check | Smooth ON then sharp OFF during first 2 s | Indicator self-check only. |
| VC unserviceable fault | Source specifies 1 s ON / 1 s OFF (calls this a 1 s period) | Actual full cycle is 2 s under explicit durations; resolve wording and fault-priority override with controller owner. |

PC source timings: SHARP = 200 ms ON/500 ms OFF; SOFT = rise/fall with stated
1 s cycle; SHORT = 100 ms ON/1000 ms OFF; OFTEN = 100 ms ON/100 ms OFF. Final
PWM/timer implementation and visibility need hardware qualification, not new LEDs.
The sources specify no PC/VC front-panel keyboard or display; product help shall
not instruct users to press nonexistent local buttons on those devices.

## 8. Planned Acceptance Matrix

These UI-AC labels are test-design references, not claims of existing tests.
Evidence remains empty until implemented and verified on the real service/target.

| Label | Acceptance coverage |
| --- | --- |
| UI-AC-01 | Visit W00-W23 through every entry/back/deep-link route; every table element is present, sourced or capability-explained; simulator controls absent from product firmware. |
| UI-AC-02 | Desktop, tablet and 320 CSS px mobile, portrait/landscape, zoom 200%/400%, keyboard; all six destinations and Home reachable, no hidden STOP/target/stale warning. |
| UI-AC-03 | Keyboard-only and screen-reader operation, focus dialogs/errors/menu/tree/table, contrast, reduced motion and non-color states; English/Russian safety labels and safe fallback. |
| UI-AC-04 | Empty-cache/no-Internet asset load; uncommissioned boot, AP access, URL/QR equality, absent WiFi, invalid clock, secret preserve/replace/clear, reconnect and partial setup persistence. |
| UI-AC-05 | Pyramid/trunk mapping, duplicate/unsupported/capacity topology, retype/replace/reassign/remove with active/queued work; stable history, no virtual creation, conflict and re-arm gates. |
| UI-AC-06 | Daily/weekdays/N-day anchor/multiple times/monthly31/February/cross-midnight/clock change; correct effective preview, suspension/season scale, no catch-up. |
| UI-AC-07 | Calibration reversed/identical/invalid refs, own-zone sensor, warm-up/stale/failure, explicit fallback, bounded subdose/soak/cap and midnight behavior. |
| UI-AC-08 | Fixed configured manual target/bounds/caps, missing manual policy, double-click/lost START ACK, queue full/busy, identity reconciliation and global Web UI STOP. Backend/local exact-target STOP independently qualified. |
| UI-AC-09 | ACK versus observed actuator and hydraulic evidence, stop timeout/residual flow, ABORT_ALL latch, no re-enable on acknowledgement/back/reload, uncertain shared path. |
| UI-AC-10 | SSE loss/gap/out-of-order/reconnect/new boot, frozen browser and clock jumps, stale source despite connected transport; bounded retry and no mutation replay. |
| UI-AC-11 | Prime/refill/air setup, tank unknown/conservative ledger, exclusive busy, bounded cancellation, water/air accounting and shutdown with isolation/storage failure/external PC. |
| UI-AC-12 | Multi-page history during eviction, retained scope/invalid time/gaps, typed chart/table, changed calibration, filtered aggregate, bounded partial export and CSV untrusted text. |
| UI-AC-13 | Status03 minimal/medium/maximum/custom checks, hydraulic authorization, unsupported/skipped/incomplete, global STOP evidence and persisted incomplete reboot results. |
| UI-AC-14 | Wrong role/device/hardware, oversize/chunk bounds, integrity mismatch, interrupted/second upload, actual cancel support, activation versus observed version, recovery no false success. |
| UI-AC-15 | Advanced settings whole-candidate validation, hard limits, two-browser revision conflict, live draft retention, pending/effective and write-fenced ambiguity. |
| UI-AC-16 | Valid/corrupt/foreign/oversize backup, secret exclusion, complete import preview/atomicity/disarm, network-only vs irrigation reset, protected counter/history preservation. |
| UI-AC-17 | Actual 320x240 and 240x320 panel evaluation, font/QR memory and clipping, seven-key debounce/repeat/idle behavior, approved stop mapping across all screens/overlays, I2C faults. |
| UI-AC-18 | Local L00-L08 readability, localization, key-only workflows, readiness/WiFi separation, source LED/BUZ patterns versus approved final codes and failure priority. |
| UI-AC-19 | Approved shell: Home01 brand/no active tab; six ordered destinations02-07; only brand interactive header; compact 320px labels/time, pinned global STOP across dialogs/keyboard; secondary workflow ownership/deep-link return. |
| UI-AC-20 | Four-line topology per actual PC, stable/grouped targets and replacement, child configured vs inherited effective OFF, scoped OFF stop/cancel readback, ON no re-arm; fixed manual dose/runtime independent automatic mode, missing policy and grouped duplicate prevention. |
| UI-AC-21 | Status03 component aggregation and separate freshness, no hardware FAIL inferred from disconnect, qualified metric epochs/models, detailed checks consent/bounds/identity/busy/results and global STOP. |
| UI-AC-22 | Logs05 distinct operation/test contributions, unknown consumption subtotal, bounded cursor/source coverage; History06 Operations filter handoff and atomic exact CSV/JSON under unchanged authority, failed partial assembly produces no file. |
| UI-AC-23 | History06 multiple stable/offline/retired series, quantity/unit compatibility, rolling range/coverage, current values vs equivalent historical buckets, calibration/gaps, frozen visible-scope telemetry downloads distinct from operation exports. |
| UI-AC-24 | Debug07 diagnostics no safety bypass/simulator controls; actual WC-CCU/PSU/PC/VC firmware targets, negotiated staging, supported cancel phases, separate activation and observed post-reboot version, no automatic re-arm. |

Implementation is intentionally outside this change. API/service gaps, hardware
qualification and unresolved policy choices must be resolved before any affected
planned requirement is marked implemented.
