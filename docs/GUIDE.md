# Documentation Guide

Hub and table of contents for the project documentation. The documentation is
split three ways:

- `requirements/` — the numbered requirement tree (`requirements/README.md`),
  sourced from `input_documents/` and the traceability index.
- `plans/` — planning and execution documents (the canonical plan lives in
  `plans/irrigation-system-plan.md`).
- `docs/` — as-built reference documents.

## Table of contents

| Document | Answers | Read when |
| --- | --- | --- |
| `plans/irrigation-system-plan.md` | Requirements, scenarios (SC01–SC96), step gates | understanding *what* and *why* |
| `docs/ARCHITECTURE.md` | Top-down shape: layering, language split, roles/deployment, time model, invariants, controllers, RS-485 protocol/pipeline, storage shape, simulation | understanding *how it fits together* |
| `docs/SYSTEM-DESIGN.md` | Internals: shared-source composition and reuse matrix, persistence service guarantees, diagnostics, operational aspects, extending the system | implementing or extending a controller |
| `docs/MODULES.md` | Per-module types, public APIs, behavior | finding a module's contract |
| `docs/STORAGE.md` | Media/record/commit/history/update formats | touching persistence |
| `docs/BUILD.md` | CMake targets, toolchains, warnings, deps, tools and scripts | touching the build |
| `docs/API.md` | WC + simulator HTTP/JSON/SSE contract | touching the Web UIs |
| `docs/TESTING.md` | Suites, labels, adding tests, scenario authoring | adding tests |
| `docs/FILE-INDEX.md` | Directory map + file/function index | navigating the tree |
| `docs/implementing.md` | Step-by-step implementation record (S01–S39) | reviewing history/evidence |
| `requirements/README.md` | Requirement tree: numbering, F/T split, change process, traceability | reconciling requirements |
| `requirements/input_documents/` | Original source requirements (`system`, `wc`, `pc`, `vc`, `sim`, `simui`, `webui`, `webui2`, `ui_draft`) | checking the original specification |
| `docs/capability-matrix.md` | Fixed parts, capability profiles, pin/peripheral matrix, CP-01..CP-20 | verifying hardware assumptions |
| `docs/resource-budgets.md` | Buffer, stack, firmware and storage budgets | checking resource fit |
| `docs/memory-partitions.md` | Flash/SRAM regions, bootloader/config reserve, measured usage | touching linker regions |
| `docs/standalone-diagnostic-cli.md` | Host diagnostic CLI contract | operating the standalone PC |
| `docs/blocked-features.md` | Unsupported/deferred/blocked register | reconciling limitations |
| `plans/documentation-plan.md` | Documentation-system plan (structure, architecture docs, diagrams, Doxygen) | maintaining the docs |
| `plans/wc-webui-gap-plan.md` | TIS/FIS Web UI gap analysis + unimplemented input-document requirements | planning Web UI feature work |
| `plans/wc-webui-implementation-plan.md` | Task-by-task implementation companion to the gap plan (T1–T11) | executing Web UI feature work |
| `plans/lan-listen-plan.md` | Bind-address option (`--bind`/`BIND`) to reach the WC/SIM servers from another device on the LAN | enabling LAN access |
| `plans/1793046562332-webui-update-plan.md` | WebUI rebuild plan (9-section UI, per-zone irrigation, control surface) | tracing the S37 WebUI work |
| `plans/remaining-implementation-plan.md` | Not-yet-implemented items (Task 1–27) selected for execution | picking up remaining work |
| `plans/gpt_plan.md` | Modernization plan (GP-01..GP-40) | planning modernization work |
| `plans/gpt_remaining.md` | Open modernization items | reviewing remaining modernization work |

## Suggested reading order

1. `README.md` (get it running).
2. `docs/ARCHITECTURE.md` (the shape of the system).
3. `docs/SYSTEM-DESIGN.md` (how the pieces work internally).
4. `docs/FILE-INDEX.md` (where everything lives).
5. `docs/MODULES.md` + `docs/STORAGE.md` (dive into the code).
6. `docs/API.md` + `docs/TESTING.md` (interfaces and verification).
