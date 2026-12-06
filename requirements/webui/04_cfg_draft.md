# 04. Configuration Screen — Control Panel And Configuration Tree (Draft)

Status: **draft design, not implementation evidence**. This document is a
per-screen UI draft that elaborates the product web UI at the control level. It
inherits the interaction contract, ID rules and state/evidence model from
`requirements/webui/screen-specification.md`. All sketches are ASCII/Unicode
schematics, not pixel-perfect artwork. Unicode icons are illustrative glyphs
that production may render with an icon font or SVG; some glyphs render
double-width, so frame alignment in the sketches is approximate. State names,
values and readings are illustrative, never fabricated live data.

Screen 04 is the **configuration screen** (`cfg`), opened from the main screen's
`cfg` button (`S01.NAV.CFG`). It reuses the same top status bar (`S01.HDR`) and
bottom navigation (`S01.NAV`) as screen 01; those shared shell regions are
defined in `01_main_draft.md` and are not redefined here.

The configuration content has three panels:

1. a **configuration control panel** (`S04.CFG.CTL`) with `Scan`, `Import` and
   `Export`, fixed above the tree;
2. a **configuration tree panel** (`S04.CFG.TREE`) showing the PC and its four
   hydraulic lines, the VCs attached to each line, the irrigation mode and its
   options, and the flower count; it fills the middle and **scrolls
   independently**;
3. a **common configuration panel** (`S04.CFG.COMMON`) below the tree with the
   **First-time setup**, system-wide settings and the **Flushing / Blow-out**
   hydraulic-maintenance button.

Traceability: the control panel maps to `W03.scan` (discovery), `W19` (scoped
hydraulic check with explicit consent) and `W22` (configuration export/import);
the tree maps to `W03.tree`/`W04` (inventory, topology and mapping); the
flushing/blow-out entry maps to `W14`/`W15` maintenance operations with explicit
consent; the **By time** mode maps to `W07` (schedule/recurrence); the **By
humidity** mode maps to `W08` (soil calibration and moisture campaign:
low-trigger, target, hysteresis).

## 1. Common Description

### 1.1 Shared top bar

Screen 04 uses the **same top status bar** (`S01.HDR`) as screen 01, showing
exactly four facts and nothing else:

1. **System identity** (`S01.HDR.BRAND`) — the brand icon and the `TIS` name.
2. **Web UI connection** (`S01.HDR.CONN`) — `Connected`, `Disconnected`, or
   `Warning`, with an icon.
3. **Controlled-system status** (`S01.HDR.SYS`) — `OK`, `WARN`, `ERR`, `IRR`, or
   `UNK`, with an icon.
4. **System date/time** (`S01.HDR.DATETIME`) — the controller clock, ticking
   every second.

The bar carries no additional facts on this screen. Colors and icons reinforce
the words; the words are authoritative. See `01_main_draft.md` §3.3 for the
per-field definition and state rules.

### 1.2 Shared bottom navigation

Screen 04 uses the **same bottom navigation** (`S01.NAV`) as screen 01, in the
same order:

`control | status | cfg | logs | history | debug | STOP`

- The `cfg` button (`S01.NAV.CFG`) carries the active indicator
  (`S01.NAV.ACTIVE`) on this screen; exactly one section button is active.
- The emergency stop (`S01.NAV.STOP`) keeps its safety behavior from screen 01:
  it is not a navigation button, is never shown active, and dispatches
   `ABORT_ALL` immediately without a confirmation dialog. It is the only web
   stop control; no active-operation stop/cancel buttons are offered. Guarded
   queued-only cancellation remains a distinct non-stop queue action. STOP remains
   keyboard/assistive-technology accessible through modal focus containment,
   dirty-edit guards and offline states. Offline safety dispatch is attempted
   with pending/unknown delivery until reconciled, never a false stopped claim;
   ordinary offline writes remain disabled.
- Offline and error behavior of the navigation is unchanged; this screen adds no
  shell behavior.

### 1.3 Configuration control panel

The control panel (`S04.CFG.CTL`) is a fixed row above the tree with three
buttons:

1. **Scan** (`S04.CFG.CTL.SCAN`, `🔍`) — discovers connected PCs and VCs
   without hydraulic actuation or automatic binding. Discovery results offer a
   separate, explicit **Review hydraulic check** entry. Its warning dialog
   (`S04.CFG.CTL.SCAN.WARN`) reviews selected paths, water use, volume/runtime
   bounds and capability/readiness gates. Fresh preparation consent
   (`S04.CFG.CTL.SCAN.CONSENT`) is required before **Start check**
   (`S04.CFG.CTL.SCAN.START`). No check is implicitly appended to discovery;
   detailed check execution/results are owned by Status 03 (`03_status_draft.md`).
2. **Import** (`S04.CFG.CTL.IMPORT`, `📥`) — lets the user upload a
   configuration JSON file (`S04.CFG.CTL.IMPORT.FILE`). The file is validated and
   previewed before it can affect live configuration.
3. **Export** (`S04.CFG.CTL.EXPORT`, `📤`) — lets the user download the current
   configuration as a JSON file (`S04.CFG.CTL.EXPORT.FILE`).

The buttons are disabled when the Web UI is disconnected or the inventory/config
revision is stale, and each action shows its own progress/failure state. None of
the three claims success optimistically.

### 1.4 Configuration tree panel

The tree panel (`S04.CFG.TREE`) occupies the space between the control panel and
the common configuration panel and **scrolls independently**; scrolling the tree
does not move the fixed panels around it. Its structure is:

- **PC** (`S04.CFG.TREE.PC`) — the root, identified by address/identity; it has
  exactly **four hydraulic lines**, `Line 1` … `Line 4`
  (`S04.CFG.TREE.LINE`). Repeat the group for every actual commissioned PC;
  multi-PC execution is gated by reported controller capability, not inferred
  from visible inventory. Never invent PCs or extra lines.
- **Hydraulic line** (`S04.CFG.TREE.LINE`) — a line is used in exactly one of
  two ways: **irrigating flowers directly** (flower-fed) or **feeding connected
  VCs** (VC-fed); it cannot be both, and a line with neither is empty.
  - A **flower-fed** line has a `Flowers (N)` child, its own `Valve` child and
    its own `Settings` child (`By time` only), like a VC.
  - A **VC-fed** line has **no child `Valve` item and no `Settings` item**; it
    shows only its VC children, and the connected VCs define the irrigation
    options.
  - Every line has an **ON/OFF** button (`S04.CFG.TREE.LINE.ONOFF`).
- **VC** (`S04.CFG.TREE.LINE.VC`) — each connected VC shows its **irrigation
  mode**, the mode's options, and its flower count (**1..N**; a VC always has at
  least one flower). A VC has its own three child nodes (`Flowers`,
  `Valve`, `Settings`), its own **ON/OFF** button
  (`S04.CFG.TREE.LINE.VC.ONOFF`), and add/delete-flower commands.
- **Flowers** — flowers on a line and on a VC are shown **only as a number**
  (`S04.CFG.TREE.LINE.FLOWERS.COUNT` /
  `S04.CFG.TREE.LINE.VC.FLOWERS.COUNT`). A line with direct flowers has no VCs
  and 1..N flowers; a line with VCs has no direct flowers, and each VC has 1..N
  flowers. Individual flowers have no separate tree nodes and no per-flower
  settings; the user can only add or delete them.
- **ON/OFF** — every line and every VC has configured enablement separately
  from effective eligibility. Line OFF makes all connected VCs effectively OFF
  without overwriting their configured enablement. OFF stops active and cancels
  queued affected work; report acknowledgement/outcome, not assumed physical
  closure. ON never clears abort/fault, rearms, or directly dispatches a run.
  OFF is not the global emergency stop (`S01.NAV.STOP`).

There are two irrigation modes (`S04.CFG.TREE.MODE`):

1. **By time** (`by-time`) — available on a **flower-fed** hydraulic line and on
   a VC, and the user can view and change it. Time options are:
   - **Daily** (`daily`) — every day at the configured start times;
   - **Days of week** (`days-of-week`) — on selected weekdays at those times;
   - **Every N days** (`every-n-days`) — anchored to an explicit local date;
   - **Monthly** (`monthly`) — selected day of month, clamped to month end.
   Each recurrence accepts multiple distinct start times and previews upcoming
   occurrences in the configured time zone; see §3.8 for timing rules.
2. **By humidity** (`by-humidity`) — **available only on a VC, never on a PC
   hydraulic line**. Irrigation starts when the measured humidity falls below
   the **humidity irrigation tolerance threshold**
   (`HUMIDITY.TOLERANCE`). A bounded campaign alternates subdoses and soak
   periods, reevaluating that VC's own fresh calibrated sensor; it completes at
   **humidity target value** (`HUMIDITY.TARGET`) or ends at a safety cap/failure,
   never waters continuously waiting for a threshold. See §3.8.

Mode and options are set at the **flower-fed line or VC** level, never per
flower.

### 1.5 Common configuration panel

Below the tree and above the shared bottom navigation, the **common
configuration panel** (`S04.CFG.COMMON`) holds common controls that are not
specific to one line or VC. It contains:

- **First-time setup** (`S04.CFG.COMMON.SETUP`) - a resumable, disarmed
  commissioning flow covering discovery, reviewed mapping, clock/time zone,
  tank limits, calibration, check evidence and a separate explicit Arm action;
  see §3.8. Status 03 owns detailed diagnostics/checks; setup links there and
  returns with evidence, rather than duplicating diagnostic controls.
- **System settings** (`S04.CFG.COMMON.SETTINGS`) - clock/time zone, tank,
  authority and safety budgets, calibration references and configuration review.

- **Flushing / Blow-out** (`S04.CFG.COMMON.FLUSH`) — opens the guarded
  hydraulic-maintenance dialog (`S04.FLUSH`) for flushing the system with water
  or blowing it out with air. Pressing the button itself changes nothing; the
  dialog warns and requires explicit confirmation before anything runs.

The panel stays outside the tree's scroll area, so scrolling the tree does not
move it. Compact entries open secondary views; their contents scroll without
obscuring the fixed shared STOP. Existing import/export and tree features remain.

### 1.6 Flushing and blow-out

The flushing/blow-out dialog (`S04.FLUSH`) performs a maintenance operation on
the hydraulic system, not an irrigation run. The user must choose one procedure:

- **Flushing** (`S04.FLUSH.MODE.FLUSHING`) — supply water through the system and
  connect the inlet pipe to a water container/canister. Water will flow through
  the hydraulic system.
- **Blow-out** (`S04.FLUSH.MODE.BLOWOUT`) — supply air through the system and
  disconnect the inlet pipe from the water container/canister. Air will be blown
  through the hydraulic system.

Both choices show a warning before anything runs: the procedure's physical
prerequisite, the fact that water or air will move through the lines, and that
this is maintenance, not irrigation. The dialog opens with a generic
hydraulic-maintenance warning and no procedure selected; the warning becomes
procedure-specific after a choice. The user must confirm the preparation with
the readiness acknowledgement (`S04.FLUSH.CONSENT`). `Start`
(`S04.FLUSH.START`) stays disabled until a procedure is selected and the
acknowledgement is checked and all scope, bounds, capability and safety gates
pass; changing procedure, scope, bounds or configuration clears acknowledgement.
`Cancel` (`S04.FLUSH.CANCEL`) closes the dialog without starting anything.

The procedure requires a live, fresh connection and an available hydraulic
system. While offline, stale, busy with irrigation or another exclusive
operation, or when the service does not support the procedure, the entry button
is disabled and the dialog explains the reason. After start, the dialog reports
progress and the result; it never claims success without the service's evidence.
The shared `STOP` remains available. Water flushing is a distinct supported water
procedure, not an alias for air blow-out. Each procedure reviews target paths,
isolation/preparation, tank/water needs where applicable, pressure/flow limits
and maximum duration/volume supported by the service/hardware. Unknown bounds
or unsupported routes inhibit Start; the UI never invents air-supply capability.

### 1.7 Editing, states, and data rules

- The tree is readable at all times it has a last-known structure, but it is
  **editable only when connected and fresh**; edits are reviewed and saved, and
  never auto-saved.
- Offline or stale: the tree keeps the last known structure with an explicit
  stale marker, all edit commands are disabled, and `Scan`/`Import`/`Export`
  are disabled. Stale values are never presented as current.
- Unknown is not zero: a device or count that is not reported is shown as
  unknown/missing, never as absent hardware that the UI invented.
- Discovery and scan results do not bind devices or create flowers implicitly;
  any binding, flower add, or flower delete is an explicit reviewed edit.
- A line's **direct flowers and connected VCs are mutually exclusive**: it may
  not have both. Switching requires first removing its flowers or disconnecting
  its VCs, as a separate reviewed edit; the UI never silently drops flowers or
  devices.
- Each actual PC has exactly four hydraulic lines; the number of VCs per line
  and the number of flowers per line/VC come from the source inventory and its limits,
  not from the UI.
- `By humidity` is offered only where the target device is a VC with the needed
  humidity measurement capability; it is never offered for a line.
- ON/OFF changes require a live, fresh connection; the UI never claims a line or
  VC is OFF without evidence. ON/OFF is not the emergency stop.

## 2. View Draft

### 2.1 Full phone view

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 05:41:35                  |
+-----------------------------------------------------------------------------+
| [🔍 Scan]          [📥 Import]          [📤 Export]                        |
+-----------------------------------------------------------------------------+
|  🖥 PC-01  addr 0x10                                                        |
|  ├─ 🚰 Line 1  VCs 2                                                [ON]   |
|  │   ├─ 🚰 VC-A  addr 0x21  by-humidity · 60% ⇡ 50% ⇣  flowers 2   [ON]   |
|  │   │    ├─ 🌱 Flowers (2)                                                 |
|  │   │    ├─ 🔧 Valve                                                       |
|  │   │    └─ ⚙ Settings                                                     |
|  │   └─ 🚰 VC-B  addr 0x22  by-time · Mon,Wed,Fri 18:00  flowers 4  [OFF]  |
|  ├─ 🚰 Line 2  by-time · every 2 days 07:00  flowers 3  [＋][🗑]      [ON]  |
|  │   ├─ 🌱 Flowers (3)                                                      |
|  │   ├─ 🔧 Valve                                                            |
|  │   └─ ⚙ Settings                                                          |
|  ├─ 🚰 Line 3  by-time · daily 06:00  flowers 1  [＋][🗑]             [ON]  |
|  │   ├─ 🌱 Flowers (1)                                                      |
|  │   ├─ 🔧 Valve                                                            |
|  │   └─ ⚙ Settings                                                          |
|  └─ 🚰 Line 4  (empty)                                               [OFF]  |
|      [Add flower / review binding]                                          |
+-----------------------------------------------------------------------------+
|  Common configuration                                                        |
|  [First-time setup] [System settings] [Flushing / Blow-out]                   |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | [⚙cfg] | 📄logs | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

The example shows a VC-fed line (no line `Valve`/`Settings` children; its VCs
carry them), a flower-fed line, a line with a single flower, and an empty line. A
line is either flower-fed or VC-fed, never both. Every line and every VC has an
ON/OFF button. Counts and schedules are illustrative; `⇡` marks the humidity
target and `⇣` the tolerance threshold. The tree between the control panel and
the common panel scrolls independently; the top bar, control panel, common panel
and bottom navigation stay fixed.

### 2.2 Control panel and scan warning

```text
+-----------------------------------------------------------------------------+
| [🔍 Scan]          [📥 Import]          [📤 Export]                        |
+-----------------------------------------------------------------------------+
```

Pressing `Scan` performs non-actuating discovery. An explicit check entry then
opens the warning/consent dialog (§2.4) before any hydraulic action. `Import`
opens a JSON file chooser. `Export` downloads a JSON snapshot.

### 2.3 Tree anatomy

```text
+-----------------------------------------------------------------------------+
|  PC  address/identity                                                       |
|  ├─ LINE  [flower-fed: MODE · options]   [＋][🗑][⚙]   [ON/OFF]             |
|  │   ├─ (one of)
|  │   │    ├─ Flower-fed:  Flowers (N) · Valve · Settings
|  │   │    └─ VC-fed:      VC ...  (no line Valve/Settings)
|  │   │         each VC:  Flowers (N) · Valve · Settings · [ON/OFF]
|  └─ LINE ...                                                                |
+-----------------------------------------------------------------------------+
```

- A line is either flower-fed (a `Flowers (N)` child plus the line's own `Valve`
  and `Settings`) or VC-fed (VC children only, with **no line `Valve`/`Settings`
  children**), never both; if it is empty it has neither usage child.
- Every line and every VC has an **ON/OFF** button; it changes that node's
  configured enablement. Parent line OFF also inhibits all its VCs effectively
  without changing their configured enablement; show both states and the reason.
- **MODE** is `By time` on a flower-fed line, and `By time` or `By humidity` on
  a VC.
- **[＋]/[🗑]** add/delete a flower count at the line (only when it has direct
  flowers, or is empty for the first addition) or at a VC; they never open a
  per-flower editor. Empty lines have no Flowers/Valve/Settings children until
  the reviewed first addition; VC-fed lines never get those line children.
- **[⚙]** opens a flower-fed line/VC irrigation-settings editor (§2.5); a
  VC-fed line has no line editor.
- A VC's `Flowers`, `Valve` and `Settings` are its three child nodes; `Settings`
  holds the mode/options.

### 2.4 Scan warning dialog

```text
+------------------------------------------------------------------+
|  ⚠ Hydraulic test and water use                                  |
|                                                                  |
|  Discovery complete; no hydraulics actuated.                     |
|  Selected check: PC-01 / Line 1; reviewed service bounds shown.  |
|  Water required; prepare selected paths. Details: Status 03.     |
|                                                                  |
|  [ ] I confirm the system is ready for the hydraulic test        |
|                                                                  |
|  [Cancel]                        [Start check] (disabled)        |
+------------------------------------------------------------------+
```

`Start check` stays disabled until fresh acknowledgement, bounded reviewed scope
and every admission gate pass. Cancel closes without any hydraulic action.

### 2.5 Irrigation settings editor

For a **VC** (both modes available):

```text
+-----------------------------------------------------------------------------+
|  🚰 VC-A  addr 0x21 — irrigation settings                                   |
+-----------------------------------------------------------------------------+
|  Mode   ( ) By time          (•) By humidity                               |
|                                                                             |
|  By time                                                                    |
|    Automatic dose basis [Per plant / Total zone] Amount [configured ml]      |
|    Computed total [service value] Maximum runtime / safety caps [...]        |
|    ( ) Daily                                                               |
|    ( ) Days of week  [Mon][Tue][Wed][Thu][Fri][Sat][Sun]                      |
|    ( ) Every N days  every [2] days; anchor [2026-12-06]                      |
|    ( ) Monthly       day [31] (clamp to month end)                           |
|    Start times [06:30] [18:00] [+]  Zone [configured zone]                   |
|    Upcoming occurrences [preview]; missed occurrences are not replayed      |
|                                                                             |
|  By humidity                                                                |
|    Target value          [60] %                                             |
|    Tolerance threshold   [50] %                                             |
|    Subdose [configured bound] / soak [configured interval]                  |
|    Campaign volume/runtime/cycle caps [configured bounds]                   |
|    Own calibrated sensor only; recheck after soak; no continuous watering   |
|  Manual IRG dose [fixed bounded dose]  Maximum runtime [configured cap]      |
|                                                                             |
|  [Cancel]                                            [Review / save]        |
+-----------------------------------------------------------------------------+
```

For a **flower-fed hydraulic line** (only `By time`; the humidity option is
absent):

```text
+-----------------------------------------------------------------------------+
|  🚰 Line 2 — irrigation settings                                            |
+-----------------------------------------------------------------------------+
|  Mode   (•) By time          ( ) By humidity  (not available on a line)    |
|                                                                             |
|    Automatic dose basis [Per plant / Total zone] Amount [configured ml]      |
|    Computed total [service value] Maximum runtime / safety caps [...]        |
|    (•) Daily                                                               |
|    ( ) Days of week  [Mon][Tue][Wed][Thu][Fri][Sat][Sun]                      |
|    ( ) Every N days  every [2] days; anchor [2026-12-06]                      |
|    ( ) Monthly       day [31] (clamp to month end)                           |
|    Start times [06:30] [18:00] [+]  Zone [configured zone]                   |
|    Upcoming occurrences [preview]; missed occurrences are not replayed      |
|  Manual IRG dose [fixed bounded dose]  Maximum runtime [configured cap]      |
|                                                                             |
|  [Cancel]                                            [Review / save]        |
+-----------------------------------------------------------------------------+
```

The line editor never lets the user save `By humidity`; the choice is shown
unavailable with the reason, not silently accepted. A **VC-fed line has no line
editor and no child `Settings` item**: configure its VCs instead, because the
connected VCs define the irrigation options.

### 2.6 Common configuration panel

```text
+-----------------------------------------------------------------------------+
|  Common configuration                                                        |
|  [First-time setup] [System settings] [Flushing / Blow-out]                   |
+-----------------------------------------------------------------------------+
```

- Fixed below the scrollable tree and above the shared bottom navigation.
- Contains first-time setup, system settings and flushing/blow-out entries.
- It does not scroll with the tree.

### 2.7 Flushing / blow-out warning dialog

```text
+-----------------------------------------------------------------------------+
|  Hydraulic flushing / blow-out                                               |
+-----------------------------------------------------------------------------+
|  Procedure:  ( ) Flushing          (•) Blow-out                             |
|                                                                             |
|  ⚠ Blow-out requires an air supply through the system and the inlet pipe     |
|    disconnected from the water container/canister. Air will be blown         |
|    through the hydraulic system.                                            |
|                                                                             |
|  Make sure the hydraulic path and container are ready before starting.      |
|                                                                             |
|  [ ] I have prepared the system for this procedure                          |
|                                                                             |
|  [Cancel]                                                    [Start]        |
|  Start requires reviewed scope/bounds, procedure, consent and ready gates.   |
+-----------------------------------------------------------------------------+
```

- No procedure is selected by default. On open, a generic warning states that
  this is a hydraulic maintenance action that can move water or air through the
  system, that it is not irrigation, and that a procedure must be selected; after
  a choice, the warning and prerequisite text follow the selected procedure.
- `Start` requires procedure, reviewed scope/bounds, `CONSENT` and all admission
  gates; changing the procedure, scope, bounds or revision clears consent.
- `Cancel` closes without starting. After start, the dialog shows progress and
  then the result; `Close` replaces `Cancel`.

## 3. Detailed Description

### 3.1 Identifier Index

Shared shell identifiers (`S01.HDR`, `S01.NAV` and their children) are defined
in `01_main_draft.md`; they are listed here only where this screen's active
state matters.

| ID | Element | Type | Notes |
| --- | --- | --- | --- |
| `S04.CFG` | Configuration content | Region | Control panel + tree + common panel between the shared shell bands |
| `S04.CFG.COMMON` | Common configuration panel | Region | Setup, system settings and maintenance entries |
| `S04.CFG.COMMON.SETUP` | First-time setup | Button/view | Resumable disarmed commissioning; explicit final Arm |
| `S04.CFG.COMMON.SETUP.NETWORK` | Local access / Wi-Fi | Setup subview | W02 AP/station state, local URL/QR and explicit credential preserve/replace/clear |
| `S04.CFG.COMMON.SETUP.TIME` | Controller clock / offset | Setup subview | W02 source/validity and reviewed fixed-offset time configuration |
| `S04.CFG.COMMON.SETTINGS` | System settings | Button/view | Time zone/clock, tank, safety/authority and calibration references |
| `S04.CFG.COMMON.SETUP.ARM` | Arm commissioned configuration | Reviewed action | Separate explicit authority transition, never implied by Save/ON/import/check |
| `S04.CFG.MANUAL` | Target manual IRG policy | Settings group | Fixed bounded dose and maximum runtime independent of automatic mode |
| `S04.CFG.AUTO.DOSE` | Automatic portion policy | Settings group | Explicit per-plant or total-zone basis, amount/unit, service-computed total and uncertainty |
| `S04.CFG.AUTO.LIMITS` | Automatic safety bounds | Settings group | Maximum runtime, minimum interval and rolling budget within immutable controller limits |
| `S04.CFG.TIME.ANCHOR` | N-day anchor | Local date | Required for every-n-days on line/VC |
| `S04.CFG.TIME.MONTHDAY` | Monthly day | Number | 1..31; clamp to last day of shorter months |
| `S04.CFG.TIME.PREVIEW` | Upcoming occurrences | Read-only list | Configured zone and all start times, including DST resolution |
| `S04.CFG.HUMIDITY.BOUNDS` | Moisture campaign bounds | Settings group | Subdose, soak, volume, runtime and cycle caps; own sensor binding |
| `S04.CFG.COMMON.FLUSH` | Flushing / Blow-out button | Button | Opens the warning/consent dialog; disabled offline/stale/busy |
| `S04.FLUSH` | Flushing / blow-out dialog | Dialog | Procedure choice, warning, consent, start, progress, result |
| `S04.FLUSH.TITLE` | Dialog title | Text | Procedure name |
| `S04.FLUSH.MODE` | Procedure choice | Radio group | `Flushing` or `Blow-out`; no default |
| `S04.FLUSH.MODE.FLUSHING` | Flushing option | Radio | Water flush; shows the water prerequisite |
| `S04.FLUSH.MODE.BLOWOUT` | Blow-out option | Radio | Air purge; shows the air/disconnect prerequisite |
| `S04.FLUSH.WARNING` | Warning text | Text | Procedure-specific effect and warning |
| `S04.FLUSH.PREREQ` | Prerequisite text | Text | Water + connected inlet, or air + disconnected inlet |
| `S04.FLUSH.CONSENT` | Readiness acknowledgement | Checkbox | Cleared on procedure/scope/bounds/revision changes |
| `S04.FLUSH.START` | Start procedure | Button | Requires reviewed bounded scope + capability + consent + ready gates |
| `S04.FLUSH.CANCEL` | Cancel | Button | Closes without starting |
| `S04.FLUSH.PROGRESS` | Progress | Status | Operation progress |
| `S04.FLUSH.RESULT` | Result | Status | Completed / rejected / cancelled / aborted / expired / skipped / failed; unknown pending reconciliation |
| `S04.FLUSH.CLOSE` | Close | Button | Closes after start; does not stop the procedure |
| `S04.CFG.CTL` | Configuration control panel | Region | `Scan` / `Import` / `Export` |
| `S04.CFG.CTL.SCAN` | Scan button | Button | Non-actuating discovery; separate explicit hydraulic-check review entry |
| `S04.CFG.CTL.SCAN.WARN` | Scan warning dialog | Dialog | Hydraulic-test and water-use warning |
| `S04.CFG.CTL.SCAN.WARN.TEXT` | Warning text | Text | States that water is required and some water will pass |
| `S04.CFG.CTL.SCAN.CONSENT` | Readiness acknowledgement | Checkbox | Explicit confirmation; cleared on each new request |
| `S04.CFG.CTL.SCAN.START` | Start check | Button | Explicit bounded check only; consent, scope and ready gates required |
| `S04.CFG.CTL.SCAN.CANCEL` | Cancel scan dialog | Button | Closes the dialog with no hydraulic action |
| `S04.CFG.CTL.SCAN.PROGRESS` | Scan progress | Text/progress | Discovery and hydraulic-check progress |
| `S04.CFG.CTL.SCAN.RESULT` | Scan result | List/text | Known/new/missing devices and hydraulic result |
| `S04.CFG.CTL.IMPORT` | Import button | Button | Opens the JSON file chooser |
| `S04.CFG.CTL.IMPORT.FILE` | Import file input | File input | Configuration JSON |
| `S04.CFG.CTL.IMPORT.REVIEW` | Import review | Dialog/diff | Validation and difference preview |
| `S04.CFG.CTL.EXPORT` | Export button | Button | Downloads the configuration JSON |
| `S04.CFG.CTL.EXPORT.FILE` | Export download | Download | Configuration JSON snapshot |
| `S04.CFG.TREE` | Configuration tree | Tree region | PC, lines, VCs, flower counts |
| `S04.CFG.TREE.PC` | PC node | Tree node | Repeated per actual PC; stable commissioned identity, address is a label |
| `S04.CFG.TREE.LINE` | Hydraulic line node | Repeated node | Exactly four per PC (`line-1`..`line-4`) |
| `S04.CFG.TREE.LINE.VC` | VC node | Repeated node | On a VC-fed line; one per connected VC |
| `S04.CFG.TREE.LINE.VC.ONOFF` | VC ON/OFF | Button | Toggles that VC on/off |
| `S04.CFG.TREE.LINE.VALVE` | Line valve | Tree node | Only on a flower-fed line; the line's own valve |
| `S04.CFG.TREE.LINE.SETTINGS` | Line settings | Tree node | Only on a flower-fed line; holds mode/options |
| `S04.CFG.TREE.LINE.ONOFF` | Line ON/OFF | Button | Changes line enablement; OFF gates all connected VCs and stops/cancels affected work |
| `S04.CFG.TREE.ONOFF` | ON/OFF state | Enum | `ON` / `OFF` |
| `S04.CFG.TREE.MODE` | Irrigation mode | Enum | `by-time` / `by-humidity` (`by-humidity` = VC only) |
| `S04.CFG.TREE.LINE.MODE` | Line irrigation mode | Select | `by-time` only; flower-fed line only |
| `S04.CFG.TREE.LINE.TIME` | Line by-time options | Group | Recurrence + time of day; flower-fed line only |
| `S04.CFG.TREE.LINE.TIME.KIND` | Line recurrence | Enum | `daily` / `days-of-week` / `every-n-days` / `monthly` |
| `S04.CFG.TREE.LINE.TIME.AT` | Line start times | Time set | One or more distinct `HH:MM` values |
| `S04.CFG.TREE.LINE.TIME.DAYS` | Line weekdays | Set | Used for `days-of-week` |
| `S04.CFG.TREE.LINE.TIME.INTERVAL` | Line N days | Number | Used for `every-n-days` |
| `S04.CFG.TREE.LINE.VC.MODE` | VC irrigation mode | Select | `by-time` or `by-humidity` |
| `S04.CFG.TREE.LINE.VC.TIME` | VC by-time options | Group | Recurrence + time of day |
| `S04.CFG.TREE.LINE.VC.TIME.KIND` | VC recurrence | Enum | `daily` / `days-of-week` / `every-n-days` / `monthly` |
| `S04.CFG.TREE.LINE.VC.TIME.AT` | VC start times | Time set | One or more distinct `HH:MM` values |
| `S04.CFG.TREE.LINE.VC.TIME.DAYS` | VC weekdays | Set | Used for `days-of-week` |
| `S04.CFG.TREE.LINE.VC.TIME.INTERVAL` | VC N days | Number | Used for `every-n-days` |
| `S04.CFG.TREE.LINE.VC.HUMIDITY` | VC humidity options | Group | `by-humidity` only |
| `S04.CFG.TREE.LINE.VC.HUMIDITY.TARGET` | Humidity target | Number | Irrigation completes at/above this value |
| `S04.CFG.TREE.LINE.VC.HUMIDITY.TOLERANCE` | Tolerance threshold | Number | Irrigation starts below this value |
| `S04.CFG.TREE.LINE.FLOWERS` | Line flowers | Tree node | When the line has direct flowers; count only, no per-flower nodes |
| `S04.CFG.TREE.LINE.FLOWERS.COUNT` | Line flower count | Number | Direct flowers on a flower-fed line (1..N) |
| `S04.CFG.TREE.LINE.ADD-FLOWER` | Add line flower | Command | Empty or flower-fed line only; reviewed first addition establishes usage/children |
| `S04.CFG.TREE.LINE.DELETE-FLOWER` | Delete line flower | Command | Only when the line has direct flowers; decrements the count |
| `S04.CFG.TREE.LINE.VC.FLOWERS` | VC flowers | Tree node | Count only, no per-flower nodes |
| `S04.CFG.TREE.LINE.VC.FLOWERS.COUNT` | VC flower count | Number | Flowers attached to that VC (1..N) |
| `S04.CFG.TREE.LINE.VC.ADD-FLOWER` | Add VC flower | Command | Increments the VC flower count |
| `S04.CFG.TREE.LINE.VC.DELETE-FLOWER` | Delete VC flower | Command | Decrements the VC flower count |
| `S04.CFG.TREE.VC.VALVE` | VC valve | Tree node | Second of three VC children; commissioned binding/capability |
| `S04.CFG.TREE.VC.SETTINGS` | VC settings | Tree node | Third of three VC children; mode/options and manual policy |

The top bar children are not redefined here; see `01_main_draft.md` §3.3.

### 3.2 Functionality Features

| ID | Function | Trigger | Behavior |
| --- | --- | --- | --- |
| `S04.CFG.F1` | Scan | `Scan` pressed | Non-actuating discovery; separate reviewed bounded check with fresh consent; Status 03 owns detailed check execution/results |
| `S04.CFG.F2` | Import | `Import` pressed | Chooses a JSON file, validates and previews it, then applies atomically while disarmed with readback |
| `S04.CFG.F3` | Export | `Export` pressed | Downloads the current configuration JSON snapshot with schema/version |
| `S04.CFG.F4` | Tree navigation | Expand/select | Expands/collapses nodes and selects a node; selection alone never writes |
| `S04.CFG.F5` | Line flower count | Line add/delete | Add on empty/flower-fed lines; delete on flower-fed; review first/last transitions and children; no per-flower entities |
| `S04.CFG.F6` | Line irrigation settings | Flower-fed line `⚙` | Sets the line's `By time` and recurrence/time options; no `By humidity`; a VC-fed line has no line settings |
| `S04.CFG.F7` | VC flower count | VC add/delete | Adds or removes one flower on the VC; flowers stay a number; review/save |
| `S04.CFG.F8` | VC irrigation settings | VC `⚙` | Sets `By time` or `By humidity` and the matching options |
| `S04.CFG.F9` | Guarded writes | Any edit | Offline/stale/unsaved guards; no autosave; STOP remains available |
| `S04.CFG.F10` | Exclusive line usage | Topology change | Rejects direct flowers plus VCs on the same line; switching usage requires removing flowers or disconnecting VCs first |
| `S04.CFG.F11` | Line/VC ON/OFF | ON/OFF button | OFF stops/cancels affected work; parent OFF gates VCs without rewriting child enablement; ON never clears abort/fault, rearms or directly dispatches irrigation |
| `S04.CFG.F12` | Flushing/blow-out entry | `Flushing / Blow-out` pressed | Opens the warning/consent dialog; does nothing until Start is confirmed |
| `S04.CFG.F13` | Procedure warning and consent | Dialog | Shows prerequisites, effect, scope and bounds; requires supported procedure, fresh consent and all gates; procedure/scope/bounds/revision changes clear consent |
| `S04.CFG.F14` | Procedure dispatch and result | `Start` | Dispatches the selected maintenance procedure; reports progress and result; no success without evidence |

### 3.3 Control panel detail

**Scan flow**

1. The user presses `Scan`.
2. Discovery inventories PCs/VCs without moving water or actuating valves. It
   does not establish hydraulic correctness or change commissioned bindings.
3. The user may explicitly choose Review hydraulic check. Review shows selected
   paths, capability, maximum runtime/water bounds and preparation warning;
   consent starts unchecked. Start check requires fresh consent and all safety
   gates; it never tests all discovered devices implicitly. Detailed controls,
   evidence and outcomes are owned by Status 03, linked from this review.
4. Progress (`S04.CFG.CTL.SCAN.PROGRESS`) and results
   (`S04.CFG.CTL.SCAN.RESULT`) show known devices, newly found devices, missing
   devices, and separately linked hydraulic-check evidence/outcome.
5. Cancel (`S04.CFG.CTL.SCAN.CANCEL`) closes the dialog without starting a
   hydraulic action. If the system becomes unready during the flow, the action
   stops and reports why.
6. Scan results are informative: no device is bound, no flower is created, and
   no configuration revision changes without a separate reviewed edit.

**Import** — the chosen JSON file is untrusted input: size/schema/version, unit
and range, duplicate IDs, target compatibility, mapping collisions, and the
exclusive line-usage rule (no direct flowers plus VCs on one line) are validated
before any effect. A difference preview precedes the atomic, disarmed apply and
readback; an invalid or foreign file cannot partially publish.

**Export** — downloads a validated configuration snapshot with schema/version
manifest. It excludes secrets and separate logs/history, and a partial transfer
is marked incomplete rather than presented as a complete backup.

**Disabled states** — with no connection or a stale revision, all three buttons
are disabled with a reason. A busy or unsafe hydraulic state disables the
hydraulic-check action, not inherently non-actuating discovery; discovery still
obeys reported service availability. The UI never queues a check silently.

### 3.4 Tree detail

- **Root** — `S04.CFG.TREE.PC` is the PC with its address/identity and exactly
  four `S04.CFG.TREE.LINE` children, `Line 1` … `Line 4`.
- **Line children** — a line is either flower-fed (a `Flowers (N)` child) or
  VC-fed (VC children), never both; a flower-fed line has 1..N direct flowers
  and no VCs, and a VC-fed line has 1..N connected VCs and no direct flowers.
- **Line valve and settings (flower-fed only)** — a flower-fed line has its own
  `Valve` (`S04.CFG.TREE.LINE.VALVE`) and `Settings`
  (`S04.CFG.TREE.LINE.SETTINGS`) child nodes; `Settings` holds the line's
  mode/time. A **VC-fed line has neither child**: it shows only VC children, and
  the VCs carry the irrigation options.
- **Line row** — shows the mode (`By time` only) and option summary on a
  flower-fed line, plus the flower count (flower-fed) or VC count (VC-fed), with
  add/delete-flower on a flower-fed line and settings commands. `By humidity` is
  never offered on a line.
- **ON/OFF** — every line and VC has configured enablement and effective state.
  Parent OFF inhibits all connected VCs without rewriting child configuration;
  show configured ON/effective OFF with the parent reason. OFF stops active and
  cancels queued affected work, with evidence. ON never clears abort/fault,
  rearms or directly dispatches a run. Only global STOP dispatches ABORT_ALL.
- **Line flowers** — a count (`S04.CFG.TREE.LINE.FLOWERS.COUNT`), shown as a
  number; add/delete changes the count by one after review. Removing the last
  flower makes the line empty and removes its Flowers/Valve/Settings children.
  An empty line offers reviewed Add flower (if no VCs): first addition creates
  the flower-fed children and requires valid policy/binding before eligibility.
  Neither transition starts irrigation or changes the stable zone identity.
  There are no per-flower nodes or settings.
- **Switching** — connecting VCs to a flower-fed line, or adding flowers to a
  VC-fed line, is rejected until the conflicting side is removed. The change is
  a separate reviewed edit and never silently drops flowers or devices.
- **VC row** — shows the address/identity, the mode (`By time` or `By
  humidity`), the matching option summary, and the VC flower count (1..N;
  delete is disabled at one), with add/delete-flower, settings and ON/OFF
  controls. A VC's three child nodes are `Flowers` (its count),
  `Valve`, and `Settings`.
- **By time options** — exactly one recurrence kind:
  - `daily` — every day at `TIME.AT`;
  - `days-of-week` — on `TIME.DAYS` at `TIME.AT`;
  - `every-n-days` — every `TIME.INTERVAL` local calendar days from its anchor;
  - `monthly` — selected day 1..31, clamped to the last day of shorter months.
  The local start-time set is `TIME.AT`; the weekly pattern is `days-of-week`.
  All kinds support multiple distinct start times, preview and no catch-up (§3.8).
- **By humidity options** — only on a VC: `HUMIDITY.TARGET` and
  `HUMIDITY.TOLERANCE`. Irrigation starts when the measured humidity falls
  below `TOLERANCE` and runs bounded subdose/soak cycles until `TARGET` or a cap
  or failure (§3.8). The source's units
  and ordering rules apply; the editor must not accept a tolerance at or above
  the target.
- **Editing model** — changes are drafts until reviewed and saved; a dirty tree
  guards against navigation loss; saves never silently re-arm an imported or
  changed configuration; `STOP` and read-only viewing remain available.
- **Flowers are numbers, not entities** — adding/deleting changes the count; it
  does not create a per-flower schedule, and irrigation settings live only on
  the line or VC.

### 3.5 Common Configuration Panel Detail

- The panel (`S04.CFG.COMMON`) sits below the tree and above the shared bottom
  navigation; it is outside the tree's scroll area.
- It contains `S04.CFG.COMMON.SETUP`, `S04.CFG.COMMON.SETTINGS` and
  `S04.CFG.COMMON.FLUSH`; secondary setup/settings views retain shared STOP.
- The maintenance entry is disabled offline/stale, while hydraulics are busy, or when
  the procedure is unavailable; it shows the reason and never implies an
  unspecified capability.

### 3.6 Flushing / Blow-out Detail

| ID | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- |
| `S04.CFG.COMMON.FLUSH` | `[💧/💨 Flushing / Blow-out]` | Entry to the maintenance procedure | Enabled / disabled | Opens `S04.FLUSH` | Disabled offline/stale/busy; reason shown |
| `S04.FLUSH.MODE.FLUSHING` | `Flushing` | Water flush procedure | Selected / unselected | Chooses flushing; updates the warning | No default; only if supported |
| `S04.FLUSH.MODE.BLOWOUT` | `Blow-out` | Air blow-out procedure | Selected / unselected | Chooses blow-out; updates the warning | No default; only if supported |
| `S04.FLUSH.WARNING` | `⚠ ...` | Procedure warning | Text | States the water/air effect and the physical prerequisite | Follows the selected procedure |
| `S04.FLUSH.PREREQ` | `supply water... / supply air...` | Physical preparation | Text | States what the user must prepare | Visible before consent |
| `S04.FLUSH.CONSENT` | `[ ] I have prepared the system...` | Readiness acknowledgement | Checked / unchecked | One required Start gate | Fresh per run; procedure/scope/bounds/revision changes clear consent |
| `S04.FLUSH.START` | `[Start]` | Dispatch | Disabled / starting | Requests selected bounded procedure; may queue only explicitly | Requires scope/bounds + capability + mode + consent + all safety gates |
| `S04.FLUSH.CANCEL` | `[Cancel]` | Close | Enabled | Closes without starting | Never dispatches |
| `S04.FLUSH.PROGRESS` | `Flushing...` / `Blowing out...` | Progress | Progress | Shows operation progress | No success without evidence |
| `S04.FLUSH.RESULT` | `Completed` / `Aborted` / `Unknown` | Outcome | All controller terminal outcomes; unknown pending | Reports reason and evidence | No fabricated success or terminal transport-unknown |
| `S04.FLUSH.CLOSE` | `[Close]` | Close after start | Enabled | Closes the dialog | Does not stop the procedure |

### 3.7 Open Points

| Label | Question | Tentative treatment |
| --- | --- | --- |
| 04-OP1 | Service-specific hydraulic-check algorithm, routes, volume/runtime limits and readiness evidence. | Discovery is non-actuating; only a separate explicit reviewed bounded check may actuate. Status 03 owns detailed checks; unknown bounds inhibit Start. |
| 04-OP2 | Import file schema/version and whether import may create devices or only apply mappings/policies/limits. | Assume `W22` validation, diff, disarmed atomic apply and readback; no implicit device creation; confirm schema and scope. |
| 04-OP3 | Resolved: VC children. | Flowers, Valve and Settings; counts only, commissioned binding and target settings respectively. |
| 04-OP4 | Resolved: line usage and transitions. | Exclusive flower-fed/VC-fed/empty; remove conflicting usage first; explicit first/last flower transitions with consistent children (§3.4). |
| 04-OP5 | Enablement persistence and physical valve evidence across reboot. | Approved OFF stops/cancels affected work, parent OFF gates VCs, child configured enablement is preserved; ON does not clear abort/fault/rearm or dispatch. Service must specify persistence and physical acknowledgement. |
| 04-OP6 | Scheduler API limits and time-zone database/DST representation. | Monthly, anchored N-day and multiple times are required, not optional; enforce preview, clamp and no-catch-up rules in §3.8. |
| 04-OP7 | Sensor units, sampling/averaging and hardware campaign limits. | Own calibrated sensor only; bounded subdose/soak with caps, hysteresis and fail-safe behavior (§3.8); missing capability inhibits the mode. |
| 04-OP8 | Controller multi-PC execution capability. | Render every actual PC with four lines and stable commissioned identities; multi-PC execution requires reported support, not inferred capability. |
| 04-OP9 | Service availability for non-actuating discovery during active work. | Discovery is separate from exclusive hydraulic checks; import applies while disarmed. Do not silently abort or actuate as a prerequisite; show controller readiness reasons. |
| 04-OP10 | Controller count limits and deleted-policy retention. | Logical flower counts are separate from grouped PC outlet mappings; no new hardware. Flower-fed line/VC minimum is one, line last-delete becomes empty, VC delete disabled at one. Controller supplies maxima and retention contract. |
| 04-OP11 | Resolved: numbering. | 01 main, 02 control, 03 status, 04 configuration, 05 logs, 06 history, 07 debug. |
| 04-OP12 | Binding API and detachment/readback support. | Explicit reviewed binding via W03/W04 preserves zone identity; discovery never binds. Removing the last VC produces an empty line with no usage children. |
| 04-OP13 | Resolved: common setup ownership. | Common Configuration owns first-time setup and system settings alongside maintenance; compact entries open scrollable secondary views with STOP accessible. |
| 04-OP14 | What are the exact flushing and blow-out contracts: durations/bounds, valve/route behavior, completion detection, and service support (blow-out exists in maintenance; flushing is new)? | Treat both as maintenance operations; require service support; report progress/result; never invent completion. |
| 04-OP15 | Autonomous service behavior on link/power loss and reconciliation support. | No local/exact-operation stop: shared ABORT_ALL is the only web stop. Enforce service bounds without browser connectivity; unknown stays pending until reconciled, never claim stopped from link loss. |
| 04-OP16 | May flushing/blow-out run while irrigation or a test is active, and what does "available" mean? | Require an idle, available hydraulic system; disable the button with the reason; confirm exclusivity rules. |
| 04-OP17 | Is a checkbox sufficient acknowledgement, and what evidence decides success (flow/pressure/valve state vs command echo)? | Use a fresh per-procedure checkbox; base success on service evidence, not dispatch; confirm with a safety review. |

### 3.8 Normative Resolved Decisions

These requirements resolve approved product choices; remaining open points are
implementation, service or hardware dependencies, not permission to omit them.

**Commissioning and authority.** First-time setup belongs to Common
Configuration, not a new navigation section. New/imported/changed configurations
remain disarmed. The resumable checklist shows known/pass, failed, missing,
stale or unsupported evidence for discovery; explicit reviewed zone-to-PC/line/VC
mapping; clock and time zone; tank capacity, level source and reserve limits;
flow/dose and soil-sensor calibration where required; fixed manual dose/runtime
and automatic safety budgets; and selected hydraulic checks. Link to Status 03
for detailed diagnostics/check execution and back to the checklist with evidence
identity/revision. Discovery alone never proves hydraulic readiness. Review the
complete configuration and readback, then offer a separate explicit Arm action
only when all required gates pass. Save, import, ON, discovery, checks and
calibration completion never arm or clear latched abort/fault. Missing hardware
or evidence stays blocked, not replaced with sample values or defaults.

Setup includes local access and Wi-Fi provisioning through W02: actual AP/station
state, authoritative local URL and identical QR, SSID and masked passphrase with
explicit preserve/replace/clear semantics, reviewed apply and reconnect guidance.
Never fetch/log saved secrets or include them in ordinary configuration backups.
Wi-Fi connectivity is separate from controller hydraulic readiness. The time
step shows controller source/validity/offset; browser time may only prefill an
explicitly reviewed unverified draft, never silently replace controller time.

**Identity and grouped outlets.** Preserve stable commissioned logical zone and
binding identities through count edits, row reorder, address changes and
discovery. Commands identify the owning PC and commissioned path; rebinding is
explicit, reviewed and revision-checked, never silent reassignment. A zone may
bind multiple supported PC outlets/lines; this is distinct from its flower count.
Show each participating line's shared-zone reference and the complete outlet
set in one commissioned group detail. Edit the shared policy as one zone, not
independent copies. Control exposes one canonical IRG entry for that group;
other participating rows reference it without a second independent start.
Unassigned/conflicting mappings remain visible and ineligible until resolved.
Flowers are counts, not inferred individually controllable physical hardware.
Each actual PC has four lines; display of several PCs does not establish support
for multi-PC dispatch. Unknown/unsupported execution capability blocks that scope.

**Schedules.** Daily, weekdays, anchored every-N-days and monthly are available
in cfg for flower-fed lines and VCs. All accept one or more distinct local start
times with controller-declared limits and a configured time zone. Every-N-days
uses a required local calendar anchor date, not last execution or elapsed hours;
monthly uses day 1..31, clamped to the last calendar day of a shorter month
(31 becomes February 28/29), without drifting the configured day thereafter.
Preview upcoming occurrence dates/times and configured UTC offset before Save.
The baseline is a fixed UTC offset with no automatic DST, matching W07. A
separately supported named-zone/DST extension must declare service-owned
gap/fold resolution shared with preview; unsupported extensions are unavailable,
not a requirement for a timezone database. Validate duplicate times
and occurrences, range, N > 0 and calendar values. Missed occurrences after
controller unavailability, disarmed/abort/fault periods, clock changes or restart
are recorded as missed/skipped, never caught up or replayed in a watering burst.
Browser disconnection alone neither stops controller schedules nor authorizes a
catch-up request. Preserve occurrence identity across clock changes to prevent
duplicate runs. Enablement or arming resumes future eligible occurrences only;
it is not a Start command.

**Automatic portion dose.** The time-policy editor separately configures amount,
unit and per-plant versus total-zone basis, with a service-computed requested
total and commissioned flower count. Validate positive bounded amounts, checked
multiplication/quantization, maximum runtime, minimum interval and rolling budgets
against immutable controller ceilings. Show uncertainty and remaining reservations.
Automatic and manual policies are separate explicitly saved revisions; editing
either does not silently copy to the other. Missing automatic dose/bounds blocks
automatic eligibility even when recurrence and start times are valid.

**Moisture campaigns.** A VC uses only its own explicitly bound, calibrated,
fresh moisture sensor, never a sibling, PC aggregate or stale substitute.
Require trigger < target and explicit hysteresis/retrigger rules in valid source
units. Automatic irrigation below trigger consists of bounded subdoses followed
by configured soak time and fresh sensor reevaluation; reaching target completes
the campaign. Require positive subdose/runtime bounds and campaign maximum
volume, elapsed runtime and cycle count, plus tank/budget and hydraulic gates.
Cap exhaustion without reaching target reports the capped/failed reason, not
success. Invalid/stale sensor, OFF, abort/fault or lost safety authority stops or
inhibits the campaign safely; no continuous watering while waiting for target.
Hardware/API values and sampling remain capability dependencies. Manual IRG is
a separate configured fixed bounded dose with a maximum runtime, independent
of automatic mode; no amount editor appears in Control 02. Missing/invalid
manual dose or runtime cap inhibits Start rather than falling back to this
campaign, schedule policy or an unlimited run.

**Maintenance and operation lifecycle.** Discovery is non-actuating; a hydraulic
check requires a separately reviewed bounded scope and fresh preparation consent.
Status 03 owns detailed checks. Flushing with water and blowing out with air are
distinct maintenance procedures, each capability-gated with reviewed route,
duration/volume/pressure bounds, preparation and exclusive-resource admission.
They do not change schedules, flower counts or arming, and never bypass abort,
fault or safety gates. Unknown bounds inhibit Start. Service-side bounds remain
enforced if the browser disconnects; no completion is inferred from elapsed time.

All actuating Starts carry a stable request identity, commissioned target/binding
and configuration revision. Double clicks, timeouts and retries of one logical
request reuse identity; reconcile pending requests by request/operation identity
after close/reopen, reconnect or reload before offering a retry, never silently
issue a second request. Accepted/queued is not running or delivered water. Show
accepted, queued and running as reported, then all controller terminal outcomes,
including completed, rejected, cancelled, aborted, expired, skipped or failed,
with reason/evidence. Unknown transport outcome is pending reconciliation, not
terminal success/failure. Cancel before dispatch is
dispatch-free; Close after dispatch only dismisses. OFF cancels queued and stops
active affected work with evidence and inhibits descendants without rewriting
their configured enablement. Global STOP/ABORT_ALL is the only web stop control,
including secondary operation details. It remains accessible through every modal
and offline state; safety dispatch bypasses ordinary offline-write inhibition,
but its delivery/result stays unknown until evidenced. ON is enablement only:
it never clears abort/fault, rearms, or directly dispatches any run.

## 4. Full Screen Examples

Complete phone screens combining the shared top bar (`S01.HDR`), the control
panel (`S04.CFG.CTL`), the tree (`S04.CFG.TREE`), the common panel
(`S04.CFG.COMMON`), and the shared bottom navigation (`S01.NAV`) with the `cfg`
button active. Icons and frame alignment are illustrative.

### 4.1 Normal operation — connected, tree editable

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 05:41:35                  |
+-----------------------------------------------------------------------------+
| [🔍 Scan]          [📥 Import]          [📤 Export]                        |
+-----------------------------------------------------------------------------+
|  🖥 PC-01  addr 0x10                                                        |
|  ├─ 🚰 Line 1  VCs 2                                                [ON]   |
|  │   ├─ 🚰 VC-A  addr 0x21  by-humidity · 60% ⇡ 50% ⇣  flowers 2   [ON]   |
|  │   │    ├─ 🌱 Flowers (2)                                                 |
|  │   │    ├─ 🔧 Valve                                                       |
|  │   │    └─ ⚙ Settings                                                     |
|  │   └─ 🚰 VC-B  addr 0x22  by-time · Mon,Wed,Fri 18:00  flowers 4  [OFF]  |
|  ├─ 🚰 Line 2  by-time · every 2 days 07:00  flowers 3  [＋][🗑]      [ON]  |
|  │   ├─ 🌱 Flowers (3)                                                      |
|  │   ├─ 🔧 Valve                                                            |
|  │   └─ ⚙ Settings                                                          |
|  ├─ 🚰 Line 3  by-time · daily 06:00  flowers 1  [＋][🗑]             [ON]  |
|  │   ├─ 🌱 Flowers (1)                                                      |
|  │   ├─ 🔧 Valve                                                            |
|  │   └─ ⚙ Settings                                                          |
|  └─ 🚰 Line 4  (empty)                                               [OFF]  |
|      [Add flower / review binding]                                          |
+-----------------------------------------------------------------------------+
|  Common configuration                                                        |
|  [First-time setup] [System settings] [Flushing / Blow-out]                   |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | [⚙cfg] | 📄logs | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

### 4.2 Explicit Hydraulic Check After Discovery

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 05:41:35                  |
+-----------------------------------------------------------------------------+
| [🔍 Scan]          [📥 Import]          [📤 Export]                        |
+-----------------------------------------------------------------------------+
| +-----------------------------------------------------------------+         |
| |  ⚠ Hydraulic test and water use                                 |         |
| |                                                                 |         |
| |  Discovery complete; no hydraulics actuated.                    |         |
| |  Review PC-01 / Line 1 and service water/runtime bounds.        |         |
| |  Prepare selected water paths; detailed checks: Status 03.      |         |
| |                                                                 |         |
| |  [ ] I confirm the system is ready for the hydraulic test       |         |
| |                                                                 |         |
| |  [Cancel]                       [Start check] (disabled)        |         |
| +-----------------------------------------------------------------+         |
+-----------------------------------------------------------------------------+
|  Common configuration                                                        |
|  [First-time setup] [System settings] [Flushing / Blow-out]                   |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | [⚙cfg] | 📄logs | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

### 4.3 Disconnected — stale tree, actions disabled

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✖ Disconnected   🤖 ❓ UNK   🕒 2026-12-06 05:41:35            |
+-----------------------------------------------------------------------------+
| [🔍 Scan]          [📥 Import]          [📤 Export]   (disabled)           |
+-----------------------------------------------------------------------------+
|  🖥 PC-01  addr 0x10        (last known, stale)                             |
|  ├─ 🚰 Line 1  VCs 2                                                [ON]   |
|  │   ├─ 🚰 VC-A  addr 0x21  by-humidity · 60% ⇡ 50% ⇣  flowers 2   [ON]   |
|  │   └─ 🚰 VC-B  addr 0x22  by-time · Mon,Wed,Fri 18:00  flowers 4  [OFF]  |
|  ├─ 🚰 Line 2  by-time · every 2 days 07:00  flowers 3                      |
|  │   ├─ 🌱 Flowers (3)                                                      |
|  │   ├─ 🔧 Valve  ?                                                        |
|  │   └─ ⚙ Settings                                                          |
|  ├─ 🚰 Line 3  by-time · daily 06:00  flowers 1                              |
|  │   ├─ 🌱 Flowers (1)                                                      |
|  │   ├─ 🔧 Valve  ?                                                        |
|  │   └─ ⚙ Settings                                                          |
|  └─ 🚰 Line 4  (empty)                                                      |
|      [Add flower / review binding] (disabled)                               |
+-----------------------------------------------------------------------------+
|  Common configuration                                                        |
|  [First-time setup] [System settings] [Flushing / Blow-out] (read-only)       |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | [⚙cfg] | 📄logs | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

When disconnected, the shell and the last known tree still render with explicit
stale markers; all tree commands and `Scan`/`Import`/`Export` are disabled, and
no value is presented as fresh. The emergency stop keeps its screen-01 behavior.

### 4.4 Flushing / blow-out warning dialog

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 09:41:35                  |
+-----------------------------------------------------------------------------+
| [🔍 Scan]          [📥 Import]          [📤 Export]                        |
+-----------------------------------------------------------------------------+
| +-----------------------------------------------------------------+         |
| |  Hydraulic flushing / blow-out                                  |         |
| |                                                                 |         |
| |  Procedure:  ( ) Flushing          (•) Blow-out                 |         |
| |                                                                 |         |
| |  ⚠ Blow-out requires an air supply through the system and the   |         |
| |    inlet pipe disconnected from the water container/canister.   |         |
| |    Air will be blown through the hydraulic system.              |         |
| |                                                                 |         |
| |  [ ] I have prepared the system for this procedure              |         |
| |                                                                 |         |
| |  [Cancel]                       [Start]  (disabled)             |         |
| +-----------------------------------------------------------------+         |
+-----------------------------------------------------------------------------+
|  Common configuration                                                        |
|  [First-time setup] [System settings] [Flushing / Blow-out]                   |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | [⚙cfg] | 📄logs | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

The dialog is shown after the common-panel button is pressed; the tree is
obscured while the warning is open. `Start` remains disabled until a supported
procedure and bounded scope are reviewed, readiness is acknowledged and all
safety gates pass. Choosing `Flushing`
changes the warning to require a water supply and the inlet pipe connected to a
water container/canister.
