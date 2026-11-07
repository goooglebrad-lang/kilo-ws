# WebUI Update Plan

Rebuild `webui/` so it satisfies `requirements/input_documents/webui.md` (5 top-level sections) and
`requirements/input_documents/ui_draft.md` (Screen A dashboard + Screen B watering configuration),
extend the WC host API so the UI is functional end-to-end, and add UI acceptance tests.

## Context

The current `webui/` (`index.html`, `app.js`, `style.css`) is a developer/API-debug page:
five `<section>` blocks (Status, Devices, System Checks, Telemetry, Update) that render raw
`<dl>` dumps and a telemetry `<table>`. No navigation, dashboard, control, configuration,
logs/export, or charts.

The WC API (`controllers/wc/api/wc_api.c`) is a host stub: `/status` returns hardcoded
`state:"ready"`, `/devices` returns all `online:true`. It exposes no environmental/power
readings, no pump/valve state, no control, no schedule, no zone config, no history logs,
and no export.

## Locked decisions

1. **Scope** — Frontend + WC host API + UI tests.
2. **UI tests** — Playwright (Node + Playwright) is the target, but Node is currently
   absent (`which node` returns nothing). Playwright is a documented prerequisite; if Node
   cannot be installed, the SC59/SC60/SC79–SC84 browser gates stay open in
   `docs/blocked-features.md` and coverage falls back to the C integration tests
   (`tests/integration/test_wc_api.c`, `test_concurrent.c`) plus manual `file://` checks.
3. **Language** — English UI; Russian strings from `ui_draft.md` kept in an i18n dictionary
   (`en` + `ru`).
4. **No build step** — vanilla HTML/CSS/JS; ordered classic `<script>` tags (NOT ES modules,
   which are CORS-blocked under `file://`).
5. **HTTP constraints (verified in `shared/net/http.c`)** — the router matches exact
   `method`+`path` pairs only (no path parameters); CORS advertises `GET, POST, OPTIONS`
   with `Content-Type` allowed. Therefore **all mutations use `POST`** and identifiers go in
   the JSON body or query string, never in the path. No `PUT`/`DELETE`.
6. **Host model, not device reads** — the new state is an in-memory host representation of
   the WC CCU (single-tenant, seeded defaults), consistent with the existing stub. On
   target, values the CCU cannot report are `null`/`unknown`, never fabricated. Persistence
   of watering config via `config_store` is a follow-up (this milestone keeps it in RAM).

## Target frontend structure

Five top-level sections via a single-page hash router (keeps `file://` support):

- **Dashboard** = ui_draft Screen A (Status Card, Debug Panel, Log List).
- **Control** = webui.md Control (mode AUTO/SLAVE/TEST, pump toggle, valve toggles).
- **Diagnostics** = webui.md Diagnostics (health overview, check-run controls + report,
  error logs).
- **Configuration** = ui_draft Screen B (watering mode selector, schedule settings, lane
  cards) + webui.md zone configuration (read-only topology, "unconfigured" flag).
- **History** = webui.md History (telemetry canvas chart, logs with cursor pagination,
  CSV/JSON export).

```
webui/
  index.html                     # shell: header, nav, section containers, footer
  style.css                      # design system: grid, cards, status colors, responsive
  js/
    api.js                       # fetch helpers, API base, error handling
    i18n.js                      # en/ru dictionaries + t(key)
    state.js                     # app state + SSE snapshot polling
    components/
      header.js                  # DashboardHeader: brand + connection + device status
      status-card.js             # StatusCard: uptime, battery, flow, capacity
      debug-panel.js             # DebugPanel: expand/collapse + navigate to Diagnostics
      log-list.js                # LogList: scrollable timestamp/lane/volume/status table
      watering-mode.js           # WateringModeSelector: maintenance/portion radios
      schedule.js                # ScheduleSettings: period/time/frequency
      lane-control.js            # LaneControl: per-lane cards
      help-popover.js            # HelpPopover: contextual help
      chart.js                   # lightweight Canvas chart (no server rendering)
    sections/
      dashboard.js  control.js  diagnostics.js  configuration.js  history.js
    app.js                       # router + boot + SSE wiring
```

## WC host API implementation plan

### 7.1 Host model state (`wc_api.c`)

Extend the file-scope singleton with an in-memory host model alongside the existing
`media/store/history/update/time_valid` fields. Defaults are seeded in `irr_wc_api_init`.

```c
#define IRR_WC_MAX_VALVES 4u
#define IRR_WC_MAX_LANES  8u

typedef struct {
    uint8_t valve_id[IRR_WC_MAX_VALVES];
    uint8_t open[IRR_WC_MAX_VALVES];
    uint8_t available[IRR_WC_MAX_VALVES];
    uint8_t valve_count;
} wc_valves_t;

typedef struct {
    uint32_t id;            /* 1-based */
    char     valve[4];      /* "V01".."V08" */
    int32_t  volume_ml;
    char     time[6];       /* "HH:MM" */
    uint8_t  status;        /* 0 ok, 1 partial, 2 full */
} wc_lane_t;

typedef struct {
    int64_t uptime_s;
    int32_t battery_pct;    bool battery_valid;
    int32_t flow_ml_min;    bool flow_valid;
    int32_t capacity_pct;   bool capacity_valid;

    uint8_t mode;           /* 0 auto, 1 slave, 2 test */
    bool    pump_running;
    bool    pump_available;
    wc_valves_t valves;

    uint8_t watering_mode;  /* 0 maintenance, 1 portion */
    int32_t humidity_target_pct;
    int32_t portion_ml;

    uint8_t period;         /* 0 night, 1 day, 2 allday */
    char    start_time[6];  /* "HH:MM" */
    int32_t freq_times;
    int32_t freq_per_days;

    wc_lane_t lanes[IRR_WC_MAX_LANES];
    uint32_t  lane_count;

    bool degraded;
} wc_host_model_t;
```

### 7.2 Endpoint set (additions/extensions to `g_routes`)

All mutations are `POST`; reads are `GET`. No path parameters. New routes reuse the
existing `query_int` helper plus a new `query_str`/`query_u32` helper for `channel`,
`format`, `cursor`, `limit`.

| Route | Status | Body / query | Response |
| --- | --- | --- | --- |
| `GET /api/v1/status` | extend | — | add `degraded:bool` to existing `{ok,state,time_valid}` |
| `GET /api/v1/telemetry/current` | new | — | `{uptime_s,battery_pct,flow_ml_min,capacity_pct,valid:{...}}` |
| `GET /api/v1/control` | new | — | `{mode,pump:{running,available},valves:[{id,open,available}]}` |
| `POST /api/v1/control/mode` | new | `{"mode":"auto\|slave\|test"}` | `200 {mode}` / `400` |
| `POST /api/v1/control/pump` | new | `{"run":bool}` | `200 {running}` |
| `POST /api/v1/control/valves` | new | `{"id":1,"open":bool}` | `200 {id,open}` / `400`/`404` |
| `GET /api/v1/config/watering` | new | — | `{mode,humidity_target_pct,portion_ml}` |
| `POST /api/v1/config/watering` | new | `{mode,humidity_target_pct,portion_ml}` | `200 {…}` / `400` |
| `GET /api/v1/config/schedule` | new | — | `{period,start_time,frequency_times,frequency_per_days}` |
| `POST /api/v1/config/schedule` | new | `{period,start_time,frequency_times,frequency_per_days}` | `200 {…}` / `400` |
| `GET /api/v1/config/lanes` | new | — | `{lanes:[{id,valve,volume_ml,time,status}]}` |
| `POST /api/v1/config/lanes` | new | `{"id":1,"volume_ml":20,"time":"18:05"}` | `200 {…}` / `400`/`404` |
| `GET /api/v1/config/zones` | new | — | `{configured:false,zones:[]}` (read-only stub) |
| `GET /api/v1/check-runs` | keep | — | already returns `run_id/status/planned/results`; no `{id}` variant (single in-memory run, no run-history store) |
| `GET /api/v1/history/logs` | new | `?channel=telemetry\|event\|checkrun\|any&start=&end=&cursor=&limit=` | `{entries:[{seq,channel,ts_epoch,value,time_valid}],next_cursor:<n\|null>}` |
| `GET /api/v1/history/export` | new | `?start=&end=&format=csv\|json` | bounded CSV/JSON of the retained ring |
| `GET /api/v1/events` | extend | — | snapshot adds `mode`, `watering_active` |

### 7.3 Handler notes (parse → validate → respond)

- **Input parsing** uses `irr_json_reader_t` exactly as `handle_checkrun_start` does:
  `irr_json_begin_object` → `irr_json_next_key` loop → `irr_json_read_int/bool/string`
  → `irr_json_skip_value` for unknown keys → `irr_json_end_object`. Malformed input →
  `400 {"error":"bad_request"}`.
- **Validation rules** (each returns `400`):
  - `mode` ∈ `auto|slave|test`; `watering_mode` ∈ `portion|maintenance`;
    `period` ∈ `night|day|allday`.
  - `humidity_target_pct` 0..100; `portion_ml` > 0; `volume_ml` > 0;
    `freq_times` ≥ 1; `freq_per_days` ≥ 1.
  - `start_time`/`time` match `HH:MM` (`sscanf("%2u:%2u")` with 0..23 / 0..59 bounds).
  - valve/lane `id` must be in `[1, count]` else `404 {"error":"not_found"}`.
- **Reused primitives**: `GET /history/logs` and `/history/export` call `irr_query_range`
  (`shared/data/query.h`) with a channel filter + cursor + limit (bounded, e.g. limit ≤ 64)
  over `g_wc.history`. `GET /check-runs` already lists `planned`/`results` via the
  `check_run_c_api.h` bridge; no change needed.
- **JSON writing** uses `irr_json_writer_t` into a fixed stack buffer (e.g. `char buf[2048]`)
  and `irr_json_w_null` for invalid readings; overflow sets `w.overflow` (guard before
  responding).
- **`/history/export`** serializes the retained ring (≤ 64 slots) as `format=csv`
  (`seq,channel,ts,value,valid\n`) or `format=json` (array of entries); Content-Type
  `text/csv` / `application/json`, Content-Length bounded. A true streaming exporter is
  deferred with the real SD-backed history.

### 7.4 Route table and header

- Append the new routes to `g_routes` in `wc_api.c` (only `GET`/`POST` entries).
- No public header change needed; state stays file-scope. If tests need to seed valves/lanes,
  they drive `POST` routes (or defaults are seeded in `init`), avoiding new public functions.

### 7.5 Tests

- `tests/integration/test_wc_api.c` — add cases per route: happy path (GET returns seeded
  shape), each mutation returns `200` + echoed state and a follow-up GET reflects it, each
  validation failure returns `400`, unknown valve/lane id returns `404`, and `history/logs`
  pagination returns a `next_cursor` (seed telemetry/event samples via
  `irr_wc_api_append_telemetry`).
- `tests/integration/test_concurrent.c` — add one case confirming a `POST /control/mode`
  and `POST /check-runs` serialize without corrupting state (reuse existing concurrency
  harness).
- `tests/unit/` — add JSON parse/write boundary tests for the new handlers if new helpers
  (`query_str`, `HH:MM` parser) are introduced; otherwise reuse existing `test_http.c` /
  `test_json` coverage patterns.
- Register any new C unit test via `irr_add_unit_test` in `tests/CMakeLists.txt`.

## Ordered tasks (detailed)

Tasks are ordered; backend (B) tasks are independent of frontend (F) tasks once the API
contract in §7.2 is frozen. Each task lists files, concrete steps, and a verify command.

### Phase B — WC host API

#### B1. Add host model state and helpers
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** define `IRR_WC_MAX_VALVES 4u`, `IRR_WC_MAX_LANES 8u` and the `wc_valves_t`,
  `wc_lane_t`, `wc_host_model_t` structs exactly as in §7.1. Add a `wc_host_model_t model;`
  field to the existing `wc_state_t`. Add string↔enum helpers (file-scope `static`):
  `mode_str`/`mode_from_str` (`auto|slave|test`), `watering_mode_str`/`watering_mode_from_str`
  (`maintenance|portion`), `period_str`/`period_from_str` (`night|day|allday`),
  `lane_status_str` (`ok|partial|full`), and `parse_hhmm(const char*, int *hh, int *mm)`
  (accepts exactly `HH:MM`, 0..23 / 0..59). Add `query_str(const irr_http_request_t *req,
  const char *key, char *out, size_t n)` mirroring the existing `query_int` loop, and
  `channel_from_str` (`telemetry|event|checkrun|any` → `IRR_HISTORY_CH_*`/`IRR_QUERY_CHANNEL_ANY`).
- **Verify:** `cmake --build build/host --parallel -DIRR_WARNINGS_AS_ERRORS=ON` passes with
  no new warnings.

#### B2. Seed defaults in `irr_wc_api_init`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** in `irr_wc_api_init`, after existing init, seed `g_wc.model` with host defaults
  (host representation, not device reads): `uptime_s=1296000`, `battery_pct=68` valid,
  `flow_ml_min=750` valid, `capacity_pct=92` valid; `mode=auto`, `pump_running=false`,
  `pump_available=true`; 4 valves `id 1..4`, `open=false`, `available=true`; `watering_mode=
  portion`, `humidity_target_pct=40`, `portion_ml=50`; `period=night`, `start_time="18:05"`,
  `freq_times=1`, `freq_per_days=2`; two lanes (`{1,"V01",20,"18:05",partial}` and
  `{2,"V02",15,"18:05",partial}`); `degraded=false`.
- **Verify:** existing tests still pass (`ctest -L unit`), confirming no init regression.

#### B3. Extend `/status` and `/events`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** in `handle_status`, append `"degraded":` + `irr_json_w_bool(&w, g_wc.model.degraded)`
  before `obj_end`. In `handle_events`, append `"mode"` (from `mode_str`) and
  `"watering_active"` (`= g_wc.model.pump_running`, host-model approximation) to the snapshot
  JSON before `irr_http_sse_send`.
- **Verify:** `ctest -L integration` — existing `test_status`/`test_sse_resnapshot` substrings
  (`"ok":true`, `"state":"ready"`, `event: snapshot`) still match.

#### B4. `GET /api/v1/telemetry/current`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** new `handle_telemetry_current`: write `{uptime_s, battery_pct, flow_ml_min,
  capacity_pct, valid:{battery, flow, capacity}}`. Emit `irr_json_w_null` for any reading whose
  `*_valid` is false. Use a `char buf[512]` writer; guard `w.overflow` before `respond_json_body`.
- **Verify:** add an integration assertion that a seeded default returns `"battery_pct":68`.

#### B5. `GET /api/v1/control`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** new `handle_control`: write `{mode, pump:{running, available},
  valves:[{id, open, available}]}` from `g_wc.model`. Use a `char buf[1024]` writer.
- **Verify:** integration assertion `"mode":"auto"` and at least one valve `id` present.

#### B6. `POST /api/v1/control/mode`, `/control/pump`, `/control/valves`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** three handlers following `handle_checkrun_start` parsing style.
  - `handle_control_mode`: parse `mode` string; reject unknown → `400`; store
    `g_wc.model.mode`; respond `200 {"mode":"…"}`.
  - `handle_control_pump`: parse `run` bool; store `g_wc.model.pump_running`; respond
    `200 {"running":bool}`.
  - `handle_control_valves`: parse `id` int + `open` bool; find `id` in
    `[1, valve_count]` else `404 {"error":"not_found"}`; store; respond `200 {"id":n,"open":b}`.
- **Verify:** integration: set `mode=test`, then GET `/control` shows `"mode":"test"`;
  unknown `id` returns `404`; malformed JSON returns `400`.

#### B7. `GET`/`POST /api/v1/config/watering`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** `handle_config_watering_get` writes `{mode, humidity_target_pct, portion_ml}`.
  `handle_config_watering_post` parses the same fields (any subset; missing keys keep current
  value), validates (`watering_mode` ∈ maintenance/portion; `humidity_target_pct` 0..100;
  `portion_ml` > 0), mutates, responds `200` with the full updated object.
- **Verify:** integration: POST `{"mode":"maintenance","humidity_target_pct":55}` → GET
  reflects both; `humidity_target_pct:101` → `400`.

#### B8. `GET`/`POST /api/v1/config/schedule`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** `handle_config_schedule_get` writes `{period, start_time, frequency_times,
  frequency_per_days}`. `handle_config_schedule_post` parses/validates (`period` ∈
  night/day/allday; `start_time` via `parse_hhmm`; `frequency_times` ≥ 1;
  `frequency_per_days` ≥ 1), mutates, responds `200` full object.
- **Verify:** integration: POST valid schedule → GET reflects; `start_time:"25:00"` → `400`.

#### B9. `GET`/`POST /api/v1/config/lanes` and `GET /api/v1/config/zones`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** `handle_config_lanes_get` writes `{lanes:[{id, valve, volume_ml, time, status}]}`.
  `handle_config_lanes_post` parses `id`, `volume_ml` (>0), `time` (`parse_hhmm`); find lane
  by `id` else `404`; mutate; respond `200` with the updated lane. `handle_config_zones`
  responds `200 {"configured":false,"zones":[]}` (read-only stub; full zone editing is out of
  scope).
- **Verify:** integration: POST lane `{id:1,volume_ml:25}` → GET shows 25; unknown id → `404`.

#### B10. `GET /api/v1/history/logs`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** `handle_history_logs`: parse `channel` (default `any`), `start`/`end` (default whole
  ring), `cursor` (default 0), `limit` (default 16, clamp ≤ 64). Call `irr_query_range(&g_wc.
  history, channel, start, end, cursor, samples, limit, &next)`. Write
  `{entries:[{seq, channel, ts_epoch, value, time_valid}], next_cursor}` where `next_cursor`
  is `irr_json_w_null` when the range is exhausted, else the returned cursor. Map channel
  number back to string via `channel_str`.
- **Verify:** integration: seed event/telemetry via `irr_wc_api_append_telemetry`; assert
  `next_cursor` and `entries` counts; `limit=0` → `400`.

#### B11. `GET /api/v1/history/export`
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** `handle_history_export`: parse `start`/`end`/`format` (default `csv`). Iterate
  `irr_query_range` to exhaustion over the ring; serialize CSV
  (`seq,channel,ts,value,valid\n`) or JSON (array of `{seq,channel,ts_epoch,value,time_valid}`)
  into a bounded buffer. Respond with Content-Type `text/csv` or `application/json`.
  Unsupported `format` → `400`. (Bounded to the ≤64-slot ring; true streaming is deferred.)
- **Verify:** integration: `format=json` returns an array; `format=xml` → `400`.

#### B12. Register routes
- **Files:** `controllers/wc/api/wc_api.c`.
- **Do:** append the new `GET`/`POST` entries to `g_routes` (order does not matter — exact
  match). Do not add `PUT`/`DELETE`. Reconfirm the existing `query_int` still used by
  telemetry/history.
- **Verify:** full rebuild + `ctest -L integration` (no 404 for new routes).

#### B13. Backend tests (integration + concurrency + unit)
- **Files:** `tests/integration/test_wc_api.c`, `tests/integration/test_concurrent.c`,
  `tests/unit/` (new `test_wc_api_json.c` if helpers warrant), `tests/CMakeLists.txt`.
- **Do:** add cases per §7.5: per-route happy path, mutation→GET round-trip, every `400`
  validation path, `404` unknown valve/lane, `history/logs` pagination `next_cursor`, and one
  concurrency case (`POST /control/mode` racing `POST /check-runs`). Unit-test `parse_hhmm`,
  `query_str`, and the string↔enum mappers at boundaries. Register new C unit via
  `irr_add_unit_test`.
- **Verify:** `ctest --test-dir build/host -L unit --output-on-failure` and
  `ctest --test-dir build/host -L integration --output-on-failure`.

#### B14. Document the API
- **Files:** `docs/API.md`.
- **Do:** add the §7.2 route/schema table and validation rules to the WC API section;
  mark mutations as `POST`-only and note the no-path-parameter constraint.
- **Verify:** proofread against `g_routes` (no doc-vs-code drift).

### Phase F — Frontend

#### F1. Shell + navigation (`index.html`)
- **Files:** `webui/index.html`.
- **Do:** replace the five debug `<section>`s with: a `<header>` (brand + `#status-line`
  connection text + `#device-status`), a `<nav>` with five `<a href="#dashboard|control|
  diagnostics|configuration|history">` links (plus matching `<section id=…>` elements), a
  `<footer id="footer-ts">`. Keep `<meta viewport>`, `role="status"`/`aria-labelledby` on
  sections, and load scripts as ordered classic tags (no `type="module"`): `i18n.js`,
  `api.js`, `state.js`, component files, section files, then `app.js`.
- **Verify:** open `webui/index.html` via `file://` in a browser — header, nav, and five
  empty section shells render; no console errors.

#### F2. `api.js` (fetch layer)
- **Files:** `webui/js/api.js`.
- **Do:** expose `const API = "http://127.0.0.1:8080/api/v1";`,
  `async function getJson(path)`, `async function postJson(path, body)` (sets
  `Content-Type: application/json`, returns parsed JSON or throws on non-2xx with the error
  text), and a `setStatus`/`setDevices`-agnostic error reporter. Replace the ad-hoc fetches in
  the old `app.js`.
- **Verify:** a temporary `getJson("/status")` console call resolves.

#### F3. `i18n.js`
- **Files:** `webui/js/i18n.js`.
- **Do:** define `I18N = { en: {...}, ru: {...} }` with keys for brand, section names, field
  labels, status words (`OK/Warn/Error`, `online/offline`, `unknown/unavailable`), and the
  Russian strings from `ui_draft.md` (`Виды полива`, `Порционный полив`, `Изменить настройку`,
  `Переход в отд. страницу`). Expose `t(key)` reading a `currentLocale` (default `en`) and a
  `setLocale(l)`.
- **Verify:** `t("brand")` returns the English brand; no missing-key exceptions for keys used
  by other files.

#### F4. `state.js` (shared state + SSE)
- **Files:** `webui/js/state.js`.
- **Do:** hold `state = { status, telemetry, control, config, checkrun, logs }`; `subscribe(fn)`
  notifies listeners on change; `connectSSE()` opens `/events`, updates `status`, and on
  `error`/`close` schedules a reconnect in 2 s (port the existing `connectSSE` behavior, one-shot
  snapshot semantics preserved).
- **Verify:** with `wc_server` running, `state.status` updates after connect.

#### F5. `app.js` (router + boot)
- **Files:** `webui/js/app.js`.
- **Do:** hash router that shows only the section matching `location.hash` (default
  `#dashboard`); call `loadDashboard()/loadControl()/…` on activation; `updateFooterTs()`
  renders current `DD/MM/YY HH:MM` into the footer; boot: `connectSSE()` + initial loads.
- **Verify:** navigating between hashes swaps visible sections; footer shows a timestamp.

#### F6. Header component
- **Files:** `webui/js/components/header.js`.
- **Do:** `renderHeader()` fills `#status-line` (Connected/Unreachable from `state.status`)
  and `#device-status` (three-state `OK/Warn/Error` dot + text, driven by `state.status.
  degraded`/devices). Status text is independent of color (a11y).
- **Verify:** header updates on SSE snapshot; text present even without CSS.

#### F7. Dashboard section
- **Files:** `webui/js/components/status-card.js`, `debug-panel.js`, `log-list.js`,
  `webui/js/sections/dashboard.js`.
- **Do:** `dashboard.js` fetches `/telemetry/current` (Status Card: uptime, battery bar,
  flow, capacity), `/status` (Debug Panel: expand/collapse + "navigate to Diagnostics" link),
  and `/history/logs?channel=any&limit=20` (Log List: scrollable table `timestamp/lane/volume/
  status`, color-coded, "show more" via cursor). Render "unknown/unavailable" for invalid
  readings.
- **Verify:** seeded defaults (battery 68%, flow 750, capacity 92) appear; invalid reading
  renders "unavailable", not "0".

#### F8. Control section
- **Files:** `webui/js/sections/control.js`.
- **Do:** mode radio group (`AUTO/SLAVE/TEST`) → `POST /control/mode`; pump toggle →
  `POST /control/pump`; per-valve open/close buttons → `POST /control/valves`. Re-render from
  `GET /control` after each mutation and on SSE.
- **Verify:** toggling a valve round-trips through the API and persists on refresh.

#### F9. Diagnostics section
- **Files:** `webui/js/sections/diagnostics.js`.
- **Do:** health overview from `/status` + `/devices`; check-run form (IDs) → `POST
  /check-runs`, `GET /check-runs` report (status/planned/results), `POST /check-runs/cancel`
  with BUSY handling; error logs from `/history/logs?channel=event`.
- **Verify:** starting a run shows `run_id`+status; cancel returns `cancelled`.

#### F10. Configuration section
- **Files:** `webui/js/components/watering-mode.js`, `schedule.js`, `lane-control.js`,
  `help-popover.js`, `webui/js/sections/configuration.js`.
- **Do:** `watering-mode.js` radios (`maintenance` ↔ `portion`) + humidity target (0..100) +
  portion amount (ml) → `POST /config/watering`. `schedule.js` period radios (Night/Day/All
  Day) + start time (`<input type="time">`) + frequency `times`/`per days` → `POST
  /config/schedule` (period/time only applies per ui_draft). `lane-control.js` cards per lane
  (valve id, volume, time, status) → `POST /config/lanes`. `help-popover.js` renders the ❓
  help text from `i18n`. Zones shown read-only from `GET /config/zones`.
- **Verify:** changing mode/amount and a lane volume round-trips; help popover shows text.

#### F11. History section
- **Files:** `webui/js/components/chart.js`, `webui/js/sections/history.js`.
- **Do:** `chart.js` draws `/history/telemetry` buckets on a `<canvas>` (min/max/mean, gaps
  shown as breaks, no lines across missing data); `history.js` shows the log list with
  cursor "next" paging and CSV/JSON export links hitting `/history/export`.
- **Verify:** seeded buckets render with visible mean values; export link downloads CSV/JSON.

#### F12. Styling + accessibility
- **Files:** `webui/style.css`.
- **Do:** two-column grid on Dashboard (Status Card left, Debug Panel right), single-column
  elsewhere; bordered cards with subtle shadow; status colors green/yellow/red plus text
  labels; responsive `@media` breakpoints (desktop/tablet/mobile); `:focus-visible` outline;
  ensure every control has a `<label>`/`aria-label` and status is text-not-color-only.
- **Verify:** resizing to mobile width keeps sections usable; keyboard Tab order is sane.

#### F13. UI acceptance tests (Playwright + fallback)
- **Files:** `webui/package.json`, `webui/playwright.config.js`, `webui/tests/*.spec.js`,
  `docs/blocked-features.md`.
- **Do:** add a minimal Playwright project (Chromium) with specs mapping SC59/SC60 and
  SC79–SC84 to browser cases (two clients + SSE reconnect; simulator with WC off; check-run
  lifecycle; telemetry chart gaps; long-history/export pagination). If Node cannot be
  installed, record SC59/SC60/SC79–SC84 as open gates in `docs/blocked-features.md` and rely
  on the C integration suite + manual `file://` checks.
- **Verify:** if Node present, `npx playwright test` passes; else the fallback is documented.

#### F14. Docs
- **Files:** `README.md`, `docs/implementing.md`.
- **Do:** update README manual-run section to describe the five UI sections and new routes;
  append the implementation record to `docs/implementing.md`.
- **Verify:** README commands match actual behavior.

### Cross-cutting

- After B14 and F12 are done, run the full validation commands in the next section and update
  `docs/API.md` if any schema drifted during implementation.

## Validation

- `cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug -DIRR_WARNINGS_AS_ERRORS=ON`
- `cmake --build build/host --parallel`
- `ctest --test-dir build/host -L unit --output-on-failure`
- `ctest --test-dir build/host -L integration --output-on-failure`
- Manual: `./build/host/bin/wc_server 8080`, open `webui/index.html` via `file://`; verify
  all five sections, status colors, keyboard nav, live SSE snapshot, and that `POST`
  mutations round-trip.
- If Node is installed: run Playwright specs for SC59/SC60 and SC79–SC84; otherwise record
  them as open gates.

## Risks / scope notes

- The host API stays a stub; new control/config endpoints are host-model representations,
  not real device reads. Values must degrade to `null`/`unknown`, honoring the
  "no fabricated data" invariant.
- Zone configuration full editing is out of scope (matches the plan's
  explicit-unconfigured-binding requirement); only read-only topology + flag.
- `file://` + ordered classic scripts required; no ES modules or build step.
- No path-parameter routing; all identifiers ride in the JSON body or query string.
- SSE is a one-shot snapshot in the host stub, not a persistent stream; live refresh is a
  frontend reconnect/poll concern (already reconnects every 2 s).
- Backend tasks 1–6 are independent of frontend tasks 7–13 once the contract in
  `docs/API.md` is frozen; they can be split across two implementation agents.
