# Documentation System Plan

This plan describes the full documentation effort for the project: document
structure, project/architecture/system description, diagrams, cross-references,
tools/build documentation, a concise README, a new `requirements/` folder,
folder/file descriptions, and Doxygen-based source documentation with a build
target and helper script.

Main goal: make the project easy to understand, easy to change, and easy to
extend with new functionality.

## Context discovered

- Source tree: **103 `.h`**, **73 `.c`**, **29 `.cpp`**, roughly **925**
  function/type definitions, and **0** Doxygen-style comments today.
- `doxygen` is **not installed**.
- Documentation already exists and is being reorganized: `docs/` (as-built
  reference), `plans/` (planning/execution), `requirements/input_documents/`
  (raw requirements) and the `requirements/` requirement tree.
- Only 1 mermaid diagram exists (`plans/irrigation-system-plan.md`);
  `docs/ARCHITECTURE.md` uses ASCII art.
- CI (`ci.yml`) installs only `cmake gcc g++ make`.

---

## PART A — Content documentation (items 1-9)

### A1. Document structure & file list

- Finalize `docs/GUIDE.md` as the single hub/TOC: one row per document with
  **"What it answers" / "Read when"**.
- Extend `docs/FILE-INDEX.md` with a **"Directory map"** table: every folder +
  one-line purpose.
- Keep the three-way split:
  - `docs/` — as-built reference documents.
  - `plans/` — planning/execution documents.
  - `requirements/` — source requirements (new, see A8).

### A2. Detailed architecture & system description

Enrich `docs/ARCHITECTURE.md`, and add a new `docs/SYSTEM-DESIGN.md` if the
content outgrows one file, with:

- **System overview**: the four MCU roles — WC CCU (RP2350 / Pico 2 W), WC PSU
  (STM32G030K6), PC (STM32G030K8), VC (STM32G030F6) — their responsibilities and
  memory/flash budgets.
- **Architecture decisions** (with rationale): C11 portable core vs C++17 WC
  logic, the language split, one-way dependency layering, deterministic event
  engine, at-most-once scheduling, torn-safe CRC storage, static allocation (no
  heap in the portable core), explicit `extern "C"` C↔C++ bridges.
- **Data structures**: `irr_event_t`, `irr_scaled_t`, `irr_calendar_t` /
  `irr_time_us`, the message catalog (`irr_msg_t`), link frames/sessions/leases,
  records, history rings, two-slot config commits.
- **Protocols**: RS-485 byte framing (`stream_parser`), discovery + address
  assignment (`discovery`), node/master runtimes, WC/PC/VC message flow
  (`HELLO`/`HELLO_ACK`, `OPEN`/`CLOSE`, `PC_START`/`PC_STOP`/`PC_RENEW`,
  `STATUS_ACK`), HTTP/JSON/SSE contract, CRC-24/CRC-32, CRC-32 firmware update.
- **Main algorithms**: PC arbiter protection lattice, VC lease expiry /
  idempotent renewal, WC `WateringCoordinator` state machine
  (PrepareVc→AwaitVcAck→StartPc→Delivering→StopRequested→Isolating→Done/Aborted),
  `WateringLoop` schedule/moisture decision, hydraulic world model (mass
  balance), scheduler recurrence (daily/weekly/every-N-days/monthly, Hinnant
  civil algorithms).
- **Shared source files between controllers**: the portable C11 core
  (`shared/`) linked by every role and the simulator — `shared/comm` (codec,
  CRC, JSON, link, bus, stream_parser, node/master runtimes, discovery,
  host_adapter, wire_budget), `shared/control` (time, units, event, command,
  zone, operation, budget, clock_authority, journal, quality, scheduler,
  moisture, standalone, maintenance, calibration, provisioning, local_ui),
  `shared/data` (media, record, config_store, config_service, layout_manifest,
  media_region, revision, append_log, operation_store, clock_store, storage,
  history, query, persist, update), and `shared/net` (http). Describe how each
  role reuses these instead of reimplementing them, and where the C↔C++ bridges
  sit (`controllers/wc/ccu/check_run_c_api.{h,cpp}`).
- **Per-controller implementation specifics**: PC (`pc_controller` arbiter over
  4 outlets, protection lattice, terminal STOP fencing, reserve-pump policy,
  cumulative dose meters), VC (`vc_controller` addressed valve, lease
  expiry/idempotent renewal, SENSOR/COIL fault distinction, per-boot counters,
  two-slot persistent identity), WC PSU (`psu_controller` two-step bring-up,
  local protection latch, CCU-loss grace, mains/battery policy), WC CCU
  (`CommissioningCoordinator`, `DeviceSupervisor`, `WateringCoordinator`,
  `WateringLoop`, `BootIntegrityCoordinator`, `CheckRunCoordinator`), and the
  WC/simulator API route handlers. For each: entry points
  (`*_config_default/init/step/reset/selfcheck`), the C11 or C++17 form, and the
  task/binding that drives it (FreeRTOS task vs deterministic engine tick).
- **Data & configuration storage methods**: durable-storage stack —
  `media` (NOR/FRAM/SD/MCU-flash byte model + fault injection), explicit
  `record` encoding (magic/version/len/CRC24), two-slot torn-safe
  `config_store`/`layout_manifest` commits (CRC as the atomic commit point,
  generation/epoch identity, fail-closed recovery), `revision` staging,
  `append_log`, `config_service` (bounded typed owner with CAS, disarmed
  recovery), `operation_store`, `clock_store`, and `persist` (identity/water/
  counter snapshot). Document the on-media byte layouts and the
  commit/recover/read-back protocol for each.
- **Event-log storage methods**: `append_log` (bounded linear append) and the
  operation/clock journals (`journal`) — ordered record primitives with
  recovery/sync/read-back barriers and corruption fences; how operation-store
  integration is wired (or explicitly open) per `docs/blocked-features.md`.
- **Measured-data (telemetry/history) log storage methods**: `history`
  ring store (wrap/gaps/eviction) with channels `telemetry`/`event`/`checkrun`/
  `watering`; the hot FRAM ring vs long-term SD ring (144k samples ≈ 100 days at
  1/min), `query` (range/cursor + bucket aggregation), and the CSV/JSON export
  path that streams from the long-term ring with the hot ring as fallback.
- **Diagnostics methods**: self-checks (`*_selfcheck`), boot-integrity and
  check-run coordinators (dependency-ordered checks, degraded scopes, deadlines,
  run IDs, cancel + verify-stop, incomplete-on-reboot), fault latch/ack via
  `local_ui` (ack never clears the condition), measurement quality/provenance
  (`quality.h`, `irr_measurement_t`, `irr_telemetry_t`), communication statistics
  (RS-485 exchange counters, discovery inventory), and the standalone diagnostic
  CLI (`shared/comm/cli.h`, `docs/standalone-diagnostic-cli.md`). Document which
  diagnoses are actually observable vs reported unknown/degraded (no fabricated
  data invariant).
- **Operational aspects**: boot/self-check, commissioning, maintenance
  (fill/blow-out/refill), history/telemetry, firmware update (chunked staged
  transfer + CRC-32), standalone PC mode, WiFi provisioning state machine, PSU
  rail sequencing.
- **Simulation decisions**: deterministic virtual time vs wall-clock,
  `(time, priority, device, seq)` ordering, generation-tagged event handles,
  fault-injection model, scenario schema (actions/assertions vocabulary), and why
  host vs target paths can diverge (per `audit.md`).

### A3. System architecture diagrams (mermaid)

Add GitHub-renderable mermaid diagrams:

- `docs/ARCHITECTURE.md`: (a) layered dependency graph, (b) four-role
  deployment/topology, (c) RS-485 discovery + watering sequence diagram.
- `docs/STORAGE.md`: storage-layering diagram (replace ASCII art).
- `docs/SYSTEM-DESIGN.md`: WC/PC/VC message-flow sequence + `WateringCoordinator`
  state diagram.

### A4. Cross-references

- Full link sweep after every move/rename (README, `docs/`, `plans/`,
  `audit.md`). The 19 `input_documents/` references plus the `requirements/`
  tree and `docs/…` references are the known targets.

### A5. Tools, installation & build scripts

- `docs/BUILD.md`: add a **Tooling** section documenting `tools/minify.py`,
  `start.sh`, `stop.sh`, `rebuild.sh`, `rebuild.doc.sh` (new, see B4), CMake
  presets, toolchains, and the CI workflow.
- Document how to install prerequisites (CMake, GCC, cross-toolchain); see
  Part C for the Doxygen install.

### A6. Short README.md

- Trim the top of `README.md` into a concise intro (what it is, quick start, doc
  pointer). Push verbose details into `docs/`.

### A7. Internal links update

- Covered by A4; run as one final verification pass.

### A8. Create `requirements/` folder

- Create `requirements/` (nested layout, approved).
- Move `input_documents/` → `requirements/input_documents/`.
- Move `docs/gpt_requirements.md` → `requirements/` (now the numbered requirement tree).
- Update all references accordingly (A4).

### A9. Folder/file descriptions

- Add one-line descriptions to every folder and doc file that lacks one (README
  layout table, `docs/GUIDE.md` TOC, `docs/FILE-INDEX.md` directory map).

### A10. Detailed test-scenario descriptions (`scenarios/`)

The 102 behavioral scenarios (`scenarios/sc*.yaml`) currently carry only a single
one-line comment each. Add a structured, self-documenting comment block at the
top of every scenario file, keeping the existing `#`-comment YAML convention, so
each scenario is understandable without opening `docs/TESTING.md`. Each block
should include:

- **Summary** — what behavior is verified (one paragraph).
- **Setup** — the fixture (`config:`), seed, duration, and any preconditions.
- **Stimulus** — the `actions` sequence in plain language (what is injected and
  when, e.g. fault injection, link drop/restore, command ordering).
- **Expectation** — the `assertions` in plain language (which observation must
  hold, with which `kind`/`op`/`value`, and why).
- **Cross-reference** — the requirement/step ID (`SC###`) and, where relevant,
  the corresponding requirement from `requirements/`, an audit finding
  (`F##`), or `docs/TESTING.md` §6 vocabulary.

The comment stays a YAML `#` header (no schema change); the existing `schema`,
`id`, `config`, `seed`, `duration_ms`, `actions`, `assertions` fields are
untouched. Update `docs/TESTING.md` §6 to document this comment convention so
future scenarios follow it.

---

## PART B — Doxygen source documentation

### B1. Doxygen-style comments to source files, classes & functions

Add `/** ... */` (and `///` for inline) comments across the source tree in
stages, prioritizing **public headers first** (the contracts), then `.c`/`.cpp`
implementations. Per the approved decision, begin with **one sample module**
(`shared/control/time`) for style review before rolling out across all sources:

0. Sample module `shared/control/time` (headers + sources) — review gate.
1. `shared/` headers + sources (portable core — comm, control, data, net).
2. `controllers/` (PC, VC, WC CCU/PSU classes, API, watering loop, check
   coordinators).
3. `sim/` (engine, world, scenario, api) and `hal/`.

For every public function/type: one-line summary, `@param`, `@return`,
`@note`/`@warning` where behavior matters (saturating arithmetic, at-most-once,
torn-safe, fault-injection semantics). Add `@file` headers describing each
module; `@class`/`@brief` for C++ classes. Comments are English and concise,
matching the existing code style.

### B2. Doxygen configuration

- Add `docs/doxygen/Doxyfile`:
  - `PROJECT_NAME` = irrigation system.
  - `INPUT` = `shared`, `controllers`, `sim`, `hal`, `apps`, `firmware`, `docs`.
  - `RECURSIVE = YES`.
  - `OUTPUT_DIRECTORY` = `build/docs/doxygen`.
  - Enable call/caller graphs and class diagrams.
  - `EXCLUDE` = `third_party`, `build`, `testui`, vendor sources.

### B3. CMake target

- Add to `CMakeLists.txt` (host build only): `find_package(Doxygen)` guarded by a
  new `IRR_BUILD_DOCS` option (default OFF), adding a `docs` target that runs
  Doxygen, plus `add_custom_target(doc_clean ...)`.
- Only generate when `doxygen` is found; print a clear warning otherwise.

### B4. `rebuild.doc.sh`

- New script (mirroring `rebuild.sh` style) that configures/executes only the
  Doxygen `docs` target and reports the output path
  (`build/docs/doxygen/html/index.html`).

### B5. Doxygen installation

- Document install commands for the target platform
  (`sudo apt-get install -y doxygen graphviz` on Ubuntu/Debian; `graphviz` for
  call graphs).
- Add Doxygen to the CI install step (`ci.yml`) so docs generation is exercised
  in CI (optional, behind a job).

---

## PART C — Proposed execution order

1. **A8** folder moves (`requirements/`) → **A4/A7** link sweep.
2. **A1/A9** GUIDE + FILE-INDEX + README layout tables.
3. **A10** scenario comment blocks (`scenarios/*.yaml`) + `docs/TESTING.md` §6 update.
4. **A2/A3** architecture/system content + mermaid diagrams.
5. **A5/A6** tools + short README.
6. **B5 → B1 → B2 → B3 → B4** Doxygen (install first, then comments, config,
   CMake target, script).
7. Final link verification + `git status`/`git diff` review (no commit unless
   requested).

## Decisions (approved)

1. **Doxygen source commenting (B1)**: do it **public headers first + one sample
   module** so the style can be reviewed before rolling out across all sources.
   The sample module is `shared/control/time` (small, central, representative of
   the portable-core style). After review, continue with the remaining public
   headers, then `.c`/`.cpp` implementations.
2. **`requirements/` layout**: `requirements/input_documents/` +
   the `requirements/` requirement tree (nested layout).

## Implementation status

Completed in this pass:

- **A8** — `requirements/` created; `input_documents/` moved there and the
  numbered requirement tree later replaced `gpt_requirements.md`; all references updated.
- **A1/A9** — `docs/GUIDE.md` hub expanded; `docs/FILE-INDEX.md` gains a
  directory map; README repository-layout and documentation index updated;
  stale `host_adapter` references reconciled with the actual
  `bus_service`/`node_identity`/`pc_status_poll` files.
- **A10** — structured comment blocks added to all 102 `scenarios/sc*.yaml`
  (YAML body unchanged); convention documented in `docs/TESTING.md` §6.
- **A2/A3** — `docs/SYSTEM-DESIGN.md` added; mermaid diagrams added to
  `docs/ARCHITECTURE.md` (layering, deployment, discovery/watering sequence)
  and `docs/STORAGE.md` (storage layering).
- **A5/A6** — `docs/BUILD.md` gains prerequisites and tooling/scripts sections;
  README top trimmed and pointed at the new docs.
- **B2/B3/B4/B5** — `docs/doxygen/Doxyfile`, `IRR_BUILD_DOCS` CMake option with
  `docs`/`doc_clean` targets, `rebuild.doc.sh`, Doxygen install documented, CI
  `docs` job added.
- **Doxygen build fix** — the `docs` target now pre-creates
  `build/docs/doxygen` (Doxygen 1.9.8 only creates the final directory
  component, not missing parents) and `rebuild.doc.sh` does `mkdir -p`; the
  obsolete `CLASS_DIAGRAMS` tag was removed. `./rebuild.doc.sh` now exits 0 and
  writes `build/docs/doxygen/html/index.html`.
- **B1 (stage 0)** — `shared/control/time` converted to Doxygen style as the
  style sample.

Pending (gated on style review, per the approved decision): the remaining
`shared/` headers and sources, then `controllers/`, then `sim/` and `hal/`.
