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
   **Flushing / Blow-out** hydraulic-maintenance button.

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
  `ABORT_ALL` immediately without a confirmation dialog.
- Offline and error behavior of the navigation is unchanged; this screen adds no
  shell behavior.

### 1.3 Configuration control panel

The control panel (`S04.CFG.CTL`) is a fixed row above the tree with three
buttons:

1. **Scan** (`S04.CFG.CTL.SCAN`, `🔍`) — starts the guarded scan process. It
   checks the connected PCs and VCs, discovers new devices, and checks the
   hydraulic connection of all devices with a special algorithm. Because that
   check can move water, pressing `Scan` first shows a warning dialog
   (`S04.CFG.CTL.SCAN.WARN`): a **hydraulic test** will run, **water is
   required**, and **some water will pass through the system**. The user must
   confirm that the whole system is ready for the hydraulic test
   (`S04.CFG.CTL.SCAN.CONSENT`) before `Start scan`
   (`S04.CFG.CTL.SCAN.START`) becomes available. Scan never starts hydraulics
   implicitly and never binds discovered devices automatically.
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
  (`S04.CFG.TREE.LINE`).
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
  least one flower). A VC has its own three child nodes (provisional: `Flowers`,
  `Valve`, `Settings`), its own **ON/OFF** button
  (`S04.CFG.TREE.LINE.VC.ONOFF`), and add/delete-flower commands.
- **Flowers** — flowers on a line and on a VC are shown **only as a number**
  (`S04.CFG.TREE.LINE.FLOWERS.COUNT` /
  `S04.CFG.TREE.LINE.VC.FLOWERS.COUNT`). A line with direct flowers has no VCs
  and 1..N flowers; a line with VCs has no direct flowers, and each VC has 1..N
  flowers. Individual flowers have no separate tree nodes and no per-flower
  settings; the user can only add or delete them.
- **ON/OFF** — every line and every VC has an ON/OFF button. ON enables that
  line/VC; OFF disables it. ON never starts irrigation, and OFF is not the
  emergency stop (`S01.NAV.STOP`).

There are two irrigation modes (`S04.CFG.TREE.MODE`):

1. **By time** (`by-time`) — available on a **flower-fed** hydraulic line and on
   a VC, and the user can view and change it. Time options are:
   - **Daily** (`daily`) — every day at a time of day;
   - **Days of week** (`days-of-week`) — on the selected weekday(s) at a time of
     day;
   - **Every N days** (`every-n-days`) — once every N days at a time of day.
2. **By humidity** (`by-humidity`) — **available only on a VC, never on a PC
   hydraulic line**. Irrigation starts when the measured humidity falls below
   the **humidity irrigation tolerance threshold**
   (`HUMIDITY.TOLERANCE`) and completes when the measured humidity reaches the
   **humidity target value** (`HUMIDITY.TARGET`). Both values are configurable.

Mode and options are set at the **flower-fed line or VC** level, never per
flower.

### 1.5 Common configuration panel

Below the tree and above the shared bottom navigation, the **common
configuration panel** (`S04.CFG.COMMON`) holds common controls that are not
specific to one line or VC. In this draft it contains one control:

- **Flushing / Blow-out** (`S04.CFG.COMMON.FLUSH`) — opens the guarded
  hydraulic-maintenance dialog (`S04.FLUSH`) for flushing the system with water
  or blowing it out with air. Pressing the button itself changes nothing; the
  dialog warns and requires explicit confirmation before anything runs.

The panel stays outside the tree's scroll area, so scrolling the tree does not
move it. Further common controls may be added later; this draft defines only the
flushing/blow-out entry.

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
acknowledgement is checked; changing the procedure clears the acknowledgement.
`Cancel` (`S04.FLUSH.CANCEL`) closes the dialog without starting anything.

The procedure requires a live, fresh connection and an available hydraulic
system. While offline, stale, busy with irrigation or another exclusive
operation, or when the service does not support the procedure, the entry button
is disabled and the dialog explains the reason. After start, the dialog reports
progress and the result; it never claims success without the service's evidence.
The shared `STOP` remains available.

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
- The PC has exactly four hydraulic lines; the number of VCs per line and the
  number of flowers per line/VC come from the source inventory and its limits,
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
|      ├─ 🔧 Valve                                                            |
|      └─ ⚙ Settings                                                          |
+-----------------------------------------------------------------------------+
|  Common configuration                                                        |
|  [💧/💨 Flushing / Blow-out]                                                |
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

Pressing `Scan` opens the warning/consent dialog (§2.4) before any hydraulic
action. `Import` opens a JSON file chooser. `Export` downloads a JSON snapshot.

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
- Every line and every VC has an **ON/OFF** button; it toggles only that line or
  VC.
- **MODE** is `By time` on a flower-fed line, and `By time` or `By humidity` on
  a VC.
- **[＋]/[🗑]** add/delete a flower count at the line (only when it has direct
  flowers) or at a VC; they never open a per-flower editor.
- **[⚙]** opens a flower-fed line/VC irrigation-settings editor (§2.5); a
  VC-fed line has no line editor.
- A VC's `Flowers`, `Valve` and `Settings` are its three child nodes; `Settings`
  holds the mode/options.

### 2.4 Scan warning dialog

```text
+------------------------------------------------------------------+
|  ⚠ Hydraulic test and water use                                  |
|                                                                  |
|  Scan runs a hydraulic test. Water is required, and some water   |
|  will pass through the system.                                   |
|  Make sure the whole system is ready for the hydraulic test.     |
|                                                                  |
|  [ ] I confirm the system is ready for the hydraulic test        |
|                                                                  |
|  [Cancel]                        [Start scan]  (disabled)        |
+------------------------------------------------------------------+
```

`Start scan` stays disabled until the acknowledgement is checked. Cancel closes
the dialog without any hydraulic action.

### 2.5 Irrigation settings editor

For a **VC** (both modes available):

```text
+-----------------------------------------------------------------------------+
|  🚰 VC-A  addr 0x21 — irrigation settings                                   |
+-----------------------------------------------------------------------------+
|  Mode   ( ) By time          (•) By humidity                               |
|                                                                             |
|  By time                                                                    |
|    ( ) Daily         at [06:30]                                             |
|    ( ) Days of week  at [06:30]  [Mon][Tue][Wed][Thu][Fri][Sat][Sun]        |
|    ( ) Every N days  every [2] days at [07:00]                              |
|                                                                             |
|  By humidity                                                                |
|    Target value          [60] %                                             |
|    Tolerance threshold   [50] %                                             |
|    Starts below threshold; completes at or above the target.               |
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
|    (•) Daily         at [06:30]                                             |
|    ( ) Days of week  at [06:30]  [Mon][Tue][Wed][Thu][Fri][Sat][Sun]        |
|    ( ) Every N days  every [2] days at [07:00]                              |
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
|  [💧/💨 Flushing / Blow-out]                                                |
+-----------------------------------------------------------------------------+
```

- Fixed below the scrollable tree and above the shared bottom navigation.
- Contains the flushing/blow-out entry; further common controls may be added
  later.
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
|  Start stays disabled until a procedure is selected and acknowledged.       |
+-----------------------------------------------------------------------------+
```

- No procedure is selected by default. On open, a generic warning states that
  this is a hydraulic maintenance action that can move water or air through the
  system, that it is not irrigation, and that a procedure must be selected; after
  a choice, the warning and prerequisite text follow the selected procedure.
- `Start` is disabled until a procedure is selected and `CONSENT` is checked;
  changing the procedure clears the acknowledgement.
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
| `S04.CFG.COMMON` | Common configuration panel | Region | Below the tree; holds the flushing/blow-out entry |
| `S04.CFG.COMMON.FLUSH` | Flushing / Blow-out button | Button | Opens the warning/consent dialog; disabled offline/stale/busy |
| `S04.FLUSH` | Flushing / blow-out dialog | Dialog | Procedure choice, warning, consent, start, progress, result |
| `S04.FLUSH.TITLE` | Dialog title | Text | Procedure name |
| `S04.FLUSH.MODE` | Procedure choice | Radio group | `Flushing` or `Blow-out`; no default |
| `S04.FLUSH.MODE.FLUSHING` | Flushing option | Radio | Water flush; shows the water prerequisite |
| `S04.FLUSH.MODE.BLOWOUT` | Blow-out option | Radio | Air purge; shows the air/disconnect prerequisite |
| `S04.FLUSH.WARNING` | Warning text | Text | Procedure-specific effect and warning |
| `S04.FLUSH.PREREQ` | Prerequisite text | Text | Water + connected inlet, or air + disconnected inlet |
| `S04.FLUSH.CONSENT` | Readiness acknowledgement | Checkbox | Cleared when the procedure changes |
| `S04.FLUSH.START` | Start procedure | Button | Disabled until mode + consent + ready |
| `S04.FLUSH.CANCEL` | Cancel | Button | Closes without starting |
| `S04.FLUSH.PROGRESS` | Progress | Status | Operation progress |
| `S04.FLUSH.RESULT` | Result | Status | Completed / failed / unknown |
| `S04.FLUSH.CLOSE` | Close | Button | Closes after start; does not stop the procedure |
| `S04.CFG.CTL` | Configuration control panel | Region | `Scan` / `Import` / `Export` |
| `S04.CFG.CTL.SCAN` | Scan button | Button | Starts the guarded scan/hydraulic-check flow |
| `S04.CFG.CTL.SCAN.WARN` | Scan warning dialog | Dialog | Hydraulic-test and water-use warning |
| `S04.CFG.CTL.SCAN.WARN.TEXT` | Warning text | Text | States that water is required and some water will pass |
| `S04.CFG.CTL.SCAN.CONSENT` | Readiness acknowledgement | Checkbox | Explicit confirmation; cleared on each new request |
| `S04.CFG.CTL.SCAN.START` | Start scan | Button | Enabled only with consent and a ready system |
| `S04.CFG.CTL.SCAN.CANCEL` | Cancel scan dialog | Button | Closes the dialog with no hydraulic action |
| `S04.CFG.CTL.SCAN.PROGRESS` | Scan progress | Text/progress | Discovery and hydraulic-check progress |
| `S04.CFG.CTL.SCAN.RESULT` | Scan result | List/text | Known/new/missing devices and hydraulic result |
| `S04.CFG.CTL.IMPORT` | Import button | Button | Opens the JSON file chooser |
| `S04.CFG.CTL.IMPORT.FILE` | Import file input | File input | Configuration JSON |
| `S04.CFG.CTL.IMPORT.REVIEW` | Import review | Dialog/diff | Validation and difference preview |
| `S04.CFG.CTL.EXPORT` | Export button | Button | Downloads the configuration JSON |
| `S04.CFG.CTL.EXPORT.FILE` | Export download | Download | Configuration JSON snapshot |
| `S04.CFG.TREE` | Configuration tree | Tree region | PC, lines, VCs, flower counts |
| `S04.CFG.TREE.PC` | PC node | Tree node | Root; identity by address |
| `S04.CFG.TREE.LINE` | Hydraulic line node | Repeated node | Exactly four per PC (`line-1`..`line-4`) |
| `S04.CFG.TREE.LINE.VC` | VC node | Repeated node | On a VC-fed line; one per connected VC |
| `S04.CFG.TREE.LINE.VC.ONOFF` | VC ON/OFF | Button | Toggles that VC on/off |
| `S04.CFG.TREE.LINE.VALVE` | Line valve | Tree node | Only on a flower-fed line; the line's own valve |
| `S04.CFG.TREE.LINE.SETTINGS` | Line settings | Tree node | Only on a flower-fed line; holds mode/options |
| `S04.CFG.TREE.LINE.ONOFF` | Line ON/OFF | Button | Toggles that line on/off |
| `S04.CFG.TREE.ONOFF` | ON/OFF state | Enum | `ON` / `OFF` |
| `S04.CFG.TREE.MODE` | Irrigation mode | Enum | `by-time` / `by-humidity` (`by-humidity` = VC only) |
| `S04.CFG.TREE.LINE.MODE` | Line irrigation mode | Select | `by-time` only; flower-fed line only |
| `S04.CFG.TREE.LINE.TIME` | Line by-time options | Group | Recurrence + time of day; flower-fed line only |
| `S04.CFG.TREE.LINE.TIME.KIND` | Line recurrence | Enum | `daily` / `days-of-week` / `every-n-days` |
| `S04.CFG.TREE.LINE.TIME.AT` | Line time of day | Time | `HH:MM` |
| `S04.CFG.TREE.LINE.TIME.DAYS` | Line weekdays | Set | Used for `days-of-week` |
| `S04.CFG.TREE.LINE.TIME.INTERVAL` | Line N days | Number | Used for `every-n-days` |
| `S04.CFG.TREE.LINE.VC.MODE` | VC irrigation mode | Select | `by-time` or `by-humidity` |
| `S04.CFG.TREE.LINE.VC.TIME` | VC by-time options | Group | Recurrence + time of day |
| `S04.CFG.TREE.LINE.VC.TIME.KIND` | VC recurrence | Enum | `daily` / `days-of-week` / `every-n-days` |
| `S04.CFG.TREE.LINE.VC.TIME.AT` | VC time of day | Time | `HH:MM` |
| `S04.CFG.TREE.LINE.VC.TIME.DAYS` | VC weekdays | Set | Used for `days-of-week` |
| `S04.CFG.TREE.LINE.VC.TIME.INTERVAL` | VC N days | Number | Used for `every-n-days` |
| `S04.CFG.TREE.LINE.VC.HUMIDITY` | VC humidity options | Group | `by-humidity` only |
| `S04.CFG.TREE.LINE.VC.HUMIDITY.TARGET` | Humidity target | Number | Irrigation completes at/above this value |
| `S04.CFG.TREE.LINE.VC.HUMIDITY.TOLERANCE` | Tolerance threshold | Number | Irrigation starts below this value |
| `S04.CFG.TREE.LINE.FLOWERS` | Line flowers | Tree node | When the line has direct flowers; count only, no per-flower nodes |
| `S04.CFG.TREE.LINE.FLOWERS.COUNT` | Line flower count | Number | Direct flowers on a flower-fed line (1..N) |
| `S04.CFG.TREE.LINE.ADD-FLOWER` | Add line flower | Command | Only when the line has direct flowers; increments the count |
| `S04.CFG.TREE.LINE.DELETE-FLOWER` | Delete line flower | Command | Only when the line has direct flowers; decrements the count |
| `S04.CFG.TREE.LINE.VC.FLOWERS` | VC flowers | Tree node | Count only, no per-flower nodes |
| `S04.CFG.TREE.LINE.VC.FLOWERS.COUNT` | VC flower count | Number | Flowers attached to that VC (1..N) |
| `S04.CFG.TREE.LINE.VC.ADD-FLOWER` | Add VC flower | Command | Increments the VC flower count |
| `S04.CFG.TREE.LINE.VC.DELETE-FLOWER` | Delete VC flower | Command | Decrements the VC flower count |
| `S04.CFG.TREE.VC.VALVE` | VC valve | Tree node | Provisional second of three VC children |
| `S04.CFG.TREE.VC.SETTINGS` | VC settings | Tree node | Provisional third of three VC children; holds mode/options |

The top bar children are not redefined here; see `01_main_draft.md` §3.3.

### 3.2 Functionality Features

| ID | Function | Trigger | Behavior |
| --- | --- | --- | --- |
| `S04.CFG.F1` | Scan | `Scan` pressed | Shows the hydraulic-test warning; requires readiness consent; then discovers PCs/VCs, checks hydraulic connections, and reports progress/results |
| `S04.CFG.F2` | Import | `Import` pressed | Chooses a JSON file, validates and previews it, then applies atomically while disarmed with readback |
| `S04.CFG.F3` | Export | `Export` pressed | Downloads the current configuration JSON snapshot with schema/version |
| `S04.CFG.F4` | Tree navigation | Expand/select | Expands/collapses nodes and selects a node; selection alone never writes |
| `S04.CFG.F5` | Line flower count | Line add/delete | Available only when the line has direct flowers; adds or removes one flower; flowers stay a number; review/save |
| `S04.CFG.F6` | Line irrigation settings | Flower-fed line `⚙` | Sets the line's `By time` and recurrence/time options; no `By humidity`; a VC-fed line has no line settings |
| `S04.CFG.F7` | VC flower count | VC add/delete | Adds or removes one flower on the VC; flowers stay a number; review/save |
| `S04.CFG.F8` | VC irrigation settings | VC `⚙` | Sets `By time` or `By humidity` and the matching options |
| `S04.CFG.F9` | Guarded writes | Any edit | Offline/stale/unsaved guards; no autosave; STOP remains available |
| `S04.CFG.F10` | Exclusive line usage | Topology change | Rejects direct flowers plus VCs on the same line; switching usage requires removing flowers or disconnecting VCs first |
| `S04.CFG.F11` | Line/VC ON/OFF | ON/OFF button | Toggles that line or VC between `ON` and `OFF`; never starts irrigation; separate from `S01.NAV.STOP` |
| `S04.CFG.F12` | Flushing/blow-out entry | `Flushing / Blow-out` pressed | Opens the warning/consent dialog; does nothing until Start is confirmed |
| `S04.CFG.F13` | Procedure warning and consent | Dialog | Shows the procedure's prerequisite and effect; Start disabled until a procedure and consent are present; changing procedure clears consent |
| `S04.CFG.F14` | Procedure dispatch and result | `Start` | Dispatches the selected maintenance procedure; reports progress and result; no success without evidence |

### 3.3 Control panel detail

**Scan flow**

1. The user presses `Scan`.
2. The warning dialog explains that a hydraulic test will run, water is needed,
   and some water will pass through the system. The readiness acknowledgement
   starts unchecked; `Start scan` is disabled.
3. With the acknowledgement checked and the system ready, `Start scan` runs the
   scan algorithm: it checks connected PCs and VCs, discovers new devices, and
   checks the hydraulic connection of all devices.
4. Progress (`S04.CFG.CTL.SCAN.PROGRESS`) and results
   (`S04.CFG.CTL.SCAN.RESULT`) show known devices, newly found devices, missing
   devices, and the hydraulic-check outcome.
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
are disabled with a reason. A busy or unsafe hydraulic state disables `Scan`
with the reason shown; the UI never queues a hydraulic action silently.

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
- **ON/OFF** — every line (`S04.CFG.TREE.LINE.ONOFF`) and every VC
  (`S04.CFG.TREE.LINE.VC.ONOFF`) has an ON/OFF button. ON enables that line/VC;
  OFF disables it. ON never starts irrigation, and OFF is not the emergency stop.
- **Line flowers** — a count (`S04.CFG.TREE.LINE.FLOWERS.COUNT`), shown as a
  number; add/delete changes the count by one after review. Removing the last
  flower makes the line empty. There are no per-flower nodes and no per-flower
  settings.
- **Switching** — connecting VCs to a flower-fed line, or adding flowers to a
  VC-fed line, is rejected until the conflicting side is removed. The change is
  a separate reviewed edit and never silently drops flowers or devices.
- **VC row** — shows the address/identity, the mode (`By time` or `By
  humidity`), the matching option summary, and the VC flower count (1..N;
  delete is disabled at one), with add/delete-flower, settings and ON/OFF
  controls. A VC's three child nodes are provisional: `Flowers` (its count),
  `Valve`, and `Settings`.
- **By time options** — exactly one recurrence kind:
  - `daily` — every day at `TIME.AT`;
  - `days-of-week` — on `TIME.DAYS` at `TIME.AT`;
  - `every-n-days` — every `TIME.INTERVAL` days at `TIME.AT`.
  This refines the earlier "time of day / time of week" wording: the time of
  day is `TIME.AT`, and the weekly pattern is `days-of-week`.
- **By humidity options** — only on a VC: `HUMIDITY.TARGET` and
  `HUMIDITY.TOLERANCE`. Irrigation starts when the measured humidity falls
  below `TOLERANCE` and completes when it reaches `TARGET`. The source's units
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
- It contains `S04.CFG.COMMON.FLUSH`, the flushing/blow-out entry. Further
  common controls may be added later and each gets its own identifier under
  `S04.CFG.COMMON`.
- The entry is disabled offline/stale, while the hydraulics are busy, or when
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
| `S04.FLUSH.CONSENT` | `[ ] I have prepared the system...` | Readiness acknowledgement | Checked / unchecked | Enables Start | Fresh per run; cleared when the procedure changes |
| `S04.FLUSH.START` | `[Start]` | Dispatch | Disabled / starting | Starts the selected procedure | Requires mode + consent + ready connection |
| `S04.FLUSH.CANCEL` | `[Cancel]` | Close | Enabled | Closes without starting | Never dispatches |
| `S04.FLUSH.PROGRESS` | `Flushing...` / `Blowing out...` | Progress | Progress | Shows operation progress | No success without evidence |
| `S04.FLUSH.RESULT` | `Completed` / `Failed` / `Unknown` | Outcome | Result | Reports the outcome | No fabricated success |
| `S04.FLUSH.CLOSE` | `[Close]` | Close after start | Enabled | Closes the dialog | Does not stop the procedure |

### 3.7 Open Points

| Label | Question | Tentative treatment |
| --- | --- | --- |
| 04-OP1 | What exactly does the scan's hydraulic test do (which valves/paths, duration, expected water volume), and what does "system ready" require the user to confirm? | Map to `W19` scoped hydraulic check and consent; show the water warning; confirm the exact algorithm and volume with the service. |
| 04-OP2 | Import file schema/version and whether import may create devices or only apply mappings/policies/limits. | Assume `W22` validation, diff, disarmed atomic apply and readback; no implicit device creation; confirm schema and scope. |
| 04-OP3 | "Each VC has three child nodes" — which three? | Provisional `Flowers`, `Valve`, `Settings`; confirm labels and contents before implementation. |
| 04-OP4 | Line exclusivity and transitions: what are the minimum counts, and how does a line switch between direct flowers and VCs (remove/disconnect first vs an atomic change)? | Enforce the exclusive rule from this request; require removing flowers or disconnecting VCs first; confirm minimums and the transition flow. |
| 04-OP5 | ON/OFF semantics: does OFF close the line/VC valve or cancel active irrigation, does ON re-arm, and is the state persisted across reboot? Does a line OFF gate its connected VCs? | Treat OFF as disabling that line/VC without claiming a physical closure; ON only enables; confirm valve/cancel/persistence and whether a line OFF overrides its VCs. |
| 04-OP6 | Exact `By time` semantics: recurrence mapping to `W07` (daily/weekdays/N-day), whether monthly is needed, time-zone/DST handling, and multiple start times per day. | Implement `daily`/`days-of-week`/`every-n-days` with one time of day; reconcile with `W07` and confirm monthly/multi-time needs. |
| 04-OP7 | `By humidity` details: units, sensor capability, sampling/averaging, hysteresis beyond the tolerance, target/tolerance ordering, and behavior when no humidity sensor is present. | Map to `W08` trigger/target/hysteresis; capability-gate the option; reject tolerance ≥ target; confirm units and sampling. |
| 04-OP8 | Tree root: the request says PC with its four lines, while `W03` and the simulator tree show WC → PCs → lines → VCs. Should the WC appear above the PC, and how are multiple PCs handled? | Render the PC root as requested; confirm whether a WC root or multi-PC level is needed. |
| 04-OP9 | May `Scan` or `Import` run while irrigation is active? | Require an idle/disarmed state and show the reason; confirm service rules and whether a preceding abort is needed. |
| 04-OP10 | Flower add/delete semantics and limits (logical plant vs physical hardware, maximum per line/VC, the 1-flower minimum on a flower-fed line and on a VC, retention after delete). | Change only the logical flower count; never invent hardware; confirm limits and delete retention. |
| 04-OP11 | The numbering map is now 01 main, 02 control, 03 status, 04 configuration; confirm it and that `03_status_draft.md` is the status screen. | Keep file number `04`; the earlier missing-`03` gap is resolved by the control (02) and status (03) drafts. |
| 04-OP12 | How are VCs connected to or disconnected from a line (reviewed scan/binding vs a tree command), and can a VC-fed line temporarily have zero VCs? | Treat connection/detachment as reviewed binding via `W03`/`W04`; do not invent a tree command; confirm the zero-VC state and detachment flow. |
| 04-OP13 | Which further common configuration controls belong in the bottom panel, and should the panel scroll or expand if it grows? | Keep the panel fixed; flushing/blow-out is the only control in this draft; add others only when specified. |
| 04-OP14 | What are the exact flushing and blow-out contracts: durations/bounds, valve/route behavior, completion detection, and service support (blow-out exists in maintenance; flushing is new)? | Treat both as maintenance operations; require service support; report progress/result; never invent completion. |
| 04-OP15 | After start, is there a procedure-specific stop/cancel, and what happens on link loss or power loss? | Keep the shared `STOP` available; add a local stop only with a safe service contract; never claim stopped without evidence. |
| 04-OP16 | May flushing/blow-out run while irrigation or a test is active, and what does "available" mean? | Require an idle, available hydraulic system; disable the button with the reason; confirm exclusivity rules. |
| 04-OP17 | Is a checkbox sufficient acknowledgement, and what evidence decides success (flow/pressure/valve state vs command echo)? | Use a fresh per-procedure checkbox; base success on service evidence, not dispatch; confirm with a safety review. |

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
|      ├─ 🔧 Valve                                                            |
|      └─ ⚙ Settings                                                          |
+-----------------------------------------------------------------------------+
|  Common configuration                                                        |
|  [💧/💨 Flushing / Blow-out]                                                |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | [⚙cfg] | 📄logs | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

### 4.2 Scan confirmation dialog

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 05:41:35                  |
+-----------------------------------------------------------------------------+
| [🔍 Scan]          [📥 Import]          [📤 Export]                        |
+-----------------------------------------------------------------------------+
| +-----------------------------------------------------------------+         |
| |  ⚠ Hydraulic test and water use                                 |         |
| |                                                                 |         |
| |  Scan runs a hydraulic test. Water is required, and some water  |         |
| |  will pass through the system.                                  |         |
| |  Make sure the whole system is ready for the hydraulic test.    |         |
| |                                                                 |         |
| |  [ ] I confirm the system is ready for the hydraulic test       |         |
| |                                                                 |         |
| |  [Cancel]                       [Start scan]  (disabled)        |         |
| +-----------------------------------------------------------------+         |
+-----------------------------------------------------------------------------+
|  Common configuration                                                        |
|  [💧/💨 Flushing / Blow-out]                                                |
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
|      ├─ 🔧 Valve  ?                                                        |
|      └─ ⚙ Settings                                                          |
+-----------------------------------------------------------------------------+
|  Common configuration                                                        |
|  [💧/💨 Flushing / Blow-out] (disabled)                                     |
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
|  [💧/💨 Flushing / Blow-out]                                                |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | [⚙cfg] | 📄logs | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

The dialog is shown after the common-panel button is pressed; the tree is
obscured while the warning is open. `Start` remains disabled until a procedure is
selected and the readiness acknowledgement is checked. Choosing `Flushing`
changes the warning to require a water supply and the inlet pipe connected to a
water container/canister.
