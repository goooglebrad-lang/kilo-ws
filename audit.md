# Project Audit

Date: 2026-11-04. Audited revision: `e73a765`. Scope: requirements alignment, architecture, implementation reliability, simulation/testing, documentation, and a proposed remediation plan. This audit changes no application code.

Second review: 2026-11-04, same application revision. Read this together with [`requirements/gpt_requirements.md`](requirements/gpt_requirements.md), which analyzes original requirement inconsistencies and proposes software-only refinements within the fixed hardware. Sections 11-15 append the second-pass findings, evidence, revised priorities and requirement mappings. F01-F27 remain the first-pass baseline; F28-F45 add distinct findings or materially expanded integration gaps. Proposed new requirements are not misrepresented as obligations already approved in the original specification.

## 1. Executive Assessment

**The repository is a substantial, useful host prototype with reusable embedded control primitives, but it is not yet a validated implementation of the complete irrigation system.** The strongest work is in bounded portable modules, explicit controller state, serialization, storage primitives, and automated module tests. The largest weaknesses are integration correctness, divergence between execution paths, and acceptance evidence that is weaker than the completion language suggests.

Release-blocking examples include STOP/ABORT not issuing actuator stop commands, repeated START resetting dose accounting, target communication that cannot reliably complete a command/feedback cycle, and the default HTTP static server truncating a required JavaScript asset. Simulation results cannot yet validate core hydraulic or communication decisions end to end: the interactive simulator's mass-balance world is disconnected from its topology actuators, while many scenarios bypass the bus or substitute a simpler behavior for the stated requirement.

The second review additionally reproduced false accounting of a second automatic delivery without new flow, repeated counting of missed schedules, loss of the soak guard at day rollover, and PSU outputs remaining enabled after CCU-heartbeat grace expiry. These are current code defects, not merely gaps against the newly proposed requirements.

Do not deploy this revision for unattended physical watering. Continue using it for development, with the limitations below made visible. Do not interpret the green host suite or successful target size reports as product acceptance.

## 2. Scope and Evidence

The requested `input_docements` directory does not exist; the actual directory is `requirements/input_documents`. The review covered its Markdown requirements (`system`, `wc`, `pc`, `vc`, `sim`, `simui`, `webui`, `webui2`, and `ui_draft`), `docs/FILE-INDEX.md`, `README.md`, the S01-S39 implementation record, the architecture/module/storage/build/API/testing documents, and the development plans under `plans/`. Relevant controllers, firmware entry points, HALs, shared libraries, simulator paths, Web UIs, CI, and tests were inspected.

The original requirements are the baseline. Later plans explain design choices but do not, by themselves, waive original functional requirements. In particular, `webui2.md` expands the earlier five-section UI into nine sections; this is not a reason to report the nine-section implementation as a deviation. `system.md:13` explicitly permits passwordless access: authentication is not treated as an original requirement, although cross-origin command protection remains advisable.

Evidence gathered during the audit:

| Verification | Result and interpretation |
| --- | --- |
| Existing host CTest suite | 169/169 passed: 56 unit, 8 integration, 4 RTOS, 101 scenario registrations. |
| Fresh out-of-tree Debug build and CTest | 169/169 passed. Establishes reproducibility of the authored tests, not completeness of acceptance coverage. |
| Focused API/query/static-serving tests | 4/4 passed despite the uncovered defects in those paths. |
| Live static asset response | `/js/i18n.js` returned 16,383 bytes; source size was 19,938 bytes. |
| Live update request | A 300-byte image manifest was rejected with HTTP 400. |
| Small query reproduction | Six records, page size three: first page `0,1,2`, next cursor `4`; second page `4,5`. Record `3` was lost. |
| Wrapped/corrupted history reproduction | Four slots, six appends, one corrupt slot: recovered order was sequences `5,6,3`, not chronological order. |
| Target resource evidence | Existing size reports indicate all four images fit. They were inspected, not independently established by a fresh hardware run. |

Limitations: no physical hardware, logic-analyzer, browser/mobile, or long-duration acceptance run was performed. A fresh ASan/UBSan attempt did not complete because temporary storage filled during linking; it is not a sanitizer pass or a code failure. The PDF `requirements/input_documents/web ui draft.pdf` could not be decoded by the available review tooling, and `pdftotext` was unavailable. Its Markdown companion was reviewed, but visual/PDF-only requirements remain unverified. Historical reports named under `build/reports/` were not available and cannot be accepted as current evidence.

Findings below distinguish observed reproductions from source-level defects and documented deferrals. File/line references identify this revision and will shift after edits. Priority definitions: **P1** = safety, major functionality, data correctness, or acceptance blocker; **P2** = significant robustness, usability, or maintainability issue; **P3** = lower-risk improvement. Priority is remediation urgency, not a claim that every issue is currently reachable on physical hardware.

## 3. Requirements Alignment

| Requirement family | Assessment | Evidence / remaining gap |
| --- | --- | --- |
| Shared C protocols, C/C++ controllers, FreeRTOS | Largely aligned at module/build level | Good language separation and target images; host RTOS tests do not exercise the complete target application task set. |
| WC orchestration of PC and up to 32 VCs on one RS-485 bus | Partial | Shared codecs/node runtimes exist; target feedback, supervision, DE turnaround, and RX buffering are incomplete or defective (F03-F05). |
| Default mixed Pyramid/Trunk topology | Partial | Topology and network-type editing exist; portion calculation and network-specific hydraulic behavior are not established by the scenarios (F10, F24). |
| PC-only autonomous four-Pyramid configuration | Not integrated on target | Standalone primitives exist, but the PC firmware excludes them and does not execute a stored program (F06). |
| Scheduled and moisture-triggered autonomous watering | Partial on host; not operational on target | Host entries are created; target entries are not. Multi-zone moisture uses one reading, and claims are not durably integrated (F06-F08). |
| Local protection, safe interruption, dose accounting | Good primitives; critical integration defects | Conservative PC/VC cores, but abort, repeated START, boot admission, and requested-versus-measured accounting need correction (F01-F02, F09-F11). |
| Initialization, self-tests, fault significance, communication statistics | Partial | Check coordinators and diagnostics exist; check-run completion/stop verification and UI fault reporting remain deficient (F12, F22). |
| Browser configuration and operation on phone/computer | Partial; default served UI broken | Nine-section UI is present, but static truncation, global JS collisions, loopback URLs, and uncovered workflows prevent acceptance (F14-F16, F22). |
| Durable configuration, counters, logs, history | Strong foundation; incomplete durability | CRC records/two-slot commits are useful; process-crash durability, pagination, damaged-ring recovery, and fallback behavior are defective (F08, F18-F20). |
| WC/PC/VC software update and recovery | Demonstration only | Tiny staging, incompatible chunk limits, unsupported roles, and incomplete lifecycle; physical bootloader remains deferred (F17). |
| Full software simulation and at least 50 automated fault scenarios | Quantity achieved; semantic coverage incomplete | 101 scenario files exist, but several are proxies and simulation paths diverge (F23-F26). |
| File-configurable world, editable faults, reusable application code | Partial | Strict fixtures and topology editing are useful; some configuration/fault inputs are ignored and host/target orchestration differs. |
| Detailed English implementation documentation | Broad coverage, unreliable current-state reconciliation | Extensive documents exist but contradict one another and overstate some integration gates (Section 7). |

No overall completion percentage is assigned: the requirements do not have agreed weights, and a high fraction of implemented helpers cannot compensate for an absent end-to-end safety path.

## 4. Architecture and Control Findings

### F01 - P1: Manual STOP/ABORT does not stop the active delivery

`WateringCoordinator::abort()` only changes the phase to `Aborted`; the next step changes it to `Idle`, without emitting `PcStop` or `VcClose` (`controllers/wc/ccu/wc_coordinator.cpp:268-272,449-451`). The HTTP STOP/ABORT routes reach this path through the simulator (`controllers/wc/api/wc_api.c:3889,3903`; `sim/api/sim_api.cpp:1949-1952`). The queued work is not explicitly cancelled either.

**Impact:** the API can acknowledge cancellation while local controllers continue until volume/permit/lease termination. With queued work present, the next step changes Aborted to Idle and the following step starts dequeuing work again. STOP and ABORT currently use the same simulator path. This is not a hardware-only deferral. Proposed operation-scoped STOP versus latched ABORT_ALL semantics are specified separately in GR-05.

**Change/test:** implement an explicit stopping/isolation state, define whether queued orders are cancelled, emit stop/close commands, and retain an incomplete/uncertain outcome until observed safe. Test STOP and ABORT during every delivery phase, with queued orders, lost replies, and stuck valves; assert output and flow cessation bounds, not just coordinator state.

### F02 - P1: Duplicate START can reset dose accounting

`irr_pc_start()` rejects terminal states but not an already-active order; it replaces the order and resets `dose_pulses_at_start` (`controllers/pc/pc_controller.c:86-122`). The node dispatcher applies decoded commands without session/sequence deduplication (`shared/comm/node_runtime.c:56-92`), and the PC binding ignores the START acceptance result (`controllers/pc/pc_node.c:15-22`).

**Impact:** retransmitted or overlapping START can restart the volume baseline and over-deliver. The tested `irr_link_t` deduplication primitive is not equivalent to using it in this command path.

This applies while an order is active. After normal completion, a different problem occurs: terminal STOPPED rejects the next START and can produce a false-success report without new water (F28). Fixing replay must preserve the ability to start a distinct later operation safely.

**Change/test:** correlate operations with an identity/session, make duplicate START idempotent, reject a different active order, and return explicit acceptance/rejection. Replay identical and stale frames after partial delivery; verify unchanged metering and no additional actuation.

### F03 - P1: Target CCU lacks a complete request/feedback protocol

The CCU task receives `STATUS_ACK`/`PC_STATUS_ACK` but never issues the corresponding STATUS polls (`controllers/wc/ccu/main.c:164-232`); nodes answer status only on request. Feedback handling drops the sender identity and treats any matching message type as feedback for the active operation. Send return codes are discarded. `AwaitVcAck` has no timeout or retransmission (`wc_coordinator.cpp:347-365`), and target reachability is initially set during discovery rather than maintained by ongoing link-loss supervision.

**Impact:** even after UART and plan-loading work, a normal target VC delivery cannot reliably progress, and unrelated/stale feedback could advance it incorrectly. `docs/implementing.md:1634-1636` says retries are redundant because the coordinator re-emits unacknowledged commands; that is not true for OPEN in `AwaitVcAck`.

**Change/test:** share a real master service between target and host: addressed polling, pending-command correlation, bounded retries/timeouts, explicit NACK/send failures, and link-age supervision. Test lost OPEN, lost ACK, wrong-source ACK, delayed prior-session responses, and failure while awaiting closure.

### F04 - P1: UART turnaround and reception contracts are not met

`hal/mcu/uart_byte_link.c:18-23` asserts DE for transmission. Both MCU drivers release DE through `tx_busy()` checks (`hal/mcu/stm32g0/uart_driver_stm32g0.c:101-112`; `hal/mcu/rp2350/uart_driver_pico.c:79-90`), but there is no guaranteed post-transmit service call. Node `idle()` is conditional on another pending response (`shared/comm/node_runtime.c:115-118`). DE can remain asserted after the response, preventing the next exchange.

Separately, the STM32 driver reads the peripheral directly without an RX ring (`uart_driver_stm32g0.c:122-132`) while PC/VC tasks sleep for 1 ms between polls (`controllers/pc/main.c:141-157`; `controllers/vc/main.c:116-125`). At 115200 8N1 a byte arrives about every 87 microseconds; the hardware receive capacity cannot absorb a continuous command frame during that gap.

**Change/test:** use a transmit-complete interrupt/service that always deasserts DE, and an IRQ/DMA-backed RX ring sized against measured worst-case latency. Add a timed UART fake that models busy/TC, finite RX capacity, and inter-frame gaps. Then measure real multi-node turnaround/overrun behavior on hardware. The current mock's always-idle behavior cannot prove this contract.

### F05 - P1: Lease assumptions differ between coordinator and wire protocol

The coordinator calculates a lease from the PC permit plus margins (`wc_coordinator.cpp:300-309`), but OPEN carries no lease duration. The target VC uses a fixed 60-second local lease (`controllers/vc/main.c:30`; `controllers/vc/vc_node.c:16-17`). The CCU discards the returned lease (`controllers/wc/ccu/main.c:234`).

The host bus path also uses a fixed VC lease (`sim/world/rs485_network.h:210`; `rs485_network.cpp:163`), so this mismatch is not confined to firmware.

**Impact:** sufficiently long permitted deliveries can outlive the actual VC lease while the coordinator believes its safety inequality holds.

**Change/test:** negotiate or transmit a bounded lease and acknowledge the accepted expiry/duration; base PC admission on that actual contract. Test long doses, renewal loss, asymmetric delay, and clock drift. A local arithmetic test alone is insufficient.

### F06 - P1: Target autonomy is not integrated

The target creates a `CcuRuntime` but does not populate its watering entries. The C bridge passes no moisture reading (`controllers/wc/ccu/ccu_runtime.cpp:89-104`), and target time is passed as uptime seconds rather than a validated calendar (`controllers/wc/ccu/main.c:192-194`). The PC firmware deliberately omits scheduler/standalone/moisture modules (`firmware/CMakeLists.txt:104-108`; `docs/implementing.md:1935-1937`).

**Impact:** neither the full WC-driven target nor the required PC-only autonomous system is implemented as an operational application. A periodic call to an empty watering loop does not establish autonomous watering.

**Change/test:** load validated plans/calibration/claims, admit execution only after readiness, supply valid civil time and per-device measurements, and implement standalone program load/readback/enable/handover. Test the same application entry path on host and target, including absent WC/VC and reboot in the watering window.

### F07 - P1: Different zones share one moisture sample

`sim/api/sim_api.cpp:470-495` reads the active VC or first discovered VC and passes a single reading to the loop. `WateringLoop::step()` applies that sample to every moisture-enabled entry (`controllers/wc/ccu/watering_loop.cpp:109-124`). The source comment acknowledges this simplification, but it is incompatible with independent per-plant moisture decisions.

**Impact:** a dry plant can cause wet plants to be watered, or a wet plant can suppress a dry plant's dose. Single-VC tests do not expose this.

**Change/test:** provide telemetry keyed by the entry's stable VC identity, with quality and freshness preserved. Test at least two simultaneous campaigns with opposing moisture values and independent stale/faulted sensors.

### F08 - P1: At-most-once watering is not durably enforced

The loop enqueues work and updates an in-memory scheduler claim (`watering_loop.cpp:96-105`); `irr_scheduler_claim()` only assigns `last_claimed_epoch` (`shared/control/scheduler.c:220-226`). Entry initialization recreates scheduler/moisture state, and the runtime has no integrated claim-commit barrier before actuation. This conflicts with the durable-before-start invariant in `docs/ARCHITECTURE.md:73-75`. The host also saves its backing file only on orderly shutdown (`apps/sim_wc_server.cpp:179-184`).

**Impact:** restart/reconstruction can lose occurrence claims and moisture reservations. Durable configuration storage alone does not prevent watering replay or preserve a daily cap.

**Change/test:** persist operation identity, occurrence claim, and reserved dose before admitting actuation; recover interrupted work as uncertain/aborted without replay. Test process termination at every claim/enqueue/start/finish boundary, plus configuration changes during a window. Preserve stable zone identity across topology edits.

### F09 - P1: Boot readiness fails at nonzero time and does not gate execution

`CcuRuntime` registers required checks with deadline zero (`ccu_runtime.cpp:10-12`); the check implementation rejects late results (`controllers/wc/ccu/check_coordinator.cpp:42-46,76-78`). Actual target results arrive after startup/discovery. More importantly, `CcuRuntime::step()` ignores `boot_.finalize()` and executes the watering loop anyway (`ccu_runtime.cpp:26-31`). The unit test records results at time zero.

**Change/test:** define startup-relative deadlines or an explicit no-deadline representation, and make readiness an enforced admission condition. Test missing/failed/late storage, configuration, bus, and identity checks at realistic nonzero times. Do not infer healthy hardware merely from driver presence.

### F10 - P1: Actuator model is insufficient for four-line pressure-controlled operation

The PC order stores `valve_index`, but the output contract exposes a single `valve_open` boolean and no pump PWM/duty output (`controllers/pc/pc_controller.h:70,120-137`; `pc_controller.c:110`). The current host bus path sends the index but does not actuate the corresponding `LineState.valve_open` (`sim/world/rs485_network.cpp:608-623`); line opening is separately available through manual topology control. Pressure is supplied synthetically rather than regulated.

**Impact:** the architecture has not demonstrated selection/isolation of the owning PC outlet or the pressure/PWM behavior required in `requirements/input_documents/pc.md` section 3. Passing volume counters are not proof of flow to the selected plant.

**Change/test:** make selected outlet and pump drive explicit outputs; derive sensors from those outputs through the world/HAL. Test all four outlets, no unintended parallel path, Pyramid per-plant portion calculation, Trunk sequencing, and pressure regulation against varying resistance.

### F11 - P1: Completion accounting substitutes requested volume for measurement

Terminal and isolation paths add `r.volume_ul` to the destination's total (`wc_coordinator.cpp:386-394,414-432`), although `Feedback::pc_dose_ul` exists. A terminal fault can therefore flow into full requested-volume accounting and `Done` without proof of a successfully metered dose.

**Change/test:** distinguish requested, measured, reserved, and uncertain volumes; require verified completion for successful outcomes. Test partial dose then fault, flow-sensor failure, timeout, abort, and lost final telemetry. Store outcome and measurement quality rather than inventing a complete dose.

### F12 - P1: System-check lifecycle and stop verification are incomplete

`RunStatus::Complete` is not reached by the current check coordinator; `verifyOutputsStopped()` is a no-op (`controllers/wc/ccu/check_coordinator.cpp:133,193-207`). The API performs only the COMM_LOAD calculation (`controllers/wc/api/wc_api.c:1590-1595`), while UI presets request additional checks (`webui/js/sections/system-checks.js:6-10`). A wire-budget calculation is useful but is not a measured communication load test.

**Change/test:** implement producers and terminal aggregation for each advertised profile, explicit unsupported/skipped outcomes, bounded cancellation, actual stop verification, and durable interrupted-run status. Assert that minimal/medium/maximum runs terminate with honest results and that hydraulic tests use the normal actuator owner.

### F13 - P1: HTTP traffic controls host simulation progress

`apps/sim_wc_server.cpp:130-172` advances one simulation tick per server-loop iteration, not per elapsed monotonic interval. A ready HTTP connection makes `select()` return early, accelerating simulated time under request load. Conversely, accepted requests are served synchronously; `hal/host/socket.c:66-94` uses blocking `recv`/`send` with no configured deadline. A client that connects and sends an incomplete request can stop all simulation/control progress. Long exports can have the same coupling.

**Impact:** the host harness does not demonstrate control independence from Web clients, and its advertised x1/xN timing depends on traffic. Local-controller lease timing is also frozen because those controllers run on the same simulated clock.

**Change/test:** decouple bounded I/O from control scheduling, pace real-time mode using elapsed monotonic time, and retain a separately defined deterministic fast-run mode. Test slow headers/bodies/readers, concurrent export and watering, request floods, and identical traces with zero versus heavy HTTP traffic.

## 5. Implementation and UI Findings

### F14 - P1: Static asset truncation breaks the served product UI

`apps/static_files.c:6,23-37,62-79` reads at most 16,383 bytes and returns success without checking EOF. The current `webui/js/i18n.js` is 19,938 bytes; the live response confirmed truncation mid-script. Debug serves the source tree. Minification alone does not reliably solve the no-gzip case.

**Change/test:** stream complete assets in bounded chunks or explicitly reject oversize files; never silently truncate. Fetch and compare every referenced asset, plain and gzip, and run a browser boot test. Existing tests sample small files and miss the offending asset.

### F15 - P1: Global JavaScript helper collisions break zone editing

`webui/js/components/zone-config.js:145,173` declares two-argument `numberField`/`textField`; later-loaded `webui/js/sections/history.js:242,257` redeclares those global names with three arguments (`webui/index.html:98,107`). Zone fields then receive incorrect labels/undefined values. Zone save also hardcodes `interval_basis: "week"` (`zone-config.js:99`), losing a monthly setting.

**Change/test:** isolate script scope or use uniquely named helpers, preserve all unedited schedule fields, and exercise render/edit/save/reload in a real browser for weekly and monthly zones.

### F16 - P1: Actuation endpoints lack cross-origin protection; mobile access is not implemented

`shared/net/http.c:123-128,388-393` grants wildcard CORS and permissive preflight without an origin/CSRF policy. This was verified on live responses and contradicts `docs/API.md:334`. In browsers permitting the local-network request, unrelated origins can submit state-changing commands. Browser private-network restrictions may mitigate some environments; they are not an application security boundary.

The listener currently binds only loopback (`hal/host/socket.c:22`) and the product UI hardcodes `http://127.0.0.1:8080/api/v1` (`webui/js/api.js:3`). This limits exposure but prevents the intended phone/tablet workflow: a remote device would call itself.

**Change/test:** keep passwordless operation if desired, but require same-origin or a narrowly allowed development origin, validate mutation origins/tokens, and use relative API URLs when served over HTTP. Make LAN listening explicit and opt-in only after hardening. Test denied origins and a non-loopback/mobile deployment. Adding mandatory user accounts is not necessary to satisfy the original requirements.

### F17 - P1: Update workflow is a small-image demonstration, not a usable updater

The API stage is 256 bytes (`controllers/wc/api/wc_api.h:29`); `irr_update_begin()` rejects larger images (`shared/data/update.c:154-157`). The UI sends 32,768-byte chunks (`webui/js/sections/updates.js:136-139`) against a 4,096-byte HTTP body limit (`shared/net/http.h:29`). The updater is initialized for WC CCU only, although the UI offers other roles. UI cancellation resets only browser state, with no server cancel/reject route, and staging/ACTIVE states prevent subsequent begin calls (`shared/data/update.c:143-149,229-230`). Tests upload a four-byte image.

**Change/test:** define per-role capabilities and realistic image/staging sizes, stream bounded chunks including encoding overhead, implement cancel/retry/resume/activation acknowledgement, and expose unavailable physical activation honestly. Test representative real-sized images, wrong roles, interrupted chunks, failure recovery, and a second update. The reserved bootloader region is not itself a recovery implementation. CRC32 is an integrity check, not image authenticity; decide separately whether trusted-network-only updates are sufficient.

### F18 - P1: History pagination skips records; damaged wrapped rings lose chronological order

`shared/data/query.c:42-60` consumes a matching lookahead record after the output page is full and returns the advanced cursor. The six-record reproduction lost the fourth record. Do not blindly change the cursor to `cursor + emitted`: the implementation also scans filtered records, so cursor semantics must be defined consistently.

`shared/data/history.c:129-143,209-215` recovers the newest position, but infers the oldest position from `count == slot_count`. After wrap plus a corrupt slot, valid count is below capacity and iteration incorrectly starts at slot zero; the reproduction returned sequences `5,6,3`.

**Change/test:** preserve the first unconsumed position and define cursor behavior for filtering, gaps, and concurrent append/eviction. Recover oldest valid order independently of valid-count fullness. Add multi-page tests and wrap-plus-corruption/torn-write tests, checking exact records and sequence order.

Second-pass test-oracle finding: `tests/integration/test_wc_api.c:430-442` expects `next_cursor:3` for a limit-two page, encoding the consumed-lookahead behavior. Correct the oracle to verify complete record coverage across pages rather than preserving the erroneous cursor value.

### F19 - P1: Host persistence does not establish crash durability

Besides shutdown-only saving (F08), `hal/host/file_media.c:45-54` and `hal/host/sd_file_media.c:41-50` overwrite the live file using `fopen(...,"wb")`. A crash can truncate the whole image, destroying both logical config slots. Load can partially overwrite the caller's backing before rejecting a short file (`file_media.c:26-30`), and the WC load path does not transactionally restore the previous backing (`wc_api.c:1124-1137`).

**Change/test:** define a durable commit API rather than equating an in-memory media commit with a disk commit. Use an atomic replacement protocol with file/directory sync where appropriate, or a journal/block adapter with bounded writes. Load into temporary state and publish only after validation. Test abrupt termination and short writes during active operation and save, not only orderly round trips.

### F20 - P2: History fallback and aggregation can silently omit data

The SD ring is marked ready at initialization (`wc_api.c:115-123`); missing/unreadable `.sd` load does not establish a usable long-term dataset (`:1075-1089`), while export selects it (`:3048`). The advertised hot-ring fallback is not effective. History aggregation caps results at 16 buckets without a truncation indicator (`wc_api.c:1769-1772`; `shared/data/query.c:77-81`). UI defaults query epoch seconds 0 through 3600 (`webui/js/sections/history.js:121-125`).

**Change/test:** report media availability and partial coverage, define fallback/merge semantics, use recent valid time by default, and paginate or explicitly report truncated aggregation. Test missing SD with retained hot data and windows exceeding 16 buckets.

### F21 - P1: Bounds and string contracts contain memory/actuator hazards

| Defect | Evidence | Required correction |
| --- | --- | --- |
| SSE passes non-NUL-terminated JSON to `strlen` | `wc_api.c:1913-1929`, `shared/comm/json.c:15-23`, `shared/net/http.c:192-198` | Use explicit lengths or reserve/write a terminator. Source-level out-of-bounds read risk; not claimed as observed disclosure. |
| Valve ID narrowed before validation | `wc_api.c:2285-2288` | Reject IDs outside range before casting; `257` must not select valve `1`. |
| Zone IDs and recurrence fields narrowed without sufficient bounds | `wc_api.c:3537-3538,3566-3571,3631-3638` | Validate against numeric and topology constraints before conversion. |
| Portion/settings lack upper or meaningful lower limits | `wc_api.c:2411,3764-3779,3870` | Reject overflow, impossible dose sizes, and unsafe zero timing. Do not convert blank UI fields to zero. |
| Public revision API copies unchecked length into fixed buffers | `shared/data/revision.c:21-30,73-83` | Reject lengths above `IRR_REVISION_DATA_MAX`; current bounded callers do not make the public contract safe. |

Add sanitizer-backed boundary tests, including exact capacity, capacity plus one, negative values, large JSON integers, stale IDs, and malformed strings.

### F22 - P2: Several visible operations do not match their advertised effect

| Workflow | Issue and evidence | Recommendation |
| --- | --- | --- |
| Lane editing | Bridged GET derives fixed values from topology while POST edits an ignored model (`wc_api.c:2539-2562,2656-2672`). | Route edits to the authoritative configuration or reject them as read-only. Test POST followed by GET with the bridge enabled. |
| WiFi passphrase | UI promises empty means keep, but sends an empty string that replaces the saved value (`configuration.js:93,102-105`; `shared/control/provisioning.c:36-53`). | Distinguish unchanged from explicit clear; test both. This clears credentials, not an established radio connection. |
| Manual target/volume | Empty target resolves to the first discovered VC and optional requested volume is ignored (`wc_api.c:3846-3875`). | Require explicit target or explicit documented default selection; honor or remove the per-request volume contract. |
| Diagnostics | UI reads `net.wc_fault_rs485` rather than the emitted `wc_faults`, omits exchange statistics, and lacks some dynamic fault translations (`diagnostics.js:122`; `configuration.js:140-164`; `wc_api.c:1394-1432`). | Contract-test all emitted faults/statistics and render unknown faults safely. |
| History presentation | Requested versus measured volume is not fully tracked (`webui/js/sections/history.js:185`). | Implement the operation result schema from F11 instead of presenting requested volume as measurement. |

## 6. Simulation and Testing Audit

### F23 - P1: The interactive simulator has disconnected physical truths

`irr_sim_api_tick()` steps `g_sim.hydraulic` but does not apply topology pump/valve outputs to it (`sim/api/sim_api.cpp:1783-1802`). Topology setters change booleans and call pressure propagation (`:1881-1902`). The RS-485 PC core separately receives synthetic tank level, pressure, flow, and pulses (`sim/world/rs485_network.cpp:785-835`). `SimEnvironment::propagate()` is a pressure-presence calculation, not a conserved hydraulic model (`sim/world/environment.cpp:5-20`).

**Impact:** a logical dose can complete without a corresponding physical tank decrease or measured path flow. Broken lines, empty tanks, resistance, pump failure, and unintended flow are not consistently coupled. Existing `/world` tests check keys and mutation success, not actuator-to-physics effects (`tests/integration/test_sim_api.c:69-107`).

**Change/test:** establish one authoritative world per run: controller outputs drive pumps/valves, the world conserves water, and sensor adapters derive only observable measurements. Test commanded dose against tank decrement, destination receipt, pulses, coast volume, and residual. Keep pressure-presence fixtures explicitly labeled as simplified UI fixtures, not hydraulic acceptance evidence.

### F24 - P1: Scenario identifiers overstate the behavior actually tested

Representative mismatches between `plans/irrigation-system-plan.md` and the YAML/runtime:

| Scenario | Required behavior | Actual coverage / missing assertion |
| --- | --- | --- |
| SC12 | PWR1 absent at boot; PC unavailable | `sc012-pwr1-absent.yaml:9-12` drops a PC link; no PSU/PWR1 boot sequence. |
| SC25 | Four-plant Pyramid portion calculation | `sc025-pyramid-portion.yaml:9-17` supplies 20,000 ul directly. Fixture 50 ml/plant would imply 200,000 ul for four plants; network/plant calculation is bypassed. |
| SC26 | Simultaneous Trunk requests serialized and separately accounted | `sc026-serialized-delivery.yaml:8-40` uses identical destination requests and total-volume assertions, not distinct destinations/no overlap. |
| SC37 | Stuck-open VC, upstream isolation, no normal completion | Separate PC/VC cases assert fault codes, not complete upstream isolation and outcome. |
| SC44-SC46 | Specific soil/environment/ADC failures and dependent inhibition | Cases substitute generic VC validity or PSU temperature/rail quality; required sensors/dependencies are not exercised. |
| SC49-SC50 | PWR2 loss; CCU reboot without replay | Supply/link flags or PSU heartbeat changes, not actual rail loss and CCU reconstruction/replay checks. |
| SC54 | 100-day retention | Eight-slot ring and twelve samples; useful wrap test, not full retention/load evidence. |
| SC55/SC88 | Standalone PC delivers with no WC/VC | Default fixture and standalone flags; no autonomous PC-only hydraulic cycle. |
| SC57 | TEST-mode actuator limits | Maintenance blow-out behavior, not TEST control. |
| SC59-SC60 | Two Web clients/SSE; CCU-off simulator reachability/replay | Revision/store/history primitives, no browsers or required lifecycle. |
| SC78 | Maximum bus load, asymmetric delay, drift | Two permit-bound calculations (`sc078-permit-inequality.yaml:9-24`), no timed loaded bus. |
| SC79-SC84 | Browser/system-check/history acceptance | Module checks/query operations, not the specified complete browser/device workflows. |

All 101 scenario files select `config: default`; `configs/maximum.yaml` and `configs/standalone.yaml` are not used by those cases. No scenario uses the generic `fault.inject`/`fault.clear` actions. The runtime directly calls controllers for many command actions (`sim/scenario/runtime.cpp:1221-1263`) and does not implement the fixture's networks/plant counts as a full hydraulic topology (`:250-307,414-430`). Direct-controller tests remain valuable, but must be labeled as such.

**Change/test:** replace scenario-count acceptance with requirement-to-observable traceability. Retain existing module tests; add or rewrite system scenarios rather than merely renaming them. Every acceptance case needs a real trigger, an independently observed effect, bounded timing, and negative assertions against unintended actuation. Include a mutation check: removing the required behavior should cause the test to fail.

### F25 - P2: Simulator controls and fault claims exceed their implementation

`/scenarios/run` ignores the requested scenario and executes a synthetic `builtin-reach` timeline (`sim/api/sim_api.cpp:1694-1720`); the UI posts an empty body (`testui/js/app.js:134-137`). `HydraulicSystem::apply()` consumes only a small subset of fault scope/ID combinations (`sim/world/system.cpp:45-49`); generic communication/storage faults are not thereby injected into those subsystems. New driver-specific faults are useful but do not close that generic contract.

The deterministic event engine is tested separately; actual interactive advancement uses its own tick state, and the scenario runner uses 1 ms steps rather than the interactive 10 ms base. Engine ordering/reset guarantees cannot automatically be attributed to both paths.

**Change/test:** make the UI invoke the actual YAML runner/configuration or clearly expose a demo, reject unsupported faults instead of silently accepting inert ones, and test fault effects at their real injection boundary. Either share the execution engine or explicitly specify/test equivalence of the supported timing models, including step-size convergence.

### F26 - P1: CI and browser tests do not enforce the claimed acceptance gates

`.github/workflows/ci.yml:17-29` builds and tests host Debug, without dedicated sanitizer, browser, or target-resource jobs. The host build may skip target compilation when the Arm compiler is absent (`CMakeLists.txt:63-93`), and CI does not install it. Scenario registration globs files (`tests/CMakeLists.txt:232-245`) without validating requirement IDs or coverage.

`webui/playwright.config.js:13` still launches the removed `wc_server`; the current executable is `sim_wc_server`. The browser spec covers only five sections, not all nine. This is a configuration defect in addition to the documented unavailable browser tooling. Loopback HTTP tests cannot substitute for DOM, JavaScript scope, accessibility, mobile, and reconnect testing.

**Change/test:** require separate host, sanitizer, browser, and cross-build jobs; fail explicitly when a required toolchain is unavailable. Publish exact revision/configuration, test inventory, target maps/size reports, and traceability artifacts. Repair browser launch paths, cover all nine sections and all large assets, and include mobile viewport/keyboard and multi-client behavior.

### F27 - P2: Embedded reliability needs boundary and real-resource evidence

Target sensor stubs currently supply nominal values labeled valid (`controllers/pc/main.c:84-98`; `controllers/vc/main.c:71-80`; `controllers/wc/psu/main.c:23-39`), despite the no-fabricated-success policy. Physical output drivers remain absent; these are skeletons, not observed healthy hardware. Use unavailable/invalid quality and inhibit actuation until drivers are present.

Target clocks derive microseconds from a 32-bit FreeRTOS tick (`pc/main.c:79-82`; `vc/main.c:66-69`; `wc/ccu/main.c:69-72`). At a 1 ms tick they wrap after about 49.7 days, violating the monotonic contract unless extended. VC sensor handling rejects INVALID but not STALE (`controllers/vc/vc_controller.c:166-170`). PC zero-flow detection can fault on one sample (`pc_controller.c:216-223`), requiring validation against meter quantization and startup/coast envelopes.

**Change/test:** test tick wrap, stale and unsupported sensor qualities, pulse quantization, and deadline arithmetic boundaries. Measure target stack high-water marks, worst-case task/IRQ latency, watchdog response, and flash/RAM usage with the actual operational services linked. Present size-gated skeletons separately from operational resource budgets.

### Overall Testing Judgment

The unit suite is a strong foundation, especially strict parsing, codec corruption rejection, storage primitives, recurrence arithmetic, controller transitions, topology bounds, and fault-state tests. The fresh all-green build is meaningful positive evidence. It is nevertheless insufficient for acceptance because tests often validate individual mechanisms rather than their integration, and several test oracles are the same synthetic assumptions used by the implementation.

The simulator is adequate for some local state-machine and arithmetic decisions. It is not yet adequate to validate the complete hydraulic design, 32-VC communication timing, power-loss recovery, independent per-plant moisture control, or host/target behavioral equivalence. Those are central requirements, not optional realism improvements.

## 7. Documentation Audit

Documentation breadth is good: requirements, step history, architecture, public modules, storage formats, API routes, build commands, and a blocked-feature register all exist. Completeness of the *final as-built handover* is not established. Appending a new status section without correcting obsolete assertions leaves readers with incompatible descriptions.

| Documentation issue | Concrete evidence | Recommended treatment |
| --- | --- | --- |
| Obsolete CCU architecture/build description | `docs/ARCHITECTURE.md:99-101` and `docs/BUILD.md:55-56` call CCU a non-FreeRTOS placeholder; their S39 notes describe the current FreeRTOS image. | Replace stale current-state text; retain history only in the implementation log. |
| Stale file/function index | `docs/FILE-INDEX.md:33` lists removed `host_adapter`; `:89-90` calls mains skeletons; UI sections omit the newer layout. | Reconcile against tracked files and actual exports; automate missing-path checks. |
| Autonomy and shared-harness claims exceed integration | `README.md:74-78`, `docs/implementing.md:1839-1842`, `plans/host-ccu-harness-plan.md:16-19,71-80`; see F03, F06, F13, F23. | Label host core reuse, target compilation, and actual application integration separately. |
| Retry claim contradicts state machine | `docs/implementing.md:1634-1636`; OPEN wait does not retry. | Describe the actual protocol and reopen the integration task. |
| Security contract conflicts | `docs/API.md:334` prohibits wildcard CORS; `README.md:171-173` and implementation enable it. | Publish one deployment/origin policy including file-mode development behavior. |
| Export contract contradicts itself and code | `docs/API.md:169-175` mixes streaming support with older deferred/capped text; fallback is ineffective. | Specify source selection, gaps, order, cursor stability, and partial coverage. |
| Update UI/API maturity is overstated | Real-image/role/cancel behavior differs from `docs/API.md:212-214` and visible UI. | Publish capability/size limits and host-only activation status. |
| Completion language substitutes file count for acceptance | `docs/blocked-features.md:43`, `docs/implementing.md` S20/S21/S39; see F24. | Mark each requirement VERIFIED, PARTIAL, UNVERIFIED, BLOCKED, or NOT IMPLEMENTED with current evidence. |
| Evidence is not durable/auditable | Historical `build/reports/*` links are unavailable; testing map names removed/nonregistered targets. | Commit a concise traceability baseline and publish CI artifacts with revision and retention policy. |
| Unsupported-driver policy conflicts with valid dummy readings | `docs/blocked-features.md:23-27`; see F27. | Distinguish synthetic test inputs from production unavailable values. |
| Host-only memory/service coupling threatens portability | `docs/implementing.md:1960-1961` explicitly says WC API is host-only with file media and about 3.4 MiB SD backing. | Document the storage abstraction and RAM budget required before porting product routes to CCU. |

The final documentation should additionally provide a single operational capability matrix by host/target role; approved schematics/pin maps; boot/commissioning/replacement procedures; recovery and update procedures; configuration/schema migration policy; clock-validity and timezone behavior; safety invariants and detection-to-stop budgets; persistence guarantees; simulator fidelity/exclusions; and a release acceptance checklist. Existing partial material should be consolidated rather than duplicated in another layer of plans.

## 8. Architectural Recommendations

1. **Keep the portable cores; unify application composition.** Avoid a wholesale rewrite. Extract only the necessary seams so the same CCU orchestration, command acceptance, persistence barriers, and readiness rules run against target or host adapters. Direct-controller scenarios remain unit/component tests, not substitutes for this application path.
2. **Make one authority own each state.** Separate configured intent, controller command, observed hardware state, and simulator ground truth. The WC API should submit commands and read snapshots, not mutate a parallel model that reports success without an effect.
3. **Treat safety as end-to-end contracts.** Explicitly define abort, stop verification, lease negotiation, repeated commands, partial dose, unavailable sensors, and resource ownership. Require measured timing/quality evidence before reporting success.
4. **Preserve stable identities across topology edits.** Configuration, occurrence claims, reservations, history, and replacement operations should reference stable zone/device identities, not discovery position or renumbered array index.
5. **Make durability observable.** Distinguish accepted, applied, and durably committed configuration/operations. Surface storage failure and uncertain recovery; avoid silently switching to default plans that could actuate.
6. **Keep physical models as simple as validation permits, not simpler.** Conservation, flow quantization, coast/priming, resistance, and failure observability are needed; high-fidelity fluid dynamics is not. Calibrate uncertain parameters and state which decisions each model can validate.
7. **Bound large services without linking host-sized arrays on target.** Use paged/block-aware storage and streamed history/static/update I/O. Budget service stacks and working buffers with the real CCU route set, not only skeleton tasks.
8. **Reduce global coupling incrementally.** The large API/simulator files and shared browser globals encourage parallel state and hidden contracts. Split by ownership/capability where this removes an identified defect; avoid abstraction work unrelated to the acceptance gaps.

## 9. Proposed Change Plan

Implement in dependency order. Each phase should produce focused changes and regression evidence; do not mark a phase complete based on compilation or a UI round trip alone.

| Phase | Work | Exit criteria |
| --- | --- | --- |
| 0. Establish an honest baseline | Record F01-F45, resolve the proposed D01-D15 decisions in `requirements/gpt_requirements.md`, reconcile unsupported features, repair test inventory and Playwright launch, preserve current green suite. | Current revision has a requirement/evidence matrix; missing gates cannot appear as passes. |
| 1. Contain immediate control and memory hazards | Fix STOP/ABORT, duplicate START, boot admission, feedback correlation/error handling, measured outcomes, narrowing/SSE/revision bounds (F01-F03, F09, F11, F21). | Tests prove bounded stop/isolation, no over-delivery on replay, no actuation on failed readiness, and no invalid-ID aliasing or sanitizer errors. |
| 2. Restore essential browser workflows | Fix asset streaming, helper scope/monthly preservation, lane/passphrase/manual-target semantics, diagnostics, and origin policy (F14-F16, F22). | All nine sections boot without errors; every asset is complete; browser tests cover saves and denied origins; opt-in LAN use works on mobile. |
| 3. Complete the shared application/bus path | Implement reliable UART TX completion/RX buffering, master supervision, accepted lease semantics, target plan/time/telemetry loading, selected outlet/PWM interface, and standalone execution (F03-F06, F10, F27). | Same host application path completes discovered multi-node and PC-only cycles; UART fake and hardware traces satisfy overrun/turnaround/deadline budgets. |
| 4. Make operation state durable and per-zone | Persist claims/reservations/outcomes, use stable identities and per-VC moisture, fix file commit/load, query cursors, ring recovery, and history coverage (F07-F08, F18-F20). | Crash/restart at every operation boundary cannot replay water; mixed wet/dry zones behave independently; logs/export contain exact ordered records or explicit gaps. |
| 5. Make simulation predictive | Connect actuators to one conserved world, derive sensors, decouple HTTP pacing, wire actual scenarios/faults, and exercise real topology/network semantics (F13, F23-F25). | A delivered dose changes tank/destination/pulse measurements consistently; traffic does not alter outcomes; maximum/standalone and faulted runs use the intended application path. |
| 6. Finish advertised workflows | Complete check-run producers/termination and update staging/chunk/role/cancel/recovery lifecycle (F12, F17). | Profiles terminate honestly; representative-size images transfer/recover; unsupported activation is explicit; real bootloader activation has separate hardware evidence. |
| 7. Qualify and hand over | Enforce sanitizer/browser/cross-build gates, rewrite proxy acceptance scenarios, measure hardware resources/timing, reconcile docs and procedures (F24, F26-F27; Section 7). | Every original requirement has an accepted result or explicit agreed deferral; final docs match the release; no open safety-critical deployment blocker. |

Suggested regression order within Phase 1: first write tests that fail on the current abort and repeated-START paths, then implement fixes. For integration defects, add tests at the actual boundary rather than only adding another helper-level test. For simulation, compare independently derived water/flow measurements, not two counters incremented from the same requested dose.

## 10. Release Decision

**Current disposition: development prototype, not accepted for unattended deployment.** The repository provides a credible foundation worth retaining, but completing the application integrations and correcting the test evidence are more important than adding further screens or helpers. The next milestone should be a single trustworthy vertical slice: persisted plan -> valid boot -> discovered bus -> selected physical path -> measured dose -> verified stop -> durable result -> accurate browser/history view, with fault and restart variants. Once that slice is shared by host and target, expanding coverage to all required configurations becomes both safer and more meaningful.

## 11. Second Review: Baseline and Evidence

The second pass examined architecture, simulation, controller/API/UI implementation and test oracles again, informed by the original-document consistency analysis and the proposed GR-01-GR-48 requirements. No hardware changes or application fixes were made. Online sources and their limitations are recorded in `requirements/gpt_requirements.md` Section 3; product examples motivated proposals, not assertions about this repository.

The original requirements need resolution before they can serve as a complete acceptance baseline: unconditional PC AUTO boot conflicts with WC authority; maximum self-test has inconsistent stage counts; soil-sensor bindings, water/energy budgets, timing limits and all-sensor retention rates are unspecified; some diagnostic claims exceed the documented sensor observability. D01-D15 propose software resolutions and CP-01-CP-20 identify required existing-hardware/commissioning facts. The original passwordless-access and fixed-hardware constraints are retained. No new sensor or controller is used to make the requirements appear achievable.

### Verification Performed

`ctest --test-dir build/host --output-on-failure --no-tests=error` was rerun: **169/169 passed**, approximately 9.7 seconds. Focused scheduler/moisture/PSU/watering-loop/coordinator/dose-cycle tests also passed **6/6**. This pass used existing build artifacts, not a new full rebuild or sanitizer run. Earlier fresh-build evidence remains in Section 2.

Four isolated probes were created outside the repository in `/tmp/kilo/probes` and linked against existing `build/host/lib` libraries. Their source-level mechanisms were checked against the current source. Probe files are temporary supporting evidence, not committed regression tests.

| Probe / method | Observed result | Implication |
| --- | --- | --- |
| Scheduler: restore a claim, advance over one missed occurrence twice at identical time | `missed_after_first=1 missed_after_second=2` | Missed occurrences are counted repeatedly without time advancing (F29). |
| Moisture: dry sample 60 seconds into soak, same versus changed day index | Same day: `dose_now=0 state=1`; new day: `dose_now=1 dose_ul=5000 state=0` | Civil-day rollover discards active soak (F31). |
| PSU: normal rails, heartbeat lost, advance through CcuLost grace | At expiry: `rail_enabled=[1,1,1,1] ccu_boot=0 fault=0` | Controller state says off while downstream rails remain commanded on (F35). |
| Two deliveries: real WateringLoop/PC/VC cores; directly apply coordinator commands, no manual PC reset | START accepted then rejected; accounted `5000 + 5000 = 10000 ul`; PC lifetime `5000 ul`, state STOPPED | Second requested dose is counted without additional metered delivery (F28). |

The fourth probe is a component harness mirroring the node binding's ignored START rejection, not a full on-wire or physical test. The PSU probe exercised the CcuLost expiry branch; the analogous On expiry branch was inspected but not separately executed. These distinctions prevent overstating the evidence.

### Clarifications to Earlier Findings

- F03: OPEN/CLOSE need explicit polling or an acknowledgement protocol; the VC binding returns no immediate response. The current target also never fills `pc_dose_ul` from its status message. Adding a poll alone does not solve command acceptance, measurement, correlation and timeout semantics.
- F07/F08: per-zone sample ownership and persistent claims are necessary but not sufficient; policy double-enqueue, midnight soak reset, invalid civil time and runtime reconstruction are additional defects (F30-F33).
- F20: epoch-zero UI defaults reflect a deeper uptime-as-calendar problem, not merely an inconvenient chart preset (F30).
- F22: PC/VC fault arrays are emitted and rendered. The identified display gaps are WC fault-field mismatch, omitted exchange statistics and missing labels, not absence of all PC/VC faults.
- F27: valid placeholder data also exists in the host product API, not only target skeletons (F39).
- A one-shot SSE reconnect eventually can mark disconnected on a failed subsequent connection. The issue is missing bounded freshness and live view reconciliation, not proof that the header must remain green forever (F38).
- A requirement to observe valve mechanics or exact per-plant water cannot be met merely by adding a software field. Proposed GR-22 and GR-33 require honest unknown/estimated states with existing sensing.

## 12. Additional Findings

### F28 - P1: A second automatic delivery can be falsely counted without new water

`irr_pc_start()` rejects STOPPED/FAULT (`controllers/pc/pc_controller.c:94-97`). The normal completion path leaves PC STOPPED, while `pc_node.c:15-22` discards subsequent START rejection. The coordinator advances and accounts requested volume from stale terminal/dose-complete feedback (`controllers/wc/ccu/wc_coordinator.cpp:380-395,414-434`). There is no normal inter-operation re-arm handshake in the dispatch path. `scenarios/sc030-repeat-cycles.yaml:18-20` explicitly resets PC between cycles, hiding this integration gap.

The probe counted 10 ml across two destinations while PC lifetime metering increased by only 5 ml. **Fix:** distinct operation identity plus accepted new-operation transition, without removing stale-command fencing or clearing latched faults. Test two/three doses through the production bus path, each with its own measured pulse increment and independent physical destination receipt. Maps to GR-06, GR-20, GR-33; GS-05/GS-06.

### F29 - P1: Scheduler advancement repeatedly counts the same misses and scans years per tick

`shared/control/scheduler.c:155-181` scans from the last *claimed* occurrence, increments `missed_count`, but never marks a missed occurrence as scanned. Fresh state scans a 3,660-day lookback plus the current day, up to 3,661 daily iterations. `WateringLoop::step()` invokes it for each scheduled entry on every step (`watering_loop.cpp:98-100`). The loop is technically bounded per call, but repeating that scan per entry is unsuitable for a millisecond control budget. Whether it overruns a particular target deadline still requires measurement.

Probe confirmed one miss becomes two at unchanged time. **Fix:** separate incremental scan watermark from claim identity, define first-run/forward-jump behavior, saturate counters and bound work per cycle. Maps to GR-14, GR-48; GS-17.

### F30 - P1: Product schedules use uptime instead of validated civil time; frequency fields are ineffective

Host `stepWatering()` uses `now_us / 1000000` as epoch (`sim/api/sim_api.cpp:440,492-495`); target does likewise (`controllers/wc/ccu/main.c:192-194`). Topology datetime edits are not the scheduler's clock. Host API seeds `time_valid=true` and a constant uptime (`controllers/wc/api/wc_api.c:1019-1024`). Calendar conversion ignores `utc_offset_min` (`shared/control/scheduler.c:44-70`). `translate_schedule()` creates a daily recurrence while `freq_times` and `freq_per_days` only influence reconstruction (`sim/api/sim_api.cpp:216-250,270-276`).

**Impact:** the UI's civil-time/frequency configuration is not the effective schedule; reboot and timezone behavior are undefined. **Fix:** one explicit clock authority, validity/holdover policy, effective recurrence representation and preview. Test every-other-day and multiple-start plans against actual calendar timestamps, not epoch-zero boot. Maps to GR-14-GR-17; GS-15/GS-16.

### F31 - P1: Day rollover cancels soak; watering triggers do not share a budget

`shared/control/moisture.c:50-55` resets reservations and forces IDLE on any changed day, including backward change. The probe released another 5 ml only 60 seconds into soak at rollover. Within-day backwards wall time can also prolong soak because it uses civil elapsed time (`:59-68`).

Separately, host entries enable schedule watering even in moisture mode (`sim/api/sim_api.cpp:335-380`), and the loop runs both trigger blocks (`controllers/wc/ccu/watering_loop.cpp:98-124`). Scheduled/manual water does not debit the moisture budget. The declared “rolling” daily cap is actually a day-index reset, not a rolling 24-hour limit.

**Fix:** one selected zone policy, independent eligibility windows, shared durable reservations and monotonic soak timing that survives civil-day boundaries. If a calendar-day cap is retained as an extra restriction, label it accurately. Maps to GR-10-GR-13, GR-15, GR-17; GS-11-GS-14.

### F32 - P1: Configuration/topology changes can abandon a live operation and reset claims

`syncWatering()` constructs an entirely new runtime when its fingerprint changes (`sim/api/sim_api.cpp:302-331,432`), recreates schedulers with no claims, and arms every discovered device (`:325-329`). It does not first stop/isolate the previous operation. Some topology edits also resync device runtimes. A save during an open window can therefore create a fresh eligible occurrence, and a save during delivery can lose its coordinator/queue while an existing controller command remains active.

**Fix:** stage revision changes through the owner, preserve operation/occurrence state, stop affected work before disruptive reconfiguration, and never infer arming from discovery. Test no-op and changed saves, VC removal/replacement and schedule edits during active water and during an already-claimed window. Maps to GR-04, GR-17, GR-31, GR-42; GS-18/GS-19.

### F33 - P1/P2: Displayed per-zone configuration is not consistently the executed configuration

`apply_zone()` ignores all zone policy fields unless `explicit_schedule` is set (`sim/api/sim_api.cpp:356-359`), including volume/target fields displayed for seeded zones. `zones_seed()` derives the line view from the first PC and hardcodes PC 1 for line-only entries (`controllers/wc/api/wc_api.c:490-545`; `sim/world/rs485_network.cpp:890-928`). Once seeded, topology add/remove does not rebuild the configuration consistently (`wc_api.c:3640-3652`). Network type is stored but does not establish plant-count dose computation.

Additionally, settings for timing/tolerances/calibration and product mode are stored without corresponding application consumers (`wc_api.c:3688-3785`; `sim/api/sim_api.cpp:216-249`). The optional multi-PC topology can exceed the 36-entry plan limit and ignores `addEntry()` failure (`sim_api.cpp:405-428`). Multi-PC support is not an original fixed-system obligation; advertising it silently is nevertheless a product-contract defect.

**Fix:** maintain one explicit effective zone revision; reject unsupported fields/topologies rather than accept inert settings. Validate/add/remove records transactionally, implement Pyramid group calculations and make mode ownership effective. Maps to GR-02, GR-09, GR-31, GR-37; GS-09/GS-18/GS-32.

### F34 - P1: Full required bus capacity does not fit the protocol; replacement leaves conflicting identities

`IRR_LINK_ADDR_MAX=32` (`shared/comm/link.h:31-34`) and discovery capacity 32 (`shared/comm/discovery.h:22`) cannot represent 32 VCs plus the default PC as distinct downstream nodes. Simulator discovery truncates at this bound (`sim/world/rs485_network.cpp:191-193`). SC008's 32-VC discovery does not establish a full PC-plus-VC system.

`CommissioningCoordinator::replaceDevice()` appends the new identity with the old destination while retaining the old record and its arming state (`controllers/wc/ccu/wc_coordinator.cpp:42-67`); subsequent topology validation rejects their shared destination (`:99-115`). Target discovery auto-arms replies and assumes pre-provisioned unique addresses (`controllers/wc/ccu/main.c:80-108`). Offline identity programming is a legitimate solution already present; it must be an explicit commissioning prerequisite, not confused with automatic blank-node discovery.

**Fix:** address/buffer budget for at least PC + 32 VCs; preserve the separate PSU link; retire old active identity on replacement and require re-arm. Verify installed transceiver loading separately from software address capacity. Test full inventory, duplicate/blank identities, replace-then-validate and old-device reconnection. Maps to GR-03, GR-04, GR-08; GS-03/GS-04.

### F35 - P1: CCU-loss shutdown leaves PSU rail outputs enabled

`PsuController::step()` sets rails from `!shutdown_requested` before processing heartbeat-loss state (`controllers/wc/psu/psu_controller.cpp:123-134`). On grace expiry it sets internal state Off and returns without clearing rail outputs (`:181-185,208-211`). The isolated CcuLost probe observed all four rail outputs true with CCU boot disabled. A following call can re-enter RailsUp rather than remaining in a defined inhibited/recovery policy.

**Fix:** derive all outputs from the final state and explicit power policy, with external-PC exceptions documented; define bounded reboot/retry behavior. Existing PSU tests inspect indicators/CCU enable but not the required rail-off invariant. Maps to GR-26, GR-27; GS-27/GS-28. This is a current controller bug even though physical PSU output wiring remains deferred.

### F36 - P1: Maintenance, manual and power commands bypass the automatic actuator owner

Manual pump/line control edits topology booleans (`sim/api/sim_api.cpp:1881-1902`), while automatic orders use PC/VC cores. Power controls set separate flags and poweroff returns ready (`:1905-1921`). Maintenance fill/blow-out apply the requested amount arithmetically and end immediately (`controllers/wc/api/wc_api.c:3192-3221`); they do not execute the required physical valve/pump sequence. `/maintenance/load` is tank refill arithmetic, not the line-loading operation described in `pc.md:53`.

The updater's maintenance flag is unconditionally enabled at initialization (`wc_api.c:1007-1010`), not acquired from the same owner. Modes and conflict responses therefore do not prove exclusion among watering, update, manual commands and maintenance.

**Fix:** single ownership/admission service, separate tank reconciliation from line priming, real bounded maintenance progress, and evidence-based poweroff readiness. Mutation acknowledgement must report acceptance separately from observed state. Maps to GR-02, GR-05, GR-28-GR-30, GR-36, GR-38, GR-42; GS-07/GS-29-GS-31/GS-37.

### F37 - P1: Tank inventory, physical world and maintenance ledger disagree

Host maintenance initializes a 50 L available-water model (`controllers/wc/api/wc_api.c:1069`; `shared/control/maintenance.c:13-18`), the hydraulic world starts with a separate empty 10 L tank (`sim/api/sim_api.cpp:1749-1751`), and topology reports another tank state (`sim/world/topology.cpp:33-34`). PC control inputs use a hardcoded full-tank value (`sim/world/rs485_network.cpp:807`). The live watering path neither reserves nor debits the maintenance ledger; consumption recording in the target PC loop does not reconcile the host states.

**Fix:** one authoritative tank/usable-water/reservation ledger plus separate actual world truth for tests, with sensor-derived estimates and quality. Never initialize unknown available water as full. Test refill -> dose -> decrement -> restart and empty-tank admission across API/maintenance/PC telemetry. Maps to GR-13, GR-21, GR-32, GR-43; GS-21.

### F38 - P1/P2: Live UI lacks effective freshness and operation reconciliation

The SSE handler sends one snapshot and closes (`controllers/wc/api/wc_api.c:1907-1931`). `webui/js/state.js:34-62` reconnects after two seconds, but suppresses immediate disconnected state after a successful snapshot and has no independent snapshot-age watchdog. Sections generally fetch on navigation rather than subscribing to effective telemetry/run/check updates (`webui/js/app.js:60-68`; `webui/js/sections/control.js:3-17`). A later failed reconnect can clear connected state; no permanent-green behavior is assumed here.

Manual START returns `active:true` on enqueue, and STOP resolves a target that the simulator ignores when calling global abort (`wc_api.c:3789-3908`; `sim/api/sim_api.cpp:1944-1983`). The UI cannot reliably distinguish queued/active/stopping or reconcile a duplicate click. Monthly/weekday/plant-group inputs also do not represent the proposed effective policy sufficiently.

**Fix:** operation IDs, accepted/observed phase, timestamped freshness, active-view refresh and explicit reconnect snapshot reconciliation. Browser-test disconnection after one successful snapshot, duplicate requests and stop of a different target. Maps to GR-05, GR-06, GR-37, GR-38; GS-07/GS-38/GS-39.

### F39 - P1: Production telemetry/watering history is not connected and lacks attribution

`irr_wc_api_append_telemetry()` and `irr_wc_api_append_watering()` exist (`controllers/wc/api/wc_api.c:1105-1113`), but their callers are tests rather than the operational delivery/telemetry path. Normal event logging uses a seeded constant uptime as a valid timestamp (`:234-239,1019-1032`). The product host seeds battery/flow/uptime as nominal values that the physical projection does not consistently replace.

The scalar history record lacks device, sensor, zone and operation identity (`shared/data/history.h:15-23,48-54`), so it cannot satisfy all-sensor/per-zone history merely by increasing slot count. At one sample per minute, 144,000 slots hold 100 days for **one series**. Even 32 soil-moisture series alone need 4,608,000 samples, before PC/WC sensors, events, indexing or redundancy. This is a storage design gap, not a claim that the fixed SD hardware cannot fit the required history.

**Fix:** connect production event/telemetry writers to a typed record schema and measured outcomes; capacity-plan all series and expose unavailable values honestly. Test actual dose -> journal/usage/export, without direct test-only append calls. Maps to GR-33, GR-34, GR-37; GS-34/GS-35.

### F40 - P1/P2: Telemetry queries mix data kinds and suppress coverage uncertainty

Scalar aggregation uses `IRR_QUERY_CHANNEL_ANY` (`controllers/wc/api/wc_api.c:1769-1772`), allowing telemetry, event codes and watering volumes into one result. The per-device path emits fixed zero gap/uncertainty values (`:1724-1758`). Usage aggregates retained records without honoring a requested time range (`:2892-2946`). These errors become visible once production history is actually populated; a sparse synthetic ring can conceal them.

**Fix:** typed single-series queries, strict sensor/channel validation, coverage-aware aggregation and applied range filtering. Verify mixed rings and missing/invalid samples with exact numerical oracles. Maps to GR-34, GR-35; GS-35/GS-36.

### F41 - P1: Simulation dose timing depends on step size and soil response is not integrated

PC flow inputs are synthetic and pulses accrue one per delivering tick rather than from physical flow integrated over elapsed simulated time (`sim/world/rs485_network.cpp:785-835`, especially `:824-828`). Increasing simulated dt therefore changes pulse rate per simulated second. The soil/pipe helper models are not connected to the interactive watering path; topology soil readings do not evolve from delivered water. `pcFeedback()` reads controller output directly (`:700-718`) rather than proving feedback reception over the bus.

This sharpens F23: end-state equality at selected speeds is not sufficient if duration, timeout, pressure or moisture response differs. A zero residual constructed from the same removed-water variable is not independent proof of physical delivery. **Fix:** GR-43-GR-45 world/sensor separation, real wire feedback in system acceptance, time-integrated pulses and independently tracked destination/pipe/leak volumes. GS-42/GS-43 must compare equal simulated timestamps and transient bounds, not only requested totals.

### F42 - P2: Fault switches often report faults without exercising the detection path

Topology fault flags are copied into node/display state (`sim/world/rs485_network.cpp:351-364`), but several are not injected into communication bytes or PC actuator/sensor inputs. Line break affects the pressure-presence model (`sim/world/environment.cpp:5-20`) rather than a complete conserved flow path. Generic fault scopes are only partially consumed (`sim/world/system.cpp:45-49`). The test UI also omits some supported flow/moisture fault controls and device-specific reset cases (`testui/js/properties.js:173-181,236-242`).

The requirements must distinguish physical cause injection from explicit diagnostic-flag override used for UI testing. **Fix:** expose supported boundary faults, reject inert ones, and test detection from independently altered signals/physical behavior. Sensor agreement at a shared manifold must not be treated as direct leak localisation. Maps to GR-23, GR-25, GR-45; GS-23-GS-25/GS-44.

### F43 - P1/P2: Fault inhibition is narrower than the shared hydraulic hazard

`WateringCoordinator::inhibitDestination()` is only a per-destination boolean (`controllers/wc/ccu/wc_coordinator.cpp:279-290,436-440`); no Trunk/PC-wide dependency scope is modeled, and no explicit reconcile/clear path exposes this state to the API. A potentially open VC can share a Trunk with another destination that remains eligible. The original fault-significance requirement and plan's shared-resource rules require broader reasoning than the current boolean.

**Fix:** fault-to-resource dependency matrix, scoped admission, visible inhibit reason, and explicit proof/acknowledgement separation for clearing. Account for the fixed hardware's inability to guarantee mechanical closure or prevent some siphon paths; do not require nonexistent position sensors. Maps to GR-22, GR-25; GS-24.

### F44 - P2: Normal launch is ephemeral unless persistence is explicitly requested

`start.sh:24` does not supply `--persist`, while the server loads/saves only when that option is present (`apps/sim_wc_server.cpp:70-92,179-185`). `stop.sh:29-41` can escalate to SIGKILL, bypassing even the optional shutdown save. README does qualify persistence with `--persist`; this is not an unqualified README contradiction, but it is an operational gap in the normal startup workflow and stronger “resolved persistence” claims elsewhere.

**Fix:** explicit durable default state path or unmistakable ephemeral-mode warning; persist acknowledged changes with documented crash guarantees, not only shutdown. Test documented start/stop workflow and forced termination. Maps to GR-32; GS-33.

### F45 - P1: Some tests encode fabricated outputs or defects as their success oracle

Beyond the cursor oracle corrected under F18, browser acceptance asserts seeded values `68/750/92` (`webui/tests/acceptance.spec.js:16-21`) rather than source/quality-aware telemetry. The repeat-cycle scenario uses `pc.reset`, SC008's 32-VC discovery omits PC, and replacement tests preserve old/new record count without validating operational topology (`scenarios/sc030-repeat-cycles.yaml:18-20`; `sc008-32-vc-discovery.yaml`; `sc086-replace-vc-serial.yaml:35-43`). The separate `configs/maximum.yaml` includes a PC but is not exercised by these scenarios. Dose-cycle success checks coordinator accounting that the F28 probe proved can increase without new pulses.

**Fix:** independent oracles for physical volume, actual output/scope and typed evidence; test production paths and the declared full fixture. Add negative/mutation checks so removing control behavior fails acceptance. Retain useful component tests under honest labels. Maps to GR-46, GR-47; GS-05/GS-03/GS-04/GS-45.

## 13. Reassessment Against the Refined Baseline

| Area | Second-pass assessment | Requirement mapping / distinction |
| --- | --- | --- |
| Architecture | Portable modules remain useful, but ownership, effective config, time, tank state and feedback are split across models. Reconstructing runtime is not a safe config-apply transaction. | GR-01-GR-08, GR-17, GR-31, GR-42. Mostly clarifies existing autonomy/safety obligations. |
| Irrigation algorithms | Repeated-cycle completion, moisture policy exclusivity, common budgets and civil-time behavior are not reliable. Plant-group volume and missed-run semantics need explicit effective policy. | GR-09-GR-17. Rolling caps/precise stop semantics are proposed refinements; false completion and ignored schedules are current defects. |
| Fixed-hardware feasibility | Input/pin ambiguity and limited observability prevent some original diagnostics from being specified honestly. Software must report estimates/unknown, not require extra sensors. | D03-D13 and CP register; especially GR-03, GR-08, GR-10-GR-11, GR-20-GR-30, GR-34, GR-48. Deployment gates, not authorization for hardware change. |
| Simulation | Separate worlds, synthetic pulses, static soil and flag injection do not establish controller-to-plant correctness or speed invariance. | GR-43-GR-45. Original full-model requirement remains unmet in key integrations. |
| Implementation | New executable probes confirm logic defects in scheduler, moisture, PSU and repeated delivery. History and maintenance APIs often represent data structures rather than completed real workflows. | F28-F45 and their per-finding GR mappings in Section 12. Strong reason to prioritize integration correctness over more features. |
| Product UI | Current UI has known asset/scope errors plus ineffective settings, weak operation/freshness semantics and missing usable irrigation inputs. | GR-37-GR-40. Proposed UI contracts distinguish commanded state from evidence; browser acceptance still unrun. |
| Testing | 169/169 still green; four new defect probes plus erroneous oracles demonstrate inadequacy of acceptance coverage. | GR-46-GR-48 and GS-01-GS-46. Scenario count alone is not closure. |
| Documentation | New supplement supplies contradictions, sources, missing data, requirements and scenarios, but implementation documents must eventually be reconciled to actual accepted changes. | D/CP/GR/GS IDs provide a traceable proposal; they are not evidence of implementation. |

Proposed seasonal/weather, notification/localization and backup enhancements (GR-18, GR-19, GR-40, GR-41 where marked S/O) should not be used to inflate the present defect count or delay core safety work. Existing applicable local fault-indication obligations still apply. Conversely, an original requirement that cannot be achieved with the fixed sensing must be explicitly narrowed or marked unsupported; it cannot be closed by simulator omniscience.

## 14. Updated Remediation Priorities

This refines Section 9 rather than replacing its useful workflow. Preserve the fixed hardware and scope the first accepted release to the original one-PC configurations; reject unsupported simulator extensions explicitly.

1. **Resolve the baseline and stop unsafe success claims.** Adopt authority/stop/quality policies and commissioning gates; address F01/F02/F09/F11/F28/F35 first. Regression criteria: no replay, a real second dose, actual PSU output withdrawal, and no measured-success label without measurement.
2. **Make time, policy and configuration coherent.** Fix F29-F33, shared budgets/tank inventory and effective settings; preserve claims across edits/reboot. Execute GS-10-GS-21 before claiming autonomous multi-zone operation.
3. **Complete ownership, discovery and bus safety.** Fix F03-F05/F34/F36/F43; use addressed, acknowledged commands, explicit arming, shared-resource inhibition, and bounded local protection. Full-capacity means PC plus 32 VCs.
4. **Make the simulator an independent oracle.** Fix F23/F25/F37/F41/F42, connect soil/pipe/meter and use simulated-time integration. Qualify physics and communication envelopes, not just logical phase transitions.
5. **Make evidence and interaction honest.** Fix assets/global helpers, production history, typed/ranged queries, durable startup, live freshness, and operation-scoped API responses (F14-F22/F38-F40/F44). Then finish genuine maintenance/self-test/update workflows.
6. **Replace weak acceptance assertions and qualify release.** Fix F24/F26/F45; add GS cases, model sensitivity and boundary tests, CI/toolchain/browser gates, full service resource measurements and hardware timing evidence. Publish a current requirement-to-result matrix.

Recommended immediate regression additions are the four successful temporary defect probes as permanent tests, expanded to the actual bus/application boundary where appropriate. Do not merely change tests to agree with the current code. A test should independently establish that the second plant received water, not that two requested volumes were added to a counter.

## 15. Updated Release Conclusion

The disposition remains **development prototype, not accepted for unattended deployment**, now supported by stronger repeated-operation and power-output evidence. The original requirements themselves need the software clarifications and missing-data decisions in `requirements/gpt_requirements.md`; implementation cannot be judged complete against contradictory or unmeasurable promises.

No hardware alteration is proposed. Required next work is software integration, truthful capability/quality reporting, commissioning of existing hardware parameters, and acceptance tests that observe real effects. If the fixed installation cannot isolate a hazardous hydraulic condition, the correct result is a documented operational restriction/manual intervention requirement, not a fabricated software guarantee.
