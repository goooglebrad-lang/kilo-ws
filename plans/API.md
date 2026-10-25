# HTTP/JSON API Contract

Two separate host listeners expose the real backend APIs. Both are fixed-route
HTTP/1.1, strict on bodies/headers, with bounded buffers. Mutations return
operation state; malformed input returns `400 {"error":"bad_request"}`; unknown
routes return `404 {"error":"not_found"}`. SSE is chunked `text/event-stream`.

## 1. WC product API — `wc_server` (default port 8080)

Backed by the real S12–S16 primitives (`check_run_c_api`, `query`, `update`).

### Status / devices

- `GET /api/v1/status` → `{"ok":true,"state":"ready","time_valid":true,"degraded":false}`
- `GET /api/v1/devices` → `{"devices":[{"id":"ccu","online":true}, ...]}`

### Telemetry / control

Reads are `GET`; all mutations are `POST` (the router matches exact
method+path pairs and CORS advertises only `GET, POST, OPTIONS`, so there is no
`PUT`/`DELETE` and identifiers ride in the JSON body or query string, never in
the path).

- `GET /api/v1/telemetry/current` →
  `{"uptime_s":<n>,"battery_pct":<n|null>,"flow_ml_min":<n|null>,
   "capacity_pct":<n|null>,"valid":{"battery":bool,"flow":bool,"capacity":bool}}`.
  Any reading the host cannot report is `null` (never a fabricated `0`).
- `GET /api/v1/control` →
  `{"mode":"auto|slave|test","pump":{"running":bool,"available":bool},
   "valves":[{"id":<n>,"open":bool,"available":bool}]}`.
- `POST /api/v1/control/mode` — body `{"mode":"auto|slave|test"}` → `200 {"mode":"…"}`
  or `400`.
- `POST /api/v1/control/pump` — body `{"run":bool}` → `200 {"running":bool}` or `400`.
- `POST /api/v1/control/valves` — body `{"id":<n>,"open":bool}` → `200 {"id":<n>,"open":bool}`;
  `400` malformed; `404 {"error":"not_found"}` for an unknown valve id.

### Configuration

- `GET /api/v1/config/watering` →
  `{"mode":"maintenance|portion","humidity_target_pct":<n>,"portion_ml":<n>}`.
- `POST /api/v1/config/watering` — accepts any subset of
  `{mode,humidity_target_pct,portion_ml}`; missing keys keep their value.
  Validation: `humidity_target_pct` 0..100, `portion_ml` > 0 → `200` full object or `400`.
- `GET /api/v1/config/schedule` →
  `{"period":"night|day|allday","start_time":"HH:MM","frequency_times":<n>,
   "frequency_per_days":<n>}`.
- `POST /api/v1/config/schedule` — accepts any subset of
  `{period,start_time,frequency_times,frequency_per_days}`. Validation: `period`
  token; `start_time` exactly `HH:MM` (0..23/0..59); `frequency_times`/`frequency_per_days`
  ≥ 1 → `200` full object or `400`.
- `GET /api/v1/config/lanes` →
  `{"lanes":[{"id":<n>,"valve":"V01"..,"volume_ml":<n>,"time":"HH:MM","status":"ok|partial|full"}]}`.
- `POST /api/v1/config/lanes` — body `{"id":<n>,"volume_ml":<n>,"time":"HH:MM"}`; `id` is
  required; `volume_ml` > 0 and `time` parse per `HH:MM` → `200` updated lane, `400`
  malformed, `404` unknown lane id.
- `GET /api/v1/config/zones` → `{"configured":false,"zones":[]}` (read-only stub;
  full zone editing is out of scope).

### History / logs / export

- `GET /api/v1/history/logs?channel=telemetry|event|checkrun|any&start=<s>&end=<s>&cursor=<n>&limit=<n>`
  → `{"entries":[{"seq","channel","ts_epoch","value","time_valid"}],"next_cursor":<n|null>}`.
  `limit` defaults 16 and is clamped to ≤ 64; `limit=0` → `400`. `next_cursor` is `null`
  when the range is exhausted (the frontend stops paging on `null`).
- `GET /api/v1/history/export?start=<s>&end=<s>&format=csv|json` — bounded serialization
  of the retained ring (≤ 64 slots) as `text/csv`
  (`seq,channel,ts,value,valid\n`) or `application/json` (array of entries). An
  unsupported `format` → `400`. A true streaming exporter is deferred with the real
  SD-backed history.

### SSE

- `GET /api/v1/events` — `text/event-stream`; emits `event: snapshot` carrying the
  full current state on (re)connect, now including `mode` and `watering_active`
  (host-model approximation of `pump_running`).

### System Checks (check-runs)

- `POST /api/v1/check-runs` — body `{"checks":[1,2,3]}`.
  - `201 {"run_id":<n>,"status":"running"}`, or `409 {"error":"busy"}` when a run
    is already active.
- `GET /api/v1/check-runs` — `{"run_id":<n>,"status":"running|completed|incomplete|
  cancelled|idle","planned":[ids],"results":[{"id","pass","skipped","supported"}]}`.
- `POST /api/v1/check-runs/cancel` — `200 {"status":"cancelled"}` or `409`.

### History / telemetry

- `GET /api/v1/history/telemetry?start=<s>&end=<s>&bucket=<s>` →
  `{"bucket_sec":<n>,"uncertain":<n>,"buckets":[{"t","count","gaps","min","max","mean"}]}`.
  Buckets have exact edges `start + i*bucket`; invalid samples show as `gaps`,
  uncertain-time samples are reported separately and never bucketed.

### Updates

- `POST /api/v1/updates/begin` — `{"role":<n>,"version":<n>,"length":<n>,"hash":<n>}`
  → `200 {"status":"staging"}`; `400 {"error":"rejected"}`; `409 {"error":"unavailable"}`
  for a non-updatable role.
- `POST /api/v1/updates/chunk` — raw image bytes as the body →
  `200 {"received":<n>}`.
- `POST /api/v1/updates/activate` — finalize + activate → `200 {"status":"active"}`;
  `400 {"error":"hash_mismatch"}`; `400 {"error":"incomplete"}`.

### SSE

- `GET /api/v1/events` — `text/event-stream`; emits `event: snapshot` carrying the
  full current state on (re)connect.

## 2. Simulator API — `sim_server` (default port 8081)

Host-only; ground truth is separate from the WC listener.

- `GET /api/v1/world` → `{"tank_l":<ml>,"outflow_ml":<n>,"pulses":<n>,"residual_ml":<n>}`
- `POST /api/v1/world` — `{"tank_add_l":<ml>}` (model edit) → `{"ok":true}`
- `POST /api/v1/faults` — `{"scope":0..3,"id":0..7,"active":bool}` → `{"active":bool}`
- `POST /api/v1/control` — `{"action":"pause|resume|step|reset|speed","speed":<milli>}`
  → `{"paused":bool,"speed":<milli>}`
- `GET /api/v1/engine` → `{"now_us":<n>,"paused":bool,"generation":<n>,"steps":<n>}`
- `POST /api/v1/scenarios/run` → `{"ok":bool,"id":"builtin-reach"}`

## 3. Conventions

- Same-origin mutations; no wildcard CORS; no password (per requirements).
- Bounded body (`IRR_HTTP_MAX_BODY = 4096`), header line, path and query limits are
  enforced in `shared/net/http.h`.
- No simulator mutation route ever appears in a target image (verified by the S18
  route-exclusion report).
