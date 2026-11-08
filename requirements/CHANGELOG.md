# Requirements Changelog

Append-only delta feed. Newest first. Format: `<date> · <ID> · <kind> · <note>`
where `kind` ∈ `added | refined | deprecated | status-flip`.

- 2026-11-08 · SIM-F-003..SIM-F-011 · added · per-function simulator Web UI requirements (device tree, WC/PC/Line/VC property panels, toolbar/execution control, fault injection, physical simulation, fixture persistence) with ASCII sketches, reconciled against input_documents/simui.md + sim.md and the implemented `testui/`.
- 2026-11-08 · UI-F-005..UI-F-013 · added · per-section product Web UI requirements with ASCII screen sketches (Dashboard, Control, Watering, Diagnostics, Configuration, Maintenance, History, System Checks, Updates), reconciled against input_documents/webui{,2}.md + ui_draft.md and the implemented `webui/`.
- 2026-11-07 · WC-T-016 · added · WiFi provisioning + local UI requirement (closed a coverage gap found during the mirroring audit).
- 2026-11-07 · * · added · Initial requirement tree created (Phase 1). 110
  requirements across 9 subsystems, replacing `gpt_requirements.md`. All blocks
  carry `{NEW}`; `TRACEABILITY.md` and `STATUS.md` generated.
