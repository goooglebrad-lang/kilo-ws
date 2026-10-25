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

### Topology (configurable device tree)

A separate in-memory model — one mandatory WC, a list of PCs (seeded with one),
each with exactly four irrigation lines, each line holding 0–30 VCs — with
per-object named faults and a derived hydraulic-pressure pass. All mutations are
`POST` and identifiers ride in the JSON body (the router is exact method+path, so
there are no path parameters). `GET /topology` recomputes pressure before
serializing; per-object mutations recompute it too.

- `GET /api/v1/topology` → full tree (schema below).
- `POST /api/v1/topology/settings` — `{"physical_sim":bool}` → `200 {"physical_sim":bool}`.
- `POST /api/v1/topology/wc` — any subset of WC props (schema below) → `200 {"wc":{...}}` / `400`.
- `POST /api/v1/topology/pc` — `{"pc":<n>,...props}` → `200 {"pc":{...}}` / `400` / `404`.
- `POST /api/v1/topology/line` — `{"pc":<n>,"line":<n>,"valve_open":bool,"fault_break":bool}` → `200 {"line":{...}}` / `400` / `404`.
- `POST /api/v1/topology/vc` — `{"pc":<n>,"line":<n>,"vc":<n>,...props}` → `200 {"vc":{...}}` / `400` / `404`.
- `POST /api/v1/topology/vc/add` — `{"pc":<n>,"line":<n>}` → `200 {"vc":{...}}` / `400` when the line already has 30 VCs.
- `POST /api/v1/topology/vc/remove` — `{"pc":<n>,"line":<n>,"vc":<n>}` → `200 {"ok":true}` / `404`; renumbers the remaining VCs to 1..n.
- `POST /api/v1/topology/save` — `{}` → `200 {"ok":true}` / `500` (writes the fixture file).
- `POST /api/v1/topology/load` — `{}` → `200 {"ok":true}` / `400` (replaces in-memory state from the fixture file).

Validation: `pc`/`line`/`vc` ids are 1-based and in range; the PC `pressure_pa`
(setpoint) and the WC `tank_water_ml`/`tank_capacity_ml` are ≥ 0; `moisture_pct`
is 0..100; `address` ≥ 1. Unknown/duplicate/out-of-range fields → `400`.

The fixture is `configs/simui_topology.json` (CWD-relative default, overridable:
`irr_sim_api_set_fixture_path()` for embedders, or the server's
`--fixture <path>` argument). It is written with direct file I/O, not the HTTP
body, so it is not subject to `IRR_HTTP_MAX_BODY`. `irr_sim_api_init` loads it
when present and falls back to the default topology otherwise; `POST /control`
`{"action":"reset"}` resets the topology to defaults (Load is the explicit
fixture action).

#### Topology GET schema (also the fixture file format)

```json
{
  "physical_sim": true,
  "wc": { "serial":"WC-0001", "irrigation_active":false,
          "datetime":{"y":2026,"mo":10,"d":25,"h":9,"mi":0,"s":0},
          "schedule":{"start_min":0,"duration_min":0},
          "tank_water_ml":50000, "tank_capacity_ml":50000,
          "faults":{"rs485":false,"config_flash":false,"oled":false,"buzzer":false} },
  "pcs": [ { "id":1, "serial":"PC-0001", "address":2, "pump_on":false,
             "pressure_pa":200000,
             "faults":{"leak":false,"config_storage":false,"pump":false,
                       "valve":false,"water_meter":false,"rs485":false},
             "lines":[ { "id":1, "valve_open":false, "fault_break":false,
                         "vcs":[ { "id":1, "serial":"VC-0001", "light_lux":0,
                                    "temp_mc":22000, "moisture_pct":30,
                                    "pressure_pa":0, "pressure_valid":true,
                                    "faults":{"valve":false,"pressure_sensor":false,
                                              "temp":false,"light":false} } ] } ] } ]
}
```

`temp_mc` is milli-°C and `pressure_pa`/`light_lux`/`tank_*_ml` are integer-scaled
(the bounded JSON writer has no float type). A VC's `pressure_pa`/`pressure_valid`
are derived, recomputed on every read and after every mutation; the master toggle
is `physical_sim`.

## 3. Conventions

- Same-origin mutations; no wildcard CORS; no password (per requirements).
- Bounded body (`IRR_HTTP_MAX_BODY = 4096`), header line, path and query limits are
  enforced in `shared/net/http.h`.
- No simulator mutation route ever appears in a target image (verified by the S18
  route-exclusion report).
