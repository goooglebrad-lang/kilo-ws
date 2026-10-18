# HTTP/JSON API Contract

Two separate host listeners expose the real backend APIs. Both are fixed-route
HTTP/1.1, strict on bodies/headers, with bounded buffers. Mutations return
operation state; malformed input returns `400 {"error":"bad_request"}`; unknown
routes return `404 {"error":"not_found"}`. SSE is chunked `text/event-stream`.

## 1. WC product API — `wc_server` (default port 8080)

Backed by the real S12–S16 primitives (`check_run_c_api`, `query`, `update`).

### Status / devices

- `GET /api/v1/status` → `{"ok":true,"state":"ready","time_valid":true}`
- `GET /api/v1/devices` → `{"devices":[{"id":"ccu","online":true}, ...]}`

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
