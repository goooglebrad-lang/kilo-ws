# Requirements Hierarchy Plan

Replace the single consolidated `requirements/gpt_requirements.md` with a
**tree of numbered requirement documents**, categorized into functional and
technical requirements, populated from what is **actually implemented** (the
S01–S39 + GP-05…GP-18 build record, the as-built `docs/` references, the
`plans/` work packages, and the code itself). Then thread the new requirement
IDs back through the documentation, source comments, test scenarios and the
implementation history.

This plan defines the numbering system, the directory tree, the change process,
the extraction/traceability method, and the revision work packages. It makes **no
code or document changes** except creating this plan file.

---

## 1. Objective and scope

1. Create a hierarchical tree of requirement documents under `requirements/`,
   starting with a table of contents (a designated index file), then one
   requirement file per subsystem. Subdirectories group requirements for the
   individual components.
2. Split every subsystem into **functional** requirements (user-visible behavior)
   and **technical/technological** requirements (internal architecture not
   directly visible to the user).
3. Number every requirement so it can be cited from code comments, architecture
   descriptions, tests and the implementation history. The numbering uses a
   **per-subsystem prefix** so expanding one subsystem never renumbers another.
4. Provide a **designated file and a clear process** for adding or refining
   requirements as they are identified during implementation.
5. **Entirely replace** `requirements/gpt_requirements.md` (delete it once the
   tree exists and is traced).
6. Revise the documentation, function/class comments, and test scenarios to
   reference the new requirement numbers, and update the implementation history
   (`docs/implementing.md`) to record them.

### 1.1 Fixed constraints (from the project as-built)

- Physical hardware is fixed: one WC (CCU + PSU), one PC (two pumps, four
  normally-closed outlets), up to 32 VCs, one RS-485 bus, one CCU–PSU link, one
  tank. Additional PCs are a simulator extension only.
- Language split is fixed: PC/VC/shared core C11; WC CCU/PSU C++17 with
  `extern "C"` bridges; simulator C++17 host-only.
- Each requirement carries a **status** (`implemented` / `planned` / `blocked` /
  `deprecated`). The tree records **both** what is already built and what is
  still open: implemented features become `implemented` requirements with test
  evidence, while the not-yet-implemented work from `plans/gpt_plan.md`
  (GP-01…GP-40), `plans/gpt_remaining.md` and
  `plans/remaining-implementation-plan.md` (Task 1–27) becomes `planned` or
  `blocked` requirements. Nothing that is not yet built is presented as
  implemented; `docs/blocked-features.md` / `docs/TODO.md` remain the live
  hardware/deferral register.

### 1.2 Inputs to reuse (read, do not duplicate)

| Artifact | Contents | Role in the new tree |
| --- | --- | --- |
| `requirements/gpt_requirements.md` | GR-01…GR-48 (proposed requirements), GS-01…GS-46 (acceptance scenarios), D01…D15 (consistency decisions), CP-01…CP-20 (commissioning parameters) | Source of normative text, priorities (M/S/O), origins (B/R/E1–E5) and acceptance links; to be redistributed and then deleted |
| `requirements/input_documents/` | `system.md`, `wc.md`, `pc.md`, `vc.md`, `sim.md`, `simui.md`, `webui.md`, `webui2.md`, `ui_draft.md`, `web ui draft.pdf` | Original specifications (unchanged, kept as source material) |
| `audit.md` (project root) | Findings F01…F45 (priorities P1/P2/P3), §3 requirements alignment, §9 proposed change plan, §11–15 second review | **Root document**; its findings are the defect inventory the tree must express as `planned`/`blocked` technical requirements (via `gpt_plan.md` §7.2 "Audit Closure Owners" and GP-02) — see §6.4 |
| `docs/implementing.md` | S01–S39 steps + GP-05…GP-18 increments | Evidence of what is actually implemented; becomes the target of the history update |
| `docs/` | ARCHITECTURE, SYSTEM-DESIGN, MODULES, STORAGE, API, TESTING, BUILD, FILE-INDEX, capability-matrix, resource-budgets, memory-partitions, standalone-diagnostic-cli, blocked-features, GUIDE, TODO | As-built source of truth for requirement content |
| `docs/doxygen/Doxyfile` | Doxygen config (INPUT = shared/controllers/sim/hal/apps/firmware/docs) | Target for the `@req` ALIAS added in Phase 2 |
| `plans/` | `irrigation-system-plan.md` (SC01–SC96), `gpt_plan.md` (GP-01…GP-40 modernization + §7 traceability/audit-closure owners), `gpt_remaining.md` (open GP-01…GP-40 items), `remaining-implementation-plan.md` (Task 1,2,3,6,7,8,9,10,11,12,22,23,25,27), `wc-webui-gap-plan.md`, `wc-webui-implementation-plan.md`, `1793046562332-webui-update-plan.md`, `documentation-plan.md`, `rs485-runtime-plan.md`, `host-ccu-harness-plan.md`, `integrate-unwired-modules.md`, `lan-listen-plan.md`, `webui-build-and-memory-plan.md`, `doxygen-performance-plan.md` | Development plans. **Two distinct uses:** (a) *done* GP/S steps are evidence for `implemented` requirements; (b) *open* GP-01…GP-40 and Task items are promoted into the tree as `planned`/`blocked` requirements so the hierarchy also tracks future work — see §6.3 |
| `configs/` | `default.yaml`, `maximum.yaml`, `standalone.yaml`, `simui_topology.json` | Scenario fixtures and the persisted simulator topology; referenced by the SIM/FLT requirements and the scenario `# Cross-reference` blocks |
| `scenarios/` | 104 `sc*.yaml` (+ 2 timeline examples) with `# Cross-reference` headers | Test evidence; each scenario will cite the requirement IDs it verifies |
| `tests/` | unit / integration / rtos suites | Same |
| `webui/tests/` + `webui/playwright*.config.js` | Playwright browser acceptance (`acceptance.spec.js`, `boundary.spec.js`) | Browser evidence for `UI-*` requirements; noted as BLOCKED in `docs/blocked-features.md` (Node.js absent) and therefore evidence-for-later, not green today |

> Note: there is **no `plans/kilo/` subdirectory** in the repository today (only
> an empty `.kilo/plans/`). This plan and its successors therefore live directly
> under `plans/`; nothing is placed under `.kilo/`.

> **Explicitly excluded from the requirement sources** (reviewed, not inputs):
> `llminfo.md` (LLM model/pricing notes, unrelated to the product), `AGENTS.md`
> (working conventions), `CMakeLists.txt`/`CMakePresets.json` and the
> `rebuild.sh`/`rebuild.doc.sh`/`start.sh`/`stop.sh` scripts (build/run tooling,
> already covered by `docs/BUILD.md`/`README.md`), `cmake/` helpers (build infra),
> `third_party/` (vendored Unity/yaml-cpp/FreeRTOS/Pico SDK/STM32G0 LL), and
> `build/`/`.run/`/`.git/` (generated/local state).

---

## 2. Numbering system (prefix-based, independent per subsystem)

### 2.1 Requirement ID format

```
<PREFIX>-<CATEGORY>-<NNN>
```

- **`PREFIX`** — 2–4 uppercase letters, one unique prefix per subsystem.
- **`CATEGORY`** — `F` (functional) or `T` (technical).
- **`NNN`** — 3-digit zero-padded integer, unique within the `(PREFIX, CATEGORY)`
  pair, assigned **append-only** (never renumbered, never reused).

Examples: `SYS-F-001`, `WC-T-012`, `PC-F-003`, `COM-T-021`.

Because `NNN` is scoped per `(PREFIX, CATEGORY)`, adding a requirement to the PC
file never shifts a WC/VC/UI/COM number; the prefix guarantees independence.

### 2.2 Subsystem prefixes

| # | Subsystem | Prefix | Covers |
| --- | --- | --- | --- |
| 1 | System (whole) | `SYS` | roles/deployment, invariants (safe outputs on reset, no fabricated data, bounded everything, torn-safe storage), time model, determinism/at-most-once, language split, build/CI/size gates, cross-role quality model |
| 2 | Irrigation Controller (WC) | `WC` | CCU (commissioning, `DeviceSupervisor`, `WateringCoordinator`, `WateringLoop`, boot/check coordinators), PSU (rails, heartbeat, battery), durable WC state, WC HTTP API, provisioning, maintenance, update workflow, standalone-vs-WC authority |
| 3 | Pump Controller (PC) | `PC` | pump/outlet arbiter, protection lattice, dose metering, reserve pump, standalone program, identity |
| 4 | Valve Controller (VC) | `VC` | valve lease, diagnostics (SENSOR/COIL/STUCK), identity |
| 5 | WC Web UI | `UI` | product web UI (9 sections), i18n EN/RU, SSE, accessibility, no mutation-via-GET, asset/gzip serving |
| 6 | Simulation & testing | `SIM` | deterministic engine, world model (hydraulics/soil/sensors), scenario runner + YAML schema, simulator `/api/v1`, simulator web UI (`testui`), sim↔WC bridge |
| 7 | Failure simulation | `FLT` | world fault injection (electrical/hydraulic/communication/storage) + driver-level faults (overrun, DE turnaround, teardrop, ADC latency), boundary faults |
| 8 | Flash-memory simulation | `FLS` | media kinds (NOR/FRAM/SD/MCU-flash) + media fault injection; record/config_store/layout_manifest/history durability; host file-backed media substitutes |
| 9 | Communication protocol | `COM` | RS-485 physical/link/codec/message catalog, sessions/retries/dedup/leases, discovery + address assignment, bus service, node/master runtime, wire budget |

### 2.3 Category definitions (F vs T)

- **Functional (`F`)** — behavior observable by the user/operator through the
  product UI, the HTTP API, the local LED/UI, or by the irrigation outcome:
  manual start/stop, schedules, tank/water ledger display, diagnostics shown,
  history/export, maintenance, check-runs, power-off readiness.
- **Technical (`T`)** — internal correctness not directly visible: deterministic
  event ordering, CRC/codec framing, torn-safe commits, bounded buffers/queues,
  static allocation, size gates, same-origin policy, task/thread model, protocol
  framing, media erase geometry.

Each subsystem may have both files, but some are predominantly one category
(see §4). A requirement that is borderline is classified by its *primary*
audience: if an end user can see/trigger it, it is `F`; otherwise `T`.

---

## 3. Directory tree (target layout)

```
requirements/
├── README.md                     # ⭐ designated file: TOC, numbering scheme,
│                                 #   F/T definitions, change process, reference
│                                 #   conventions, old→new traceability index
├── TRACEABILITY.md               # GR/GS/D/CP/GP/S/SC/F → new-ID mapping table
├── CHANGELOG.md                  # append-only change log (date · ID · added/refined/
│                                 #   deprecated/status-flip · note) — the delta feed
├── STATUS.md                     # regenerated flat index: ID | status | changed | verify | task
│                                 #   — what an agent greps to find the live backlog
├── system/
│   ├── functional.md             # SYS-F-xxx
│   └── technical.md              # SYS-T-xxx
├── wc/
│   ├── functional.md             # WC-F-xxx
│   └── technical.md              # WC-T-xxx
├── pc/
│   ├── functional.md             # PC-F-xxx
│   └── technical.md              # PC-T-xxx
├── vc/
│   ├── functional.md             # VC-F-xxx
│   └── technical.md              # VC-T-xxx
├── webui/
│   ├── functional.md             # UI-F-xxx
│   └── technical.md              # UI-T-xxx
├── sim/
│   ├── functional.md             # SIM-F-xxx  (incl. simulator web UI)
│   └── technical.md              # SIM-T-xxx
├── fault-sim/
│   ├── functional.md             # FLT-F-xxx  (thin; mostly via SIM-T)
│   └── technical.md              # FLT-T-xxx
├── flash-sim/
│   ├── functional.md             # FLS-F-xxx  (thin)
│   └── technical.md              # FLS-T-xxx
├── comm/
│   ├── functional.md             # COM-F-xxx  (discovery inventory, address map)
│   └── technical.md              # COM-T-xxx
└── input_documents/              # unchanged original sources
```

- `functional.md` / `technical.md` are the canonical filenames; the header inside
  each file declares its prefix and category.
- A subsystem with no functional content still ships an empty `functional.md`
  with a one-line "no functional requirements — see `technical.md`" note, so the
  tree shape is uniform and tooling can iterate it.
- `requirements/README.md` is the single entry point (see §5).
- **`STATUS.md`** is the agent-facing dashboard: one row per requirement ID with
  its `status`, `changed` date, `verify` target and `task`. It is regenerated
  (a small `requirements/check` script or a documented `grep`/`awk` command) after
  every requirement edit, so an agent diffing `STATUS.md` or grepping for
  `planned`/`blocked` sees the exact work set and the exact delta since last time.
- **`CHANGELOG.md`** is the append-only delta feed: newest first, one line per
  change. Agents read only this file (plus `STATUS.md`) to learn what was added,
  refined, deprecated, or flipped in status.

---

## 4. Requirement file format (uniform, machine-greppable)

Every requirement uses the same block so an ID can be found, cited, and
**detected as changed** anywhere:

```markdown
### <ID> — <short title>  [priority: M|S|O · status: implemented|planned|blocked|deprecated] {NEW|CHANGED:YYYY-MM-DD}

<Normative "shall" sentence(s).>

- **Origin:** <GR-xx|GP-xx|Sxx|Fxx|input-doc|new>
- **Added:** <YYYY-MM-DD> · **Changed:** <YYYY-MM-DD or —>
- **Trace:** <old ID(s), e.g. GR-05 · GP-18 · S21>
- **Verify:** <SC### · test_<name> · <command> · — until implemented>
- **Task:** <plan/task ID, e.g. GP-07 / Task-12, or —>
- **Evidence:** <SC### · test_<name> · docs/<ref>>  (— when status ≠ implemented)
- **Deprecated by:** <ID or —>   (only when superseded)
```

The `{NEW}` / `{CHANGED:YYYY-MM-DD}` badge in the heading is the **delta marker**:
it is present whenever the requirement has been added or edited since it was last
acted on by an implementing agent, and is removed (or reset) when that agent
lands the change. Together with `CHANGELOG.md` and `STATUS.md` (§3, §5) this lets
an agent answer "what changed since I last looked?" by grepping for `{NEW}` /
`{CHANGED:` — no manual re-reading of the whole tree.

Rules:

- IDs are **append-only**: a new requirement gets the next `NNN` in its
  `(PREFIX, CATEGORY)` file. Deleted requirements are never removed; they are
  marked **`Deprecated by: <ID>`** so external references never dangle.
- `priority` and `origin` are inherited from `gpt_requirements.md` where a
  requirement maps to a `GR-*`; new requirements get `origin: new`.
- `status` distinguishes what is real from what is still aspirational:
  - `implemented` — present in the code, with test/scenario evidence.
  - `planned` — specified but not yet built (from GP-01…GP-40 / Task 1–27 / GS).
  - `blocked` — specified but blocked by a hardware/dependency gate
    (`docs/blocked-features.md`).
  - `deprecated` — superseded by another requirement.
  A requirement marked `implemented` must carry `Evidence:`; `planned`/`blocked`
  requirements carry `Evidence: —` and point to the open item in `Trace:`.
- `Trace` preserves the old `GR/GP/S/D/CP` lineage; `Evidence` points at the
  implementing step, test, or scenario that proves it.
- `Added:` is immutable; `Changed:` is bumped on every refinement (and the
  `{CHANGED:date}` badge is re-armed).
- `Verify:` is the **definition of done** for the requirement — the concrete
  tests, scenarios and simulation commands an implementing agent must produce or
  update. A `planned` requirement lists its *target* `Verify:` so the agent knows
  exactly what "done" means before starting; an `implemented` requirement lists
  the *existing* evidence.
- `Task:` links the requirement to the work item that implements it (a `GP-*`
  item, a `remaining-implementation-plan.md` `Task-N`, or a newly cut task), so
  assignment to an agent is explicit and traceable.

---

## 5. Designated file and change process

**`requirements/README.md` is the designated file.** It contains:

1. **Table of contents** — links to every subsystem directory and file above.
2. **Numbering scheme** — the prefix table and the `<PREFIX>-<CATEGORY>-<NNN>`
   grammar from §2.
3. **Category rules** — the F vs T definitions from §2.3.
4. **Reference conventions** — the exact tokens used to cite a requirement (see
   §7) so code, docs and tests stay consistent.
5. **Change process** (normative):

   **Adding a new requirement**
   1. Decide subsystem + category (F/T).
   2. Append the next free `NNN` in the target file (check for the highest
      existing number; never renumber or reuse).
   3. Write the `### <ID>` block with priority, `origin`, `trace`, `Added:`/
      `Changed:` dates, the `Verify:` target, and a `{NEW}` heading badge.
   4. Record the mapping in `TRACEABILITY.md` if it derives from/relates to an
      old ID.
   5. Append a line to `CHANGELOG.md` (`<date> · <ID> · added · <note>`) and
      regenerate `STATUS.md`.

   **Refining an existing requirement**
   - Edit the requirement's normative text in place; do **not** change its ID.
     Bump `Changed:`, re-arm the `{CHANGED:date}` badge, and append a
     `CHANGELOG.md` line (`refined`).
   - If the refinement changes meaning enough that old citations become wrong,
     leave the original block and add a new requirement that supersedes it,
     marking the old one `Deprecated by: <new-ID>` (and logging both in
     `CHANGELOG.md`).

   **Citing a requirement**
   - Code (Doxygen): `@req WC-F-012` (via a Doxygen `ALIAS`), or in a plain
     comment `// REQ: WC-F-012`.
   - Markdown docs: `(WC-F-012)` inline after the relevant sentence.
   - Scenario YAML: extend the existing `# Cross-reference:` header line.

6. **Delta detection** — how an agent finds "what changed or was added". The
   repository is already Git, so **Git is the primary tool**; the in-tree signals
   (`CHANGELOG.md`, `STATUS.md`, `{NEW}`/`{CHANGED}` badges) complement it with
   *semantic* deltas (which ID, what kind of change, what the `Verify:` target is)
   that a raw text diff cannot express.

   **Git-based detection (structural diff + history):**
   ```sh
   # files touched under requirements/ since a sync point (commit/tag/date)
   git diff --name-status <last-sync>..HEAD -- requirements/
   git log --oneline <last-sync>..HEAD -- requirements/
   # the exact added/removed requirement headings (structured IDs)
   git diff <last-sync>..HEAD -- requirements/ | grep -E '^[+-]### '
   # uncommitted work in progress
   git status --short requirements/ && git diff -- requirements/
   # recency window
   git log --since="1 day ago" --oneline -- requirements/
   ```
   Because each requirement is a `### <PREFIX>-<CATEGORY>-<NNN>` heading and IDs
   are append-only, `git diff … | grep '^[+-]### '` yields the precise list of
   added/removed/changed requirement IDs without reading any file body.

   **In-tree signals (semantic delta + assignment/verify context):**
   1. Read `requirements/CHANGELOG.md` (newest first) for the changes since the
      last sync point, with the change *kind* (`added`/`refined`/`deprecated`/
      `status-flip`).
   2. Diff or grep `requirements/STATUS.md` for `status: planned` / `blocked` /
      `deprecated`, or for rows whose `changed` date is newer than the agent's
      last sync. (`STATUS.md` is itself git-tracked, so `git diff … STATUS.md`
      is a one-line-per-requirement semantic diff.)
   3. Grep the tree for the heading badges `{NEW}` / `{CHANGED:` to jump straight
      to the affected blocks.
   4. Read only the changed blocks (each carries its own `Verify:` target and
      `Task:` link), not the whole tree.

   **Recommendation for an implementing agent:** use Git for *which* requirements
   moved (`git diff … | grep '^[+-]### '`), then read the changed block for *what*
   to do (`Verify:` + `Task:`). Keep a per-agent "last sync" commit/tag; the next
   run diffs from there. Git is available with no extra tooling, works across
   branches/worktrees, and is already how the project tracks everything else.

7. **Implementation loop** — the agent-facing definition of done. When a
   requirement is `planned`/`blocked` (or newly `{CHANGED}`) and assigned to an
   agent via its `Task:` link, the agent must, to mark it `implemented`:

   1. Implement the code change cited by `@req <ID>` / `// REQ: <ID>`.
   2. Add or update the tests and/or scenarios named in `Verify:` (unit /
      integration / RTOS / scenario YAML / simulator fault setup).
   3. Add a `docs/implementing.md` step entry listing the requirement ID(s).
   4. Flip `status:` → `implemented`, fill `Evidence:` with the actual test/
      scenario names, bump `Changed:`, and remove the `{NEW}`/`{CHANGED}` badge.
   5. Append the `CHANGELOG.md` line (`status-flip`), regenerate `STATUS.md`, and
      run the project gates (`ctest`, scenario run, firmware size gate).

   A requirement must **not** be marked `implemented` on intent alone; `Verify:`
   plus `Evidence:` is the gate. `blocked` requirements stay `blocked` (with the
   `docs/blocked-features.md` entry) until the dependency is cleared.

8. **Traceability pointer** — a link to `TRACEABILITY.md`.

The process is deliberately append-only and ID-stable: any edit elsewhere in the
tree leaves every existing citation valid, and the CHANGELOG/STATUS/badge
mechanism makes the delta observable to the next agent without re-reading
history.

---

## 6. Extraction method (implemented features → requirements)

Per subsystem, derive each requirement from three sources and reconcile them:

1. **As-built docs** — `docs/ARCHITECTURE.md`, `SYSTEM-DESIGN.md`, `MODULES.md`,
   `STORAGE.md`, `API.md`, `TESTING.md`, `capability-matrix.md`,
   `resource-budgets.md`, `blocked-features.md` (authoritative for behavior).
2. **Implementation history** — `docs/implementing.md` steps S01–S39 and GP-05…
   GP-18 (authoritative for *when/why* a behavior landed).
3. **Code** — `shared/`, `controllers/`, `sim/`, `hal/`, `apps/`, `tests/`
   (authoritative for the exact contract; used to verify the docs, not to invent
   unimplemented features).

Then attach the matching `GR-*` text (from `gpt_requirements.md`) as the
normative wording, and the matching `GS-*`/`SC###`/test as evidence.

### 6.1 Mapping the old `gpt_requirements.md` content

| Old element | Destination in the new tree |
| --- | --- |
| GR-01…GR-48 (requirements) | Redistributed into the per-subsystem files by topic (authority/commands → WC/PC/COM; irrigation policies/time → WC; hydraulic/power/fault → PC/VC/PSU/WC; data/update/UI → WC/UI/FLS; architecture/sim/verification → SYS/SIM/FLT). Each keeps priority + origin + trace. |
| GS-01…GS-46 (acceptance scenarios) | Preserved as **evidence** on the requirements they exercise, and recorded in `TRACEABILITY.md` (GS → SC###/test name). Not re-authored as separate requirement docs. |
| D01…D15 (decisions) | Already frozen in `docs/capability-matrix.md` §"Frozen decisions"; each is expressed as a `T` requirement (or embedded in a `F` requirement) with origin `R`. |
| CP-01…CP-20 (commissioning params) | Remains the commissioning register (`docs/capability-matrix.md`); referenced by the relevant `T` requirements as verification gates, not duplicated as requirements. |
| §1 Purpose/Status, §2 baseline, §3 online examples, §4 feasibility/safety boundary | The safety/quality boundary becomes `SYS` requirements (quality model, no fabricated data, commissioning gates). The online-example prose is *not* carried over (it was evidence, not a requirement). |

**Deletion gate:** `requirements/gpt_requirements.md` is removed only after the
new tree exists and `TRACEABILITY.md` shows every `GR-*`/`GS-*`/`D-*`/`CP-*` is
either redistributed or explicitly retired.

### 6.2 Per-subsystem implemented-feature inventory (summary)

- **SYS** — four roles + deployment (§ARCH 4), layering/dependency (§2), language
  split (§3), time model (§5), determinism/at-most-once (§6), invariants (§7),
  size gates + static allocation (R1, blocked-features), quality model
  (`quality.h`), build/CI (§14, resource-budgets).
- **WC** — `CommissioningCoordinator`/`DeviceSupervisor`/`WateringCoordinator`/
  `WateringLoop`/`BootIntegrityCoordinator`/`CheckRunCoordinator` (§ARCH 8.4),
  PSU rails/heartbeat/battery (§8.3), WC API routes (`wc_api`), provisioning,
  maintenance, update, standalone handover, durable WC regions (R2).
- **PC** — `irr_pc_t` arbiter, protection lattice, dose meters, reserve pump,
  terminal STOP fencing, standalone authority (`standalone.h`), `pc_node`
  binding.
- **VC** — `irr_vc_t` lease, stale-renewal rejection, SENSOR/COIL/STUCK,
  per-boot counters, two-slot identity, `vc_node` binding.
- **UI** — nine sections, hash router, i18n EN/RU, SSE live view, `POST`-only
  mutations, static/gzip serving, boundary tests.
- **SIM** — `irr_engine_t`, `HydraulicSystem` + sub-models, `SimTopology`,
  `Rs485Network`, `ScenarioRuntime`, YAML schema, simulator `/api/v1`,
  `testui/` two-panel UI, sim↔WC bridge, `WateringLoop` runtime.
- **FLT** — `FaultInjector` (scoped world faults), driver-level faults
  (`DriverFaults`), boundary fault injection in `media`.
- **FLS** — `media` (NOR/FRAM/SD/MCU-flash) + `irr_fault_injector_t`,
  `record`/`config_store`/`layout_manifest`/`media_region`/`history`, host
  file-backed media (`file_media`, `paged_file_media`, `sd_file_media`).
- **COM** — link frame + CRC-24, codec v2, message catalog, sessions/retries/
  dedup, `stream_parser`, `node_runtime`/`master_runtime`, `discovery`,
  `bus_service`, `pc_status_poll`, `node_identity`, `wire_budget`, `cli.h`.

### 6.3 Planned/open requirements from the modernization and remaining plans

The three "not-yet-done" plan documents define requirements that must live in
the tree too, with `status: planned` or `status: blocked` (never `implemented`):

- **`plans/gpt_plan.md` (GP-01…GP-40)** — the authoritative modernization work
  breakdown. Each GP item is a requirement *cluster*: the parts already landed
  (recorded as GP-05…GP-18 in `docs/implementing.md`) become `implemented`
  requirements; the parts still open become `planned`/`blocked` requirements.
- **`plans/gpt_remaining.md`** — the open-items register for GP-01…GP-40
  (grouped Safety/Control+Storage/Nodes+Bus/Runtime+Simulation/Product Services/
  Qualification/Optional). This is the primary source for which GP items are
  still open; every open bullet there becomes one or more `planned` requirements
  with `Trace: GP-xx` and the open sub-item noted in the normative text.
- **`plans/remaining-implementation-plan.md` (Task 1,2,3,6,7,8,9,10,11,12,22,23,
  25,27)** — concrete executable tasks. Each task maps to the GP item it closes
  and contributes `planned`/`blocked` requirements (e.g. Task 2 → static
  allocation; Task 23 → SD-backed long-term history; Task 7 → four-task CCU set).
  Its "Verified current state" notes mark what is already `implemented`.

Mapping rules for these three documents:

1. A GP/Task item whose behavior is **already in the code** → an `implemented`
   requirement (evidence = the `Snn`/`GP-xx` step + test). Its `Trace:` cites
   the GP number so the lineage is kept.
2. A GP/Task item that is **still open** → a `planned` requirement; if it is
   gated on hardware/dependency (`docs/blocked-features.md`), mark it `blocked`.
3. Optional/downstream items (GP-39, GP-40) → `planned` with `priority: O`.
4. `gpt_remaining.md` bullets are grouped by subsystem prefix (§2.2) so, e.g.,
   GP-13/14/15/16/17 → `COM-*`, GP-20/21/31/33 → `PC-*`/`VC-*`/`PSU`(`WC-*`),
   GP-18/19/25/29 → `WC-*`, GP-22/23/24/36 → `SIM-*`/`FLT-*`, GP-26/27/28 →
   `COM-*`/`FLS-*`/`WC-*`, GP-34/35/37/38 → `SYS-*`, GP-39/40 → `WC-*`/`UI-*`.

This is what makes the tree a **complete** requirements baseline (implemented +
remaining), not just an as-built retrospective, and it gives the "add new/refine"
process (§5) its starting backlog: as each GP/Task item lands, its requirement
flips from `planned`/`blocked` to `implemented` (same ID, only the status and
`Evidence:` change) and the step is recorded in `docs/implementing.md`.

### 6.4 Audit findings (`audit.md` F01…F45) → technical requirements

The root `audit.md` is the project's own defect inventory: 45 findings (F01…F45)
with P1/P2/P3 priorities, grouped under architecture/control, implementation/UI,
simulation/testing, and a second-review appendix (F28…F45). These are **not**
separate requirements documents; they are the observed gaps that the tree must
express as `planned`/`blocked` technical requirements:

- Every finding maps to a `T` requirement (and, where user-visible, a `F`
  requirement) with `status: blocked` (if it still reproduces) or `planned`
  (if scheduled), `origin: new`, and `Trace: Fxx`.
- The mapping is driven by `gpt_plan.md` §7.2 ("Audit Closure Owners"), which
  already assigns audit findings to GP work items; GP-02 explicitly converts
  audit probes into permanent regression tests. So the chain is
  **Fxx → GP-xx → requirement ID**, recorded in `TRACEABILITY.md`.
- Example groupings: F01/F02/F03/F05/F34 → `COM`/`WC` (command/feedback,
  fencing, capacity); F07/F31/F37/F41 → `WC`/`SIM` (moisture, budgets, world);
  F13/F44/F19/F32 → `SYS`/`FLS` (determinism, persistence); F16/F18/F38/F40 →
  `COM`/`UI`/`WC` (HTTP origin, query/export, freshness); F23/F24/F25/F42 →
  `SIM`/`FLT` (simulator truth, scenario fidelity, fault injection).
- Findings already resolved by S31–S39 / GP-05…GP-18 become `implemented`
  requirements with the fixing step as evidence; the audit's "second review"
  (§11–15) and `docs/blocked-features.md` state which remain open.
- `audit.md` itself is **kept and not rewritten** (it is dated review evidence);
  only its links into the new requirement IDs are added during Phase 3.

---

## 7. Reference conventions (used across code, docs, tests, history)

| Surface | Token / form |
| --- | --- |
| Doxygen (`/** … */`) | `@req WC-F-012` (add `ALIASES += req=\xrefitem req "Requirement" "Requirements"` to `docs/doxygen/Doxyfile`) |
| Plain C/C++ comment | `// REQ: WC-F-012 — <short>` (also `/* REQ: … */`) |
| Markdown docs | `(WC-F-012)` inline, plus a "Requirements: …" line in section footers |
| Scenario `# Cross-reference:` | append the IDs, e.g. `# Cross-reference: SC005; WC-F-004, VC-T-002, COM-T-010` |
| Test file header | a `Requirements:` comment line listing the covered IDs |
| `docs/implementing.md` step | a `### Requirements:` line under each `## Sxx`/`## GP-xx` block listing implemented IDs |

One grep-able token (`REQ:` / `@req`) is the contract; both spellings are
accepted but each file uses one consistently.

---

## 8. Execution phases (ordered, gated)

Each phase ends in a **verification gate** before the next begins.

### Phase 0 — Foundation (this plan + approvals)
- Confirm the numbering scheme (§2), tree (§3), format (§4) and process (§5).
- Confirm the `gpt_requirements.md` deletion gate (§6.1).

### Phase 1 — Author the requirement tree
1. Write `requirements/README.md` (TOC + scheme + category + process),
   `requirements/TRACEABILITY.md` (empty table), `requirements/CHANGELOG.md`
   (initial "tree created" entry) and `requirements/STATUS.md` (regenerated index).
2. Author the 9 subsystem files (18 files) in dependency order:
   `system → comm → pc → vc → wc → sim → fault-sim → flash-sim → webui`.
   (COM first because WC/PC/VC requirements cite the protocol; SIM/FLT/FLS after
   because they cite PC/VC/WC behavior.) Populate **both** the implemented
   requirements (§6.2) and the planned/blocked backlog (§6.3), each carrying the
   §4 metadata (`status`, `Added:`/`Changed:`, `Verify:`, `Task:`).
3. Populate `TRACEABILITY.md` mapping every `GR-*`/`GS-*`/`D-*`/`CP-*` and every
   `GP-01…GP-40`/`Task 1–27` item to its new ID (or "retired"), so the three
   remaining-work plans are fully accounted for. Regenerate `STATUS.md`.
4. **Gate:** delete `requirements/gpt_requirements.md`; update every reference to
   it (`docs/GUIDE.md`, `docs/FILE-INDEX.md`, `README.md`, `docs/implementing.md`
   header, `plans/documentation-plan.md`, `docs/ARCHITECTURE.md` §1) to point at
   the new tree. `gpt_plan.md` / `gpt_remaining.md` /
   `remaining-implementation-plan.md` are **kept** (they are execution/planning
   documents, not requirement documents) but gain a one-line pointer to the
   requirement IDs they now produce.

### Phase 2 — Annotate code with requirement IDs
- Add `@req`/`REQ:` citations to **public headers and classes first**, then key
  implementation functions, in subsystem order (shared → controllers → sim → hal
  → apps). Use the `documentation-plan.md` B1 style (one sample module first for
  review: `shared/control/time`).
- Add the Doxygen `ALIASES` entry for `req`.
- **Gate:** `./rebuild.doc.sh` succeeds; a `grep -rn "REQ:"`/`@req` sweep shows
  coverage; no dangling IDs (each ID resolves to a block in the tree).

### Phase 3 — Revise the documentation
- Thread requirement IDs through `docs/ARCHITECTURE.md` (§7 invariants, §8
  controllers, §10 protocol, §12 storage, §13 simulation), `SYSTEM-DESIGN.md`,
  `MODULES.md`, `STORAGE.md`, `API.md` (per route), `TESTING.md` (per scenario
  group), `capability-matrix.md` (D/CP gates), `blocked-features.md` and
  `standalone-diagnostic-cli.md`.
- Update `README.md` doc index and `docs/GUIDE.md` TOC to the new tree.
- **Gate:** link sweep (no stale `gpt_requirements.md` links); `docs/FILE-INDEX.md`
  updated with the `requirements/` subdirectories.

### Phase 4 — Update test scenarios and tests
- Extend every `scenarios/sc*.yaml` `# Cross-reference:` block with the
  requirement IDs it verifies (via the SC → ID map).
- Add `Requirements:` headers to `tests/unit`/`tests/integration`/`tests/rtos`
  files.
- Regenerate/refresh `build/reports/s20-traceability.md` (or its successor) to
  include requirement IDs.
- **Gate:** full `ctest` green; scenario YAML still parses (schema unchanged).

### Phase 5 — Update the implementation history
- Add a `### Requirements:` line to every `## S01…S39` and `## GP-*` block in
  `docs/implementing.md`, listing the IDs implemented by that step.
- Update `docs/implementing.md`'s intro to reference the new tree.
- **Gate:** each step's IDs resolve; history still reads top-down.

### Phase 6 — Final verification
- Uniqueness/lint pass over the tree (no duplicate IDs, no gaps claimed as free
  incorrectly, all `Deprecated by` pointers valid).
- Regenerate `STATUS.md` and verify it is consistent with the files (a small
  `requirements/check` helper, or documented `grep`/`awk`, flags: an
  `implemented` requirement without `Evidence:`, a `{NEW}`/`{CHANGED}` badge with
  no `CHANGELOG.md` line, an ID cited in code/tests/scenarios that does not
  resolve to a block).
- Full link + reference sweep; `git status`/`git diff` review.
- `cmake --preset sim && cmake --build --preset sim && ctest` green; firmware
  size gate green (comments must not change binaries — verify with a build diff).
- **No commit unless requested.**

---

## 9. Verification and acceptance checklist

- [ ] `requirements/README.md` exists and is the single TOC + process file.
- [ ] 9 subsystems × functional/technical files present; every requirement has a
      unique `PREFIX-CATEGORY-NNN` ID.
- [ ] Prefix independence demonstrated: adding one requirement to `pc/` changes
      no ID outside `PC-*`.
- [ ] `TRACEABILITY.md` maps every old `GR/GS/D/CP` ID **and** every `GP-01…GP-40`,
      `Task 1–27`, and `F01…F45` item to a new ID or "retired".
- [ ] `gpt_requirements.md` deleted; no references remain anywhere.
- [ ] `CHANGELOG.md` and `STATUS.md` exist; `STATUS.md` is regenerable and agrees
      with the requirement files.
- [ ] Delta detection works: an agent can find every added/refined requirement
      via `CHANGELOG.md` + `STATUS.md` + the `{NEW}`/`{CHANGED}` badges without
      re-reading the whole tree.
- [ ] Every `planned`/`blocked` requirement carries a `Verify:` target and a
      `Task:` link, so it is directly actionable by an implementing agent.
- [ ] Every `implemented` requirement carries `Evidence:` (test/scenario/step).
- [ ] Code comments, docs, scenarios and tests cite requirement IDs using the §7
      conventions.
- [ ] `docs/implementing.md` steps carry their requirement IDs.
- [ ] `./rebuild.doc.sh`, `ctest`, and the firmware size gate pass after the
      annotation pass (comments introduce no behavioral change).

---

## 10. Risks and decisions to confirm

1. **Scale of the annotation pass.** ~103 headers / 73 `.c` / 29 `.cpp` / ~925
   symbols. Mitigation: public contracts first, one sample module for review,
   subsystem-by-subsystem; internal one-liners are lower priority.
2. **Old-ID retention.** `GR/GS/D/CP` numbers are widely cited in docs and
   `audit.md`. The tree keeps them as `Trace:`/origin metadata so nothing is
   lost; `TRACEABILITY.md` is the single lookup.
3. **F vs T boundary.** Some items (e.g. fault matrix shown to the user vs the
   detection logic) straddle the line. Decision rule in §2.3 resolves this;
   confirm it before Phase 1.
4. **`gpt_requirements.md` replacement timing.** It is deleted only at the
   Phase 1 gate, after the tree and traceability are complete.
5. **`audit.md` is an input, not a rewrite target.** Its F01…F45 findings become
   `planned`/`blocked` technical requirements (§6.4), and its `GP-26`-style
   references stay valid via `TRACEABILITY.md`. Only the links pointing at
   `gpt_requirements.md` are updated in Phase 3; the findings themselves are not
   reworded.
6. **Dual truth risk.** `docs/` documents "as-built" state, `plans/` documents
   intent, and the audit documents defects; they can disagree. The tree resolves
   this with the `status` field and by treating `docs/` + code as the
   implemented truth, `plans/` + `audit.md` as the planned/blocked backlog.
7. **Iterative/parallel-agent discipline.** Multiple agents editing the tree
   concurrently could race on `CHANGELOG.md`/`STATUS.md`. Mitigation: append-only
   IDs and per-subsystem files keep requirement blocks conflict-free; the
   `CHANGELOG.md` and `STATUS.md` updates are the only shared writes and are done
   last (and `STATUS.md` is regenerated, so a lost write is corrected by re-running
   the check). Recommend one agent per subsystem per iteration, or git-merge the
   append-only lines.
8. **Badge/CHANGELOG drift.** The `{NEW}`/`{CHANGED}` badge must be removed when a
   change is acted on, otherwise agents will re-process stale deltas. The Phase 6
   consistency check treats "badge present but no unclaimed CHANGELOG line" as a
   warning; the `STATUS.md` `changed` date is the source of truth for recency.
