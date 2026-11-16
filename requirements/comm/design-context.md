# Communication Design Context

Status: architecture input, 2026-11-14. New requirements COM-F-002..003 and
COM-T-015..018 are planned, not implementation evidence. Proposals below are
not approved decisions. No pin, sensor, transceiver or wiring changes are authorized.

## Decomposition And Interfaces

| Component | Responsibility and boundary |
| --- | --- |
| Shared C codec/link | Versioned bytes, bounded parsing, integrity, session/sequence and operation correlation; no hydraulic policy |
| UART/DE adapter | Actual TX-complete, RX/errors and bounded buffering; local TX-idle is not proof the shared wire is free |
| WC bus owner | One outstanding transaction, explicit safety/control/poll scheduling, freshness and retry accounting |
| Discovery/commissioning | Observed serial-role-address inventory distinct from approved physical outlet/zone binding |
| PC/VC dispatch | Role/capability validation and local safety enforcement before application commands |
| CCU-PSU channel | Private UART for rail requests, power/temperature quality, heartbeat and shutdown readiness; PSU retains local trip authority |
| Diagnostic adapter | Same PC codec/link, optional sole-master access in PC-only installation; no extra physical bus is presumed |

Sources: `input_documents/system.md` §§3,5,7,8; `input_documents/wc.md`
CCU/PSU tables and control description; `input_documents/pc.md` AUTO/SLAVE;
`input_documents/vc.md` identity and pin table; `shared/comm/{message.h,cli.h,
node_runtime.c,bus_service.c}`; `controllers/wc/psu/psu_runtime.h`;
`plans/rs485-runtime-plan.md`. The private UART may reuse encoding, but its
power contract is not defined by the current PC/VC message enum.

## Conflicts And Proposed Resolutions

| Ref | Conflict / unresolved scenario | Proposal, not approved | Required closure evidence |
| --- | --- | --- | --- |
| C-01 | COM-F-001/COM-T-007 previously claimed implemented collision resolution; SYSTEM-DESIGN §1.6 documents simultaneous HELLO loss; discovery.c partitions an existing list | Full contracts are now planned, retaining component test references. Preserve provisioned unicast baseline in COM-T-001; any alternative discovery protocol needs an explicit architectural decision and no hardware changes | Wire protocol decision plus COM-A04 on realistic contention and target bus capture |
| C-02 | cli.h calls diagnostics sole master; source allows diagnostic monitoring of AUTO but does not define ownership transfer or WC coexistence | Default passive/read-only attachment; active diagnostic master only with WC absent/disconnected and explicit maintenance authority. Do not infer ownership from silence alone | Approved attach/detach, active-run mutation, loss-of-tool and mode-transfer state table |
| C-03 | cli.h names PROGRAM/TIME/CONFIG/LOGS/MODE but message.h has no complete wire catalog for them; source also requires maintenance/update | Version the missing catalog and capability responses; never alias unsupported operations onto START/STOP or report placeholder success | Golden vectors, role matrix, readback and restart tests |
| C-04 | Plans describe private PSU UART as not wired; runtime C bridge has no quality fields and promotes samples to valid | Require channel quality/freshness and boot-session semantics before presenting PSU data as trustworthy; framing reuse remains optional | CCU/PSU reset, invalid sample, heartbeat loss and fail-safe rail tests |
| C-05 | pc_node.c discards START/STOP/RENEW return values and sends no command result; vc_node.c STATUS reports OPENING as open, not measured valve position | Define explicit acceptance/outcome correlation and command-state versus physical-evidence quality; never treat a boolean status or silence as verified mechanical completion | Rejected command, lost response, opening/stuck valve and stale-status tests against independent output/measurement oracles |

Unresolved commissioning cases include two factory-default addresses, cloned serials,
replacement during an active dose, isolated VC rejoining with stale session, a lost
SET_ADDRESS ACK, and power loss between address write and binding commit. None may
silently select a new hydraulic destination or re-arm an affected zone.

## Timing Profile

Specify parameters symbolically until characterized: `baud`, `bits_per_char`,
`max_frame_bytes`, `rx_service_bound`, `turnaround_bound`, `parser_gap`,
`response_deadline`, `retry_limit`, `retry_backoff`, `poll_period`,
`freshness_limit`, `discovery_budget`, `heartbeat_limit`, `pc_permit`,
`vc_lease`, `stop_bound`, and `clock_drift_margin`. Each needs units,
minimum/maximum, default provenance, owner and diagnostic-edit authorization.

Review constraints include frame time = bytes * bits-per-character / baud;
response deadline covers request/response serialization, turnaround and service;
worst-case poll cycle covers admitted nodes and bounded retries; and accepted PC
permit plus stop/communication/drift margin fits the accepted VC lease. Compare
relative receipt-based durations, not absolute timestamps from different MCUs.
Existing 100 ms HELLO listening or parser tick constants are observed code values,
not approved safe maxima. Required closure: model analysis, overload tests and
on-target UART/DE/latency measurements without hardware modification.
