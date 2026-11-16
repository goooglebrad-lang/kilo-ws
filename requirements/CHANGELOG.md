# Requirements Changelog

Append-only delta feed. Newest first. Format: `<date> · <ID> · <kind> · <note>`
where `kind` ∈ `added | refined | deprecated | status-flip`.

- 2026-11-16 · COM-T-017; COM-T-018; SYS-T-004; SYS-T-007; SYS-T-018; WC-T-010; WC-T-013; WC-F-007 · refined · completed approved correlated-feedback/current-validity/readiness software trio. Reused bounded bus service; simulator PC feedback is wire-only; current owner clock and unsupported target inputs are truthful; diagnostic readiness preserves independent admission and safety controls. Final Werror200/200, ASan+UBSan196/196 (RTOS excluded), Node48/48 including real server, clean Arm ELF4/4 pass. VC unchanged with276B flash headroom. Requirement statuses unchanged; physical/target/session/browser gates remain open. Paused after this batch.

- 2026-11-16 · COM-T-017; COM-T-018; VC-T-007; VC-F-002; VC-F-004; PC-T-005; PC-T-007; SYS-T-019; SYS-T-020 · refined · completed three prioritized portable/host-model node-safety milestones: bounded servicing/retained TX/protective STOP, identified finite VC permits, and correlated wire results. Fixed target OPEN retry identity, energized-time credit and bus boundary regressions. Final Werror199/199, ASan+UBSan195/195 (RTOS excluded), refreshed Arm ELF4/4 pass; VC276B flash headroom. Reverified previous host/UI and checkpoint work; full requirement statuses unchanged, physical/target/session and browser-layout gates remain open. Paused after the batch.

- 2026-11-15 · SYS-T-005; SYS-T-009; FLS-T-005 · refined · verified portable/explicitly qualified host clean CLOSE/cold OPEN, session-bound quiescence, canonical checkpoint digests and v2 compaction compatibility. Actual HTTP acceptance includes three cold cycles, retained keys/budget, desired-disabled and revoked restart. Werror197/197, ASan+UBSan193/193 (RTOS excluded), clean Arm/resource4/4 pass. Full requirement statuses unchanged; target/physical gates remain open.

- 2026-11-15 · FLS-T-005 · status-flip · planned to implemented for the exact host-simulation journal contract after clause audit, retained-ID/key/recovery tests and bounded compact export plus atomic host publication. Late journal-close errors now report publication uncertainty without rollback/double-close. Final Werror194/194, ASan+UBSan190/190 and fresh ELF gates4/4 pass; broader GP-11, SYS-T-005 and target/physical qualification remain open.

- 2026-11-15 · SYS-T-005; SYS-T-006; WC-T-003; WC-T-004; FLS-T-005 · refined · verified atomic V5 shared reservation/settlement and explicit inventory/rebase, qualified quiet-flow isolation instead of electrical-ACK proof, and conservative offline compact export. Corrected unknown-volume overwrite, opaque context/scratch aliasing and combined timing preflight. Final Werror host192/192, ASan+UBSan188/188 and fresh resource gates4/4 pass; full requirements remain planned for documented remaining contracts/qualification.

- 2026-11-14 · SYS-T-003; SYS-T-005; FLS-T-005 · refined · verified independent-review corrections for global revision retries, committed terminal/pending reconciliation after cache eviction, and safe refusal of unpersisted moisture restriction edits. Final merged Werror191/191, ASan+UBSan187/187 and fresh ELF-remeasured gates4/4 pass; complete batch remains planned pending settlement/checkpoint/compaction contracts.

- 2026-11-14 · SYS-T-003; SYS-T-005; FLS-T-005 · refined · add retained 128-bit keyed admission, same-writer policy checkpoint and launched operation HTTP milestones; link actual tests with independent-review fixes pending. Keep planned/empty full Evidence until complete settlement/checkpoint/compaction and other full contracts are verified.

- 2026-11-14 · SYS-T-009; FLS-T-013; FLS-T-014 · refined · record verified strict image/publication barriers, network candidate fencing and startup refusal milestones. Full merged host186/186, sanitizer182/182 and four resource gates pass; production per-ack durability and remaining fidelity gates stay open, all three requirements planned.
- 2026-11-14 · SYS-T-008; WC-F-001; WC-F-002 · refined · fix independent-review permit/deadline and OFF-enable bugs with actual stepped PC-start and same-owner transition regressions; preserve original bounds and legacy fixed permits. Production closure remains planned, not inferred from portable success.

- 2026-11-14 · SYS-T-008; WC-F-001; WC-F-002 · refined · link typed owner/control and checked legacy validation milestones to focused tests and implementing log; retain planned status and empty full-requirement evidence pending review fixes, production routing and applicable qualification. Add linked STATUS generator without replacing existing GS/GP destinations.

- 2026-11-14 · UI-F-005; UI-F-008; UI-F-009; UI-F-013 · refined · remove unsupported duplicate battery/VC-pressure assumptions, restore real product topology commissioning, and distinguish WC-CCU/PSU update targets. Status changed implemented to planned for refined behavior; component test references retained without claiming end-to-end support.

- 2026-11-14 · UI-F-014..UI-F-025; UI-T-006..UI-T-010 · added · complete product/local-display screen and element contracts, commissioning, policy editors, operation/fault recovery, maintenance/history/check/update/configuration workflows, responsive accessibility, revision/freshness/transfer boundaries and planned UI acceptance.

- 2026-11-14 · SIM-F-006; SIM-F-007; SIM-F-010 · refined · remove fictitious VC pressure telemetry/sensor faults from production contract; distinguish model truth and actual controller observations. Status changed implemented to planned for refined hardware-observability qualification; legacy component references retained.

- 2026-11-14 · SYS-F-006..SYS-F-011; SYS-T-018..SYS-T-021 · added · source-backed profiles, user journeys, topology, service/simulation, immutable hardware, ownership, engineering gates and passwordless local boundary; planned with SA acceptance targets.
- 2026-11-14 · WC-F-007..WC-F-012; WC-T-017..WC-T-022 · added · commissioning, unattended control, diagnostics, service/history, CCU/PSU and power/peripheral/storage decomposition.
- 2026-11-14 · PC-F-004..PC-F-009; PC-T-009..PC-T-015 · added · standalone/modes, pump service, indications, output ownership, pressure/Hall/ADC/level acquisition and FRAM recovery.
- 2026-11-14 · VC-F-002..VC-F-005; VC-T-005..VC-T-009 · added · plant-group control, qualified sensor/electrical evidence, LED behavior, bounded permits and identity recovery.
- 2026-11-14 · COM-F-002..COM-F-003; COM-T-015..COM-T-018 · added · inventory confidence, diagnostic authority, interface catalogue, physical contention, timing and PSU link contracts.
- 2026-11-14 · SIM-F-012..SIM-F-015; SIM-T-010..SIM-T-013 · added · fixture boundaries, reproducibility, >=50 behavioral cases, independent assertions, CI artifacts and detailed test UI.
- 2026-11-14 · FLT-F-001..FLT-F-002; FLT-T-005..FLT-T-006; FLS-F-001; FLS-T-013..FLS-T-015 · added · fault/media operator workflows, provenance, recovery and physical-model limitations.
- 2026-11-14 · SYS-T-017 · refined · separate static control-path allocation from bounded platform/network allocation and complete-service qualification; component reports retained as references.
- 2026-11-14 · SYS-T-017; COM-F-001; COM-T-007 · status-flip · implemented to planned for full-contract qualification; prior component tests do not establish complete-service fit or collision-safe physical discovery.
- 2026-11-14 · VC-F-001 · deprecated · superseded by VC-F-004 because fixed hardware does not establish sensed mechanical position; stable ID and historical test reference retained.
- 2026-11-14 · documentation package · added · architecture handoff, source coverage, system fault/acceptance matrices, controller and communication/simulation contexts, decision register, and verified analogue research with 19 source references. PREF-01..03 presented but unselected; hardware and input documents unchanged.

- 2026-11-08 · SIM-F-003..SIM-F-011 · added · per-function simulator Web UI requirements (device tree, WC/PC/Line/VC property panels, toolbar/execution control, fault injection, physical simulation, fixture persistence) with ASCII sketches, reconciled against input_documents/simui.md + sim.md and the implemented `testui/`.
- 2026-11-08 · UI-F-005..UI-F-013 · added · per-section product Web UI requirements with ASCII screen sketches (Dashboard, Control, Watering, Diagnostics, Configuration, Maintenance, History, System Checks, Updates), reconciled against input_documents/webui{,2}.md + ui_draft.md and the implemented `webui/`.
- 2026-11-07 · WC-T-016 · added · WiFi provisioning + local UI requirement (closed a coverage gap found during the mirroring audit).
- 2026-11-07 · * · added · Initial requirement tree created (Phase 1). 110
  requirements across 9 subsystems, replacing `gpt_requirements.md`. All blocks
  carry `{NEW}`; `TRACEABILITY.md` and `STATUS.md` generated.
