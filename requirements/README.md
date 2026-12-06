# Requirements — Designated Index

This directory is the single source of truth for the irrigation-controller
requirements, replacing the former consolidated `gpt_requirements.md`. Every
requirement has a stable, grep-able ID and a uniform block; the process below is
append-only and ID-stable.

## Table of contents

| Subsystem | Functional (`F`) | Technical (`T`) |
| --- | --- | --- |
| System (whole) `SYS` | [system/functional.md](system/functional.md) | [system/technical.md](system/technical.md) |
| Irrigation Controller `WC` | [wc/functional.md](wc/functional.md) | [wc/technical.md](wc/technical.md) |
| Pump Controller `PC` | [pc/functional.md](pc/functional.md) | [pc/technical.md](pc/technical.md) |
| Valve Controller `VC` | [vc/functional.md](vc/functional.md) | [vc/technical.md](vc/technical.md) |
| Web UI `UI` | [webui/functional.md](webui/functional.md) | [webui/technical.md](webui/technical.md) |
| Simulation & testing `SIM` | [sim/functional.md](sim/functional.md) | [sim/technical.md](sim/technical.md) |
| Failure simulation `FLT` | [fault-sim/functional.md](fault-sim/functional.md) | [fault-sim/technical.md](fault-sim/technical.md) |
| Flash-memory simulation `FLS` | [flash-sim/functional.md](flash-sim/functional.md) | [flash-sim/technical.md](flash-sim/technical.md) |
| Communication protocol `COM` | [comm/functional.md](comm/functional.md) | [comm/technical.md](comm/technical.md) |

Supporting indexes:

- [TRACEABILITY.md](TRACEABILITY.md) — old `GR/GS/D/CP` / `GP` / `Task` / `F`
  IDs mapped to the new requirement IDs (or "retired").
- [CHANGELOG.md](CHANGELOG.md) — append-only delta feed (date · ID · kind · note).
- [STATUS.md](STATUS.md) — regenerated flat index (`ID | status | changed |
  verify | task`); the agent-facing backlog dashboard.
- [LEGACY-REFERENCES.md](LEGACY-REFERENCES.md) — `GS-*` acceptance-scenario text
  and `GP-*` task headings for the legacy IDs still cited by `STATUS.md` and
  requirement blocks.
- `input_documents/` — the original specification sources, unchanged.

Regenerate the dashboard with `python3 tools/requirements_status.py` from the
workspace root; use `--check` to detect stale metadata or source-line links. The
generator preserves clickable requirement, GS scenario and GP task references.

## Architecture Handoff (2026-11-14)

Start with [system/architecture-handoff.md](system/architecture-handoff.md) for
scope, user goals, immutable hardware, decomposition, ownership/interface
contracts, state transitions and engineering qualification gates.

- [SOURCE-COVERAGE.md](SOURCE-COVERAGE.md): source intent to requirement families, with documentation/plan inventory and evidence labels.
- [DECISIONS.md](DECISIONS.md): contradictions, proposed resolutions, unresolved preferences and analogue rationale. Unselected options are not approved policy.
- [system/acceptance.md](system/acceptance.md): specified end-to-end acceptance cases SA-01..SA-14, not executed tests.
- [system/fault-matrix.md](system/fault-matrix.md): fault scope, required response, recovery and operator evidence.
- [analogues/research-brief.md](analogues/research-brief.md): delegated research objectives and evidence method.
- [analogues/verified-analogues.md](analogues/verified-analogues.md): OpenSprinkler, ESPHome sprinkler and SIP operating principles.
- [analogues/comparison-and-applicability.md](analogues/comparison-and-applicability.md): comparisons, project-gap answers and candidate tests; exact URLs in [sources.md](analogues/sources.md).
- Subsystem `design-context.md` documents: further decomposition, source conflicts, interfaces and acceptance detail alongside stable-ID requirements.
- [webui/screen-specification.md](webui/screen-specification.md): product windows W00-W23, local display views L00-L08, element contracts, interaction scenarios and planned browser/local-UI acceptance.
- [webui/ui_drafts.md](webui/ui_drafts.md): main-dashboard draft-screenshot analysis, callout mapping, gauge/log/action requirements and open decisions; document-local `D0-*` labels only.
- [sim/test-ui.md](sim/test-ui.md): separate simulator workbench sketches, element behavior and interaction scenarios.

The 2026-11-14 expansion is requirements/design work only. `planned` means
specified, not built; existing component evidence does not establish complete
product qualification. Hardware uncertainty must be resolved by confirming the
existing installation, never by adding or replacing hardware. Normative blocks
state required outcomes; explicitly labelled proposals and engineering parameters
remain unresolved until their decision/measurement gates are closed.

## Numbering scheme

Each requirement ID is:

```
<PREFIX>-<CATEGORY>-<NNN>
```

- **`PREFIX`** — 2–4 uppercase letters, one unique prefix per subsystem (see
  table above).
- **`CATEGORY`** — `F` (functional) or `T` (technical).
- **`NNN`** — 3-digit zero-padded integer, unique within the `(PREFIX,
  CATEGORY)` pair, assigned **append-only** (never renumbered, never reused).

Examples: `SYS-F-001`, `WC-T-012`, `PC-F-003`, `COM-T-021`. Because `NNN` is
scoped per `(PREFIX, CATEGORY)`, adding a requirement to the PC file never
shifts a WC/VC/UI/COM number.

## Category rules (`F` vs `T`)

- **Functional (`F`)** — behavior observable by the user/operator through the
  product UI, the HTTP API, the local LED/UI, or by the irrigation outcome:
  manual start/stop, schedules, tank/water ledger display, diagnostics shown,
  history/export, maintenance, check-runs, power-off readiness.
- **Technical (`T`)** — internal correctness not directly visible: deterministic
  event ordering, CRC/codec framing, torn-safe commits, bounded buffers/queues,
  static allocation, size gates, same-origin policy, task/thread model, protocol
  framing, media erase geometry.

A borderline requirement is classified by its *primary* audience: if an end user
can see/trigger it, it is `F`; otherwise `T`.

## Requirement block

```markdown
### <ID> — <short title>  [priority: M|S|O · status: implemented|planned|blocked|deprecated] {NEW|CHANGED:YYYY-MM-DD}

<Normative "shall" sentence(s).>

- **Origin:** <GR-xx|GP-xx|Sxx|Fxx|new>
- **Added:** <YYYY-MM-DD> · **Changed:** <YYYY-MM-DD or —>
- **Trace:** <old ID(s)>
- **Verify:** <SC### · test_<name> · command · — until implemented>
- **Task:** <GP-xx / Task-N / —>
- **Evidence:** <SC### · test_<name> · docs/ref>  (— when status ≠ implemented)
- **Deprecated by:** <ID or —>
```

Status values:

- `implemented` — present in code, with test/scenario evidence (`Evidence:`
  required).
- `planned` — specified but not yet built (from GP-01…GP-40 / Task items).
- `blocked` — specified but blocked by a hardware/dependency gate
  (`docs/blocked-features.md`).
- `deprecated` — superseded by another requirement (never removed).

## Reference conventions

| Surface | Token |
| --- | --- |
| Doxygen (`/** … */`) | `@req WC-F-012` (with `ALIASES += req=…` in `docs/doxygen/Doxyfile`) |
| Plain C/C++ comment | `// REQ: WC-F-012 — <short>` (or `/* REQ: … */`) |
| Markdown docs | `(WC-F-012)` inline |
| Scenario `# Cross-reference:` | append IDs, e.g. `# Cross-reference: SC005; WC-F-004, COM-T-010` |
| Test file header | `Requirements:` comment line |
| `docs/implementing.md` step | `### Requirements:` line under each step |

## Change process

**Adding a requirement**

1. Decide subsystem + category (F/T).
2. Append the next free `NNN` in the target file (never renumber or reuse).
3. Write the `### <ID>` block with priority, origin, trace, `Added:`/`Changed:`
   dates, the `Verify:` target, and a `{NEW}` heading badge.
4. Record the mapping in `TRACEABILITY.md` if it derives from an old ID.
5. Append a line to `CHANGELOG.md` and regenerate `STATUS.md`.

**Refining a requirement**

- Edit the normative text in place; **do not** change its ID. Bump `Changed:`,
  re-arm the `{CHANGED:date}` badge, and log it in `CHANGELOG.md`.
- If the meaning changes enough that old citations become wrong, add a new
  requirement that supersedes it and mark the old one `Deprecated by: <new-ID>`.

## Finding what changed (delta detection)

Git is the primary tool; the in-tree signals below add semantic detail.

```sh
git diff --name-status <last-sync>..HEAD -- requirements/
git diff <last-sync>..HEAD -- requirements/ | grep -E '^[+-]### '
git status --short requirements/
```

In-tree signals: read `CHANGELOG.md` (newest first), diff/grep `STATUS.md` for
`planned`/`blocked`, and grep the heading badges `{NEW}` / `{CHANGED:`.

## Implementation loop (definition of done)

To mark a `planned`/`blocked` requirement `implemented`, the implementing agent
must: (1) implement the code cited by `@req`/`REQ:`, (2) add the tests/scenarios
named in `Verify:`, (3) add a `docs/implementing.md` step entry, (4) flip
`status:` → `implemented` and fill `Evidence:`, (5) log it in `CHANGELOG.md`,
regenerate `STATUS.md`, and run the project gates. A requirement is never marked
`implemented` on intent alone.

## Traceability

See [TRACEABILITY.md](TRACEABILITY.md) for the old→new ID mapping.
