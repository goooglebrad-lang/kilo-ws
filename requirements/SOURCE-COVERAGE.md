# Source Coverage and Provenance

This is a source-to-requirement coverage map, not a test-pass report. The source
documents are unchanged. Section references remain usable if line numbers move.
New acceptance targets are specified tests until linked execution evidence exists.

| Source key and file | Source intent | Requirement destinations and supporting detail |
| --- | --- | --- |
| SRC-SYS: `input_documents/system.md` sections 1-3 | Components, defaults, pyramid/trunk, max32 VCs, standalone PC | SYS-F-006, SYS-F-007, SYS-T-018; system/architecture-handoff.md scope/decomposition; controller design contexts |
| SRC-SYS sections 4-5 | Startup, discovery, WiFi/display access, editable topology, diagnostics, four self-test domains | SYS-F-003, SYS-F-006, SYS-F-008; WC/COM/UI requirements; DEC-02..DEC-09 |
| SRC-SYS section 6 | Scheduled and soil-moisture watering; WC authority versus standalone PC | SYS-F-007; WC-F-001..WC-F-005; PC mode/program requirements; SYS-T-001..SYS-T-005 |
| SRC-SYS sections 7-8 | Calibration/limits/timing, updates, software language/RTOS, documentation and development model | SYS-F-011; SYS-T-008, SYS-T-012..SYS-T-014, SYS-T-018..SYS-T-020; component technical requirements |
| SRC-SYS section 8 simulation items1-9 | Full host model, >=50 automated scenarios, manual fault/environment control, file-backed media, unchanged portable algorithms | SYS-F-010; sim/, fault-sim/, flash-sim/, comm/ requirements and design contexts |
| SRC-WC: `input_documents/wc.md` sections 1-2, 4-5 | CCU/PSU split, fixed pins/peripherals, power rails, battery/temperature, UART, display/keys/LED | wc/functional.md, wc/technical.md, wc/design-context.md; webui local-display design; SYS-T-018; DEC-01, DEC-05, DEC-07 |
| SRC-WC section 3 | Network/device configuration, calibration, counters, errors, logs, >3 months sensor history, WiFi settings | WC requirements; SYS-T-008..SYS-T-011; SYS-F-005, SYS-F-011; DEC-13 |
| SRC-PC: `input_documents/pc.md` sections 1-3 | Fixed MCU/FRAM/sensors, shared meter/manifold, two pumps, four NC valves, pressure regulation, reserve/alternation, prime/blowout | pc/functional.md, pc/technical.md, pc/design-context.md; SYS-F-009; SYS-T-006; DEC-01 |
| SRC-PC sections 4-7 | TEST/AUTO/SLAVE, boot, LED patterns, persistent counters/configuration, pin table | PC mode/persistence/diagnostic requirements; SYS-T-001; DEC-02, DEC-15; UI indication specification |
| SRC-VC: `input_documents/vc.md` sections 1-4 | Fixed valve/sensors, identity, MCU/RTOS, voltage diagnostics, short/open claims, LED patterns | vc/functional.md, vc/technical.md, vc/design-context.md; SYS-T-018; DEC-06 |
| SRC-UI: `input_documents/webui2.md` sections 1-4 | Consolidated product UI, local/no password, nine sections, per-window functions | webui/functional.md, webui/technical.md and detailed UI specification; SYS-F-007..SYS-F-011; SYS-T-021 |
| SRC-UI: `input_documents/webui.md`, `ui_draft.md`, `web ui draft.pdf` | Earlier screen layout, dashboard and watering concepts | Retained design provenance; webui2 explicitly supersedes earlier drafts; no requirement for unconfirmed gauges inferred from sketches |
| SRC-SIM: `input_documents/sim.md` | Physical/environment model, shared controller code, deterministic time, faults, configuration and validation | sim/, fault-sim/, flash-sim/ requirements and design contexts; SYS-F-010 |
| SRC-SIMUI: `input_documents/simui.md`; webui2 section 6 | Separate simulator tree/property editor, execution, model input and fault controls | sim/test-ui.md; SIM functional requirements; product/test boundary in SYS-T-019, SYS-T-021 |

## Documentation and Plans Reviewed

The inventory reviewed `docs/ARCHITECTURE.md`, `SYSTEM-DESIGN.md`, `API.md`,
`STORAGE.md`, `MODULES.md`, `FILE-INDEX.md`, `GUIDE.md`, `BUILD.md`, `TESTING.md`,
`TODO.md`, `implementing.md`, `resource-budgets.md`, `memory-partitions.md`,
`capability-matrix.md`, `blocked-features.md` and `standalone-diagnostic-cli.md`.
Their principal cautions and engineering gates are consolidated in
`system/architecture-handoff.md` and `DECISIONS.md`.

Planning material includes `irrigation-system-plan.md`, `gpt_plan.md`,
`gpt_remaining.md`, `requirements-hierarchy-plan.md`,
`remaining-implementation-plan.md`, `rs485-runtime-plan.md`,
`host-ccu-harness-plan.md`, `integrate-unwired-modules.md`,
`wc-webui-gap-plan.md`, `wc-webui-implementation-plan.md`,
`1793046562332-webui-update-plan.md`, `webui-build-and-memory-plan.md`,
`firmware-gate-freshness-plan.md`, `lan-listen-plan.md`,
`documentation-plan.md` and `doxygen-performance-plan.md` under `../plans/`.
Historical completion statements are not substituted for current product
qualification or the open modernization backlog.

## Evidence Labels

- **Source-backed:** directly requested by original input; detailed safe behavior may still require engineering derivation.
- **Derived:** necessary to make a source behavior safe, coherent or testable; source and rationale are recorded.
- **Proposed:** preference or optional policy awaiting decision; must not be silently treated as approved.
- **Implemented:** existing requirement metadata backed by its cited component evidence, not blanket product qualification.
- **Hardware-qualified:** requires actual target measurements; host model or code review alone is insufficient.
- **Analogue observation:** externally sourced fact with URL/date/version in `analogues/`; applicability is separately assessed.

## Cross-Cutting Obligations

Source section 8 also requires English documentation and detailed English code
comments, common C protocol code and portable controller algorithms. These remain
development obligations, not a reason to rewrite all existing source comments or
change the established language allocation during requirements work. Architecture
must trace these obligations to code/module ownership and verification artifacts.
