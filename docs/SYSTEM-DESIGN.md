# System Design (Internals)

This document is the **internals deep-dive** for the irrigation stack. It is the
companion to [`docs/ARCHITECTURE.md`](ARCHITECTURE.md), which owns the top-down
shape of the system. The split is deliberate:

- **[`docs/ARCHITECTURE.md`](ARCHITECTURE.md)** — layering and dependency
  direction, language split, the four MCU roles and deployment, time model,
  determinism and invariants, per-controller behavior, the RS-485 wire protocol
  and command-processing pipeline, the storage stack shape, simulation
  architecture, build model and the S39 requirements.
- **This document** — the internals those overviews point into: how the shared C
  core is composed (module inventory + reuse matrix), what each persistence
  service guarantees, diagnostics, operational aspects, and the procedure for
  extending the system.

Canonical references (authoritative for details these docs summarize):
[`docs/MODULES.md`](MODULES.md) (module public APIs),
[`docs/STORAGE.md`](STORAGE.md) (on-media byte layouts),
[`docs/API.md`](API.md) (HTTP/JSON/SSE routes),
[`docs/FILE-INDEX.md`](FILE-INDEX.md) (file map),
[`docs/TESTING.md`](TESTING.md) (test map).

> When an API, file or format changes, update the canonical reference first and
> keep the summaries here consistent.

## 1. Shared-source composition

Every role (and the simulator) links the same portable C11 library `irr_shared_c`.
Nothing in `shared/` is reimplemented per role; the controllers differ only in
which primitives they compose. The dependency direction and language split are
in [`ARCHITECTURE.md`](ARCHITECTURE.md) §2–§3; this section is the per-module
inventory and the "who links what" matrix.

### 1.1 `shared/comm/` — transport, codec and protocol

| Module | Files | Responsibility |
| --- | --- | --- |
| CRC | `crc24.{h,c}`, `hash.{h,c}` | CRC-24/OpenPGP (`0x21CF02`), CRC-32/IEEE (`0xCBF43926`), streaming hash |
| Codec | `codec.{h,c}`, `codec_json.{h,c}`, `message.h` | Versioned packed binary codec + JSON golden-vector codec + message catalog (COM-T-006) |
| JSON | `json.{h,c}` | Bounded writer and strict parser, no heap |
| Link | `link.{h,c}` | Framed point-to-point link, sessions, dedup, leases (COM-T-005) |
| Bus | `transport.{h,c}`, `bus_byte_link.{h,c}` | In-memory virtual bus with corruption injection; byte-link over the bus |
| Stream | `stream_parser.{h,c}` | Incremental byte-stream framer (idle-gap delimiter, resync) |
| Runtime | `node_runtime.{h,c}`, `master_runtime.{h,c}` | Portable node command loop; master encode/queue/decode loop |
| Discovery | `discovery.{h,c}` | Bus discovery + collision-resolving address assignment (COM-T-007) |
| Bus service | `bus_service.{h,c}`, `pc_status_poll.{h,c}` | Bounded master-side transactions; correlated PC_STATUS polling (COM-T-009) |
| Identity | `node_identity.{h,c}` | Per-node serial/role/address record in reserved flash (COM-T-010) |
| Budget | `wire_budget.{h,c}` | Wire byte-budget computation (COM-T-011) |
| CLI | `cli.h` | Standalone diagnostic CLI contract (header only) |

### 1.2 `shared/control/` — control primitives

`time` (two clocks), `units` (checked scaled arithmetic), `event` (deterministic
total order), `command` (bounded queue), `zone`/`operation` (stable identity),
`budget` (RAM tank/reservation/rolling cap), `clock_authority` (UTC/offset/
holdover), `journal` (ordered record primitive), `quality` (measurement
provenance/validity), `scheduler` (recurrence + civil↔epoch), `moisture`
(campaign), `standalone` (PC program authority), `maintenance`
(fill/blow-out/refill/counters), `calibration` (validated setpoints),
`provisioning` (WiFi state machine), `local_ui` (fault/ack + LED)
(SYS-T-015, SYS-T-016).

### 1.3 `shared/data/` — durable storage

`media`, `record`, `config_store`, `config_service`, `layout_manifest`,
`media_region`, `revision`, `append_log`, `operation_store`, `clock_store`,
`storage`, `history`, `query`, `persist`, `update`. See §2 for each service's
guarantees (FLS-T-002, FLS-T-008, FLS-T-009).

### 1.4 `shared/net/` — HTTP

`http.{h,c}`: a bounded fixed-route HTTP/1.1 core with strict line/header/body
limits, mutation-origin/media rejection, `Content-Length` responses, chunked
`text/event-stream` (SSE) output, and a transport-agnostic stream callback. It is
not a full security/I/O stack (GP-26 remains open). The route contract is in
[`docs/API.md`](API.md) (COM-T-012).

### 1.5 Reuse matrix (who links what)

| Primitive | PC | VC | PSU | CCU | Sim |
| --- | --- | --- | --- | --- | --- |
| `comm` (codec/link/bus/runtime) (COM-T-005) | ● | ● | – | ● | ● |
| `control` (time/units/scheduler/…) (SYS-T-013) | ● | ● | ● | ● | ● |
| `data` (media/record/config/history) (FLS-T-002) | ● | ● | – | ● | ● |
| `net` (HTTP/SSE) (COM-T-012) | – | – | – | ● | ● |

`●` = used; `–` = not linked. When adding a controller capability, prefer a
shared primitive over a role-local copy so the simulator sees the same behaviour.

### 1.6 HELLO discovery reply race and collision

`HELLO` is the master's broadcast discovery probe; every node answers
`HELLO_ACK` carrying its serial and role (`shared/comm/message.h`). The current
flow:

1. The CCU broadcasts one `HELLO` (`controllers/wc/ccu/main.c`,
   `irr_master_send` to `IRR_LINK_ADDR_BROADCAST`).
2. Each node accepts the broadcast and its role binding returns a `HELLO_ACK`
   (`controllers/pc/pc_node.c`, `controllers/vc/vc_node.c`).
3. `send_response` (`shared/comm/node_runtime.c`) queues the ACK on the request's
   `session`/`seq`, and `irr_node_tick` transmits it when the link reports idle.
   `idle()` is only "my own TX is not busy" (`hal/mcu/uart_byte_link.c`).
4. The CCU harvests `HELLO_ACK`s in a bounded 100 ms window (`ccu/main.c`).

**The race.** RS-485 is half-duplex with no hardware arbitration, but step 3 is
purely local: every node independently sees the bus idle the moment the
broadcast ends, so the PC and all VCs start their ACK at the same instant. The
overlapping bytes corrupt each other and the CRC fails, so the ACKs are lost.

**Current behavior: no collision handling.**

- The node runtime has no carrier sense, no randomized backoff, no collision
  detect and no retry; a collided response is simply lost until the next `HELLO`.
- The master sends `HELLO` exactly once and listens for 100 ms; a lost ACK means
  the device is not discovered, with no re-probe.
- `shared/comm/transport.h`/`transport.c` *model* collisions ("two or more
  transmitters in the same byte slot" abort every in-flight TX and report
  `IRR_BUS_RX_COLLISION`), and `irr_bus_send` warns "callers must observe
  `irr_bus_idle()`", but independent nodes observing the same idle still collide.
  The `bus_service` backoff is master-side transaction-layer logic and is not
  used for the `HELLO` broadcast.
- `shared/comm/discovery.c` resembles a 1-Wire-style bit-serial ROM search per
  its header comment, but the implemented `irr_discovery_assign` only partitions
  a caller-supplied serial array; it does not probe the wire bit-by-bit, so there
  is no wire-level collision resolution.

**Simulator gap.** `sim/world/rs485_network.cpp` (`runDiscovery`) avoids the race
by construction: a node answers only when the throwaway bus is idle and
`idle_ticks > 0`, and once one node sends, the wire is busy for the rest of the
step, so the remaining ACKs are serialized one at a time. The simultaneous-reply
collision therefore never occurs in simulation, and a green discovery scenario
does not prove the real race is handled.

**Open design question (TODO TD6).** The WC strategy for the reply race must be
chosen and implemented. Candidate approaches: master-driven serialization (probe
one address at a time, or a true wire-level ROM search); node-side randomized
backoff/retry with a longer bounded master window and de-duplication;
deterministic address-derived slotting; or collision detection + retransmission
(hard on a UART-only node). It must also cover correlation/de-duplication when a
node answers multiple `HELLO`s, and the master's bounded listen window and lack
of re-probe.

## 2. Persistence internals

The storage stack shape is in [`ARCHITECTURE.md`](ARCHITECTURE.md) §12;
authoritative on-media byte layouts and constants are in
[`docs/STORAGE.md`](STORAGE.md). This section records what each service
guarantees and how recovery behaves.

### 2.1 Stack and service guarantees

- **`media`** wraps a backing byte array and models four kinds: `NOR`
  (0xFF erase, clear-bit program), `FRAM` (byte-writable, `erase_size=1`), `SD`
  (block-aligned overwrite), `MCU_FLASH` (page erase + clear-bit program).
  `irr_fault_injector_t` fails a read/write/erase or tears a write after N bytes
  to prove recovery at every boundary. On the host, files stand in for flash
  (`file_media`, `paged_file_media`, `sd_file_media`) (FLS-T-001).
- **`record`** encodings: `[magic 0x49525244 "IRRD"][version u16][len u16]
  [payload][CRC24 3 BE]`; `IRR_RECORD_MAX_PAYLOAD = 48`.
- **`config_store`** — two 64-byte slots; payload `[commit counter u32][user
  config]`; commit writes the inactive slot and the CRC is the atomic commit
  point; recovery selects the valid slot with the highest counter (max user size
  44 bytes) (FLS-T-002).
- **`config_service`** — the GP-09 bounded typed config owner: required CAS,
  service IDs, disarmed recovery and explicit staging (product routing pending)
  (FLS-T-003, FLS-T-009).
- **`layout_manifest`** — GP-10 immutable, versioned, redundant region manifest
  over two 512-byte slots; CRC-valid-but-incompatible is a hard fence; two erased
  slots return EMPTY with explicit provisioning; refresh is CAS-gated; commit
  erase→sync→write→sync→read-back before publishing a generation (FLS-T-009).
- **`media_region`** — a bounded borrowed view of one verified manifest region
  that pins media identity, generation and verification epoch and preserves the
  parent's storage physics (FLS-T-009).
- **`revision`** — staged config with an unarmed fallback: stage → commit →
  read-back; any mismatch or media failure leaves the system unarmed (safe).
- **`operation_store` / `clock_store`** — durable operation identity/run guard
  and bounded clock checkpoints; recovery never restores ordinary authority or
  synchronized wall time (FLS-T-010).
- **`persist`** — 41-byte identity/water/counter snapshot through `config_store`;
  a missing slot returns defaults with `identity_valid=false` (partial history,
  never a fabricated identity) (FLS-T-008).
- **`update`** — a 21-byte durable state blob (`role/version/length/hash/
  received/state`) with image bytes staged to a fixed region; the running CRC32
  resumes from the complement of the stored hash; states IDLE→STAGING→VERIFIED→
  ACTIVE (SYS-T-012).

### 2.2 Event-log storage

Two primitives cover ordered logs:

- **`append_log`** — 17-byte entries `[id u32][kind u8][len u8][data 8][CRC24 3]`;
  recovery keeps the leading contiguous valid run and discards a torn tail;
  bounded (no wrap) (FLS-T-002).
- **`journal`** — the ordered record journal primitive with recovery/sync/
  read-back barriers and corruption fences, used for operation and clock
  checkpoints (FLS-T-010). Operation-store integration is the remaining wiring (see
  [`docs/blocked-features.md`](blocked-features.md)).

Event records are also appended to the `history` ring's `EVENT` channel when
they must be queryable from the UI.

### 2.3 Measured-data (telemetry / history) storage

`history` is a bounded ring of 24-byte entries (see [`docs/STORAGE.md`](STORAGE.md)
for the byte layout). Recovery reconstructs the write pointer and oldest retained
sequence from the medium alone, so a reboot or SD removal leaves bounded,
gap-visible partial history. `append` erases+writes the next slot, wraps with
eviction, and heals a corrupted slot; a failed append leaves the slot erased
(retransmit-safe). `gaps` (corrupted/unreadable) and `evicted` (ring-wrap) are
counted separately (FLS-T-008).

Channels: `TELEMETRY = 0`, `EVENT = 1`, `CHECKRUN = 2`, `WATERING = 3`.

There are two rings:

- **Hot ring** (FRAM / MCU flash) — fast, small, for recent samples.
- **Long-term ring** (SD) — `IRR_WC_API_SD_HISTORY_SLOTS = 144000` 24-byte
  entries ≈ 100 days at 1 sample/min. The host SD substitute is a file-backed
  `IRR_MEDIA_SD` image with byte-addressable erase (a real SD needs a block-aware
  history layer).

`query` provides `irr_query_range` (half-open `[start,end)` over samples with a
trusted epoch, append order, cursor paging) and `irr_query_aggregate`
(exact bucket edges, per-bucket `count/min/max/sum/gaps`; invalid samples count
as gaps and are never averaged; uncertain-time samples are counted separately).
`irr_query_bucket_mean = sum/count`. History export streams from the long-term
ring in bounded chunks with the hot ring as fallback ([`docs/API.md`](API.md))
(FLS-T-011).

### 2.4 Durable configuration regions

WC configuration lives in a few fixed durable regions: a fixed
config/update/history/settings layout, a two-slot **per-zone** region (36 packed
44-byte records + CRC24), and a two-slot **WiFi credential** region (SSID 32 +
passphrase 64 + CRC24). The passphrase is never returned over the API. These
regions are the durable realization of requirement R2
([`ARCHITECTURE.md`](ARCHITECTURE.md) §15) (FLS-T-012).

## 3. Diagnostics

- **Self-checks** — most portable modules export
  `int <module>_selfcheck(void)` returning `0` on success; target `main.c` files
  call them, so `--gc-sections` retains the module and the linker proves it links.
- **Boot integrity** — `BootIntegrityCoordinator` runs dependency-ordered checks
  with degraded scopes and deadlines; it never runs an automatic hydraulic test
  (WC-T-009).
- **Check runs** — `CheckRunCoordinator` issues run IDs, reports BUSY, supports
  cancel + verify-stop, marks incomplete-on-reboot, and reports the full planned
  list including skipped/unsupported entries.
- **Faults** — `local_ui` latches faults and supports acknowledge; acknowledge
  never clears the underlying condition (SC69). LED priority is fault >
  provisioning > running > ready > off (SYS-T-007).
- **Measurement quality** — `quality.h` carries `irr_quality_t`,
  `irr_measurement_source_t`, `irr_validity_t`, `irr_measurement_t` and
  `irr_telemetry_t`, so a stale/short/open/unknown reading is reported as such
  and never as a fabricated value (SYS-T-007).
- **Communication statistics** — RS-485 exchange counters and the discovery
  inventory back the network/diagnostics panels (COM-T-007).
- **Standalone CLI** — `shared/comm/cli.h` +
  [`docs/standalone-diagnostic-cli.md`](standalone-diagnostic-cli.md) define the
  host diagnostic CLI contract.

The invariant is *no fabricated data*: unsupported checks, unknown measurements,
missing history and unavailable battery/tank estimates are reported as
unknown/degraded, never as a value that looks valid.

## 4. Operational aspects

- **Boot**: outputs off; leases and faults latched; self-checks run; a terminal
  STOP cannot restart without an explicit reset (SYS-T-001).
- **Commissioning**: discovery → inventory → serial binding → arm; replacement
  preserves history but requires explicit re-arming.
- **Maintenance**: fill (commissioning only), blow-out (no dose accounting),
  refill/reconcile (clears empty-tank via preflight), counters (lifetime
  retained), and ready-for-power-off (WC-F-006).
- **Firmware update**: chunked staged transfer + CRC-32; wrong role/version/
  length/hash rejected; an interrupted transfer resumes from `received`
  (SYS-T-012).
- **Standalone PC**: an explicit `WC_CONTROLLED` vs `STANDALONE` role; only an
  explicitly enabled, valid standalone program runs without the WC (PC-F-002).
- **WiFi provisioning**: NO_WIFI / CONNECTING / CONNECTED / AP_MODE /
  CREDENTIALS_SET; SSID validated 1..32, passphrase empty or 8..64.
- **PSU rails**: two-step bring-up, CCU-loss grace, mains/battery policy,
  update-preserving rails (WC-T-005).

## 5. Extending the system

When adding functionality:

1. **Add a shared primitive** in `shared/` (C11), with a `*_selfcheck`, fixed-size
   buffers and no heap; add it to [`docs/MODULES.md`](MODULES.md) and
   [`docs/FILE-INDEX.md`](FILE-INDEX.md).
2. **Compose it in a controller** (`controllers/<role>/`) and expose a narrow
   API; drive it from `step()` so the simulator executes the same code.
3. **Add a Doxygen `@file`/`@brief` comment** and `@param`/`@return` on public
   functions (see `docs/doxygen/`).
4. **Add a unit test** (`tests/unit/test_<module>.c`) and, for behaviour, a
   `scenarios/sc*.yaml` with the structured header described in
   [`docs/TESTING.md`](TESTING.md) §6.
5. **Record the change** in [`docs/implementing.md`](implementing.md) and update
   [`docs/blocked-features.md`](blocked-features.md) if a capability remains
   unavailable.
