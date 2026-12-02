# COM — Technical Requirements (COM-T-xxx)

Scope: protocol, link, UART, bus, discovery and HTTP transport boundaries owned by the communications subsystem.

### COM-T-001 — Commissioned device bindings + address space  [priority: M · status: planned] {NEW}

The subsystem shall commission physical outlet/network/VC/soil-sensor bindings using immutable device serials and stable zone IDs, with an address space that fits 32 VCs plus the PC while excluding master/broadcast; duplicate or unidentified nodes remain unarmed.

- **Origin:** GR-03
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-03 · F34
- **Verify:** GS-03
- **Task:** GP-17
- **Evidence:** —
- **Deprecated by:** —

### COM-T-002 — Device replacement + identity retirement  [priority: M · status: planned] {NEW}

Replacement shall retire the previous active identity while preserving historical identity, require readback and explicit re-arm of the affected scope after device/topology/calibration change, and whichever provisioning method is supported shall survive reboot.

- **Origin:** GR-04
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-04 · F34
- **Verify:** GS-04
- **Task:** GP-17
- **Evidence:** —
- **Deprecated by:** —

### COM-T-003 — Bus service + correlation + leases  [priority: M · status: planned] {NEW}

Bus service shall handle polling, source/session/sequence correlation, accepted leases, bounded retries, failure propagation and continuous supervision; the PC permit plus worst-case stop/communication/drift margin shall fit the accepted VC lease without comparing unrelated MCU uptimes.

- **Origin:** GR-07
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-07 · F03 · F05
- **Verify:** GS-08
- **Task:** GP-16
- **Evidence:** —
- **Deprecated by:** —

### COM-T-004 — UART receive/transmit timing bounds  [priority: M · status: planned] {NEW}

The subsystem shall receive without overrun at the configured baud/load, release DE only after actual transmit completion, and bound IRQ/task service times, buffers, bus load and command-to-stop latency, with no busy wait or Web/storage task starving local protection.

- **Origin:** GR-08
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-08 · F04
- **Verify:** GS-08
- **Task:** GP-15
- **Evidence:** —
- **Deprecated by:** —

### COM-T-005 — Link frame + CRC-24  [priority: M · status: implemented] {NEW}

The link layer shall frame messages with address, session and sequence fields protected by CRC-24, and shall apply bounded retries, response caching/deduplication and a terminal-command fence.

- **Origin:** S05
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S05
- **Verify:** test_transport
- **Task:** —
- **Evidence:** test_transport
- **Deprecated by:** —

### COM-T-006 — Message catalog + codec v2  [priority: M · status: implemented] {NEW}

The subsystem shall provide a versioned v2 message catalog and codec with per-type byte budgets, operation identity, relative durations and measured dose quality, rejecting CRC-valid v1 actuation frames.

- **Origin:** S05
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S05 · GP-13
- **Verify:** test_codec
- **Task:** —
- **Evidence:** test_codec
- **Deprecated by:** —

### COM-T-007 — Transport + discovery supervision  [priority: M · status: planned] {CHANGED:2026-11-14}

The transport and discovery supervisor shall resolve collisions, assign serial-to-address mappings, supervise link sessions and reject duplicate or over-capacity nodes.

Mapping-list collision handling shall not be accepted as proof of resolving
simultaneous physical replies. Complete supervision requires COM-T-016's real-bus
contention and recovery verification in addition to existing component tests.

- **Origin:** S06
- **Added:** 2026-11-07 · **Changed:** 2026-11-14
- **Trace:** S06
- **Verify:** test_transport · test_discovery (component references); COM-A04 (physical contention qualification pending)
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### COM-T-008 — Node/master runtime + stream parser  [priority: M · status: implemented] {NEW}

Node and master runtimes shall decode, dispatch, step and encode bus traffic using an idle-gap stream parser that resynchronizes after framing errors and applies silence and retry bounds.

Metadata-aware dispatch shall forward the validated ingress source/session to
replay-aware bindings after all envelope/capacity checks, including protective
dispatch under TX backpressure/fault. Optional legacy dispatch shall remain valid;
response correlation shall retain the original request token and shall not convert
historical acceptance into observed running or completion.

- **Origin:** S31
- **Added:** 2026-11-07 · **Changed:** 2026-12-01
- **Trace:** S31
- **Verify:** test_node_runtime · test_pc_node · test_rs485_runtime (metadata/correlation milestone; physical UART/session qualification separate)
- **Task:** —
- **Evidence:** test_node_runtime · test_rs485_runtime
- **Deprecated by:** —

### COM-T-009 — bus_service + pc_status_poll  [priority: M · status: implemented] {NEW}

bus_service shall keep one outstanding transaction with SAFETY<CONTROL<POLL priority and bounded waits, and pc_status_poll shall provide bounded, correlated status polling with backoff.

- **Origin:** GP-16
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-16 · S31
- **Verify:** test_bus_service · test_pc_status_poll
- **Task:** —
- **Evidence:** test_bus_service · test_pc_status_poll
- **Deprecated by:** —

### COM-T-010 — node_identity flash record  [priority: M · status: implemented] {NEW}

The subsystem shall store a 16-byte node identity (serial, role, address) in flash with CRC protection and a compile-time fallback, so identity survives reboot and supports on-wire discovery.

Valid records shall also have a supported role and nonreserved unicast address, and firmware shall adopt only its expected role. Reserved rebinding and malformed provisioning arguments shall be refused before mutation or narrowing; these checks do not establish fleet uniqueness or authenticated provisioning.

- **Origin:** S36
- **Added:** 2026-11-07 · **Changed:** 2026-11-23
- **Trace:** S36
- **Verify:** test_node_identity · test_node_runtime · test_node_id_builder
- **Task:** —
- **Evidence:** test_node_identity · test_node_runtime · test_node_id_builder
- **Deprecated by:** —

### COM-T-011 — wire_budget computation  [priority: M · status: implemented] {NEW}

The subsystem shall compute byte, frame, scan, poll, lease and utilisation wire budgets, and expose the result as check 6 COMM_LOAD.

- **Origin:** S06
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S06 · S39
- **Verify:** check 6 COMM_LOAD
- **Task:** —
- **Evidence:** check 6 COMM_LOAD
- **Deprecated by:** —

### COM-T-012 — HTTP server boundaries  [priority: M · status: implemented] {NEW}

The HTTP server shall enforce fixed-route routing, strict line/header/body limits, chunked SSE with hex lengths, and origin/media-type rejection with bounded parsing.

- **Origin:** S17
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S17 · GP-05
- **Verify:** test_http · test_wc_api
- **Task:** —
- **Evidence:** test_http · test_wc_api
- **Deprecated by:** —

### COM-T-013 — Decouple HTTP I/O + local security  [priority: M · status: planned] {NEW}

The subsystem shall move client I/O off the owner loop with bounded buffers and timeouts, apply same-origin/session and CSRF policy, and stream assets and sequenced SSE so control is unaffected by slow or cross-origin clients.

- **Origin:** GP-26
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-26 · F16
- **Verify:** GS-40
- **Task:** GP-26
- **Evidence:** —
- **Deprecated by:** —

### COM-T-014 — UART RX ring sizing/budget  [priority: M · status: planned] {NEW}

The UART driver shall provide a receive ring sized to the worst-case frame and service load, with overrun/error recovery, so continuous frames at the configured baud do not lose bytes.

- **Origin:** F04
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** Task-3 · F04
- **Verify:** —
- **Task:** Task-3
- **Evidence:** —
- **Deprecated by:** —

### COM-T-015 — Explicit interface and authority contracts  [priority: M · status: planned] {NEW:2026-11-14}

The architecture shall define separate contracts for the shared WC-PC-VC half-duplex RS-485 bus, private CCU-PSU UART, and optional diagnostic adapter, as decomposed in `design-context.md`. Each contract shall state owner, direction, framing/version, units/quality, allowed commands, boot/reset behavior and loss-of-link safe state. Shared framing shall not imply shared command authority; PSU local protection shall remain independent of CCU permission.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/wc.md hardware/UART/control; input_documents/system.md §§3,8; controllers/wc/psu/psu_runtime.h
- **Verify:** Planned acceptance COM-A03: interface review plus host tests for CCU reset, PSU reset, stale heartbeat and unauthorized role commands; no response shall invent valid telemetry or energize an unauthorized output.
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### COM-T-016 — Collision-realistic bounded discovery  [priority: M · status: planned] {NEW:2026-11-14}

Discovery shall operate under simultaneous responders without assuming wired arbitration, carrier sensing or collision detection absent from the fixed hardware. Its approved wire algorithm shall bound completion/retry time, deduplicate replies and quarantine ambiguous identities or addresses. A host-supplied serial list or serialized simulator reply loop shall not count as wire-discovery evidence. Until an algorithm is approved and verified, unresolved inventory shall remain unarmed.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** COM-F-001; COM-T-007; docs/SYSTEM-DESIGN.md §1.6; shared/comm/discovery.c; shared/comm/node_runtime.c; plans/gpt_plan.md GP-17; design-context.md C-01
- **Verify:** Planned acceptance COM-A04: simultaneous default and maximum-node HELLO responses, identical address/serial, late reply, reboot mid-sweep and persistent contention; assert bounded termination, explicit unresolved nodes and no false complete inventory.
- **Task:** GP-17
- **Evidence:** —
- **Deprecated by:** —

### COM-T-017 — Versioned capability and command-result semantics  [priority: M · status: planned] {NEW:2026-11-14}

The protocol shall specify supported version/role/capability combinations, exact field sizes, units, bounds, invalid values and command-result semantics. Unsupported, truncated, oversized, old actuation and unknown-role messages shall not actuate. ACK shall distinguish receipt/acceptance from measured completion; retries shall preserve operation identity and not extend a lease or repeat a dose. Required diagnostic, configuration, maintenance and update operations absent from the current catalog shall be recorded as unsupported until versioned definitions and negative tests exist.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §§5,7,8; input_documents/pc.md; shared/comm/message.h; shared/comm/codec.c; shared/comm/cli.h; COM-T-006
- **Verify:** Planned acceptance COM-A05: host/target golden byte vectors and mixed-version/role tests; duplicate START/RENEW, stale STOP, CRC-valid legacy actuation and unsupported diagnostic requests shall yield no extra actuation and an explicit compatible result or safe rejection.
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### COM-T-018 — Validated timing profile and overload behavior  [priority: M · status: planned] {NEW:2026-11-14}

Baud, parser gap, turnaround, poll period, freshness, response deadline, discovery window, retry count/backoff, heartbeat, permit and stop margins shall be bounded configuration parameters with units, permitted ranges, provenance and cross-field constraints. The accepted profile shall account for frame serialization, service jitter, maximum node count and clock drift. Unsafe profiles shall be rejected before arming; diagnostics/storage/UI load shall not starve local protection or terminal stops. Simulator constants shall not be claimed as measured hardware limits.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §7 Data; COM-T-003; COM-T-004; COM-T-011; shared/comm/wire_budget.c; design-context.md timing profile
- **Verify:** Planned acceptance COM-A06: min/max and inconsistent profiles, saturated queues, lost responses and delayed service; measure bounded stop/freshness behavior against the selected profile, with target timing evidence required separately.
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —
