# Irrigation Implementation Plan

Date: 2026-11-04. Application baseline inspected: `e73a765`.

Inputs: the [`requirements/` tree](../requirements/README.md), [`../audit.md`](../audit.md), the original `requirements/input_documents/` requirements, existing plans, and current source interfaces. Requirements use GR-01 through GR-48; proposed acceptance scenarios use GS-01 through GS-46; audit findings use F01 through F45. Tasks in this document use GP-01 through GP-40. Each GP/Task item maps to a requirement ID in `requirements/TRACEABILITY.md`.

**Status: implementation-ready proposal, not an implementation record.** All tasks start NOT STARTED. Writing this plan does not approve unresolved commissioning values or establish hardware readiness. This document supersedes older task ordering where it conflicts with the refined requirements; it does not erase their design history. Only this plan is added by the current planning task.

## 1. Objective, Scope and Execution Rules

Deliver this verified path, then extend it to every baseline workflow:

```text
durable commissioned plan + valid clock + healthy required inputs
    -> admitted operation + durable claim/reservation
    -> acknowledged bus commands to the selected outlet/VC
    -> independently metered delivery
    -> verified stop or explicit uncertain isolation
    -> durable result + reconciled water budget
    -> accurate live UI, history and export
```

The physical hardware stays unchanged. The baseline supports WC with one PC and up to 32 VCs, plus the explicitly commissioned PC-only four-Pyramid configuration. PSU remains on its existing separate CCU link. Existing experimental multi-PC support must either be rejected explicitly by the baseline capability validator or be qualified separately; it must not silently expand this project.

Preserve C11 PC/VC/shared cores, C++17 WC orchestration, static allocation on STM32 targets, and the existing build/test toolchain. Reuse working arithmetic, codecs, state machines and storage primitives. Do not introduce a framework, second production application, generic workflow engine or new hardware to solve integration defects.

Implementation rules:

- Each task is a small series of reviewable changes, not necessarily one commit. Commit only when separately requested by the user. Put regressions beside the fix; a merged change must not intentionally leave the normal suite failing.
- Record red-before/green-after evidence locally for reproduced defects. A temporary expected-failure test must carry a task ID and cannot count as acceptance.
- New files listed below are proposed paths, not existing modules. Prefer extending an existing module when its responsibility remains cohesive; do not create duplicate abstractions with the same owner.
- Update CMake source lists and `docs/FILE-INDEX.md` with every actual module addition. Update relevant API/storage/architecture contracts when their implementation lands, not months afterward.
- No fabricated healthy production readings, guessed calibration, automatic arming on discovery, requested-volume success, or host-only shortcuts in system acceptance.
- Existing application file data is a concrete migration concern. Preserve it through explicit versioned conversion or fail safely with an export/recommission procedure. Do not build general compatibility layers without a real consumer.
- Safety stop is independent of durable-store availability, HTTP, history, UI and notifications. A failed commit may prevent START; it must never prevent STOP.
- Software work can proceed using labelled test fixtures while CP items are open. Hardware-dependent features remain UNAVAILABLE/unarmed until the corresponding facts are verified.

## 2. Decisions to Freeze Before Integration

GP-01 records acceptance or revision of D01-D15 in the `requirements/` tree (see `requirements/TRACEABILITY.md`). The following choices make this plan concrete without inventing physical limits.

| Decision | Planned implementation |
| --- | --- |
| Actuation owner | In WC-controlled mode, `CcuRuntime` owns one `HydraulicArbiter` adapter over the portable C admission/queue core; `WateringCoordinator` executes one admitted operation. In standalone mode, PC runtime owns one instance of that C core. There is never a competing WC and PC policy queue for the same authority. PC always owns final local output/protection authority. |
| Scope | All baseline deliveries share one PC/common meter and serialize. Scope identity is hierarchical: system, PC, line/network, zone/device. Do not allocate one bit per arbitrary device into a too-small mask. |
| STOP versus ABORT | STOP takes an operation ID; active work stops, queued work is cancelled, other eligible operations can continue only after safe isolation. ABORT_ALL cancels all queued work, stops active work and suspends automatic admission until explicit re-enable. |
| Queueing | A new request may queue while another operation is active if capacity, scope policy, water and window allow it. The PC rejects a different START while physically active; this does not mean the WC rejects all queued requests. |
| Calendar baseline | Valid UTC plus configured fixed offset; no automatic DST in the first release. Label this in UI. DST implementation, if later enabled, must satisfy GR-15 rather than inherit platform-local timezone behavior. |
| Operation identity | Durable monotonically allocated 64-bit operation ID within the commissioning authority; no reuse after restart. Node actuation also requires an established boot/session context. Client idempotency keys are a separate contract. |
| Discovery | Initial target release uses unique provisioned identities/addresses and bounded unicast scanning. Do not broadcast a query that causes simultaneous replies from every node. Automatic blank-node assignment is not required if the offline programming workflow is complete and honest. |
| Wire version | Introduce protocol v2 with explicit acceptance, operation identity, relative durations, observed status and measurement quality. Unknown/mixed actuation versions remain unarmed. Keep small frames where possible; do not automatically double all buffers. |
| Durability | One operation journal record atomically admits the occurrence claim, budget reservation and operation identity. A separate durable DISPATCH_INTENT precedes the first irreversible command. Durable sync completion, not RAM append success, opens the dispatch gate. |
| History | Essential claims/reservations/results are independent of optional long-term telemetry availability. Typed history is a projection, not the authority for live admission or budget recovery. |
| Host/target reuse | The same `CcuRuntime`, policy, journal/admission and bus service run in both. Simulator controllers get sensor inputs from the world and communicate through the bus. Product HTTP handlers do not directly access simulator topology or cores. |
| API evolution | Keep the exact-match router and POST mutations. Define coherent v2 operation/config/history endpoints. If v1 routes remain for the bundled UI migration, use thin validated adapters with a removal milestone; never keep a second actuator model. |
| Hardware uncertainty | Preserve distinctions between command, electrical evidence, inferred hydraulic state and actual mechanical observation. Missing feedback cannot be repaired by returning `true` from an adapter. |

## 3. Target Architecture

### 3.1 Dependency and Data Flow

```text
Browser / local UI / standalone program
                  |
        bounded requests, snapshots
                  v
WC API handlers ---> CcuRuntime (one owning control task)
                    |-- CommissioningCoordinator / effective configuration
                    |-- clock/readiness + typed measurement cache
                    |-- WateringLoop (policy only)
                    |-- HydraulicArbiter (admission, queue, suspension)
                    |-- WateringCoordinator (one-operation execution)
                    |-- fault/dependency state and result publication
                    |
          +---------+------------------------+
          |                                  |
 asynchronous persistence             bus requests/events
          v                                  v
 operation journal / config        shared bus_service + master_runtime
 budget recovery / typed history            |
          |                             byte_link
 bounded media adapters                 /        \
     host files / MCU media          host bus    MCU UART
                                         |          |
                                  node_runtime + pc_node/vc_node
                                         |
                                  PC/VC local cores
                                         |
                                  outputs -> HAL/world
                                  inputs  <- HAL/sensors

PSU: independent protection core + existing separate CCU link
Simulator: world truth + sensor/actuator adapters + deterministic runner
```

Only simulated peripheral adapters and test oracles can inspect world truth. Production WC knowledge comes from verified configuration, bus/PSU telemetry and explicit operator entries. History readers and UI GETs read snapshots; they must not issue bus commands or advance simulation time.

### 3.2 State Ownership and Module Changes

| Owner / module | Responsibility and implementation location | Remove or stop using |
| --- | --- | --- |
| `CcuRuntime` | Extend `controllers/wc/ccu/ccu_runtime.{h,cpp}`; assemble services and process inputs in a deterministic order. C bridge takes a context/handle where tests need multiple instances. | Global host `WateringRuntime` and fingerprint-driven runtime replacement in `sim/api/sim_api.cpp`. |
| Policy | Keep `watering_loop.{h,cpp}`; evaluate explicit zone mode, recurrence and per-zone soil measurements; produce admission candidates. | Direct queue writes and shared single-moisture pointer. |
| Admission | Add `controllers/wc/ccu/hydraulic_arbiter.{h,cpp}` as WC composition over the portable admission core; queue, idempotency, readiness, budget transaction, scope conflict, STOP/ABORT_ALL. Standalone PC uses the same C core with local execution. | Queue in `WateringCoordinator`; separate manual/maintenance/update ownership flags. |
| Execution | Narrow `wc_coordinator.{h,cpp}` to commissioning/supervision and single-operation delivery execution; extract later only if necessary. | Requested-volume accumulator as truth; phase advance merely because a send was attempted. |
| Portable contracts | Add `shared/control/operation.{h,c}` (contracts plus bounded admission/queue state implemented in GP-18) and `zone.{h,c}`; extend `quality.h`, `time.{h,c}`, scheduler/moisture/standalone modules. | WC API constants/types used as dependencies of portable control modules. |
| Budget | Add `shared/control/budget.{h,c}`; tank inventory, reservations, rolling caps, uncertainty, refill reconciliation. | Separate full-tank defaults and disconnected `g_maint` consumption ledger. |
| Essential persistence | Add `shared/data/operation_store.{h,c}` and a versioned configuration store service using existing record/commit primitives where suitable. | Shutdown-only durability and independent claim/reservation writes that can recover inconsistently. |
| Bus | Add `shared/comm/bus_service.{h,c}` above `master_runtime`; reuse suitable `irr_link_t` retry/dedup logic. | Ad-hoc target any-ACK loop and synchronous simulator send/pump helpers in production. |
| Local actuator authority | Extend `pc_controller`, `vc_controller`, their node bindings and explicit role runtime adapters. | Unchecked repeated START, fixed hidden lease, discarded output structs and valid dummy sensor inputs. |
| Typed history | Evolve `shared/data/history`/`query` with a v2 record decoder and media backend; one query implementation per format, not two unrelated public services. | Untyped aggregate of events/volume/telemetry and full SD image in RAM. |
| API service seam | Add `controllers/wc/api/wc_service.h`, a C interface backed by `CcuRuntime` and data services. Keep JSON/HTTP handlers separate. | `irr_wc_world_source_t` as a mutation/ground-truth shortcut; `wc_api.c` ownership of live control state. |
| Host composition | Add `sim/runtime/system_runtime.{h,cpp}` as a harness, not a second controller; owns world, role runtimes, buses, adapters and event engine. | Independent interactive/scenario control algorithms and direct feedback from `pc->out` in system tests. |

### 3.3 Proposed Contracts

Names below are implementation targets; fields describe logical contracts, not packed C memory layouts. Use fixed-width integers and explicit serialization. Avoid adding a field merely because it is convenient in host code when it is redundant on a tiny target.

| Contract | Required fields / semantics |
| --- | --- |
| `irr_operation_request_t` | trigger/class, stable zone ID, expected config revision, requested volume/dose basis, window/expiry, client request identity; no caller-selected raw actuator addresses. Maintenance supplies a validated operation kind instead of a fake zone. |
| `irr_operation_view_t` | operation ID, zone, trigger, phase, outcome/reason, accepted/started/finished timestamps and validity, requested/reserved/common-meter/estimated/uncertain volumes, isolation quality, queue position, effective revision. |
| `irr_measurement_t` | device/sensor/series identity, value/unit/scale, calibration revision, source, validity, sample age/boot context and uncertainty where justified. Remote monotonic timestamps cannot be interpreted directly as WC uptime. |
| `irr_clock_snapshot_t` | monotonic us, UTC seconds, fixed offset, validity/source, holdover age/error bound, boot ID, reset reason, restart count and clock-generation metadata. Convert local schedule slots explicitly; do not overload uptime as epoch. |
| `irr_config_view_t` | committed/effective revision, schema, per-scope armed/readiness flags, zone records and capability limits. API displays effective state, not only saved text. |
| `irr_bus_request_t` | target binding, command, operation ID, transaction identity, local deadline, priority and required response. STOP has reserved capacity. |
| `irr_bus_event_t` | source identity/address, node boot/session, sequence, operation ID, response/result, accepted duration/remaining duration, receipt time and typed measurement/status. |
| `irr_storage_completion_t` | request ID, committed generation, result, durability class and error. A successful queued write is not a successful durable commit. |
| `irr_wc_service_t` | submit/query/stop/abort/resume, snapshot, config read/stage/apply, typed query/export cursor, check/update/maintenance operations. Returns domain errors; HTTP maps them without manufacturing state. |

The arbiter may reserve multiple queued requests in memory, but publishes accepted/durable queue entries only after the corresponding journal transaction commits. If storage is unavailable, automatic START is rejected or stays explicitly pending; it is never reported as running. Use bounded pending/active/history-view slots and return capacity errors, not heap growth.

### 3.4 Operation Lifecycle and Crash Semantics

| State | Entry / actions | Exit |
| --- | --- | --- |
| VALIDATING | Check target, revision, authority, capabilities, window feasibility, safety scope, idempotency and budget. No outputs. | Rejected, duplicate existing operation, or PERSISTING. |
| PERSISTING | Append atomic ADMIT containing ID, occurrence claim and reservation; wait for sync completion. | QUEUED, cancelled-before-admission, or storage failure. |
| QUEUED | Durable admitted work; recheck expiry/readiness at dispatch. Operation-scoped STOP cancels this item. | PREPARING or durable cancellation; prove no dispatch intent before refund. |
| PREPARING | Commit DISPATCH_INTENT before VC OPEN, pump START, or any other irreversible hydraulic command. Establish current-session node state. | OPENING/STARTING or STOPPING on failure/cancel. |
| OPENING | For Trunk, request VC lease and poll observations. For VC-less Pyramid skip only the VC phase, not PC outlet selection. | STARTING only with required evidence and conservative accepted lease budget. |
| STARTING | PC START for selected outlet/operation; wait for explicit acceptance. | DELIVERING on accepted status, STOPPING on rejection/timeout. |
| DELIVERING | Poll matched measured state; enforce duration, volume, window, quality and lease renewal guards. | STOPPING on completion, user stop, fault, expiry, lost authority or lease risk. |
| STOPPING | Issue local/remote STOP promptly, independent of storage; observe coast and meter quality. Schedule CLOSE/isolation according to commissioned hydraulics. | ISOLATING or UNCERTAIN when evidence/deadline is insufficient. |
| ISOLATING | Verify applicable electrical/hydraulic evidence; inhibit shared scope when uncertain. | FINALIZING with success, cancelled, failed or uncertain outcome. |
| FINALIZING | Outputs already safe or uncertainty latched; commit outcome and budget reconciliation. Never replace missing measured volume with requested volume. | TERMINAL; if commit fails, expose pending evidence, retain conservative reservation and inhibit unsafe new admission. |
| TERMINAL | Retain bounded idempotency/result evidence; release execution slot, not fault latches. | Distinct next operation may start after its own checks. |

Cancellation remains effective in every phase. Assign a request ID immediately and expose a reserved operation ID only after its allocation is durable; PERSISTING is not durable admission. STOP of a pending request latches cancellation in RAM, consumes any late ADMIT completion without dispatch, and commits cancellation/refund before that water is reusable. A late storage completion must not resurrect stopped work.

Once ABORT_ALL is latched in RAM, no new START is allowed even if the persistence request fails. To preserve that rule across power loss, each authority durably opens a BOOT_RUN_GUARD before enabling any new hydraulic admission, including manual, maintenance and hydraulic self-test. The current boot's valid open guard permits its admitted work; an unclosed guard recovered from a prior boot does not. Only a clean shutdown with committed suspension/enable state may close that guard. Recovery of a prior unclosed guard, failed/ambiguous suspension write or unknown essential state defaults to suspended/unarmed and requires explicit recovery/re-enable; it cannot trust a stale persisted enabled plan. This deliberately conservative unclean-restart policy must be approved in GP-01 and shown in UI. Clean standalone restart may recover its explicitly enabled program; an unclean restart does not silently auto-resume authority. Read-only diagnostics, recovery STOP/isolation and non-actuating reconciliation remain available; ordinary manual watering cannot bypass the recovery barrier. STOP itself still never waits for the guard/suspension write.

Recovery rules:

- ADMIT without DISPATCH_INTENT: the architecture guarantees no actuation was sent. Recover cancelled, keep occurrence claimed, and durably release the reservation before reusing water.
- DISPATCH_INTENT without terminal record: may have actuated, including lost ACK. Recover uncertain with local outputs off and retain conservative water/budget charge. The CCU cannot directly de-energize remote nodes: establish a safe recovery session, send operation-scoped STOP/CLOSE (or explicitly authorized recovery STOP_ALL/CLOSE_ALL) to the journaled PC/VC targets, poll evidence, and inhibit shared scope until safe. Local permit/lease expiry is the independent fallback if the bus is unavailable, not a substitute for active recovery. Never resume remaining volume automatically.
- Terminal record: restore its measured/uncertain accounting exactly once. History projection can replay idempotently using operation/event ID.
- Corrupt/unavailable essential state: preserve safe outputs and inhibit new automatic work. Missing optional SD telemetry alone does not erase valid essential state.
- Log compaction must preserve open reservations, recent rolling-cap charges, operation/occurrence high-water marks, suspension and device binding generations. Publish a new checkpoint generation before erasing the previous valid one.

Allocate ID ranges durably before use or commit each next ID with ADMIT. Exhaustion/wrap is an explicit fault, not reuse. HTTP idempotency is bounded: an accepted request returns an operation ID; retries within the advertised request-validity window resolve to that operation. Retain keys/tombstones for that window, and reject expired requests rather than treating an evicted old key as new work. A reboot must not permit a still-valid client retry to create a second operation.

### 3.5 Protocol v2 and Local Safety

Keep the current codec envelope initially: version/type (2 bytes), explicit payload, CRC24 (3 bytes), inside the existing addressed link envelope. `IRR_CODEC_MAX_SIZE=32` currently includes codec overhead, leaving 27 payload bytes. A compact v2 START can fit: operation ID 8 + outlet 1 + volume 8 + run timeout ms 4 + permit ms 4 = 25 payload bytes, 30 total. Prove each message size with static assertions/golden vectors before changing limits.

| Message family | Proposed payload contract |
| --- | --- |
| HELLO/capabilities | immutable serial, role, supported protocol, boot/session establishment data and capability flags; query additional capabilities in separate bounded pages. |
| PC_START | operation ID, outlet 0..3, target ul, run timeout ms, permit duration ms. Receiver converts validated durations to its local monotonic deadlines. |
| PC_RENEW | operation ID and requested permit duration ms; bounded by the original local maximum run deadline and accepted VC lease guard at WC. Duplicate renewal retains the original accepted expiry. |
| VC_OPEN / VC_RENEW | operation ID, requested lease ms; renewal transaction is distinct from original OPEN. Duplicate exchange never refreshes expiry. |
| COMMAND_RESULT | operation ID, command, accepted/duplicate/rejected result, reason and accepted duration where applicable. Acceptance is not physical completion. |
| PC_STATUS | operation ID, local state/fault, dose/stop flags, measured cumulative dose ul, meter quality, permit remaining; split auxiliary lifetime counters into a separate response if needed. |
| VC_STATUS | operation ID, commanded output, electrical evidence, mechanical/hydraulic support and quality, local state/fault and lease remaining. No fabricated position bit. |
| STOP/CLOSE | operation-scoped terminal command. Old-operation STOP must not cancel a newer operation. Explicit current-session STOP_ALL/CLOSE_ALL is available for owner emergency recovery. |
| Telemetry/config | sensor identity, units/scaling/quality, bounded values and age; chunked config with revision/hash/readback. Keep protocol deadlines and frame sizes bounded. |

Initial byte budgets below are explicit field encodings, not `sizeof(struct)`. Add golden vectors/static assertions for each and split additional fields into a new bounded message rather than overrun 27 payload bytes.

| Message | Payload field widths in bytes | Payload / codec total |
| --- | --- | --- |
| PC_START | op 8 + outlet 1 + volume 8 + timeout 4 + permit 4 | 25 / 30 |
| PC_RENEW, VC_OPEN, VC_RENEW | op 8 + duration 4 | 12 / 17 |
| PC_STOP, VC_CLOSE | op 8; global recovery variant is a distinct current-session command | 8 / 13 |
| PC_STOP_ALL, VC_CLOSE_ALL | recovery request ID 8 + reason 1; accepted only in established owner session, no target operation wildcard in ordinary STOP | 9 / 14 |
| COMMAND_RESULT | op 8 + command 1 + result 1 + reason 2 + accepted duration 4 | 16 / 21 |
| PC_STATUS response | op 8 + state 1 + fault 2 + flags 1 + dose 8 + meter validity 1 + remaining permit 4 | 25 / 30 |
| VC_STATUS response | op 8 + state 1 + fault 2 + command 1 + evidence flags 1 + validity 1 + remaining lease 4 | 18 / 23 |
| HELLO response | serial 4 + role 1 + min/max protocol 2 + capabilities 4 + boot challenge 8 | 19 / 24 |
| SESSION_ESTABLISH / SESSION_ACK | echoed node boot challenge 8 + authority ID 4 + authority generation 8 + link session 2; ACK echoes exact accepted tuple | 22 / 27 |
| Telemetry response | sensor 2 + unit 2 + scale 1 + value 8 + age 4 + source 1 + validity 1 + calibration revision 4; device from frame binding | 23 / 28 |
| Config data chunk | revision 4 + offset 4 + data length 1 + up to 16 data bytes; separate begin/finalize carries total length/hash/schema | up to 25 / 30 |

Keep static assertions for downstream capacity >= 33 and master/broadcast exclusion. Boot challenge establishment still needs the verified persistence/nonce policy below; a byte allocation is not proof of entropy or replay resistance.

Use one active bus transaction and bounded queues. Correlate source, session, sequence and operation before applying feedback. Reserve STOP capacity and preempt queued low-priority work; an in-flight frame finishes or times out within a short bounded transaction budget. Local PC permit and VC lease expiry still stop independently when the bus is blocked.

Reuse `irr_link_t` where its assumptions match this design; document changes rather than layering two retry engines. Frame retry deduplication and operation idempotency are different protections. Cache the original accepted result/expiry for a duplicate transaction. A new renewal cannot extend a run beyond its configured hard maximum.

No common MCU uptime is assumed. Use acknowledged relative durations and a conservative WC lease lower bound derived from the first send time and accepted duration, subtracting drift/transport margins; retransmission must not reset the first-send bound. If remaining-lease status is used, subtract a proven response-age bound. Test independent node boot times and delayed ACKs. If a safe lower bound cannot be established, do not grant/renew the PC permit.

Node reboot changes its command-session context and starts de-energized. Implement boot/session fencing using verified existing identity storage or an available verified nonce source; do not invent random values from uninitialized memory. Where a reliable new session cannot be established, remain unarmed. Plan flash endurance and avoid per-packet writes on VC. PC FRAM can persist appropriate authority/operation fences. Old START frames must not be accepted merely because volatile dedup state was lost.

### 3.6 Configuration, Budget and Storage

Use stable zone IDs allocated at commissioning. A zone record references immutable PC/VC serials and physical outlet, network type, plant count, dose basis, soil binding, exactly one policy, recurrence/window, maximum duration, caps and calibration revisions. Discovery positions are never persistent identities.

The effective configuration is an immutable validated snapshot. For baseline safety-relevant edits while active, return CONFLICT; staged multi-device revisions can be added using the same commit service. Write/read back staged device configuration and publish a final manifest only after all required acknowledgements; leave affected scopes unarmed on mismatch. Non-disruptive UI names may change without resetting scheduler/operation state. A new schedule does not automatically reissue an occurrence already claimed in the current window; explicit future activation semantics must be visible.

Essential records are stored with magic/version/length/generation/CRC and explicit endian encoding. Do not persist raw structs or enlarge global `IRR_RECORD_MAX_PAYLOAD` solely to fit WC records: its current small bound is used by VC. Use dedicated bounded encoders for larger WC configuration/operation records, and determine encoded sizes from field budgets rather than assuming a C struct fits a nominal 128 bytes.

Use the following initial software storage budgets, to be proven against CP-01/CP-16 before physical layout assignment: legacy identity slots remain unchanged; a dedicated zone record has a maximum encoded size of 256 bytes including envelope and a maximum of eight explicit start slots; an essential operation record has a maximum encoded size of 256 bytes; each redundant region manifest is at most 512 bytes. Eight starts is a declared product-capacity bound, not an irrigation safety value. Every encoder defines exact offsets/lengths and rejects overflow. A 36-slot WC zone bank at this bound needs 9,216 bytes before bank metadata; two generations need at least 18,432 bytes. The PC-only four-zone configuration uses its smaller role profile. GP-09/GP-10 must produce an exact region ledger for both generations, journal/checkpoint/live-debit capacity, update staging and history; do not try to fit these into the existing 64-byte config slots. If actual media space cannot fit the approved profile, stop at the capacity gate and revise the software limits explicitly rather than changing hardware or erasing a safety record.

Extend `irr_media_t` with optional read/program/erase/sync callbacks and context while preserving the memory backend used by component tests. Track actual program/erase/block alignment. `sync` means durable at the adapter's declared guarantee; completion is propagated asynchronously to the owner. Host config/checkpoint files use temp write, full write checks, file sync, atomic rename and directory sync. Large journals/history use append/paged files with recovery framing and ordered sync, not a full-image rewrite on each sample. Target SD uses aligned blocks and bounded caching.

Keep the existing small two-slot stores for suitable identity/config records. Add an operation journal with generation checkpoints rather than depending forever on the current bounded linear append log without reclamation. Partition/manifest generation changes must be recoverable after every write. Essential and optional regions have separate failure/readiness status.

Budget algorithms:

1. Compute usable tank estimate from validated level/geometry or a commissioned conservative ledger; unknown does not mean full.
2. Before admission, check usable water minus reserve minus all live reservations, zone rolling-24h allowance, campaign cap, minimum interval and worst-case feasible completion window.
3. Atomically journal the claim and reservation; update RAM only from the committed transaction or an explicitly marked pending view.
4. Reconcile using common-meter volume plus bounded uncertainty; leak/maintenance water still depletes tank even when not credited to a plant. Cap accounting must not refund unverified water.
5. Use bounded per-operation debit records for rolling windows. Do not evict an unexpired debit to make room; reject admission on budget-state exhaustion. If conservative buckets are later used for smaller targets, prove they never expire water early and disclose the more restrictive behavior.
6. Within one boot, monotonic elapsed time governs rolling-24h debit aging, soak and minimum interval. A forward UTC edit cannot expire a debit. Across reboot, trusted clock holdover may age records; unknown downtime does not refresh caps or shorten soak/minimum interval. Migrate old day-index/civil-soak state conservatively rather than treating it as an empty new ledger. Apply this equally to standalone PC. Retain restrictions until elapsed time is trustworthy or an explicit audited recovery/recommission procedure resolves it.

### 3.7 Runtime Scheduling and Simulator Composition

Target: one control owner task mutates `CcuRuntime`; UART ISR/ring only captures/transmits bytes. HTTP and storage workers exchange bounded messages/completions; never invoke control methods concurrently. Emergency stop has a reserved mailbox/latch path. Publish snapshots through a short copy/double-buffer mechanism; do not hold a control lock across I/O. WC and standalone PC share C policy/budget primitives, not the entire C++ CCU object graph on an 8 KiB target.

Host: the same application runs in a deterministic event loop. `sim/core/engine` becomes the ordered scheduler for both scenario and interactive modes. At an event timestamp, process power/reset/fault boundary changes, elapsed physical integration and sensor sampling, local safety/node work and frame completions, then owner/admission work in documented precedence. Expiry/stop wins over a same-time renewal/start. Carry output changes forward into the next physical interval; do not algebraically feed future outputs into prior measurements.

Wall-clock pacing is an adapter: real-time xN maps elapsed monotonic wall time to target simulated time. It never multiplies a controller tick or pulse count by arbitrary HTTP iterations. Fast-run advances to scheduled events; pause/step/reset use the same engine. Heavy HTTP must not advance or freeze virtual safety time. Use bounded nonblocking I/O or a separate host I/O thread that only posts timestamped commands. Record external command arrival ordering for reproducibility.

### 3.8 History and HTTP/UI Architecture

Use typed record envelopes with kind/schema/sequence/device/zone/operation/series identity, unit/source/validity, calibration/config revision and monotonic/civil timestamp quality. Operation-result payloads and telemetry payloads can differ; avoid padding every one-minute scalar to the largest operation record. Essential journal results project idempotently into history. Budget recovery never depends on optional long-term history retention.

A query cursor binds to filter, ring generation, snapshot high-water sequence and first unconsumed sequence. Appends beyond the snapshot do not alter its pages. Eviction/corruption returns explicit gap/expired-cursor coverage; no lookahead skip. Aggregate exactly one typed series/unit at a time. Return coverage, truncation and time uncertainty. Keep legacy scalar records readable with unknown identity, not invented zone IDs.

Product API handlers become bounded adapters over `irr_wc_service_t`. Proposed v2 routes retain exact matching:

| Route | Semantics |
| --- | --- |
| `POST /api/v2/operations/start` | explicit zone/operation kind, expected revision, volume override if allowed, idempotency key; returns operation ID and accepted/queued/pending state, not `active:true`. |
| `GET /api/v2/operations?id=...` | observed phase/outcome, quality, volumes, queue/scope and timestamps. |
| `POST /api/v2/operations/stop` | operation ID; affects only that operation. |
| `POST /api/v2/operations/abort-all`, `/resume` | global suspension semantics with confirmation/readiness; no implied resumption of cancelled work. |
| `GET /api/v2/status`, `/zones`, `/time`, `/budgets` | snapshots and capability/readiness/freshness metadata only. |
| `POST /api/v2/config`, `/time` | revision-aware validated mutations through the owner. No direct topology side effects. |
| `GET /api/v2/history`, `/history/aggregate`, `/history/export` | typed filter, range, cursor and coverage. |
| `POST /api/v2/maintenance`, `/checks`, `/updates/...` | owned workflows; unavailable capability returns an explicit error. |
| `GET /api/v2/events` | bounded sequenced events or explicit snapshot invalidation; reconnect resnapshots on sequence gaps. |

Expected error classes: validation 400, unknown ID 404, conflict/not-ready 409 with structured reason, capacity/rate limit 429 where appropriate, unavailable backing/service 503. HTTP 202 means admitted/pending work, not observed execution. An idempotent repeat returns the same operation. Serialize 64-bit IDs/counters/timestamps safely for JavaScript, using decimal strings where they exceed exact Number range.

Same-origin served UI is the default; use relative URLs. Local passwordless deployment retains origin/Host checks and a same-origin session/CSRF token for mutations, with explicit development allowlist if needed. Do not rely on CORS alone to reject hostile simple POSTs. LAN bind is opt-in; no Internet-exposed unauthenticated controller. Static assets and HTTP bodies stream through bounded buffers; export/update/slow readers cannot starve the owner.

## 4. Work Breakdown

Each task specifies hard dependencies. Higher-numbered independent tasks may proceed earlier when their dependencies are satisfied. “Fake” dependencies below are bounded test ports, not alternate production implementations. S/O enhancements are separated from mandatory release work.

### GP-01 - Freeze Requirements, Capability Profile and Commissioning Gates

**Depends:** none. **Maps:** D01-D15, CP-01-CP-20; GR-01, GR-03, GR-20-GR-30, GR-48.

**Files:** `docs/capability-matrix.md`, `docs/resource-budgets.md`, `docs/blocked-features.md`, `docs/ARCHITECTURE.md`; proposed `configs/capabilities.yaml` only if a machine-readable source will actually drive validation/tests.

1. Record each proposed decision as adopted, revised or open; do not silently change original safety policy.
2. Define one-PC/32-VC and PC-only profiles, available sensor/actuator evidence and memory limits. Reject unsupported multi-PC configurations explicitly in the baseline.
3. Assign an owner/evidence source to each CP item; record units, validated ranges and unavailable behavior. Separate synthetic test values from target commissioning values.
4. Freeze the fault-priority and hardware observability rules needed by later interfaces. Resolve physical pin/rail/interface facts from existing hardware, not guessed rewiring.

**Acceptance:** every open CP has a scoped inhibition/release gate; full fixture counts PC plus VCs; no feature requires new hardware. Output is a reviewed capability/decision baseline usable by developers.

### GP-02 - Convert Audit Probes into Permanent Regression Tests

**Depends:** GP-01 for policies; isolated reproduced regressions can start immediately. **Maps:** F01, F02, F18, F28, F29, F31, F35, F45; GS-05-GS-07, GS-13, GS-17, GS-27.

**Files:** `tests/unit/test_{pc,psu,wc_coordinator,watering_loop,scheduler,moisture,history,query}.*`, `tests/integration/test_dose_cycle.c`, `test_wc_api.c`, `tests/CMakeLists.txt`.

1. Recreate the four temporary probes without depending on `/tmp` files: two doses/no PC reset, repeated same-time scheduler advance, day rollover during soak, PSU heartbeat expiry rail outputs.
2. Add abort with queued work, duplicate active START, wrong-source ACK and exact multi-page history content tests.
3. Correct test oracles that assert requested totals/seeded healthy values or a skipped cursor; document why the previous assertion was wrong.
4. Record which tests are component versus on-wire/system; initially direct-core reproduction is valid, but cannot close system acceptance.

**Acceptance:** demonstrate intended failures before their fixes; land each regression with its owning fix, not as an unexplained red default suite. No acceptance pass comes from manual reset between normal doses.

### GP-03 - Define Portable Identity, Operation and Measurement Contracts

**Depends:** GP-01. **Maps:** GR-02-GR-07, GR-09, GR-25, GR-31-GR-38.

**Files:** proposed `shared/control/operation.{h,c}`, `zone.{h,c}`; `quality.h`, `command.{h,c}`, `controllers/wc/ccu/{ccu_runtime,wc_coordinator,watering_loop}.h`; tests for new validators.

1. Introduce fixed-width operation/zone IDs, trigger/phase/outcome/rejection enums and typed measurement source/validity. Keep phase and outcome separate.
2. Specify zone/scope identity and capability-dependent validation. Store physical outlet separately from logical destination ID.
3. Define request/result/snapshot/storage-completion contracts from Section 3.3 and ownership/lifetime rules for passed buffers.
4. Define advertised queue/history-view capacities and explicit full/unknown/expired errors. Size structures on all targets; use enums/compact fields on wire, not host string objects.

**Acceptance:** C and C++ compile tests; unit/enum/range/overflow validators; no include from portable modules to WC HTTP or simulator headers; exported 64-bit values have a browser-safe representation.

### GP-04 - Repair Immediate State-Machine Safety Defects

**Depends:** GP-02, GP-03. **Maps:** F01, F09, F35; GR-01, GR-05, GR-26.

**Files:** `wc_coordinator.cpp`, `ccu_runtime.cpp`, `check_coordinator.cpp`, `psu_controller.cpp`, associated unit tests.

1. Stop treating Aborted as unconditional next-tick Idle. Introduce bounded stopping/isolation progression and prevent queued restart after user ABORT_ALL. Full operation-scoped handling is completed in GP-18.
2. Use startup-relative/no-deadline boot checks; gate new automatic admission on required readiness without gating safety stops.
3. Derive PSU outputs from final state after heartbeat expiry; preserve only documented external-power exceptions. Add explicit inhibited/retry state to avoid automatic RailsUp cycling after every expiry.
4. Assert outputs on every return path and both heartbeat-expiry branches. Do not “fix” second-dose rejection by calling a blanket fault-clearing reset.
5. Preserve electrical limits, bounded actuation, STOP and authority guards in TEST mode; only explicitly listed noncritical diagnostics may be bypassed, visibly and temporarily.

**Acceptance:** abort/boot/PSU regressions pass; unresolved feedback remains uncertain; no queued output resumes through the old abort shortcut.

### GP-05 - Fix Bounded Parsing, Static Serving and Immediate UI Defects

**Depends:** GP-02; independent of application refactoring. **Maps:** F14-F16, F21-F22; GR-31, GR-37, GR-39.

**Files:** `apps/static_files.{h,c}`, `shared/net/http.{h,c}`, `shared/data/revision.c`, `wc_api.c`, `webui/js/components/zone-config.js`, `webui/js/sections/history.js`, `settings.js`, `configuration.js`, asset/API tests.

1. Stream complete static assets or fail explicitly before headers; test every referenced plain/gzip file byte-for-byte, including `i18n.js`. Fix dist dependencies to include all assets.
2. Make SSE writes length-aware or correctly terminated; guard all narrowing/range/length operations and revision public copy limits.
3. Scope JS helpers using IIFEs/namespaces under the existing classic-script approach; preserve monthly fields and distinguish untouched passphrase from explicit clear.
4. Reject blank unsafe numeric values and unsupported commands rather than coercing them to zero/success. Add immediate origin rejection for mutations; GP-26 completes the server model.

**Acceptance:** static boot/parsing/boundary tests pass; `257` cannot alias valve 1; no unchecked truncation, global helper collision or unintended credential erasure.

### GP-06 - Implement Clock Authority and Monotonic Recovery

**Depends:** GP-03. **Maps:** F06, F27, F30; GR-15-GR-17; GS-13, GS-16, GS-46.

**Files:** `shared/control/time.{h,c}`, `scheduler.c`, `hal/include/hal.h`, host clock adapter, MCU tick/RTC adapters and target mains; proposed `shared/control/clock.{h,c}` if time.c would otherwise mix calendar-source policy with arithmetic.

1. Separate UTC/fixed-offset validity from monotonic us, boot identity and holdover error. Remove uptime-to-calendar conversion from application calls.
2. Implement wrap-safe extended MCU tick or verified hardware monotonic source, with atomic access on 32-bit targets and overflow-safe deadline math.
3. Provide explicit time-set/sync events; schedule consumers handle generation changes, while lease/soak clocks do not jump.
4. Define persisted recovery inputs and invalid-time behavior. Host fixtures specify initial civil time; topology datetime UI edits invoke the time service rather than an unrelated field.
5. Capture/persist restart count and reset reason where the existing MCU exposes them; report unknown rather than inventing a reset cause. Include this evidence in status and recovery diagnostics.

**Acceptance:** invalid/holdover, manual set, backward/forward jump, offset conversion, reboot and tick-wrap tests. Internet loss alone does not invalidate a still-valid RTC; safety STOP works with invalid calendar time.

### GP-07 - Make Recurrence Incremental, Explicit and Previewable

**Depends:** GP-03, GP-06. **Maps:** F29, F30; GR-14, GR-48; GS-15, GS-17.

**Files:** `scheduler.{h,c}`, `watering_loop.*`, config validation; `tests/unit/test_scheduler.c`.

1. Add scanned-through watermark separate from last claimed occurrence; initialize without recounting a decade of pre-commissioning history on every tick.
2. Bound advancement work; for large jumps use arithmetic counts where possible or a resumable bounded scan. Saturate counters and expose skipped/incomplete counts honestly.
3. Represent weekdays, persistent N-day anchor, explicit start times and monthly day/clamp directly. Remove inert frequency-times/per-days translation.
4. Use the same next-occurrence function for preview and execution. Define occurrence ID independent of a mere config save; future activation policy prevents reissue within a claimed window.
5. Compute worst-case completion including queue delay/prime/coast/stop margin. Baseline skips/rejects a request that cannot finish inside its window; splitting is allowed only for an explicit bounded campaign, never silent carryover.

**Acceptance:** repeated identical-time advance is idempotent; 14-day/month-end/leap-year/overnight previews equal execution; large jumps respect a measured per-tick work budget.

### GP-08 - Refactor Moisture Policy and Soak State

**Depends:** GP-03, GP-06. **Maps:** F07, F31; GR-10-GR-12; GS-10-GS-14.

**Files:** `moisture.{h,c}`, `watering_loop.{h,cpp}`, sensor calibration validators, moisture/loop tests.

1. Replace shared-sample input with stable sensor-binding lookup per zone. Preserve source, validity and freshness; do not convert stale reads into valid current samples.
2. Enforce exactly one policy: OFF, scheduled volume or moisture campaign. In moisture mode recurrence gates eligibility only.
3. Move soak timing to monotonic elapsed duration and persistent recovery state; civil-day rollover must not force IDLE or erase a campaign.
4. Separate policy suggestions from budget reservation; policy produces a candidate, GP-12/GP-18 admits it. Add calibration direction/range, hysteresis, warm-up and bounded nonresponse behavior.
5. Implement sensor-failure fallback only as a separately enabled, displayed capped-schedule policy with independent occurrence identity and the same budgets. Default is inhibition; switching fallback cannot admit a second dose for an already consumed opportunity.

**Acceptance:** independent wet/dry zones, noisy/stuck/reversed/stale sensors, midnight/reboot and schedule-plus-moisture tests; no duplicate admission or early soak release.

### GP-09 - Extract Stable Effective Configuration and Safe Apply

**Depends:** GP-01, GP-03, GP-07, GP-08 for policy schema. **Maps:** F22, F32-F34; GR-03, GR-04, GR-09, GR-31.

**Files:** zone/config logic currently in `wc_api.c`, `sim/api/sim_api.cpp`; proposed `shared/data/config_service.{h,c}` using existing stores; commissioning code and config/topology fixtures.

1. Define a versioned zone record with stable ID, serial bindings, outlet, network type, plant count, dose basis, soil binding, effective policy, windows/starts and limits.
2. Eliminate `explicit_schedule` as a switch that accidentally disables all other zone fields. Each field is effective, inherited explicitly, or unsupported.
3. Validate four-plant dose multiplication, physical split rules, supported topology capacity and calibration/timing cross-constraints before saving.
4. Add expected-revision compare-and-swap, staged/readback/manifest publication and affected-scope disarm. Reject disruptive edits while active until safe staged apply is implemented.
5. Apply changes in place by stable IDs; no runtime reconstruction, discovery-order IDs or auto-arm. Reconcile add/remove/replace and preserve claims/results separately from editable config.

**Acceptance:** two-client conflict, no-op save, volume-only edit, month preservation, add/remove/replace and current-window edit tests. Displayed effective config matches policy input; invalid device binding stays unarmed.

### GP-10 - Add Durable Media Ports and Paged Storage

**Depends:** GP-03; storage layout informed by GP-01. **Maps:** F19, F44; GR-32, GR-34, GR-48.

**Files:** `shared/data/media.{h,c}`, `config_store`, `append_log`; `hal/host/file_media.*`, `sd_file_media.*`; `controllers/wc/api/wc_api.{h,c}`, `apps/sim_wc_server.cpp`, `start.sh`, `stop.sh`; proposed media-layout manifest module; persistence integration tests.

1. Add optional backend read/write/erase/sync callbacks and geometry/capability metadata while retaining memory-backed tests.
2. Implement host atomic config/checkpoint replacement and transactionally validated load. Propagate short write/read/sync errors; never publish a partially loaded buffer.
3. Implement append/paged file backend for history/journal with bounded cache; remove the need for a 3.4 MiB SD backing array. Respect SD block alignment rather than byte-erasing arbitrary records.
4. Introduce a versioned, redundant layout/region manifest with bounds/overlap validation. Keep essential and optional readiness separate.
5. Make normal host startup use a documented state directory; explicit `--ephemeral` for demos/tests, unique temporary state per test. Preserve `--persist` as an explicit-path option or documented migration alias. Graceful shutdown remains helpful, not the durability boundary; test stop-script SIGKILL escalation.

**Acceptance:** fail/tear every write and sync boundary; recover old or new valid checkpoint, never mixed state. Forced termination after an acknowledged durable commit retains it. Memory remains bounded with large SD files.

### GP-11 - Implement Operation Journal, ID Allocation and Recovery

**Depends:** GP-03, GP-10. **Maps:** F08, F19, F32; GR-06, GR-13, GR-17, GR-32, GR-33.

**Files:** proposed `shared/data/operation_store.{h,c}`, explicit record encoder; `persist.*` recovery integration, operation-store tests.

1. Implement ADMIT, DISPATCH_INTENT, terminal/reconciliation, cancellation, refill, suspension and checkpoint records with explicit length/version/generation/CRC.
2. ADMIT atomically stores operation ID, client/occurrence key, revision, immutable target binding (PC serial/outlet, line/network, optional VC serial) and water reservation. DISPATCH_INTENT records the target command/phase needed for reboot STOP/CLOSE recovery. Do not independently commit claim and budget snapshots without a recoverable transaction identity.
3. Allocate never-reused IDs and retain request-key evidence through its accepted retry window. Reject replay with expired request metadata.
4. Implement Section 3.4 recovery and bounded compaction with generation publication; never reclaim active or unexpired safety/accounting state.
5. Expose asynchronous submission/completion; dispatch is impossible before sync success. Failed optional history projection does not invalidate a committed essential outcome.
6. Implement BOOT_RUN_GUARD, suspension and clean-close recovery semantics from Section 3.4. A failed abort-persistence write cannot be forgotten on restart; pending ADMIT cancellation cannot dispatch after a late completion.

**Acceptance:** power/process loss at every record/compaction boundary; no replay, double-debit, lost reservation, reused ID or premature refund. Full journal fails admission safely while STOP remains available.

### GP-12 - Unify Tank Ledger and Rolling Water Budgets

**Depends:** GP-03, GP-06, GP-09, GP-11. **Maps:** F31, F37; GR-13, GR-21, GR-24, GR-32.

**Files:** proposed `shared/control/budget.{h,c}`, `maintenance.*`, operation-store projections, PC counter interfaces, budget/tank tests.

1. Implement one configured/estimated tank state with quality, capacity, unusable reserve, live reservations, measured consumption, uncertain charges and refill history.
2. Check/debit all draw classes; irrigation triggers share rolling-zone/campaign limits and minimum interval. Maintenance water affects tank but is not mislabeled plant irrigation; air does not produce water volume.
3. Reconcile only from measured/uncertain operation result. Refund only a proven never-dispatched cancellation; mark leakage/unknown excess instead of clamping reality away.
4. Retain recent debits exactly or conservatively under a bounded algorithm; no midnight reset or invalid-clock expiration. Unknown initial tank remains unavailable.
5. Validate LEVEL-to-volume calibration, level jumps and operator refill entries without resetting lifetime counters.

**Acceptance:** mixed trigger cap, midnight, backward time, crash/reboot, partial refill, empty/invalid tank, uncertain abort and ledger-capacity tests; all service views agree on the same estimate.

### GP-13 - Define and Implement Protocol v2

**Depends:** GP-03, GP-01. **Maps:** F02-F05, F28, F34; GR-03, GR-06-GR-08, GR-20, GR-33.

**Files:** `message.h`, `codec.{h,c}`, `codec_json.*`, `link.*`, wire-budget tests, protocol documentation.

1. Encode Section 3.5 commands/results/status with operation identity, relative bounded durations, measured dose and quality. Separate capability/config pages as necessary.
2. Compute exact payload/frame sizes; keep compact START within 32-byte codec if possible. Any necessary increase requires explicit RAM/baud/latency evidence, not an arbitrary 64-byte default.
3. Expand logical address range and discovery/transport allocation to cover at least 33 nodes, with distinct master/broadcast sentinels. Size physical node arrays for the declared profile rather than every possible address.
4. Define boot/session establishment, duplicate cache/renewal behavior, sequence exhaustion and incompatible-version refusal. Old v1 actuation cannot be interpreted as v2.
5. Add codec golden/negative vectors and update JSON diagnostic encoding plus command capability docs.

**Acceptance:** byte-exact roundtrips, max-frame budget, overflow/truncation/version errors and independent-clock tests. No unit assumes 32 total nodes equals 32 VCs plus PC.

### GP-14 - Implement PC/VC Operation Fencing and Observable Command Results

**Depends:** GP-02, GP-03, GP-13. **Maps:** F02, F05, F11, F28; GR-05-GR-07, GR-20, GR-22.

**Files:** `pc_controller.*`, `pc_node.*`, `vc_controller.*`, `vc_node.*`, `node_runtime.*`, node/controller tests.

1. Same active operation START returns the original acceptance without resetting meter/expiry; different active START is rejected. After clean verified termination, a distinct admitted operation can start without a blanket reset.
2. Preserve latched faults and terminal fences; stale commands cannot revive a stopped operation. Establish boot/session context before accepting actuation after reset.
3. Return explicit ACK/NACK and status carrying operation ID, meter quality, dose, stop verification and actual accepted lease/remaining duration.
4. Apply duplicate response caching at node boundary; repeated renewal frames return original result without extending lease. Enforce maximum run limits locally.
5. Give STOP/CLOSE proper operation scope and an explicit owner recovery STOP_ALL path. Keep missing mechanical feedback unsupported rather than inferred from coil energization.

**Acceptance:** active replay, rejected overlap, clean second dose, stale STOP against new operation, node reboot, ACK loss and lease expiry tests through `node_runtime`, not only direct controller calls.

### GP-15 - Repair UART RX and Transmit Completion

**Depends:** GP-01, GP-13 for frame budget. **Maps:** F04, F27; GR-08, GR-48.

**Files:** `hal/include/uart_driver.h`, `hal/mcu/uart_byte_link.*`, STM32/Pico UART drivers, startup IRQ vectors, FreeRTOS interrupt configuration, timed fake UART tests.

1. Replace single-register millisecond polling reception with IRQ/DMA-backed ring on existing USART wiring. Size for worst-case scheduling latency plus maximum burst; expose overrun counters and drop/resync policy.
2. Drive DE release from actual transmit-complete handling, not a future optional call to `tx_busy()`. Define ownership across frame start/last byte/TC/turnaround.
3. Make frame TX nonblocking/bounded or explicitly budget any short synchronous transfer; avoid long busy waits that starve local safety.
4. Implement critical-section/ISR-safe producer-consumer access and UART error recovery. Use measured time for stream idle gaps; no tick-count-as-byte-time assumption.

**Acceptance:** finite-buffer fake reproduces previous overrun/stuck-DE bugs and passes repaired implementation; continuous frames, RX noise and stop-priority tests; hardware logic-analyzer evidence required at GP-38.

### GP-16 - Add Shared Bus Transactions, Polling and Supervision

**Depends:** GP-13, GP-14; fake byte link allows work before GP-15 hardware completion. **Maps:** F03-F05, F34, F41; GR-07, GR-08, GR-42.

**Files:** proposed `shared/comm/bus_service.{h,c}`, `master_runtime.*`, `link.*`, `stream_parser.*`, bus-service tests.

1. Expose frame metadata from receive; implement one outstanding transaction, bounded retry/timeout, send-error propagation and correlated events.
2. Reserve STOP capacity/priority, bound low-priority transactions, and schedule status/telemetry polls using effective timing config.
3. Maintain per-device freshness/reachability; a received unrelated frame cannot refresh the active device or satisfy its operation.
4. Negotiate and conservatively track accepted leases; stop before unsafe renewal margin. Update wire-budget calculation for PC plus all VCs, ACK/status and retries.
5. Offer bounded step/submit/drain API used by both target and host. Synchronous simulator pump-until-reply helpers remain test-only.

**Acceptance:** wrong-source/session/sequence, corrupted/truncated frame, lost OPEN/ACK/close, asymmetric delays, clock drift, poll starvation and full-bus tests; no direct-core feedback in acceptance path.

### GP-17 - Implement Commissioning, Discovery and Replacement Workflow

**Depends:** GP-09, GP-13, GP-16. **Maps:** F34; GR-03, GR-04, GR-31.

**Files:** commissioning code in `wc_coordinator.*`, `discovery.*`, `node_identity.*`, `apps/node_id_builder.c`, MCU identity load, inventory API/service tests.

1. Implement bounded unicast discovery over provisioned address space; record serial/role/protocol/capabilities without arming. Detect duplicates/conflicts and reject ambiguous replies.
2. Complete offline identity programming/readback procedure with unique address/serial validation. If SET_ADDRESS is offered, persist and read back it before reporting effective; otherwise return unsupported instead of a volatile success.
3. Bind zones/outlets/soil sensors explicitly, validate all role/address/destination constraints and require commissioning approval.
4. Replace an active identity transactionally: retire old binding, preserve historical attribution, introduce new unarmed binding, and never retain two active records for one destination.

**Acceptance:** 1 PC + 32 VCs; blank/duplicate identities; replacement then validate/reboot/old-node reconnect; discovery never silently truncates or arms. Experimental extra PCs are explicitly refused in baseline.

### GP-18 - Implement the Single Arbiter and Delivery Executor

**Depends:** GP-04, GP-09, GP-11, GP-12, GP-14, GP-16, GP-17, GP-21. **Maps:** F01-F03, F08-F11, F28, F32, F36, F43; GR-01, GR-02, GR-05-GR-07, GR-13, GR-17, GR-22.

**Files:** proposed `hydraulic_arbiter.{h,cpp}`, `wc_coordinator.*`, `watering_loop.*`, operation tests.

1. Implement the portable C admission/queue core and WC adapter using the lifecycle in Section 3.4 with a single queue and async durable barriers. Remove the coordinator's separate queue in the same integration change. Standalone PC later instantiates the same C core with local execution, not a competing owner.
2. Centralize idempotency/readiness/revision/scope/window/budget checks. Revalidate at dispatch; queued work can expire or become inhibited without actuating.
3. Implement operation-scoped STOP, ABORT_ALL suspension/resume and cancellation races during commit/ACK. Safety commands bypass persistence waits.
4. Executor advances only on matched accepted/observed events. All wait states have deadlines; terminal faults cannot become successful Done.
5. Commit measured/uncertain result once and leave scopes inhibited on uncertain isolation; do not reset into Idle just to start the next item.
6. Use FIFO by durable admission order among eligible ordinary requests; expiry/inhibition has explicit outcome, never silent starvation. Safety STOP preempts, but repeated manual requests do not indefinitely jump earlier automatic work. Exclusive maintenance/update/maximum-check requests acquire this same owner and cannot bypass it through a separate boolean.

**Acceptance:** GP-02 lifecycle regressions plus full every-phase cancellation matrix, lost sends/ACKs, queue bounds and two consecutive doses on wire. No alternate enqueue method bypasses admission.

### GP-19 - Make CcuRuntime the Shared Application Owner

**Depends:** GP-06-GP-09, GP-18, GP-21. **Maps:** F06-F09, F13, F32, F36; GR-01, GR-10, GR-15-GR-17, GR-42.

**Files:** `ccu_runtime.*`, proposed `ccu_ports.h`, `controllers/wc/ccu/main.c`, `sim/api/sim_api.cpp`, `controllers/CMakeLists.txt`, runtime tests.

1. Compose clock/effective-config/measurement cache, readiness, policy, arbiter, executor, fault state, bus events and storage completions in one runtime instance.
2. Define deterministic step ordering and bounded request/event batches. Add C bridge/service adapter with instance support for tests; one static target instance is an adapter choice, not hidden global logic.
3. Delete host `WateringRuntime`, fingerprint reconstruction and direct `stepWatering()` dispatch after their callers migrate. Preserve config/claims without copying live simulator truth into product state.
4. Automatic policy submits candidates through the same admission path as manual requests. Startup loads committed plan and recovers journal before enabling any new release.
5. Implement snapshot publication and bounded command mailbox contracts. Missing optional HTTP/SD/WiFi does not block local emergency control.

**Acceptance:** host and target compile/run the same orchestration; no plan = no automatic work; matched two-zone cycle, invalid-time/readiness and config-edit tests use this entry point.

### GP-20 - Complete PC Hydraulic Outputs, Sensor Protection and Pump Policy

**Depends:** GP-01, GP-03, GP-14. **Maps:** F10, F27; GR-20-GR-24, GR-48.

**Files:** `pc_controller.*`, `vc_controller.*`, calibration/quality primitives, role output adapters; controller/physics tests.

1. Expose selected outlet or validated valve mask plus mutually exclusive pump selection and bounded PWM duty. Commanded outputs are not mechanical feedback.
2. Implement configured priming/control/coast/isolation envelopes; pressure regulation uses valid common-manifold sensors and calibrated pump limits. Explicitly bound pre-pressurization/deadhead behavior.
3. Integrate pulse capture totals/quality, minimum-dose resolution and post-stop overshoot limits. Treat air/invalid meter as unknown water volume.
4. Add ADC reference/ground common-cause quality, dual-pressure plausibility with persistence, stale sensors and wet-enclosure response. VC diagnosis uses only available electrical/sensor evidence.
5. Balance healthy pump runtime between operations, preserve lifetime counters and allow one justified reserve attempt without resetting operation meter/budget. Low flow alone is not proof of pump failure. Implement the approved warning/service policy for the original 30,000-hour resource figure; display service-due status and audit any service-counter reset rather than treating that figure as a universal safe-run threshold.

**Acceptance:** all four outlets, both pumps, no unintended parallel path, meter quantization, pressure noise/mismatch, common-cause fault, empty supply/blockage/leak and reserve cases; commissioned physical tolerances remain CP-gated.

### GP-21 - Implement Scoped Fault, Readiness and Recovery Policies

**Depends:** GP-01, GP-03, GP-09, GP-20. **Maps:** F09, F12, F27, F43; GR-01, GR-22, GR-23, GR-25.

**Files:** extend `local_ui.*` and controller fault contracts; proposed `shared/control/fault_policy.{h,c}` if needed for shared matrix; commissioning/supervisor code and tests.

1. Define condition code, evidence/quality, severity, dependency scope, detection/stop bound, latch and clear prerequisites in one table.
2. Propagate uncertain VC closure to its Trunk/PC scope as appropriate, and common leak/reference faults to all dependent work. Do not reduce every fault to a zone boolean.
3. Separate acknowledgement, condition recovery, explicit requalification and re-arm. Persist essential inhibitions and expose them in snapshots.
4. Derive boot/continuous readiness and local indicator priority from real capabilities/conditions; unsupported checks are neither PASS nor hard failure of unrelated functions.

**Acceptance:** fault matrix has a case for every supported condition; unrelated safe scope remains available only where physically justified; acknowledgement cannot clear an active hazard; repair/reconcile restores only approved scope.

### GP-22 - Connect One Hydraulic and Soil World

**Depends:** GP-03, GP-09, GP-20; physical modeling can proceed alongside app integration. **Maps:** F23, F37, F41, F42; GR-21-GR-24, GR-43.

**Files:** `sim/world/{system,tank,pump,valve,flow_meter,pipe,soil,sensors,environment,topology}.*`, world configuration and physics tests.

1. Represent the actual tank -> inlet meter -> alternative pumps -> manifold -> four outlets -> Pyramid/Trunk/VC destinations. Reuse helper models; remove separate authoritative pressure-only world from acceptance mode.
2. Integrate flow by simulated duration with residual fractional pulse accumulator, pipe hold-up, leak/drain loss and destination receipt. Do not issue one pulse per tick.
3. Connect each zone's soil infiltration/drying and sensor lag to delivered water; model groups as estimates/assumptions where not individually sensed.
4. Derive controller inputs only through sensor adapters with noise, limits, delay and quality. Keep true tank/soil/flow accessible only to simulator UI/test oracles.
5. Add independent mass ledger and numerical convergence tests; deliberately corrupt a sensor to show the oracle can disagree with controller evidence.

**Acceptance:** physical dose changes tank/destination/soil/pulses consistently; zero/empty/broken/stuck/siphon cases behave plausibly; no conservation assertion is tautologically the same counter copied twice.

### GP-23 - Unify Simulation Runtime and Deterministic Pacing

**Depends:** GP-16, GP-19, GP-22. **Maps:** F13, F23, F25, F41; GR-16, GR-42, GR-44.

**Files:** proposed `sim/runtime/system_runtime.*`, `sim/core/engine.*`, `sim/world/rs485_network.*`, `sim/scenario/runtime.*`, `sim/api/sim_api.cpp`, host clock adapter.

1. Build a harness owning world, shared app, real PC/VC cores/node runtimes, virtual bus, storage ports and reset domains. It contains no alternative watering decisions.
2. Replace direct `pcFeedback()` and core-read telemetry in the product path with bus responses. Keep independent core/world reads in test oracle APIs only.
3. Use event ordering and expiry precedence from Section 3.7 in interactive and headless modes. Make scenario action timestamps and device reboot effects explicit.
4. Implement real-time/fast-run adapters; xN changes pacing, not physics dt/command semantics. Pause/step/reset invalidate stale scheduled callbacks and pending external requests appropriately.

**Acceptance:** identical seeded scenario in interactive/headless x1/x2/x10 has matching trace/outcomes at equal simulated time; heavy request traffic cannot determine elapsed control time.

### GP-24 - Implement Boundary Faults and Real Scenario Execution

**Depends:** GP-21-GP-23. **Maps:** F24, F25, F42; GR-29, GR-45, GR-46.

**Files:** `sim/world/fault.*`, UART/bus/media adapters, `sim/scenario/{config,scenario,runner,runtime}.*`, `sim/api/sim_api.cpp`, `testui/js/{app,properties}.js`.

1. Define supported fault registry with scope, parameters, activation time and expected boundary. Reject unknown/inert injections; distinguish diagnostic-flag UI demos from physical fault tests.
2. Wire electrical/mechanical/sensor/wire/media/clock faults, including intermittent/delayed/common-cause and per-device reset/power domains.
3. Make `/scenarios/run` select and execute actual validated fixtures/YAML through the shared harness, with bounded asynchronous progress/cancel/result rather than the built-in demo.
4. Ensure scenarios consume network type, plant count, initial time and physical parameters. Expose all supported fault/reboot controls in test UI without leaking them into product firmware.

**Acceptance:** injecting leak changes physics before diagnosis; CRC fault changes bytes; storage fault tears actual commit; unsupported fault returns error; selected YAML determines results and exit status.

### GP-25 - Extract Portable Product Service and Revision-Aware API

**Depends:** GP-09, GP-18, GP-19. **Maps:** F22, F32, F33, F36, F38, F39; GR-31, GR-37-GR-39, GR-42.

This task delivers the service/router contract and non-history routes. GP-27/GP-28 subsequently implement its typed-history port; until then those routes report unavailable. That follow-on integration is not a dependency of GP-25.

**Files:** proposed `controllers/wc/api/wc_service.h` and `controllers/wc/ccu/wc_service.cpp`; `wc_api.{h,c}`, `wc_api_util.h`, API tests, `docs/API.md`.

1. Replace `wc_host_model_t`/world-source actuator mutation with service requests/snapshots. Host world read hooks survive only on simulator API; product routes see controller knowledge.
2. Implement Section 3.8 v2 endpoints, structured errors, explicit target/operation ID/idempotency/revision and request-status query. Wrong-target STOP cannot act on current arbitrary delivery.
3. Expose effective config, capabilities, time validity, water/budget/inhibit state and no fake healthy defaults. GET handlers never transact on the bus.
4. Isolate JSON/HTTP parsing from service logic and host file I/O. Reuse the same service on target; portable route handlers may link to CCU once adapters are supplied.
5. If existing v1 routes are kept temporarily for current tests/UI, map them to the same service with explicit safe validation; remove fallbacks that report success on model-only changes. Freeze deprecation/removal in GP-38.
6. Diagnostic-mode edits require explicit confirmation, expected revision and an auditable change record. Enforce immutable commissioned hard limits independently of editable warning setpoints; neither passwordless UI nor TEST mode may remove those limits.

**Acceptance:** API tests use service/mock ports and production harness separately; accepted/queued differs from observed running; effective config roundtrip changes behavior; 64-bit IDs roundtrip exactly in JS.

### GP-26 - Decouple HTTP I/O, Stream Assets and Enforce Local Security

**Depends:** GP-05, GP-23, GP-25. **Maps:** F13-F16, F21; GR-08, GR-16, GR-37-GR-39, GR-42.

**Files:** `apps/sim_wc_server.cpp`, `hal/host/socket.*`, `shared/net/http.*`, `apps/static_files.*`, static/update/export transport adapters and concurrent tests.

1. Replace synchronous unbounded client handling with bounded nonblocking connections or a dedicated host I/O worker posting requests to the owner. Specify maximum clients/body/header/read/write time and backpressure.
2. Drive real-time simulation from elapsed monotonic pacing independent of select iterations. Do not hold owner state while streaming files/history/SSE.
3. Implement same-origin mutation token/origin/Host policy, content-type enforcement, explicit dev allowlist and opt-in LAN bind. Reject hostile simple POSTs server-side.
4. Stream static, export and update bodies with explicit lengths and bounded buffers; prevent slow readers from blocking STOP. SSE has sequence/snapshot invalidation and bounded per-client backlog.

**Acceptance:** slow/incomplete headers/body, slow export reader, two clients, request flood, denied origins, large plain/gzip assets and kill/reconnect tests; safety timing invariant under load.

### GP-27 - Implement Typed Production History and Retention Budget

**Depends:** GP-03, GP-09-GP-11 for records/backend, and GP-19 for production-writer integration and task acceptance. **Maps:** F18-F20, F39; GR-33, GR-34, GR-48.

**Files:** `history.{h,c}`, explicit v2 record encoder, `persist.*`, operation journal projection, sensor snapshot writer, paged media backend and storage docs.

1. Define versioned typed telemetry/event/check/operation/gap records with IDs, units, quality and timestamps; keep record payloads appropriate to kind.
2. Implement wrap/recovery ordering from valid sequence/generation, not `count == capacity`; maintain explicit gaps and safe index/checkpoint recovery.
3. Connect production measurement cadence and durable operation outcomes to appenders; deduplicate replayed journal projections by event/operation identity.
4. Budget 100 days for all series at approved rates plus events/index/headroom. Configure cadence/capacity from CP-16; if unavailable, expose actual coverage and keep GR-34 open rather than declaring a smaller ring compliant.
5. Read legacy scalar records as untyped/unknown-identity history. Never attach invented zone/sensor identity during migration.

**Acceptance:** real two-zone deliveries generate attributed records without test-only append calls; full-inventory accelerated retention, wrap/corruption, media removal and projection retry tests pass with exact records or explicit gaps.

### GP-28 - Implement Correct Query, Usage and Streaming Export

**Depends:** GP-27, GP-25; nonblocking streaming adapter from GP-26. **Maps:** F18, F20, F40; GR-35.

**Files:** `query.{h,c}`, WC history handlers, `webui/js/sections/history.js` API client contract, query/API tests.

1. Implement snapshot cursor contract from Section 3.8; preserve first unconsumed record across filtered full pages and report expiration/eviction.
2. Aggregate one declared series/unit, respect range/zone/sensor filters and carry count/gaps/uncertainty/coverage/truncation.
3. Define hot/SD merge/fallback with duplicate sequence identity and explicit missing-media status; missing SD cannot silently select an empty history over retained hot data.
4. Stream CSV/JSON pages with bounded memory and cancellation/backpressure. Usage sums the same typed operation records and honors range filters.

**Acceptance:** multi-page exact-set tests, mixed-kind ring, >16 buckets, unknown sensor, invalid time, SD loss, concurrent append/eviction and export-versus-usage reconciliation.

### GP-29 - Implement Zone-Centric Live Product UI

**Depends:** GP-05, GP-25, GP-26, GP-28; workflow screens finish with GP-30-GP-32. **Maps:** F15, F22, F33, F38-F40; GR-37, GR-38.

**Files:** `webui/js/{api,state,app}.js`, components/sections, `index.html`, styles/i18n; existing classic-script architecture retained with scoped modules.

1. Use relative service URLs, typed operation/config adapters and explicit target picker. Start generates a persistent request key and reuses it for retries; double-click cannot allocate twice.
2. Render accepted/queued/running/stopping/uncertain/terminal states from service evidence, not requested values. STOP targets the shown operation; ABORT_ALL and resume are distinct.
3. Implement complete effective policy editor: plant/group count, dose basis, mode, soil binding, weekday checkboxes, N-day anchor, explicit times, monthly day, window, duration/caps and next-run preview. Preserve unchanged fields and handle revision conflicts.
4. Refresh active views on snapshot invalidation or bounded polling; independent freshness watchdog marks stale/offline. Reconnect fetches snapshot and outstanding request result, never resubmits as new work.
5. Show measured/estimated/unknown water, tank/budgets, skip/inhibit reasons, all fault scopes/statistics, history coverage and calibration/time quality. Disable unavailable operations with reasons.
6. Expose reset reason/restart count, pump service-due state and diagnostic-edit confirmation/audit result. A user must be able to tell a configured warning change from an immutable hard-limit refusal.

**Acceptance:** desktop/mobile/keyboard configuration and start/stop paths; all nine sections; no seeded telemetry assertion; connection loss becomes visibly stale within the declared budget and recovery reconciles exactly once.

### GP-30 - Implement Real Maintenance and Check-Run Workflows

**Depends:** GP-12, GP-18-GP-21, GP-25; harness evidence GP-22-GP-24. **Maps:** F12, F36; GR-02, GR-28, GR-29.

**Files:** `maintenance.*`, `check_coordinator.*`, `check_run_c_api.*`, service/API adapters, maintenance/system-check UI and tests.

1. Separate tank refill/reconcile from line prime/load and blow-out. Replace the ambiguous maintenance FILL-only contract with explicit TANK_RECONCILE, LINE_PRIME and LINE_BLOWOUT requests/states. Implement exclusive owned valve/pump sequences with operator inlet/filter confirmation, limits, cancel and observed progress.
2. Account real water versus air runtime appropriately; no instant `apply(requested_volume)` success.
3. Define supported check registry and profile expansion; reject unknown IDs. Minimal/medium non-actuating checks use actual producer results; maximum explicitly requests hydraulic ownership and water.
4. Add deadlines, terminal aggregation, cancellation stop verification and durable incomplete-on-reboot state. COMM_LOAD arithmetic is a feasibility calculation; actual traffic stress is a separate measured check.

**Acceptance:** every profile terminates honestly; unsupported never PASS; maintenance conflicts reject; cancellation/power loss through every outlet stops and retains incomplete/uncertain outcome.

### GP-31 - Complete PSU Link, Power Policy and Safe Shutdown

**Depends:** GP-04, GP-10, GP-19, GP-21, GP-25; hardware facts CP-01/CP-12/CP-13. **Maps:** F35, F36; GR-26, GR-27, GR-30.

**Files:** `psu_controller.*`, `psu_runtime.h`, PSU/CCU mains, proposed bounded PSU-link codec/runtime, service power handlers and tests.

1. Define heartbeat/rail request/status/measurement/shutdown messages on the existing separate link; do not add PSU to the 33-node irrigation bus count.
2. Wire real source/rail/temperature availability and local protection; represent battery charge/reserve only to the supported confidence level. Unknown chemistry/status blocks speculative charging logic.
3. Implement bounded reboot/grace/load-shed behavior and externally powered PC exception, with output assertions on every state path.
4. Poweroff requests owned stop/isolation, essential flush and ready acknowledgement before rail removal; emergency protection can cut applicable power without waiting for slow storage, reporting incomplete recovery.
5. Default battery policy stops safely. Enable finish-current-dose only with a commissioned reserve calculation covering remaining pump/valve/control energy and shutdown margin; invalidate that permission when voltage/temperature/quality evidence no longer supports it. Never start another queued dose under that exception.

**Acceptance:** source transfer, brownout/inrush, heartbeat expiry/recovery, repeated CCU reset, low battery/temp, stopped-versus-uncertain shutdown and external-PC tests. Physical thresholds remain gated until measured.

### GP-32 - Implement Feasible Per-Role Update and Recovery

**Depends:** GP-10, GP-18, GP-25, GP-31; CP-17. **Maps:** F17, F36; GR-36.

**Files:** `shared/data/update.*`, update service/API/UI, target bootloader/partition configuration, chunk codec if node transfer supported, update tests.

1. Publish role/hardware/protocol/size/staging/activation/recovery capabilities. Budget real ELF/bin image sizes against actual fixed memory; no 256-byte demonstration presented as updater.
2. Stream chunks within HTTP/wire limits including encoding overhead; durable offset/hash verification and resumable status survive browser/process reset. UI uses acknowledged received offset, not a local progress guess.
3. Acquire exclusive ownership through the same arbiter used by watering/maximum self-test, with verified stop and power prerequisites; remove unconditional `irr_update_set_maintenance(..., true)` initialization. Implement cancel/reject/retry and second-update lifecycle.
4. Define activation handoff and post-boot version confirmation. Implement supported loader/recovery within reserved existing regions; if autonomous recovery cannot fit, explicitly require existing wired programming and leave remote activation unavailable for that role.
5. Reject incompatible/old unsafe protocol images and invalid manifests. CRC integrity is not authenticity; uphold trusted-local deployment and document residual update trust.

**Acceptance:** realistic-size image, wrong role/version/length/hash, tear at every stage, cancel/reload/retry, second update and post-boot confirmation. Never mark “running new firmware” merely because activation state was stored.

### GP-33 - Implement PC-Only Runtime and Authority Handover

**Depends:** GP-06-GP-09, GP-11, GP-12, GP-14, GP-18, GP-20, GP-21, GP-27, GP-28. **Maps:** F06, F27; GR-01, GR-09, GR-13-GR-17, GR-20-GR-25, GR-32-GR-35 as applicable to PC-only capabilities.

**Files:** `standalone.*`, proposed `controllers/pc/pc_runtime.{h,c}`, PC main, FRAM adapters, config-transfer/readback service, standalone scenarios/tests, `firmware/CMakeLists.txt`.

1. Reintroduce actual runtime use of four-entry standalone program/scheduler/clock/budget/journal, not self-check-only linkage. Use shared C primitives; do not link CCU C++ orchestration into PC.
2. Persist role/program/revision/enable and counters to existing storage; load/readback/explicit enable required. No valid enabled program means safe wait, not automatic defaults.
3. Route standalone candidates through local admission and the same PC operation executor with IDs, budgets, stop/fault fencing and outcomes.
4. WC-controlled loss never enables AUTO. Ownership change requires safe stop and a committed role transition; diagnostic computer defaults read-only and cannot become a second master by accident.
5. Persist typed operation results and bounded local telemetry/events in existing PC FRAM. Reuse GP-28's snapshot/filter/cursor semantics through read-only diagnostic query-open/query-next/query-close messages over the existing PC RS-485 link; fragment responses within the v2 payload limit, with token/offset/length and bounded timeout. Add a host diagnostic command/tool that reassembles records and exports CSV/JSON without claiming actuator ownership. Report local retention/eviction explicitly. GP-01 must explicitly approve the scope of GR-34's 100-day retention for PC-only versus WC-equipped systems based on CP-16: if PC-only cannot meet an applicable mandatory retention target on fixed media, keep that gate open or obtain a documented scoped exclusion. Limited FRAM capacity is not an automatic waiver, nor permission to add hardware.
6. Handover transfers/readbacks program revision and reconciles outstanding claims, tank state, counters and recent cap debits before switching authority. No mode change replenishes a water allowance or discards uncertain results. Unknown/partial transfer leaves the PC safely unarmed.
7. Add a diagnostic clean-shutdown command for the externally powered PC: stop/isolate, commit results and enable/suspension policy, close the current guard, report ready-for-power-removal, and prohibit new starts until explicit reopen or reboot. On authority change, persist old-authority disarm/guard close before the new authority opens its guard and is enabled; verify readback at both ends. Interrupted transfer leaves neither authority authorized to start. Unplanned removal intentionally requires recovery/re-enable under the approved boot-guard policy.

**Acceptance:** PC-only fixture with no WC/VC executes four Pyramid schedules, repeats doses, survives reboot without replay and preserves counters/caps. Test clean/unclean shutdown, lost handover acknowledgements and source/destination guard states. Two real standalone deliveries and one interrupted dose produce attributed typed records; diagnostic paged export matches the local ledger exactly or reports explicit eviction/gaps. Diagnostic/mode conflicts, retention scope and resource limits are tested.

### GP-34 - Bind Complete Target Services to Existing Hardware

**Depends:** GP-15-GP-21, GP-25-GP-28, GP-30-GP-33; verified applicable CP items. **Maps:** F04, F06, F10, F27; GR-08, GR-16, GR-20-GR-36, GR-42, GR-48.

**Files:** role mains; `hal/mcu/stm32g0/*`, `hal/mcu/rp2350/*`; FreeRTOS configs/startup, `firmware/CMakeLists.txt`, `cmake/size_check.cmake`, portable service build targets.

1. Implement actual sensor acquisition/capture and outputs using confirmed existing pins: ADC/reference/ground, pulse input, I2C/FRAM, pressure/LEVEL where wired, 1-Wire technique, timers/PWM, RTC and LEDs/local UI where verified. RTC/display/PSU-link availability remains gated by CP-01/CP-12/CP-15. Missing interfaces report unavailable and inhibit dependent operations; no placeholder can close the hardware gate.
2. Apply local PC/VC/PSU output structs at safe startup and every control cycle; test watchdog/reset output defaults. Bound driver transactions/timeouts.
3. Bind CCU journal/config/history to actual NOR/FRAM/SD with bounded page cache; no host arrays/file includes. Link complete product service and portable route handlers with lwIP/cyw43 adapter, provisioning and local URL/display capability.
4. Implement owner-task mailbox/storage completions/snapshots, priorities and watchdog progress contracts; storage/HTTP services must be real, not tasks that only sleep.
5. Load effective plan/claims/clock before autonomous release; node sessions and configuration readback precede arm. Preserve standalone PC independence.
6. Add failing dependency/symbol checks: shared control/data/comm and `wc_service` cannot include `wc_api.h`, `irr_wc_world_source_t`, simulator or host-I/O headers. The portable HTTP handler target may include its own API header but must not allocate `g_sd_backing` or import host-only `IRR_WC_API_*` storage layouts. Verify target link maps accordingly rather than blanket-banning the intended portable HTTP service.

**Acceptance:** all four complete operational images pass flash/RAM gates; target routes exclude simulator symbols; GPIO/UART/media/clock/HTTP bring-up evidence and stack/IRQ measurements recorded. Compile-only completion is explicitly insufficient.

### GP-35 - Complete Browser and Concurrency Acceptance

**Depends:** GP-26, GP-29-GP-32; optional enhancement cases added when implemented. **Maps:** F14-F16, F22, F26, F38; GR-37-GR-40, GR-47.

**Files:** `webui/playwright.config.js`, `webui/tests/acceptance.spec.js` plus focused specs, `test_webui_serve.c`, concurrent/server tests.

1. Launch `sim_wc_server` with isolated state and deterministic fixture/time; remove reference to deleted `wc_server`.
2. Test all assets/nine sections, mobile/keyboard, target selection, policy preview, monthly save, 409 revision conflict, manual STOP/ABORT and effective result reconciliation.
3. Assert dynamic controller-derived values and quality, not `68/750/92`. Check soil/tank changes against independent simulator truth through test-only endpoints.
4. Test successful snapshot then server death, reconnect, dropped event sequence, duplicate POST, two tabs, slow export/update, cross-origin denial and confirmed/audited diagnostic edits that cannot override hard limits.

**Acceptance:** browser suite catches the original JS/static issues and stale/false state; no data preservation or actuator assertion relies solely on HTTP 200.

### GP-36 - Rewrite Acceptance Scenarios and Add Fault/Crash Matrix

**Depends:** GP-23, GP-24, GP-27-GP-33, GP-35. **Maps:** F24-F26, F45; GR-43-GR-47.

**Files:** `scenarios/`, `configs/{default,standalone,maximum}.yaml`, runner/test registration, proposed `tests/requirements.json` and validation tool, `docs/TESTING.md`.

1. Preserve useful direct-module scenarios under component labels; replace proxy system claims with shared-runtime/bus/world tests. Include default two-VC mixed network, PC-only and PC-plus-32-VC fixtures.
2. Implement GS-01-GS-46 as applicable case families, parameterizing fault phase, target, quality, reset boundary and timing rather than merely adding filenames.
3. Require independent physical/pulse/ledger/operation oracles and negative assertions for unintended outputs, replay and wrong-scope flow.
4. Add crash matrix for admission/dispatch/outcome/config/compaction/update and property-based parser/time/counter tests. Use seeded bounded inputs for reproducibility.
5. Add targeted mutation checks that remove a safety guard/durable barrier/measurement writer and demonstrate scenario failure. Validate unique case IDs and requirement mappings automatically.

**Acceptance:** every M requirement has component plus appropriate system/hardware evidence or explicit open gate; at least 50 original scenario requirement remains satisfied semantically, not just by registration count.

### GP-37 - Enforce CI, Resource and Reproducibility Gates

**Depends:** GP-02 for infrastructure start; full gate depends GP-34-GP-36. **Maps:** F26, F27, F45; GR-46-GR-48.

**Files:** `.github/workflows/ci.yml`, `CMakeLists.txt`, `CMakePresets.json`, CMake test/resource helpers, toolchain bootstrap docs.

1. Split host warnings-as-errors, ASan/UBSan, browser and cross-build jobs. Exclude RTOS sanitizer cases only with documented vendor limitation; keep separate RTOS scheduling/stall tests.
2. Required cross-build fails if toolchain is missing instead of silently warning/skipping. Pin dependencies/toolchains and make clean checkout setup reproducible.
3. Publish revision/config/seed/requirements coverage, JUnit, sanitizer/browser artifacts, full image maps/sizes and memory ledger. Validate no simulator/host-only symbols in target.
4. Add bounded-work/resource regressions for scheduler, queues, caches, maximum inventory and history/export. Account for stacks/heap plus static memory, not ELF data alone.

**Acceptance:** all declared release gates run or fail explicitly; no stale report or skipped tool masquerades as a pass. Missing hardware measurements stay open outside CI rather than being fabricated.

### GP-38 - Migrate, Qualify Hardware and Reconcile Handover

**Depends:** GP-01-GP-37 applicable mandatory work. **Maps:** all M requirements; GR-04, GR-31-GR-36, GR-47-GR-48 in particular.

**Files:** data migration tooling/fixtures, deployment scripts, `README.md`, `docs/FILE-INDEX.md`, `docs/implementing.md`, architecture/API/storage/build/testing docs, capability/resource/blocked registers.

1. Execute Section 5 migration/rollout tests with old state images and mixed protocol versions; archive raw originals and never auto-arm migrated unknown mappings/calibration/budgets.
2. Verify existing schematic/rail/pin/clock/media facts and all applicable CP values; measure full-inventory bus/DE/IRQ latency, pulse capture, pressure/control/stop/overshoot and stack high water.
3. Validate isolation/siphon limits and external-PC safety. A hazardous path not isolatable with fixed hardware remains a documented deployment exclusion/manual procedure, not a passed requirement.
4. Run the complete vertical slice repeatedly through target power loss, faults, restart, config edit, second dose, UI and durable result reconciliation.
5. Replace stale as-built claims, publish operating/commissioning/replacement/refill/maintenance/update/recovery procedures and requirement-to-evidence matrix. Record accepted exclusions with rationale and scope; do not silently lower requirements to match implementation.

**Acceptance:** release checklist in Section 8 is complete, no applicable safety blocker, and all documentation describes the actual release. Only then label unattended operation supported for the qualified configuration.

### GP-39 - Add Optional Seasonal, Localization, Notifications and Backup Features

**Depends:** GP-09, GP-11, GP-19, GP-25, GP-29; implementation may precede GP-38, but must not delay core safety fixes. **Maps:** GR-18, GR-40, GR-41; GS-20, GS-38, GS-41.

**Files:** policy/config services, local UI/i18n, notification adapter, backup/import service and tests.

1. Implement date-range/zone disable/timed suspension/manual seasonal factor with no catch-up and caps applied after scaling. Expiry/restart never resumes cancelled work.
2. Add locale selector/persistence and complete dynamic fault labels; existing required critical indication remains mandatory even if optional remote notification is deferred.
3. Queue/rate-limit notifications outside control; local durable events survive network failure. Redact credentials.
4. Export/import versioned config independently of secrets/history; reset variants disarm and preserve lifetime counters unless an explicit service procedure authorizes reset. Imported mappings require validation/re-arm.

**Acceptance:** GS-20/GS-38/GS-41; optional services disabled/unavailable cannot change safety deadlines or admit water.

### GP-40 - Add Optional Weather/Temperature Advisory Policy

**Depends:** GP-39, GR-19 adoption and suitable existing inputs; not required for baseline acceptance. **Maps:** GR-19; GS-20.

**Files:** proposed optional weather adapter under WC service layer, policy/config/UI and provider fixture tests. Keep network libraries out of PC/VC.

1. Implement explicit per-zone outdoor/covered/indoor applicability, opt-in source/location, timestamp/freshness and configured bounded fallback.
2. Weather can inhibit or scale within hard dose/campaign/tank limits; no automatic blow-out, added sensor or speculative ET/plant-health guarantee.
3. Make provider errors, stale data and adjustments visible; external requests occur in low-priority bounded worker and never become a control-clock source.

**Acceptance:** stale/absurd/missing forecasts, indoor zones and network timeout tests; manual and hard safety policies remain effective with provider absent.

## 5. Data and Deployment Migration

### 5.1 Compatibility Matrix

| Boundary | Migration behavior |
| --- | --- |
| Internal C/C++ APIs | Update in-tree callers together. Do not maintain bypass methods solely to make old tests pass. Tests change to the new ownership contract. |
| Wire v1 -> v2 | Upgrade only while stopped/unarmed. Reject incompatible actuation; inventory may display mismatch. A compatibility HELLO probe is allowed only if it is read-only and cannot trigger v1 outputs. No simultaneous dual control protocol. |
| Existing config/zone files | Recognize exact old schema/layout, decode into a candidate, assign stable IDs with a stored mapping, preserve names/settings where valid, and mark newly required safety fields unknown. Validate/write new generation beside old; switch manifest only after sync/readback. |
| Identity flash | Preserve immutable serial and verified programmed address. Do not overwrite identity during generic factory reset/update. New boot/session metadata needs an explicit wear/partition budget. |
| Existing scalar history | Keep read-only/exportable with original flags and unknown sensor/zone identity. Never rewrite it as measured per-zone data. New typed writes use a new region/generation. |
| Existing counter/tank snapshot | Preserve known lifetime values; absent/ambiguous water and budgets recover unknown/conservative, not full/zero-use. Require documented reconciliation before auto-enable. |
| Existing v1 HTTP | Bundled UI migrates to v2. Optional transitional adapters call the same service and reject unsafe ambiguity. Publish supported versions/removal; never let v1 keep direct simulator mutation. |
| Rollback | Keep old firmware/state export only where storage permits. Old firmware must not parse new schema accidentally. If downgrade cannot safely read current state, require explicit restore/recommission with outputs off; do not promise transparent rollback. |

### 5.2 Crash-Safe Migration Sequence

1. Stop/isolate and suspend; export current state and record current firmware/protocol/schema versions.
2. Validate target capability/space and recovery method. Refuse migration when spare layout/backup or existing programming recovery is insufficient.
3. Decode old records into bounded candidate state; no actuator changes and no destruction of old valid generations.
4. Write new records/checkpoint to inactive region or new host file, sync, reopen/readback and validate CRC/schema/references.
5. Publish redundant manifest generation last, sync, then recover through normal startup. Incomplete migration selects the old valid manifest or unarmed recovery, never a mixed image.
6. Verify identity/address/calibration/claims/counters/history coverage and require explicit re-arm of changed/unknown scope.
7. Reclaim old storage only after the defined recovery retention interval and documented backup policy. Update release evidence, not just a migration success flag.

## 6. Dependency Waves and Parallel Work

| Wave | Tasks | Gate / useful parallelism |
| --- | --- | --- |
| A: contracts and immediate containment | GP-01-GP-05 | GP-03 contracts unblock portable work; GP-04 safety and GP-05 parser/UI repairs can proceed independently after regression definitions. |
| B: portable foundations | GP-06-GP-17, GP-20-GP-21 | Clock/scheduler/moisture, media/journal/budget, protocol/node/UART/bus, and local hydraulic/fault lanes can run separately after contract freeze. Respect per-task dependencies. |
| C: shared application and predictive harness | GP-18-GP-19, GP-22-GP-24 | Arbiter needs durable/bus contracts; physical world can develop in parallel; GP-23 joins them into one system runtime. |
| D: operational services | GP-25-GP-33 | History/query lane, API/transport/UI lane, maintenance/check lane, PSU/update lane and PC standalone lane integrate against stable services. |
| E: qualification | GP-34-GP-38 | Target services, browser/system scenarios, CI/resource evidence and migration/hardware handover. CI scaffolding begins earlier; final gate waits for complete services. |
| Optional | GP-39-GP-40 | Add only after core contracts are stable. Feature omission remains explicit and does not masquerade as an implemented requirement. |

Do not parallelize changes to the same central `wc_api.c`/`sim_api.cpp` ownership paths without first extracting/fixing the service seam and agreeing the contract. A developer can implement a service behind a fake port before target drivers are ready, but must replace the fake in qualification and label its evidence correctly.

## 7. Traceability

### 7.1 Requirement Owners

| Requirements | Primary tasks |
| --- | --- |
| GR-01 | GP-01, GP-04, GP-18, GP-19, GP-33 |
| GR-02 | GP-03, GP-18, GP-30, GP-32 |
| GR-03-GR-04 | GP-09, GP-13, GP-17, GP-38 |
| GR-05-GR-06 | GP-02, GP-03, GP-11, GP-14, GP-18, GP-25, GP-29 |
| GR-07-GR-08 | GP-13-GP-17, GP-26, GP-34 |
| GR-09 | GP-03, GP-09, GP-20, GP-29, GP-33 |
| GR-10-GR-12 | GP-08, GP-09, GP-19, GP-22 |
| GR-13 | GP-11, GP-12, GP-18, GP-33 |
| GR-14 | GP-07, GP-09, GP-29, GP-33 |
| GR-15-GR-16 | GP-06, GP-19, GP-23, GP-26, GP-33, GP-34 |
| GR-17 | GP-07, GP-11, GP-18, GP-19, GP-33 |
| GR-18-GR-19 | GP-39, GP-40 |
| GR-20 | GP-14, GP-18, GP-20, GP-22, GP-34 |
| GR-21 | GP-12, GP-22, GP-34 |
| GR-22-GR-25 | GP-18, GP-20, GP-21, GP-22, GP-34 |
| GR-26-GR-27 | GP-04, GP-31, GP-34 |
| GR-28-GR-29 | GP-24, GP-30, GP-34 |
| GR-30 | GP-31, GP-34 |
| GR-31 | GP-05, GP-09, GP-17, GP-25, GP-29 |
| GR-32 | GP-10, GP-11, GP-33, GP-34, GP-38 |
| GR-33 | GP-11, GP-18, GP-27, GP-28, GP-33 |
| GR-34-GR-35 | GP-10, GP-27, GP-28, GP-33; PC-only retention scope requires explicit GP-01 decision |
| GR-36 | GP-32, GP-34, GP-38 |
| GR-37-GR-39 | GP-05, GP-25, GP-26, GP-29, GP-35 |
| GR-40-GR-41 | GP-21 for mandatory fault indication; GP-39 for enhancements |
| GR-42 | GP-16, GP-19, GP-23, GP-25, GP-26, GP-34 |
| GR-43-GR-45 | GP-22-GP-24 |
| GR-46-GR-48 | GP-02, GP-07, GP-15, GP-34-GP-38; resource checks apply to every task |

### 7.2 Audit Closure Owners

| Findings | Tasks that must produce closure evidence |
| --- | --- |
| F01-F03 | GP-04, GP-14, GP-16, GP-18 |
| F04-F05 | GP-13-GP-16, GP-34 |
| F06-F09 | GP-04, GP-06-GP-12, GP-18-GP-19, GP-33-GP-34 |
| F10-F12 | GP-18, GP-20, GP-30, GP-34 |
| F13 | GP-23, GP-26 |
| F14-F16 | GP-05, GP-26, GP-29, GP-35 |
| F17 | GP-32, GP-34 |
| F18-F20 | GP-10, GP-27, GP-28 |
| F21-F22 | GP-05, GP-09, GP-25, GP-29 |
| F23-F25 | GP-22-GP-24, GP-36 |
| F26-F27 | GP-20, GP-34-GP-38 |
| F28-F31 | GP-07, GP-08, GP-12, GP-14, GP-18, GP-06 for calendar |
| F32-F34 | GP-09, GP-13, GP-17-GP-19 |
| F35-F36 | GP-04, GP-18, GP-25, GP-30-GP-32 |
| F37 | GP-12, GP-22 |
| F38-F40 | GP-25, GP-27-GP-29, GP-35 |
| F41-F42 | GP-22-GP-24 |
| F43 | GP-21, GP-18 |
| F44 | GP-10, GP-38 |
| F45 | GP-02, GP-35-GP-37 |

### 7.3 Acceptance Scenario Ownership

| Scenarios | Implementation / qualification owners |
| --- | --- |
| GS-01-GS-02 | GP-04, GP-18, GP-19, GP-33 |
| GS-03-GS-04 | GP-13, GP-16, GP-17 |
| GS-05-GS-08 | GP-14-GP-18, GP-25 |
| GS-09 | GP-09, GP-20, GP-22 |
| GS-10-GS-14 | GP-06, GP-08, GP-12, GP-19, GP-22 |
| GS-15-GS-17 | GP-06, GP-07 |
| GS-18-GS-19 | GP-09-GP-12, GP-18-GP-19 |
| GS-20 | GP-39, GP-40; optional weather cases conditional |
| GS-21-GS-26 | GP-12, GP-20-GP-24 |
| GS-27-GS-28 | GP-04, GP-31 |
| GS-29-GS-31 | GP-30, GP-31 |
| GS-32-GS-33 | GP-05, GP-09-GP-11, GP-25 |
| GS-34-GS-36 | GP-27, GP-28, GP-33 for standalone record/export variants |
| GS-37 | GP-32 |
| GS-38-GS-40 | GP-26, GP-29, GP-35, GP-39 for enhancements |
| GS-41 | GP-39 |
| GS-42-GS-44 | GP-22-GP-24 |
| GS-45-GS-46 | GP-34, GP-36-GP-38 |

GP-36 maintains the machine-readable detailed mappings. Tables here assign work; they do not claim tests exist or passed.

## 8. Verification Commands and Exit Gates

Use clean, separate build directories for host/sanitizer/target. Current commands, to be kept working or deliberately updated in GP-37:

```sh
cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug -DIRR_WARNINGS_AS_ERRORS=ON
cmake --build build/host --parallel
ctest --test-dir build/host --output-on-failure --no-tests=error

cmake -S . -B build/sanitize -DCMAKE_BUILD_TYPE=Debug -DIRR_BUILD_TARGET=OFF \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build/sanitize --parallel
ctest --test-dir build/sanitize -E 'rtos_' --output-on-failure --no-tests=error

cmake --preset target
cmake --build --preset target
```

Run Playwright from `webui/` after installing its pinned dependencies and browser runtime using the project's package scripts/config. GP-35 fixes the current launch path before treating its results as meaningful. Hardware tests require explicit safe fixture setup and operator approval for physical actuation; simulation authorization is not hardware authorization.

Milestone gates:

| Gate | Required evidence |
| --- | --- |
| G0: scoped design | GP-01 decisions/capabilities and CP gates; no guessed physical limits. |
| G1: corrected cores/contracts | Regression fixes, v2 codecs, local idempotency, clock/scheduler/moisture and PSU output tests. Safe behavior remains when adapters unavailable. |
| G2: durable shared host slice | Shared runtime plus actual bus path; two real simulated doses, stop/abort, crash recovery, per-zone budget/soil and effective config. |
| G3: complete host product | Live UI, production typed history, maintenance/check/update capabilities, default durability, hostile/slow-I/O tests, all applicable GS cases. |
| G4: complete target software | Operational drivers/services and PC-only runtime linked within actual memory; no placeholder healthy readings or sleeping-only service tasks counted complete. |
| G5: qualified deployment | Measured target timing/stack/clock/media/hydraulics, migration/recovery, full fixture and documentation; all adopted M requirements have evidence and no unresolved applicable safety gate. |

Every task's completion record must include changed files, requirement IDs, before/after tests, exact revision/build configuration, resource deltas where relevant, unresolved CP dependencies and current capability status. Never close F28 with coordinator totals alone, F35 with only a state enum, GR-34 with a one-series ring count, or GR-42 with only successful compilation.

The release remains unqualified until G5. If the fixed hardware prevents an originally promised measurement or safe unattended behavior, revise the scoped capability with explicit approval and honest unsupported/estimated reporting; do not work around it by fabricating evidence or adding hardware outside this plan.
