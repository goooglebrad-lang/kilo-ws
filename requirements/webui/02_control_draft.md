# 02. Control Screen — Device Tree And Irrigate Buttons (Draft)

Status: **draft design, not implementation evidence**. This document is a
per-screen UI draft that elaborates the product web UI at the control level. It
inherits the interaction contract, ID rules and state/evidence model from
`requirements/webui/screen-specification.md`. All sketches are ASCII/Unicode
schematics, not pixel-perfect artwork. Unicode icons are illustrative glyphs
that production may render with an icon font or SVG; some glyphs render
double-width, so frame alignment in the sketches is approximate. State names,
values and readings are illustrative, never fabricated live data.

Screen 02 is the **control screen**, opened from the main screen's `control`
button (`S01.NAV.CONTROL`). It reuses the same top status bar (`S01.HDR`) and
bottom navigation (`S01.NAV`) as screen 01; those shared shell regions are
defined in `01_main_draft.md` and are not redefined here.

The middle of the screen is a scrollable, read-only **device tree**
(`S02.TREE`) shaped like the configuration tree: the PC root, its four
hydraulic lines, and — depending on how a line is used — its direct flowers or
its VCs. The only control in the tree is an **IRG** (irrigate) button
(`S02.TREE.IRG`) on every item that has flowers: a flower-fed hydraulic line
and each VC. The button opens a manual-run review (`S02.IRG`) for that target.

The screen adds no other controls. It does not scan, import, export, change
ON/OFF, edit schedules, add or delete flowers, flush, or blow out. Those remain
on the configuration screen (`04_cfg_draft.md`). The emergency stop
(`S01.NAV.STOP`) stays available on the shared navigation.

Traceability: the tree is the control-view form of the topology in `W03`/`W04`;
the IRG action refines `W09` (manual control) with a `W23` review and a `W10`
operation record; the shared STOP is `W00.abort`.

## 1. Common Description

### 1.1 Shared top bar and bottom navigation

Screen 02 uses the **same top status bar** (`S01.HDR`) and **same bottom
navigation** (`S01.NAV`) as screen 01, unchanged:

- The top bar keeps the four facts — system identity (`S01.HDR.BRAND`), Web UI
  connection (`S01.HDR.CONN`), controlled-system status (`S01.HDR.SYS`), and
  system date/time (`S01.HDR.DATETIME`). It is informational and read-only
  apart from the brand link home. See `01_main_draft.md` §3.3.
- The bottom navigation keeps the order `control | status | cfg | logs |
  history | debug | STOP` with the emergency-stop control at the right end. On
  this screen the `control` button (`S01.NAV.CONTROL`) carries the active
  indicator (`S01.NAV.ACTIVE`); exactly one section button is active, and the
  active state is never shown on `S01.NAV.STOP`.
- Navigation, offline behavior and the emergency stop behave exactly as on
  screen 01. `S01.NAV.STOP` immediately dispatches `ABORT_ALL` without
  pre-confirmation and is not blocked by this screen, its review sheet, or an
  offline link. STOP attempts safety dispatch even offline and reports delivery
  as pending/unknown until reconciled; it never claims that an unreachable
  controller has stopped. Ordinary offline writes remain disabled. Modal focus
  containment must retain keyboard and assistive-technology access to STOP.

The control screen is a section destination, not a replacement for the main
home screen (screen 01). The brand still returns to the home screen.

### 1.2 Control tree panel

The tree panel (`S02.TREE`) occupies the space between the shared top bar and
the shared bottom navigation, and **scrolls independently**. The tree is a
read-only control view of the device hierarchy:

- **PC** (`S02.TREE.PC`) — the root, identified by address/identity; it has
  exactly **four hydraulic lines**, `Line 1` … `Line 4` (`S02.TREE.LINE`).
  Repeat this group for each actual commissioned PC, never invent additional
  PCs or lines; multi-PC execution is gated by reported controller capability.
- **Hydraulic line** — a line is used in exactly one of two ways:
  **irrigating flowers directly** (flower-fed) or **feeding connected VCs**
  (VC-fed). It is never both; a line with neither is empty.
  - A **flower-fed** line has 1..N direct flowers, shown as a count
    (`S02.TREE.LINE.FLOWERS`), its own on/off state, and its **By time** mode
    with option summary.
  - A **VC-fed** line has **no direct flowers**; it shows only its connected
    VCs (`S02.TREE.VC`), and each VC has its own mode and options.
- **VC** (`S02.TREE.VC`) — each connected VC shows its address/identity, its
  irrigation mode (`By time` or `By humidity`) with option summary, its flower
  count (1..N), and its on/off state.
- **Empty line** — no flowers and no VCs; shown as `(empty)`, with no IRG.

**IRG placement** — the IRG button (`S02.TREE.IRG`, visual `[💧 IRG]`) appears
on every tree item that owns flowers, and only there:

| Tree item | Has flowers | IRG |
| --- | --- | --- |
| PC root | No (lines only) | No |
| Flower-fed line | Yes, 1..N direct flowers | **Yes** (`S02.TREE.LINE.IRG`) |
| VC-fed line row | No direct flowers | No |
| VC under a VC-fed line | Yes, 1..N flowers | **Yes** (`S02.TREE.VC.IRG`) |
| Empty line | No | No |
| Flower count / individual flower | Count only; not a target node | No |

The IRG is attached to the **owning line or VC**, not to a flower count, a
`Valve` row, or a `Settings` row. A flower-fed line has no VC children, so only
the line carries IRG; a VC-fed line row has no IRG, but each of its VCs does.
The PC never carries IRG: irrigating "everything" is not offered on this
screen.

A commissioned zone may group multiple PC outlets/lines. Show the shared-zone
reference and full outlet set, with one canonical flower-bearing group IRG
entry; participating line rows do not gain independent or duplicate starts.
Resolve the exact stable zone/binding revision at review. This is separate
from grouping flowers into a count, and never implies independent actuation of
each physical outlet. Unassigned/conflicting targets remain visible but blocked.

A tree row shows, as applicable: role icon; name/address; mode and options;
flower count; ON/OFF **as a state word**, not a button; irrigation state when
active (`IRRIGATING`); and the IRG button when the item has flowers. The tree
mirrors the configuration hierarchy but **hides configuration-only child rows**
(`Flowers (N)`, `Valve`, `Settings`) and all edit controls. Those remain on the
configuration screen.

The tree is **read-only apart from IRG**. There is no add/delete, no settings
editor, no ON/OFF toggle, no scan/import/export, and no flushing/blow-out
control on this screen.

### 1.3 Irrigate action

Pressing IRG does **not** start water immediately. It opens a manual-run review
sheet (`S02.IRG`). The sheet is the decision point and shows:

- the target and its hardware path (line/VC, PC);
- the flower count;
- the configured fixed manual dose, controller-computed amount and runtime cap;
- the current admission gates;
- an explicit warning that an accepted request may queue before water starts
  and that the schedule is not changed;
- `Start irrigation` (`S02.IRG.START`) and `Cancel` (`S02.IRG.CANCEL`).

The manual run:

- requests irrigation of **the commissioned target's flowers** using a
  configured fixed, bounded manual dose, independent of its automatic mode;
  it does not start a humidity campaign or use the automatic dose as a fallback;
- has no amount editor; configure the manual dose and maximum runtime in cfg;
  missing/invalid dose or runtime bound inhibits `START`;
- does **not** change the schedule, mode, flower count, or ON/OFF state;
- is one logical request per press; a double press, timeout, or browser retry
  must not create two runs (request identity/idempotency);
- is admitted by the controller; unknown or failed gates block `START` with the
  reason visible; `START` is disabled until the gates are known to pass;
- makes `Cancel` the default focus; no outside-click confirmation and no Enter
  on an unrelated field starts water.

After `START`, the sheet shows the request's accepted/queued/running status and
then the terminal outcome with the reason. `Close` (`S02.IRG.CLOSE`)
dismisses the sheet and **does not stop** the operation. The shared STOP
(`S01.NAV.STOP`) dispatches `ABORT_ALL` and is the only web stop control,
including operation detail: no active-operation stop/cancel button is offered.
The separately guarded cancellation of an exact fresh queued-only row remains
available in queue detail; it refuses an active race without converting to STOP.

IRG is disabled, with the reason kept visible, when:

- the connection is offline or the data is stale;
- the target is effectively OFF, including a VC under an OFF parent line (a
  manual run does not enable it);
- the target is already `IRRIGATING` (queue admission is an open point).

A missing dose basis, failed gate, or unknown admission does not hide the
reason: IRG still opens the review, which lists the failed/unknown gate and
keeps `START` disabled until the gate is known to pass. There is no IRG on an
item without flowers.

### 1.4 States and data rules

- **Loading** — skeleton rows; never fake devices or fabricated counts.
- **No PC / no lines** — a tree-level empty state, distinct from unknown.
- **Stale/offline** — the last-known tree stays visible and is marked stale;
  every IRG and ordinary write is disabled; safety `ABORT_ALL` dispatch remains
  available with delivery/result uncertainty shown.
- **OFF item** — the state is shown; IRG stays visible but disabled.
- **Busy/irrigating** — the target row shows `IRRIGATING`; IRG is disabled;
  progress is never fabricated, and a missing phase is unknown.
- **Review open** — review focus guards accidental starts; navigation follows
  the shared shell rules and STOP remains reachable outside modal containment.
- **Dispatch failure/unknown** — shown honestly with retry guidance; never
  presented as "watering started".
- **Unknown is not zero** — a missing amount, flower count, mode, or state is
  `—`/unknown, never substituted with 0, `ON`, or a full bar.
- **Read-only** — this screen changes only irrigation through IRG; it never
  edits configuration.

## 2. View Draft

### 2.1 Full phone view

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 11:02:41                  |
+-----------------------------------------------------------------------------+
|  Devices                                                          (scroll)  |
+-----------------------------------------------------------------------------+
|  🖥 PC-01  addr 0x10                                                        |
|  ├─ 🚰 Line 1  by-time · daily 06:30 · 12 flowers · ON      [💧 IRG]       |
|  ├─ 🚰 Line 2  VC-fed · 2 VCs                                             |
|  │   ├─ 🚰 VC-A  by-humidity 60/50 · 6 flowers · ON         [💧 IRG]       |
|  │   └─ 🚰 VC-B  by-time Mon,Wed 18:00 · 4 flowers · OFF    [💧 IRG]       |
|  ├─ 🚰 Line 3  (empty)                                                     |
|  └─ 🚰 Line 4  by-time · every 2 days 07:00 · 8 flowers · ON [💧 IRG]      |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

Line 1 and Line 4 are flower-fed and carry IRG. Line 2 is VC-fed: the line row
has no IRG, but VC-A and VC-B do. Line 3 is empty and has no IRG. VC-B's IRG is
disabled because the VC is OFF; the button remains visible because the item has
flowers. Disabled buttons are dimmed and keep an accessible reason; the sketch
cannot show the dimming.

### 2.2 Tree anatomy

```text
+-----------------------------------------------------------------------------+
|  PC (root) — no IRG                                                         |
|  ├─ flower-fed line: mode · options · N flowers · ON/OFF    [💧 IRG]       |
|  ├─ VC-fed line: N VCs — no line IRG                                       |
|  │   ├─ VC: mode · options · N flowers · ON/OFF             [💧 IRG]       |
|  │   └─ ...                                                                |
|  └─ empty line — no IRG                                                    |
+-----------------------------------------------------------------------------+
```

| Part | Role |
| --- | --- |
| PC row | Root identity; groups the four lines; no actuator |
| Line row | Usage (`flower-fed`, `VC-fed`, or `empty`), mode/options, counts, ON/OFF state |
| Flower count | Number of direct flowers (line) or flowers of a VC; a count, not a target |
| ON/OFF | Configured and effective state; parent OFF inhibits every connected VC without overwriting child enablement |
| IRG | Manual-run entry; only on a flower-fed line or a VC |
| `IRRIGATING` | Operation state on the target row when a run is active |

The tree's visual depth mirrors the configuration tree, but the control view
does not render the configuration-only `Valve`, `Settings`, or `Flowers (N)`
child rows. The owning line or VC row is the target for IRG.

### 2.3 Irrigate review

```text
+-----------------------------------------------------------------------------+
|  Irrigate Line 1 — review                                                   |
+-----------------------------------------------------------------------------+
|  Target     Line 1 · PC-01 · flower-fed · by-time daily 06:30               |
|  Flowers    12                                                              |
|  Basis      configured fixed manual dose; runtime cap 120 s                 |
|  Amount     ≈ 600 ml (controller-computed)                                  |
|  Gates      ✔ connected · ✔ ON · ✔ ready · tank 4.2 L                      |
|                                                                             |
|  ⚠ Requests bounded irrigation; may queue. Schedule unchanged.              |
+-----------------------------------------------------------------------------+
|  [Cancel]                                          [Start irrigation]       |
+-----------------------------------------------------------------------------+
```

After `Start irrigation`, the same sheet becomes a progress/result view:

```text
+-----------------------------------------------------------------------------+
|  Irrigate Line 1 — running                                                  |
+-----------------------------------------------------------------------------+
|  Target     Line 1 · PC-01 · 12 flowers                                     |
|  Request    operation #812 · accepted                                       |
|  Phase      running · started 09:41:30                                      |
|                                                                             |
|  [Close]                                                                    |
+-----------------------------------------------------------------------------+
```

`Close` only dismisses the sheet; it never claims completion and never stops
the run. `Cancel` on the review closes it without dispatching anything.

### 2.4 States

- **No selection / no tree** — the panel shows an empty state ("no connected
  PC") rather than an empty box.
- **Stale/offline** — the tree is kept and marked stale; IRG is disabled; the
  top bar carries the authoritative connection state.
- **OFF target** — the row shows `OFF`; the IRG remains but is disabled with
  the reason.
- **Irrigating** — the target row shows `IRRIGATING`; IRG is disabled; the
  shared STOP stays available.
- **Gate failure** — the review lists the failed gate and disables `START`; a
  retry is explicit, never automatic.
- **Dispatch unknown** — the result says unknown, with safety guidance; it
  never says the water is running.

## 3. Detailed Description

### 3.1 Identifier Index

| ID | Element | Type | Notes |
| --- | --- | --- | --- |
| `S02.VIW` | Control view content | Region | Between the shared shell bands |
| `S02.TREE` | Control device tree | Region (scroll) | Read-only PC / line / VC hierarchy |
| `S02.TREE.PC` | PC root row | Row | Address/identity; exactly four lines |
| `S02.TREE.LINE` | Hydraulic line row | Repeated row | Stable commissioned PC/line identity; local label `line-1` … `line-4` |
| `S02.TREE.LINE.NAME` | Line name | Text | `Line 1` … `Line 4` |
| `S02.TREE.LINE.MODE` | Line usage/mode | Text | `by-time` summary; `VC-fed`; `(empty)` |
| `S02.TREE.LINE.FLOWERS` | Direct flower count | Text | `N flowers` on a flower-fed line |
| `S02.TREE.LINE.ONOFF` | Line ON/OFF state | Status text | `ON` / `OFF`; not a button |
| `S02.TREE.LINE.IRG` | Line IRG button | Button | Flower-fed line only; instance identity includes commissioned PC and zone |
| `S02.TREE.VC` | VC row | Repeated row | Under a VC-fed line; stable commissioned zone/binding identity, address is a label |
| `S02.TREE.VC.ADDR` | VC address/identity | Text | e.g. `VC-A · 0x21` |
| `S02.TREE.VC.MODE` | VC mode/options | Text | `by-time` or `by-humidity` summary |
| `S02.TREE.VC.FLOWERS` | VC flower count | Text | 1..N |
| `S02.TREE.VC.ONOFF` | VC ON/OFF state | Status text | `ON` / `OFF`; not a button |
| `S02.TREE.VC.IRG` | VC IRG button | Button | Instance identity includes commissioned PC, zone and binding, not address alone |
| `S02.TREE.IRG` | IRG buttons (all) | Repeated button | Generic role; one per flower-bearing item |
| `S02.TREE.IRRIGATING` | Irrigating state | Status text | On the target row; sourced from the operation |
| `S02.TREE.STATE` | Tree state banner | Banner | Stale/offline/loading/empty |
| `S02.TREE.EMPTY` | Empty tree | Text | No connected PC or no lines |
| `S02.IRG` | Irrigate review sheet | Dialog/sheet | Manual-run review for one target |
| `S02.IRG.TARGET` | Target summary | Text | Line/VC, PC, usage, mode |
| `S02.IRG.FLOWERS` | Flower count | Text | Number of flowers in the target |
| `S02.IRG.BASIS` | Dose basis | Text | Configured fixed manual dose and runtime cap; independent of automatic mode |
| `S02.IRG.AMOUNT` | Requested amount | Text | Controller-computed; unknown allowed |
| `S02.IRG.GATES` | Admission gates | Status list | Connection, ON, readiness, tank/budget |
| `S02.IRG.WARN` | Effect warning | Text | Requests irrigation; may queue; schedule unchanged |
| `S02.IRG.START` | Start irrigation | Button | Disabled unless gates pass; no double dispatch |
| `S02.IRG.CANCEL` | Cancel | Button | Default focus; dispatch-free |
| `S02.IRG.PROGRESS` | Progress | Status | Accepted / queued / running |
| `S02.IRG.RESULT` | Result | Status | Completed / rejected / cancelled / aborted / expired / skipped / failed; unknown pending reconciliation |
| `S02.IRG.CLOSE` | Close | Button | Dismisses; does not stop |
| `S02.IRG.ERROR` | Dispatch error | Text | Failure/unknown, with retry guidance |

### 3.2 Functionality Features

| ID | Feature | Trigger | Behavior |
| --- | --- | --- | --- |
| `S02.TREE.F1` | Device hierarchy | Screen load / topology update | Renders PC, four lines, flower counts or VCs in the cfg tree order |
| `S02.TREE.F2` | Shared-shell reuse | Screen entry | Uses `S01.HDR` and `S01.NAV` unchanged; `S01.NAV.CONTROL` active |
| `S02.TREE.F3` | IRG eligibility | Row render | IRG only on a flower-fed line and each VC; never on PC, VC-fed line, empty line, or count |
| `S02.TREE.F4` | Read-only tree | Any row interaction | No ON/OFF, settings, add/delete, scan, import/export or flushing command |
| `S02.TREE.F5` | Open review | IRG click | Opens `S02.IRG` for that item; does not dispatch water |
| `S02.TREE.F6` | Target identity | Review open | Carries a stable line/VC target, not a row index |
| `S02.TREE.F7` | Disabled IRG | Offline/stale/OFF/irrigating | Keeps the button visible with an accessible reason; dispatches nothing |
| `S02.TREE.F8` | Irrigating state | Operation update | Marks the target row; disables IRG; never fabricates phase/progress |
| `S02.IRG.F1` | Review summary | Sheet open | Shows target, flowers, dose basis, amount, gates and warning |
| `S02.IRG.F2` | Gate enforcement | Gate update | `START` enabled only when all required gates are known to pass |
| `S02.IRG.F3` | One logical start | START click/retry | Idempotent request; double press or retry does not create a second run |
| `S02.IRG.F4` | Progress/result | Operation update | Shows accepted/queued/running and all terminal outcomes; unknown stays pending reconciliation |
| `S02.IRG.F5` | Cancel/close | Cancel or Close | Cancel dispatches nothing; Close dismisses and does not stop |
| `S02.IRG.F6` | No configuration change | Any IRG flow | Never changes schedule, mode, flower count, ON/OFF or binding |

### 3.3 Tree Detail

- **Root** — `S02.TREE.PC` shows the connected PC's address/identity and groups
  exactly four lines. The root has no IRG.
- **Line usage** — a line is flower-fed (1..N direct flowers, by-time only) or
  VC-fed (1..N VCs, no direct flowers), never both; an empty line has neither.
- **Flower-fed line** — shows its direct flower count, its by-time option
  summary, its ON/OFF state, and `S02.TREE.LINE.IRG`. It has no VC children.
- **VC-fed line** — shows its VC count and no direct flowers; the line row has
  no IRG and no line mode/options. Each VC carries them.
- **VC** — shows address/identity, mode (`By time` or `By humidity`) with
  options, 1..N flowers, ON/OFF state, and `S02.TREE.VC.IRG`.
- **Flower counts** — a number on the owning line/VC. There are no per-flower
  nodes and no per-flower settings; a count is not a target and has no IRG.
- **ON/OFF** — read-only configured enablement and effective eligibility. A VC
  is effectively OFF whenever its parent line is OFF, while its configured
  enablement is preserved and shown separately (for example `configured ON,
  effective OFF: parent line OFF`). OFF stops active affected work and cancels
  queued affected work; ON never clears abort/fault, rearms, or directly
  dispatches a run. This screen never toggles it.
- **IRG** — one canonical button per commissioned flower-bearing target. It
  requests that zone's flowers and complete bound outlet set, not unrelated
  siblings. Grouped lines reference the one shared target rather than gaining
  independent starts.
- **No PC-wide or line-wide "irrigate all"** — a VC-fed line row and the PC
  have no IRG. This avoids an unintended cascade across VCs/lines.
- **Ordering and identity** — lines keep the controller's `Line 1` … `Line 4`
  order; VCs are ordered by address. Commands use stable commissioned zone and
  binding identities including the owning PC, not row indices or mutable
  addresses alone; rebinding is a reviewed cfg edit, never a discovery effect.
- **Scrolling** — the tree scrolls independently; the shell stays fixed. Long
  line/VC labels are truncated visibly with the full value in the accessible
  label, never silently hidden.
- **Empty and unknown** — no connected PC shows the tree empty state; a line
  with no usage shows `(empty)`; a missing mode/count/state is unknown, not
  fabricated.

### 3.4 IRG Action Detail

| ID | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- |
| `S02.TREE.LINE.IRG` | `[💧 IRG]` | Manual-run entry for a flower-fed line | Enabled / disabled | Opens the review | Disabled offline/stale/OFF/irrigating; opens when gates/dose fail to show the reason |
| `S02.TREE.VC.IRG` | `[💧 IRG]` | Manual-run entry for a VC | Enabled / disabled | Opens the review | Disabled offline/stale/OFF/irrigating; opens when gates/dose fail to show the reason |
| `S02.IRG.TARGET` | `Line 1 · PC-01 · flower-fed` | Stable target identity and path | Text | States what will be irrigated | Never inferred from the current row index |
| `S02.IRG.FLOWERS` | `12` | Flower/plant count of the target, not number of grouped PC outlets | Number or unknown | Dose basis where manual policy is per-plant; outlet set shown separately in target path | Unknown required basis blocks `START` |
| `S02.IRG.BASIS` | `fixed manual dose; cap 120 s` | Manual policy independent of automatic mode | Text or unknown | Shows fixed bounded dose and runtime cap, no editor | Missing/invalid dose or cap blocks START |
| `S02.IRG.AMOUNT` | `≈ 600 ml` | Controller-computed request | Known / unknown | Shows the bounded requested volume | Unknown blocks `START` |
| `S02.IRG.GATES` | `✔ connected · ✔ ON · ✔ ready` | Admission summary | Pass / fail / unknown | Explains admission | Any fail/unknown disables `START` |
| `S02.IRG.WARN` | `Requests irrigation; may queue` | Effect warning | Static | Acceptance is not water flow | Always shown before `START` |
| `S02.IRG.START` | `[Start irrigation]` | Dispatch the manual run | Enabled / disabled | Sends one idempotent request | Only when gates and amount are known to pass |
| `S02.IRG.CANCEL` | `[Cancel]` | Dismiss | Enabled | Closes without dispatch | Default focus; no side effect |
| `S02.IRG.PROGRESS` | `accepted` / `running` | Operation phase | Accepted / queued / running | Tracks the request | Missing phase is unknown |
| `S02.IRG.RESULT` | `completed` / `aborted` | Operation outcome | Completed / rejected / cancelled / aborted / expired / skipped / failed; unknown pending | Reports reason and evidence | Never claims physical delivery from dispatch alone |
| `S02.IRG.CLOSE` | `[Close]` | Dismiss | Enabled | Closes the sheet | Does not stop the operation |
| `S02.IRG.ERROR` | `dispatch failed` | Failure/unknown | Error | Explains retry/safety guidance | No automatic retry loop |

### 3.5 Resolved Decisions And Request Lifecycle

The fixed manual-dose policy, review-before-start, parent OFF gating, preserved
child enablement, and global `ABORT_ALL`-only web stop are approved requirements,
not open alternatives. Manual admission is independent of automatic mode but
does not bypass effective OFF, disarmed authority, latched abort/fault, tank,
budget, freshness, mapping or hardware safety gates. Four lines belong to each
actual PC; grouped outlets retain their commissioned zone/binding identity.

Every Start carries one request identity, target/binding identity, configuration
revision, fixed dose and runtime bound. The controller revalidates admission at
dispatch and execution. Accepted/queued does not mean running or water delivered.
Report all controller terminal outcomes, including completed, rejected,
cancelled, aborted, expired, skipped and failed, with reasons; transport unknown
is not a terminal outcome. Keep unresolved requests pending across close/reopen,
reconnect and reload; reconcile by request/operation
identity before retrying. Any retry of that logical request reuses its identity;
never automatically enqueue a new run after timeout or reconnect. Cancel before
Start is dispatch-free; Close after Start only dismisses. STOP remains accessible
through every review/progress/error state, even offline, with no local stop.

### 3.6 Open Points

| Label | Question | Tentative treatment |
| --- | --- | --- |
| 02-OP1 | Resolved: review before start. | IRG opens the review; no direct start. |
| 02-OP2 | Resolved: manual dose. | Fixed bounded configured manual dose independent of automatic mode; no amount editor; missing dose/runtime inhibits Start. |
| 02-OP3 | Resolved: manual authority. | No effective-OFF or safety/arming override; automatic mode does not select the manual policy. |
| 02-OP4 | Controller queue/concurrency capacity for other targets. | Disable IRG on the active target; other targets use explicit controller admission/capability gates. If accepted/queued, show that phase, not running; unknown capacity never authorizes speculative dispatch. |
| 02-OP5 | Resolved: IRG placement. | Only flower-bearing line/VC targets have IRG, not PC or VC-fed line. |
| 02-OP6 | Does "IRG" need a full word (for example `Irrigate`) for clarity/localization? | Use the compact `IRG` label with the water icon and an accessible "Irrigate flowers of <target>" name; confirm the label and translation. |
| 02-OP7 | Resolved: web stop scope. | Shared STOP dispatching ABORT_ALL is the only web stop; operation details have no exact-operation stop button. |
| 02-OP8 | Resolved: control tree depth. | Hide cfg-only Valve/Settings/Flowers child rows; counts stay inline. |
| 02-OP9 | Operation API, reconciliation storage and retention details. | Use the W10 record and lifecycle in §3.5; implementation must supply identity lookup and retained outcomes, never infer completion from elapsed time. |
| 02-OP10 | Resolved: numbering. | 01 main, 02 control, 03 status, 04 cfg, 05 logs, 06 history. |

## 4. Full Screen Examples

Complete phone screens combining the shared top bar (`S01.HDR`), the control
tree (`S02.TREE`), and the shared bottom navigation (`S01.NAV`) with its
emergency-stop control and the `control` button active. Icons and frame
alignment are illustrative.

### 4.1 Normal operation — connected tree with IRG buttons

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 11:02:41                  |
+-----------------------------------------------------------------------------+
|  Devices                                                          (scroll)  |
+-----------------------------------------------------------------------------+
|  🖥 PC-01  addr 0x10                                                        |
|  ├─ 🚰 Line 1  by-time · daily 06:30 · 12 flowers · ON      [💧 IRG]       |
|  ├─ 🚰 Line 2  VC-fed · 2 VCs                                             |
|  │   ├─ 🚰 VC-A  by-humidity 60/50 · 6 flowers · ON         [💧 IRG]       |
|  │   └─ 🚰 VC-B  by-time Mon,Wed 18:00 · 4 flowers · OFF    [💧 IRG]       |
|  ├─ 🚰 Line 3  (empty)                                                     |
|  └─ 🚰 Line 4  by-time · every 2 days 07:00 · 8 flowers · ON [💧 IRG]      |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

Line 2's VCs are individually targetable; the line itself is not. VC-B's IRG
is disabled because the VC is OFF. Line 3 has no flowers and no IRG. The PC has
no IRG.

### 4.2 Irrigate review — start confirmed by gates

```text
+-----------------------------------------------------------------------------+
|  Irrigate Line 1 — review                                                   |
+-----------------------------------------------------------------------------+
|  Target     Line 1 · PC-01 · flower-fed · by-time daily 06:30               |
|  Flowers    12                                                              |
|  Basis      configured fixed manual dose; runtime cap 120 s                 |
|  Amount     ≈ 600 ml (controller-computed)                                  |
|  Gates      ✔ connected · ✔ ON · ✔ ready · tank 4.2 L                      |
|                                                                             |
|  ⚠ Requests bounded irrigation; may queue. Schedule unchanged.              |
+-----------------------------------------------------------------------------+
|  [Cancel]                                          [Start irrigation]       |
+-----------------------------------------------------------------------------+
```

`Cancel` is the default focus. `Start irrigation` dispatches one logical manual
run and then shows progress/result; it is disabled when any gate is failed or
unknown.

### 4.3 Disconnected — tree retained, IRG disabled

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✖ Disconnected   🤖 ⚠ UNK   🕒 2026-12-06 11:02:41             |
+-----------------------------------------------------------------------------+
|  ⚠ Stale — last update 2 min ago · irrigation disabled                     |
+-----------------------------------------------------------------------------+
|  🖥 PC-01  addr 0x10                                                        |
|  ├─ 🚰 Line 1  by-time · daily 06:30 · 12 flowers · ON      [💧 IRG]       |
|  ├─ 🚰 Line 2  VC-fed · 2 VCs                                             |
|  │   ├─ 🚰 VC-A  by-humidity 60/50 · 6 flowers · ON         [💧 IRG]       |
|  │   └─ 🚰 VC-B  by-time Mon,Wed 18:00 · 4 flowers · OFF    [💧 IRG]       |
|  ├─ 🚰 Line 3  (empty)                                                     |
|  └─ 🚰 Line 4  by-time · every 2 days 07:00 · 8 flowers · ON [💧 IRG]      |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

The tree keeps its last known structure with the stale banner; every IRG is
disabled and its accessible reason is "offline/stale". The shell STOP remains
available.

### 4.4 Irrigating — target marked, duplicate start disabled

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ IRR   🕒 2026-12-06 11:02:41                  |
+-----------------------------------------------------------------------------+
|  Devices                                                          (scroll)  |
+-----------------------------------------------------------------------------+
|  🖥 PC-01  addr 0x10                                                        |
|  ├─ 🚰 Line 1  by-time · daily 06:30 · 12 flowers · ON      [💧 IRG]       |
|  │      IRRIGATING · operation #812 · running                              |
|  ├─ 🚰 Line 2  VC-fed · 2 VCs                                             |
|  │   ├─ 🚰 VC-A  by-humidity 60/50 · 6 flowers · ON         [💧 IRG]       |
|  │   └─ 🚰 VC-B  by-time Mon,Wed 18:00 · 4 flowers · OFF    [💧 IRG]       |
|  ├─ 🚰 Line 3  (empty)                                                     |
|  └─ 🚰 Line 4  by-time · every 2 days 07:00 · 8 flowers · ON [💧 IRG]      |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

While Line 1 is irrigating, its IRG is disabled to prevent a duplicate run.
Other targets remain visible; their admission while a run is active depends on
reported controller queue/concurrency capability. Unknown admission blocks Start.
The shared STOP is the only web stop control.
