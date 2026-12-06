# UI — Functional Requirements (UI-F-xxx)

Scope: user-visible behavior of the product Web UI ("TIS Web FrontEnd"), served by
`sim_wc_server` on port 8080 from `webui/`. Sources: `requirements/input_documents/webui.md`,
`webui2.md` (supersedes `webui.md`), `ui_draft.md` + `web ui draft.pdf` (screen sketches),
reconciled against the implemented `webui/` (9 sections, S17/S24/S37) and `docs/API.md`.
The current general UI requirements are the seven `01_main_draft.md` through
`07_debug_draft.md` screen descriptions and the approved 2026-12-06 decisions.
Older sources remain behavioral/safety context, not competing navigation designs.

The detailed **planned** product and fixed-hardware local UI design is in
[screen-specification.md](screen-specification.md), including the screen inventory,
ASCII schematics, element contracts, workflows, source conflicts and open decisions.
UI-F-014 onward extends the historical implementation baseline below; it does not
certify that the existing host UI or firmware already meets the target design.
In particular, source-required product commissioning is not simulator world editing.

Approved target information architecture (single-page app):

```
Brand -> Home01
Bottom: Control02 | Status03 | Cfg04 | Logs05 | History06 | Debug07 | STOP
```

Only the brand is interactive in the header. Home has no active bottom destination;
STOP is a global action, not a destination. UI-F-026 defines the normative shell.
UI-F-004 records the superseded nine-section implementation baseline; UI-F-005…025
retain their IDs and functionality under the approved destinations. Historical
component evidence does not certify the complete screen interaction contract.
Dependencies are recorded in the deferred table and extended planned blocks below.

---

## Cross-cutting requirements

### UI-F-001 — Responsive zone-centric local UI  [priority: M · status: planned] {NEW}

The UI shall provide a responsive, zone-centric local interface showing current phase and queue, requested versus measured volume, tank availability, last/next dose, skip or inhibit reason, limits, and sensor/time freshness. It shall offer an explicit target picker, units, weekday controls, monthly day, plant count, and an effective schedule preview, without raw bitmasks or deceptive unsupported controls.

- **Origin:** GR-37
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-37 · F14 · F15
- **Verify:** GS-38
- **Task:** GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-F-002 — Live operation state and freshness  [priority: M · status: planned] {NEW}

API and UI shall distinguish command acceptance, queued, starting, running, stopping, terminal and uncertain states with operation IDs and timestamps. Live views shall refresh within a declared UI budget and visibly mark expired or failed snapshots as stale/offline, so a browser disconnect never reports false current readiness.

- **Origin:** GR-38
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-38 · F38
- **Verify:** GS-39
- **Task:** GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-F-003 — Durable notifications and localization  [priority: S · status: planned] {NEW}

Local fault and maintenance notifications shall be durable and rate-limited, and optional remote notification failures shall not block control. The UI shall preserve English/Russian capability with a selector and complete safe-fallback labels, keeping fault condition, acknowledgement and clearance separate.

- **Origin:** GR-40
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-40
- **Verify:** GS-38
- **Task:** GP-39
- **Evidence:** —
- **Deprecated by:** —

### UI-F-004 — Nine-section product UI (historical baseline)  [priority: M · status: implemented] {NEW}

The historical implementation exposed nine sections (Dashboard through Updates),
per-zone irrigation cards, manual start/stop/abort, controller settings, zone editing
for add/remove/retype/replace/reassign, and supporting settings, zones, watering,
pump/power/stats and network-fault/exchange routes. This is implementation history,
not the target navigation or permission to expose exact-operation web STOP controls.
UI-F-026 supersedes its navigation; UI-F-018 supersedes its web stop interaction.

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S37
- **Verify:** test_wc_api
- **Task:** —
- **Evidence:** test_wc_api
- **Deprecated by:** UI-F-026 (navigation) · UI-F-018 (web stop interaction); baseline evidence retained

---

## Relocated requirements (S17/S24/S37 baseline and planned refinements)

The boxed sketches below are abbreviated illustrations, revised for approved target
placement where applicable, not complete target layouts or authorization contracts.
Target prose and approved screen specifications supersede residual historical layout
and illustrative values. Relocation changes were reconciled on 2026-12-06; earlier
per-block dates/test milestones remain the historical baseline record.
All existing test names/counts below are historical component evidence only; they
do not qualify the new design. UI-AC-19 through UI-AC-24 are planned acceptance.

### UI-F-005 — Dashboard (status overview, gauges, log)  [priority: M · status: planned] {CHANGED:2026-11-14}

Home01 shall show system summary and browser connection separately, with three
quantitative indices: WC/CCU monotonic uptime, tank and one accumulator. Its weather
panel shall show supported air pressure, illuminance, ambient relative humidity and
temperature with source/quality/age; ambient pressure is not hydraulic pressure.
Recent irrigation events remain on Home; detailed cursor-paged events, retained
operations and usage belong to Logs05. Supported hydraulic flow/pressure evidence
remains in Status03/Debug07 and selectable History telemetry, not invented weather
measurements. Any summary shall preserve unknown/stale/unsupported distinctions.
It shall not
duplicate one battery reading into two draft gauges or infer days of reserve without
a qualified estimate. Flow and pressure shall remain separate labeled quantities;
unsupported VC pressure shall not be presented as a measurement. Missing readings
shall render unknown, not fabricated zero or stale green. Home01 is the target landing screen.

```
┌──────────────────────────────────────────────────────────────────────┐
│ TIS Web FrontEnd          [ ⇔ conn ]  [ 21/07/23 ]  [ 11:30 ]        │
├──────────────────────────────────────────────────────────────────────┤
│ Connection: ⇔ normal · ⇔⚠ warning · ⇔✕ error    Device: ✔OK ⚠Wrn ✕Err │
├──────────────────────────────────────────────────────────────────────┤
│  Health / freshness │ Uptime │ Battery (if supported)                 │
│  Weather: air pressure hPa · illuminance lx · humidity %RH · temp C     │
│  Source / quality / age · no inferred hydraulic/weather measurements   │
├──────────────────────────────────────────────────────────────────────┤
│ LOG                                                                  │
│  20/07/23 18:00  Lane #1              250 ml   OK                    │
│  20/07/23 18:02  Lane #2              250 ml   OK                    │
│  20/07/23 18:08  Lane #4 (1,2,3,4…)   326 ml   OK                    │
│  [scrollable — cursor paging]                                        │
├──────────────────────────────────────────────────────────────────────┤
│  Bottom: control · status · cfg · logs · history · debug · STOP        │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S24 · S37
- **Added:** 2026-11-07 · **Changed:** 2026-11-14
- **Trace:** S24 · S37 · F14 · UI-F-021 · UI-T-006
- **Verify:** test_wc_api (component reference) · UI-AC-01 · UI-AC-10 (planned)
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### UI-F-006 — Control (mode, pump, valves, run state)  [priority: M · status: planned] {CHANGED:2026-12-05}

Control02 shall show the commissioned PC/line/VC hierarchy, effective enable state,
bounded IRG action and live operation/queue state (including accounted volume and
released doses). Legacy `AUTO`/`SLAVE`/`TEST` owner-mode selection and supported
pump preferences belong to reviewed Configuration settings; Debug07 exposes
service evidence and links to bounded pump/valve checks in Status03, not direct
unbounded run/open controls. Existing `control/mode`, `control/pump`,
`control/valves` and `watering/status` routes are historical context, not target
authority. All web stopping uses global STOP/ABORT_ALL; no pump/per-operation Stop
button shall be retained. Line OFF and queued-only cancellation obey UI-F-018/027.

```
┌──────────────────────────────────────────────────────────────────────┐
│ CONTROL02                                                            │
│  PC / Line / VC: configured enable + effective enable + reason         │
│  Line ON/OFF state · VC [IRG: configured bounded manual dose]          │
│  Start disabled if manual policy or required evidence is missing       │
│  Run/queue: exact identity, lifecycle, volume · global STOP in shell    │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** 2026-12-05
- **Trace:** S37 · F16 · F22
- **Verify:** test_wc_api (legacy component reference); owner-mode and bounded control acceptance planned
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### UI-F-007 — Watering configuration (modes, schedule, lane/VC cards)  [priority: M · status: planned] {CHANGED:2026-12-05}

Cfg04 shall retain watering policy selection: moisture maintenance (validated
`humidity_target_pct` 0-100) or scheduled portion (validated `portion_ml`, dose basis
and plant count), and the complete schedule editor of UI-F-016, including monthly
days and multiple starts. The PC/line/VC configuration tree shall preserve stable
zone mappings and grouped outlets; Control02 summarizes saved/effective policy,
quantity, scheduled time and plant count without becoming an amount editor.
Legacy `config/watering`, `config/schedule`, `config/lanes` and `config/zones` are
route context, not proof of complete target capability. Contextual help shall explain
each mode and field. Cfg04 also owns the independent bounded manual-dose policy
required by UI-F-018; automatic mode shall not implicitly supply that policy.

Owner policy editing shall provide separate explicit validation of the exact
unsaved draft/loaded CAS revision and explanation of the selected saved/effective
zone. Inspection shall preserve drafts, expose server-projected exact values and
current classifications, invalidate stale responses after edits/selection/revision/
disposal, and never save, arm, reserve water or grant permission. Historical
explicit/omitted/inherited presence shall remain unsupported when not recorded.

```
┌───────────────────────────────────────────────────────────────────────┐
│ CFG04: POLICY / COMPLETE SCHEDULE          │ Saved/effective summary   │
│  ○ Humidity-maintenance watering          │  Line#1          [HELP ❓] │
│      [ 40% ]  — maintain 40% humidity     │   ┌─────────────────────┐ │
│  ● Portion watering — volume per flower   │   │ [40%]  ⏲   V01      │ │
│      [ 50 ml ]  — water 50 ml each        │   ├─────────────────────┤ │
│      🌱 icon shows the flower count       │   │ [20ml] ⏲ 18:05 🪴4  │ │
│  HELP: popup with mode/period description │   │        V02          │ │
│  TIME/PERIOD                              │   └─────────────────────┘ │
│   humidity: 🌙 night · 🌗 day · ☀ allday  │  Line#2          [HELP ❓] │
│   portion:  time ⏲ 18:05                  │   [15ml] ⏲ 18:05 🪴8     │
│   portion <1/day:  1 time per N days 📅 1/2│                          │
└───────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** 2026-12-05
- **Trace:** S37 · F15 · F33
- **Verify:** test_wc_api · test_configuration_api · test_host_control_owner · test_browser_watering · test_host_owner_http (pure draft/effective inspection milestone; native-browser acceptance remains gated)
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### UI-F-008 — Diagnostics (inventory, RS-485, sensors, faults, logs)  [priority: M · status: planned] {CHANGED:2026-12-01}

Status03 shall show device inventory/counts, per-device RS-485 link state
(UNKNOWN/ONLINE/SUSPECT/LOST/RECONCILING), exchange statistics and response age,
scoped WC/CCU/PSU/PC/VC faults, and supported sensor readings with identity, units,
validity and age. Logs05 owns event logs; History06 owns bucketed history; Debug07
retains advanced diagnostic tools and resettable exchange statistics. Fixed VC hardware has no
pressure sensor: simulator location pressure shall not appear as measured VC
telemetry or a VC pressure-sensor fault. Actual supported PC pressure and model-only
hydraulic truth shall be clearly distinct. See W12-W13 and W17-W18.

Owner diagnostics shall distinguish global and selected-zone readiness inhibitors
from device-reported faults and missing/stale evidence. Missing `degraded` or an
empty network fault list shall not imply healthy owner eligibility. Selection,
revision, request generation and freshness shall bind displayed readiness; optional
legacy service failure shall not hide independently readable owner evidence. This
inspection shall submit reads only, never arm/clear/recover/resume automatically.
Acquisition shall not start new follow-up requests or publish newly healthy
evidence after the document becomes hidden.

Debug07 diagnostics shall offer an explicit retained-operation-ID lookup using GET
authority, GET record, GET authority and History's shared strict validator and
renderer. It shall require matching nonzero typed authority even for a typed
404 absence; 503/failed/malformed evidence shall remain unknown. Reads shall be
deadline-bounded and invalidated by edits, superseding requests, owner/zone refresh,
hiding, reload or disposal. Lookup shall neither auto-query an ID on load/reconnect
nor change readiness, mutate control or imply live isolation/recovery permission.

```
┌──────────────────────────────────────────────────────────────────────┐
│ STATUS03: DETAILED DEVICE EVIDENCE                                    │
│  Devices:        PC 1 · VC 2      Bus: ok                            │
│  RS-485:         VC-0001  ONLINE  (crc 0 · retries 0 · age 12 ms)    │
│  Faults:         WC: rs485 ✕ · PC: — · VC1: —                        │
│  Sensors:        VC1  light 400 lk · temp 21°C · moist 30%           │
│  Events: Logs05 · Telemetry: History06 · Advanced tools: Debug07        │
│  Detailed checks: presets / reviewed scope / per-check results          │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** 2026-12-03
- **Trace:** S37 · F22 · UI-F-021 · UI-T-006
- **Verify:** test_browser_diagnostics (scoped owner inspection and explicit retained-ID lookup, typed absence/unknown, authority/generation/hidden/deadline guards and shared History rendering) · test_control_run_api · test_ccu_runtime (existing pure readiness contract); complete UI-AC-10 · UI-AC-12 native-browser/physical qualification planned
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### UI-F-009 — Configuration (zones tree, per-VC, settings)  [priority: M · status: planned] {CHANGED:2026-11-14}

Cfg04 shall include first setup in Common Configuration (access/WiFi, time,
discovery, mapping, calibration, bounded qualification and deliberate arming), not
a lost or separate top-level setup destination. It shall show discovered inventory and commissioned stable zone mappings,
support source-required logical network/type/mapping edits and real VC replacement/
reassignment with reviewed impact and requalification, and expose supported sensor
calibration/threshold and controller timing settings. Lifetime valve/service counters
shall be read-only; no diagnostic pressure settings shall imply a nonexistent VC
sensor. Product commissioning shall not create simulated hardware or call world-edit
APIs. Simulator-only fixture editing remains separate. W03-W04/W21 specify the
planned product behavior; the old read-only-only scope is no longer the target.

```
┌──────────────────────────────────────────────────────────────────────┐
│ CFG04: COMMON CONFIGURATION / ZONES / MAINTENANCE                      │
│  Zones:  Line1 ─ VC-0001 (online, open) · VC-0002                    │
│          Line2 ─ VC-0003                                             │
│  Per-VC: serial VC-0001 · calib_gain 1.0 · tolerance 5% · alarm 10%  │
│  Settings: tolerance 5% · alarm 10% · diagnostic mode [on/off]       │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** 2026-11-14
- **Trace:** S37 · F21 · F33 · UI-F-015 · UI-F-023 · system.md §4.4
- **Verify:** test_wc_api (component reference) · UI-AC-05 · UI-AC-15 (planned)
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### UI-F-010 — Maintenance (tank card, fill/blow-out/load)  [priority: M · status: planned] {CHANGED:2026-12-05}

Cfg04 maintenance secondary views shall retain tank status from `maintenance`
(`capacity_ul`, `available_ul`, `commissioned_ul`, current op, `ready_for_power_off`,
`empty_tank_fault`) and exclusive bounded fill (`maintenance/fill`), blow-out
(`maintenance/blowout`), line load (`maintenance/load`) and safe shutdown workflows,
returning `409` when busy. Debug07 may expose service diagnostics, but relocation
shall not drop maintenance functions or bypass their safety contracts.

```
┌──────────────────────────────────────────────────────────────────────┐
│ MAINTENANCE                                                          │
│  Tank:  capacity 46000 ml · available 46000 ml · commissioned 46000  │
│         ready_for_power_off: no · empty_tank_fault: no               │
│  Operations:  [Fill]  [Blow-out]  [Load]        current op: none     │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** 2026-12-05
- **Trace:** S37 · F36 · F37
- **Verify:** test_wc_api (legacy component reference); owner maintenance acceptance planned
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### UI-F-011 — History (irrigation, usage, export)  [priority: M · status: planned] {CHANGED:2026-12-05}

Logs05 shall retain irrigation records from `history/logs?channel=watering`
(per-operation requested vs measured volume and outcome), water usage statistics
from `history/usage` (`total_ml`, `count`, `min/max/mean_ml`) and events. History06
shall provide a distinct Operations view with operation filters, retained-ID details
and CSV/JSON export, in addition to its telemetry graph, current-values table and
telemetry download. Logs05 shall hand off operation identity and applicable filters
to that view. Operations and telemetry are distinct data/export contracts; telemetry
downloads shall not replace operation exports. All remain bounded to actual retention.

Owner recent-operation export shall validate every page under one exact authority,
generation and high-water before offering any CSV/JSON file. Wide identities and
quantities shall preserve exact decimal strings; unknown measurements/timestamps
shall remain null/empty, not zero or invented UTC dates. Files shall identify recent
retained/incomplete coverage, monotonic time basis, units and non-destination meter
scope; refresh/conflict/failure/navigation shall discard incomplete downloads.
Legacy usage shall honor optional `[start,end)` UTC bounds and expose hot-only
retention, gaps, unknown-time and invalid-sample evidence. No-range compatibility
shall be explicit; scalar sums shall not be labelled owner-ledger, lifetime or
per-zone delivery totals. Native-browser acceptance and full typed-history work
remain distinct from these portable service milestones.

A separate retained-ID lookup shall read beyond the recent projection without
changing recent pages/exports or control intent. Canonical wide IDs and unknown
values shall remain exact. Typed verified absence shall be distinguished from
unavailable/corrupt storage; ambiguous boolean failures shall not imply absence
or no delivery. Pre/post owner identity and request/input/disposal guards shall
reject mismatched observations. Results are read-only observations, not live queue
state, lifetime completeness or admission/recovery permission.

```
┌──────────────────────────────────────────────────────────────────────┐
│ LOGS05: IRRIGATION / USAGE / EVENTS                                   │
│  Irrigation:  18:00  Zone1  250 ml (requested 250)  done            │
│               18:05  Zone2  326 ml (requested 330)  done            │
│  Usage:       total 576 ml · count 2 · mean 288 ml                   │
│  Handoff: History06 Operations [filters / details / CSV / JSON]         │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** 2026-12-05
- **Trace:** S37 · F20 · F39
- **Verify:** test_wc_api · test_operation_api · test_ccu_runtime · test_browser_history (atomic recent export, typed retained-ID lookup, range/source/quality/coverage and stale-response guards); native-browser downloads/layout remain qualification gates
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### UI-F-012 — System Checks (self-test)  [priority: M · status: planned] {CHANGED:2026-12-05}

Status03 shall retain detailed System Checks: chosen check lists, minimal/medium/
maximum presets, `run_id`, `status`, `planned`, per-check pass/skipped/supported
evidence and electronics/power, sensors, communication and hydraulics result matrix.
Legacy `check-runs` and `check-runs/cancel` are route context. Check cancellation
that stops active physical work shall use the global STOP/ABORT_ALL web action;
there shall be no exact-run stop button. Backend/local cancellation contracts remain
unchanged. Hydraulic checks require reviewed authorization and observed stop evidence.

```
┌──────────────────────────────────────────────────────────────────────┐
│ STATUS03: SYSTEM CHECKS                                              │
│  Presets: [Minimal] [Medium] [Maximum] [Run] · global STOP in shell      │
│  Results:   electronics/power: pass · sensors: pass                  │
│             communication: skipped · hydraulics: not run             │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** 2026-12-05
- **Trace:** S37 · F12
- **Verify:** test_wc_api (legacy component reference); owner checks and reviewed hydraulic authorization planned
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### UI-F-013 — Updates (firmware role picker, upload, activate)  [priority: M · status: planned] {CHANGED:2026-11-14}

Debug07 shall retain firmware Updates and drive supported staging/verification/activation for an explicit
role and actual hardware target. WC comprises separate CCU and PSU firmware targets;
the UI shall distinguish them and show unsupported PSU transport/recovery explicitly,
not send a CCU image to the PSU or imply the legacy WC role updates both. PC/VC
selection shall identify actual devices. Upload progress, integrity verification,
activation acknowledgement and observed running version shall be separate, with
cancel/resume/recovery only where actually supported. Legacy `updates/begin`,
`updates/chunk` and `updates/activate` are context; W20 is the planned safe contract.

```
┌──────────────────────────────────────────────────────────────────────┐
│ DEBUG07: FIRMWARE UPDATES                                             │
│  Target: WC-CCU / WC-PSU / PC / VC, actual device and capability     │
│  [Choose file] Bytes ACKed / total | Integrity verified separately   │
│  [Activate verified image] [Cancel if supported] | Running version ? │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** 2026-11-14
- **Trace:** S37 · F17 · UI-F-022 · SYS-T-012
- **Verify:** test_wc_api (component reference) · UI-AC-14 (planned)
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

---

## Dependencies And Historical Deferrals

| Function | Owner |
| --- | --- |
| WiFi provisioning / QR-link display | `WC-T-016` state machine/component; physical OLED/buzzer/button driver qualification remains separate |
| SD-backed long-term history (100+ days) + streaming export | `FLS-T-011`, `FLS-T-007` |
| Multi-PC product commissioning | Product UI shall report actual supported execution capacity; simulator model capacity does not qualify multi-PC product execution |
| Target hardware bring-up (RS-485/UART, OLED, buzzer, buttons) | `COM-T-004`, `WC-T-016` |

The historical deferred table is not a prohibition on specifying these interfaces.
UI-F-015 and UI-F-024 specify planned product onboarding and local interaction;
physical driver qualification remains outside the Web UI implementation scope.

## Detailed planned interaction requirements

### UI-F-014 — Complete screen and interaction contract  [priority: M · status: planned] {NEW}

The product shall expose Home01 and the six bottom destinations in UI-F-026,
retaining the existing setup, zone, operation, fault, confirmation, recovery and
configuration workflows as secondary views under their specified new owners.
Legacy `screen-specification.md` W00-W23 workflow IDs remain trace references,
not a requirement for nine top-level tabs. Every visible element shall have the documented
purpose, data/action source, validation, availability and failure behavior. Mobile,
tablet and desktop shall offer equivalent safe functions without simulator controls.

- **Origin:** new · webui2.md §§3-4 · system.md §4
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** UI-F-001 · UI-F-004 · UI-F-005 · UI-F-013
- **Verify:** UI-AC-01 · UI-AC-02 · UI-AC-03 (planned, screen-specification.md)
- **Task:** GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-F-015 — Passwordless onboarding and topology commissioning  [priority: M · status: planned] {NEW}

Cfg04 Common Configuration shall guide first setup: local access, WiFi provisioning, time validity, real device
discovery, hydraulic mapping, calibration, bounded checks and explicit arming in
W01-W04. It shall distinguish discovered serial identities from commissioned stable
zone identities, permit supported network add/remove/retype and VC replacement or
reassignment, preserve historical attribution, and require readback and requalification
before affected automatic operation. It shall never create a physical device by
editing a simulated world. With no WC, the standalone PC shall not be advertised as
having a WC-hosted website or local display.

- **Origin:** new · system.md §§2-4 · wc.md §§2-3
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** UI-F-009 · WC-T-007 · WC-T-016 · SYS-T-008
- **Verify:** UI-AC-04 · UI-AC-05 (planned)
- **Task:** GP-07/GP-09
- **Evidence:** —
- **Deprecated by:** —

### UI-F-016 — Zone policy and complete schedule editor  [priority: M · status: planned] {NEW}

Cfg04 (legacy W05-W07 workflows) shall edit each explicitly selected zone's OFF, scheduled-volume or
moisture-campaign policy with dose basis, plant count, hard limits and a server-derived
effective preview. Daily, selected weekdays, anchored every-N-days, multiple start
times and monthly day shall use human-readable controls, not raw bitmasks. Moisture
windows shall not independently trigger scheduled volume. Suspension, seasonal
scaling and optional weather policy shall state scope, expiry and failure behavior.
Unsaved, accepted, durable, pending and effective configurations shall remain distinct.

- **Origin:** new · webui2.md §4.3 · ui_draft.md Screen B · system.md §6
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** WC-F-001 · WC-F-002 · WC-F-003 · WC-F-004 · WC-F-005 · SYS-T-008
- **Verify:** UI-AC-06 · UI-AC-07 (planned)
- **Task:** GP-07/GP-08/GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-F-017 — Soil moisture calibration and campaign explanation  [priority: M · status: planned] {NEW}

Cfg04 calibration (legacy W08) shall show the selected zone's own soil sensor, calibration basis, sample age,
validity, hysteresis, subdose, soak, remaining campaign allowance and stop reason.
Calibration shall validate dry/wet references and direction; ambient humidity and
uncalibrated raw percentage shall not be presented as volumetric soil water content.
Sensor fallback shall be separately enabled and conspicuous, never implicit.

- **Origin:** new · ui_draft.md Screen B · system.md §6
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** WC-T-001 · WC-T-002 · WC-F-002
- **Verify:** UI-AC-07 (planned)
- **Task:** GP-08/GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-F-018 — Manual delivery, STOP and ABORT_ALL  [priority: M · status: planned] {NEW}

Control02 IRG shall request exactly one configured bounded manual dose for an
explicit commissioned target, independent of automatic mode, including moisture
maintenance. It shall have no amount editor. Cfg04 shall explicitly configure the
manual amount, amount basis and maximum runtime; Start shall remain disabled with
a reason when this policy or required safety/readiness evidence is missing/invalid.
Manual starts share automatic safety gates and budgets, idempotency, exact target
binding and lifecycle evidence; acceptance shall not imply running or delivery.

The only web stop action shall be persistent global STOP dispatching ABORT_ALL;
no exact-operation STOP(operation_id), pump Stop or equivalent secondary stop button
shall be exposed. Backend exact-operation STOP and fixed-hardware local STOP remain
unchanged. Global STOP shall not wait for confirmation, form validity, navigation
or a queued-cancel review, and shall explain its automatic-suspension latch after
dispatch. A disconnected browser shall show dispatch uncertainty, not success.
Neither an HTTP success
nor an actuator command echo shall be labeled physically stopped, closed or isolated.
Re-enable shall be a separate deliberate readiness-gated action, not a side effect of
acknowledging a fault or dismissing a dialog.

Live queue rows shall show current FIFO order separately from active work, original
deadline/window bounds and authority/run/boot/observation provenance. Remaining time
shall be labeled at observation, not animated into a countdown or permission claim;
unavailable/stale/reset-domain evidence shall not imply an empty or healthy queue.
A separate queued-only cancel review shall bind an initially unchecked checkbox to
the exact fresh waiting row and authority; changed provenance/row, hidden view or
expiry shall invalidate it. If that operation became active, cancellation shall be
refused, never converted to STOP. Ambiguous outcomes shall block further queued
mutations in that view and reconcile by reads only, without replay or re-enable.
The review shall not obstruct immediate global STOP/ABORT_ALL. This queued-only,
non-stop action remains separate; it shall not be renamed or converted into a stop.

- **Origin:** new · webui2.md §4.2 · system.md §§4-6
- **Added:** 2026-11-14 · **Changed:** 2026-12-02
- **Trace:** SYS-F-001 · SYS-T-003 · SYS-T-006 · WC-T-003 · UI-F-002
- **Verify:** UI-AC-08 · UI-AC-09 (native-browser/physical qualification planned); webui/tests/queue.node.cjs (30/30, including long-gap freshness recovery and stable-intent confirmation regressions) · test_operation_api · test_ccu_runtime · test_live_queue_http; full Werror218/218, ASan/UBSan214/214 (RTOS excluded), Node320/320 and clean Arm ELF4/4 pass
- **Task:** GP-18/GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-F-019 — Fault inbox and uncertainty-aware recovery  [priority: M · status: planned] {NEW}

Debug07 fault inbox/detail views (legacy W12-W13), linked from Status03 health
and inhibit summaries, shall show durable scoped evidence, first/last occurrence, affected
paths, inhibit reasons and required manual actions, with acknowledgement, condition
clearance, requalification and re-arm independently visible. Missing data shall be
unknown; expired data shall be stale, not green. Browser reconnection shall reconcile
pending operation IDs before allowing another start, and shall never replay an
unconfirmed mutation automatically.

- **Origin:** new · webui2.md §§2,4.4 · wc.md §3
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** UI-F-002 · UI-F-003 · WC-T-013 · SYS-T-006 · SYS-T-007
- **Verify:** UI-AC-09 · UI-AC-10 (planned)
- **Task:** GP-21/GP-26/GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-F-020 — Maintenance, tank reconciliation and shutdown  [priority: M · status: planned] {NEW}

Cfg04 maintenance (legacy W14-W15) shall distinguish priming/loading lines, entering measured tank refill,
bounded air blow-out and safe power-off. They shall show setup prerequisites,
exclusive ownership, water versus air accounting, phase progress, stop access,
inventory uncertainty and observed readiness. They shall never infer a full tank
from reboot, claim an external PC source was switched off, or equate power-off
request acceptance with safe removal of power.

- **Origin:** new · webui2.md §4.6 · system.md §4 · wc.md §5
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** WC-F-006 · WC-T-004 · WC-T-015 · SYS-F-004
- **Verify:** UI-AC-11 (planned)
- **Task:** GP-12/GP-30/GP-31
- **Evidence:** —
- **Deprecated by:** —

### UI-F-021 — History, telemetry and diagnostic evidence  [priority: M · status: planned] {NEW}

Logs05 and History06 Operations (legacy W16) shall show operation attribution, requested/common-meter/estimated and
uncertain destination volumes, outcomes and isolation quality separately. History06
filters, cursor paging, chart tables and export shall report actual retained coverage,
gaps, clock validity and calibration revisions. Device diagnostics shall distinguish
link health from hydraulic evidence and expose unavailable sensors as unsupported,
not fabricated measurements. Resettable diagnostic statistics shall be separate
from lifetime safety and service counters. History06 telemetry shall offer typed
multi-series graphs, current values and downloads, plus a separate accessible
historical bucket table equivalent to the graph query, precision, gaps and coverage.
The current-values table is not that historical alternative (UI-T-013).

Recent and retained-ID operation views and CSV/JSON exports shall preserve and
strictly validate recorded rejection (integer 0..12), effective revision (canonical
uint32 decimal string) and isolation quality (integer 0..3). Labels shall separate
no evidence, electrical, hydraulic and mechanical evidence; electrical evidence shall
not be presented as hydraulic isolation, mechanical closure or a live safety
guarantee. Read-only historical evidence grants no control/recovery permission.

Diagnostics retained-ID evidence shall use the same strict rejection/isolation/
revision validation and rendering as History. Typed absence shall be distinguished
from unavailable evidence and bound to unchanged authority before and after the
read; historical evidence shall not promote readiness or authorize actuation.

- **Origin:** new · webui2.md §§4.4,4.7 · wc.md §3 · system.md §5
- **Added:** 2026-11-14 · **Changed:** 2026-12-03
- **Trace:** UI-F-008 · UI-F-011 · UI-T-001 · SYS-T-010 · SYS-T-011
- **Verify:** UI-AC-12 (full acceptance planned); test_browser_history (strict recorded fields in recent/retained/export, shared retained-evidence helpers, non-escalating isolation labels); test_browser_diagnostics (explicit retained-ID evidence and exact shared classification/rendering)
- **Task:** GP-27/GP-28/GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-F-022 — System checks and verified firmware result  [priority: M · status: planned] {NEW}

Status03 checks (legacy W19) shall show scope and physical effects before execution, require explicit
hydraulic consent, preserve PASS/FAIL/UNSUPPORTED/SKIPPED/INCOMPLETE and verify stop
after global STOP/ABORT_ALL. Debug07 firmware (legacy W20) selection shall identify role and actual device/hardware,
compatibility, power and recovery support; staged bytes, integrity verified, activation
accepted and new version observed after reboot shall be separate states. Unsupported
cancel, resume, rollback or update targets shall not be represented as functional.

- **Origin:** new · webui2.md §§4.8-4.9 · system.md §§5,7
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** SYS-F-003 · SYS-T-012 · UI-F-012 · UI-F-013
- **Verify:** UI-AC-13 · UI-AC-14 (planned)
- **Task:** GP-30/GP-32
- **Evidence:** —
- **Deprecated by:** —

### UI-F-023 — Diagnostic settings, backup and reset review  [priority: M · status: planned] {NEW}

Cfg04 settings/backup/reset (legacy W21-W23), with advanced diagnostics in Debug07,
shall show bounded setting edits with units, immutable hard limits, config
revision and effective readback, plus backup export, validated import preview and
explicit network-only versus irrigation reset. Import and reset shall disarm affected
watering, preserve protected counters and historical identity, exclude WiFi secrets
from ordinary backups, and never silently arm imported mappings. Diagnostic mode
shall not confer authority to bypass protections.

- **Origin:** new · wc.md §3 · system.md §7 · GR-41
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** UI-F-009 · SYS-F-005 · SYS-T-008
- **Verify:** UI-AC-15 · UI-AC-16 (planned)
- **Task:** GP-09/GP-39
- **Evidence:** —
- **Deprecated by:** —

### UI-F-024 — Fixed-hardware local display and seven keys  [priority: M · status: planned] {NEW}

The local UI shall implement the compact L00-L08 views and key interaction contract
in `screen-specification.md` using only the existing display, Up/Down/Right/Left/OK/
Cancel/Fn keys, buzzer and existing indicators. It shall show startup/check progress,
local URL/QR, readiness independent of WiFi, zones, operation/stop, faults, setup and
safe shutdown without requiring touch, a new emergency switch or additional LEDs.
The 320x240 versus 240x320 source conflict shall remain an explicit orientation
decision and both layouts shall be evaluated before driver qualification. Proposed
key shortcuts and timing patterns shall not be treated as approved hardware policy.

- **Origin:** new · wc.md §§2,4,5 · system.md §§4-5
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** WC-T-016 · SYS-F-002 · SYS-F-004 · SYS-T-007
- **Verify:** UI-AC-17 · UI-AC-18 (planned)
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### UI-F-025 — Accessible responsive and localized interaction  [priority: M · status: planned] {NEW}

Every product screen shall offer keyboard and non-color status access, labeled
controls and units, focus-safe dialogs, visible inline errors and equivalent chart
tables, with WCAG 2.2 AA as the planned web acceptance target. English and Russian
labels shall preserve device IDs, data and unsaved edits across language changes;
missing translations shall use safe English fallback. Compact layouts shall not hide
STOP, active operation identity or stale-state warnings.

- **Origin:** new · webui.md §§Platforms,Requirements · webui2.md §2 · ui_draft.md Visual
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** UI-F-003 · UI-T-005
- **Verify:** UI-AC-02 · UI-AC-03 · UI-AC-18 (planned)
- **Task:** GP-29/GP-35
- **Evidence:** —
- **Deprecated by:** —

### UI-F-026 — Approved shell and retained workflow ownership  [priority: M · status: planned] {NEW}

The brand shall navigate to Home01 and be the only interactive header element.
The bottom shell shall expose Control02, Status03, Cfg04, Logs05, History06 and
Debug07 plus always-accessible global STOP/ABORT_ALL. Home shall select no bottom
destination; each other destination shall select exactly one. Compact layouts shall
retain every destination and STOP without overlap or reliance on hover.

Home owns overview; Control owns bounded IRG, read-only effective enable hierarchy and live operations;
Status owns detailed health, readiness and checks, with links to Debug fault
inbox/details; Cfg owns Common
Configuration/first setup, topology, automatic/manual policy, full schedule,
calibration, maintenance/shutdown, settings, backup/import/reset; Logs owns retained
irrigation/usage/events; History owns Operations filtering/detail/export and distinct
telemetry graph/current/download; Debug owns advanced owner/service diagnostics and
firmware transfer/update. Secondary routes shall preserve legacy functionality,
safety, exact data/export semantics and accessibility, not silently remove features.

- **Origin:** approved IA and workflow relocation
- **Added:** 2026-12-06 · **Changed:** —
- **Trace:** UI-F-004 · UI-F-005 · UI-F-014 · UI-F-018 · UI-F-025
- **Verify:** UI-AC-19 · UI-AC-21 · UI-AC-22 · UI-AC-24 (planned)
- **Task:** GP-29/GP-35
- **Evidence:** —
- **Deprecated by:** —

### UI-F-027 — Hierarchical enable and bounded manual policy  [priority: M · status: planned] {NEW}

The commissioned tree shall retain stable zone binding and grouped PC outlets,
with exactly four line slots per actual PC, never four synthetic global lines.
Discovery/display of multiple PCs shall not imply multi-PC execution support;
unsupported execution shall be unavailable with its capability reason.

Line OFF shall be an effective override for every descendant VC while preserving
each child's configured enable flag and policy. The reviewed scoped transition
shall stop active and cancel queued work belonging to that line, not unrelated work;
this enable mutation is not an exact-operation stop button or queued-cancel shortcut.
Its target/revision, impact, command acceptance, persisted setting and observed
quiescence shall remain distinct, including uncertain failure reconciliation.
Line ON shall only remove that override subject to readiness; it shall not directly
dispatch work, rearm automation, clear the ABORT_ALL latch or overwrite child flags.
VC enable and manual admission shall respect all ancestor overrides and safety gates.
IRG shall obey UI-F-018's separately configured amount/basis/runtime policy, with
no inheritance inferred from automatic moisture/portion mode and no inline editor.

- **Origin:** approved topology, enable and IRG semantics
- **Added:** 2026-12-06 · **Changed:** —
- **Trace:** UI-F-006 · UI-F-007 · UI-F-009 · UI-F-015 · UI-F-016 · UI-F-018 · UI-T-011
- **Verify:** UI-AC-20 (planned)
- **Task:** GP-09/GP-25/GP-29
- **Evidence:** —
- **Deprecated by:** —
