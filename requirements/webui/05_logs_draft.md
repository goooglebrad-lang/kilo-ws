# 05. Logs Screen — Indices And Detailed Event Log (Draft)

Status: **draft design, not implementation evidence**. This document is a
per-screen UI draft that elaborates the product web UI at the control level. It
inherits the interaction contract, ID rules and state/evidence model from
`requirements/webui/screen-specification.md`. All sketches are ASCII/Unicode
schematics, not pixel-perfect artwork. Unicode icons are illustrative glyphs
that production may render with an icon font or SVG; some glyphs render
double-width, so frame alignment in the sketches is approximate. State names,
values and readings are illustrative, never fabricated live data.

Screen 05 is the **logs screen**, opened from the main screen's `logs` button
(`S01.NAV.LOGS`). It reuses the same top status bar (`S01.HDR`) and bottom
navigation (`S01.NAV`) as screen 01; those shared shell regions are defined in
`01_main_draft.md` and are not redefined here.

The main content has two parts:

1. a compact row of **five log summary indices** (`S05.LOG.IDX`): events,
   irrigation, valves, tests, and failures;
2. a scrollable **detailed event log** (`S05.LOG`): the same information as the
   main screen's irrigating-events list (`S01.EVT`) plus event category, source,
   and detail, newest first and read-only.

Traceability: the detailed log refines `S01.EVT` and the recent-log projection
`W05.log`, and follows the retained-record, coverage and cursor-paging rules of
`W16.rows`, `W16.coverage` and `W16.more`. Failure events correspond to
`W12`/`W13` records, test steps to `W19`, and irrigation/valve operations to
`W09`/`W10`.

## 1. Common Description

### 1.1 Shared top bar and bottom navigation

Screen 05 uses the **same top status bar** (`S01.HDR`) and **same bottom
navigation** (`S01.NAV`) as screen 01, unchanged:

- The top bar keeps the four facts — system identity (`S01.HDR.BRAND`), Web UI
  connection (`S01.HDR.CONN`), controlled-system status (`S01.HDR.SYS`), and
  system date/time (`S01.HDR.DATETIME`). See `01_main_draft.md` §3.3.
- The bottom navigation keeps the order `control | status | cfg | logs |
  history | debug | STOP` with the emergency-stop control at the right end. See
  `01_main_draft.md` §3.6.
- On this screen the `logs` button (`S01.NAV.LOGS`) carries the active indicator
  (`S01.NAV.ACTIVE`); exactly one section button is active, and the active state
  is never shown on `S01.NAV.STOP`.
- Navigation, offline behavior and the emergency stop behave exactly as on
  screen 01; this screen adds no shell behavior.

### 1.2 Five log summary indices

Between the shared top bar and the event list, the main content starts with
exactly **five read-only log summary indices** (`S05.LOG.IDX`) in a fixed order:

1. **Events** (`S05.LOG.IDX.EVENTS`) — how many events are in the loaded scope,
   with the covered time range as secondary text.
2. **Irrigation** (`S05.LOG.IDX.IRRIGATION`) — irrigation runs in the loaded
   scope, with the measured water they recorded.
3. **Valves** (`S05.LOG.IDX.VALVES`) — valve open and close actions in the
   loaded scope.
4. **Tests** (`S05.LOG.IDX.TESTS`) — test step events in the loaded scope, with
   the failed-step count.
5. **Failures** (`S05.LOG.IDX.FAILURES`) — events with `FAILED` status in the
   loaded scope, with the warning count as secondary text.

The cards summarize the events **currently loaded in the list**, and the scope
label (`S05.LOG.SCOPE`) states this explicitly. Counts and totals are derived
from the loaded records; a value that cannot be derived is shown as unknown, not
zero. If the service later exposes scoped retention counts, the cards may use
them only with the same explicit scope labeling.

The five cards are read-only and issue no command. On a wide phone they fit one
row; on a narrow phone they wrap into two rows in the same fixed order (the
first three on the first row, the last two on the second row).

### 1.3 Detailed event log

Below the indices, the main content is a **scrollable detailed event log**
(`S05.LOG`): one row per event (`S05.LOG.ROW`), newest first, read-only. Each
row keeps the five fields of the main screen's event list and adds three more:

1. **Date and time** (`S05.LOG.ROW.TIME`) — controller time when the event was
   recorded.
2. **Status** (`S05.LOG.ROW.STATUS`) — `OK`, `WARN`, or `FAILED`, with icon and
   word.
3. **Event** (`S05.LOG.ROW.EVENT`) — a specific event name such as `Irrigation
   started`, `Irrigation stopped`, `Valve opened`, `Valve closed`, `Test step`,
   or `Failure raised`; more specific than the main screen's short `Irrigation`
   label.
4. **Category** (`S05.LOG.ROW.CATEGORY`) — `Irrigation`, `Valve`, `Test`,
   `Failure`, or `System`.
5. **Source** (`S05.LOG.ROW.SOURCE`) — `Automatic`, `Manual`, `Test`, or
   `System`; this is how manual and automatic irrigation are distinguished.
6. **Target** (`S05.LOG.ROW.TARGET`) — the line, VC, valve, or device the event
   concerns.
7. **Detail** (`S05.LOG.ROW.DETAIL`) — structured supporting text such as the
   step number, stop reason, duration, error code, or requested/measured volume.
8. **Water** (`S05.LOG.ROW.WATER`) — the recorded water volume for irrigation
   events, or `—` when the event has no water amount.

The event category, source, and detail supplement the main screen's fields; the
five original fields keep their meaning:

| Main screen field (`S01.EVT`) | Logs screen field (`S05.LOG`) | Difference |
| --- | --- | --- |
| `S01.EVT.ROW.TIME` | `S05.LOG.ROW.TIME` | Same controller timestamp role |
| `S01.EVT.ROW.TEXT` | `S05.LOG.ROW.EVENT` | More specific event name |
| `S01.EVT.ROW.TARGET` | `S05.LOG.ROW.TARGET` | Same target role |
| `S01.EVT.ROW.WATER` | `S05.LOG.ROW.WATER` | Same recorded-volume role |
| `S01.EVT.ROW.STATUS` | `S05.LOG.ROW.STATUS` | Same `OK`/`WARN`/`FAILED` vocabulary |
| — (not shown) | `S05.LOG.ROW.CATEGORY` | New: event category |
| — (not shown) | `S05.LOG.ROW.SOURCE` | New: manual/automatic/test/system |
| — (not shown) | `S05.LOG.ROW.DETAIL` | New: step, reason, code, duration |

The list is read-only: it never starts, stops, or acknowledges anything. The
emergency stop remains on the shared bottom navigation, not in the log.

### 1.4 Event vocabulary and detail

The log records detailed operation and diagnostic events, grouped by category:

- **Irrigation** — events for an irrigation run: requested, started, stopped,
  and completed, with the stop reason (`completed`, `manual stop`, `aborted`,
  `failure`), duration, and requested versus measured water.
- **Valve** — `Valve opened` and `Valve closed`, with the valve/line/VC target
  and the trigger (`irrigation start`, `irrigation stop`, `test`, `manual`).
- **Test** — events from a system check: test started, each test step, step
  passed/failed, and test completed/failed, with the step index and reading
  (for example, a pressure below the expected threshold).
- **Failure** — a raised or cleared failure event, with its code, severity, and
  affected device.
- **System** — controller/self events such as mode changes, when the controller
  records them.

The **source** field distinguishes the trigger, so manual and automatic
irrigation appear as the same irrigation event with different source values
rather than as unrelated event types:

| Source | Meaning |
| --- | --- |
| `Automatic` | Triggered by the schedule or automatic policy |
| `Manual` | Triggered by an operator action |
| `Test` | Produced by a system check |
| `System` | Produced by the controller itself |

The exact event names, codes, and which events the controller actually records
are controller/service-owned and are listed as an open point; the catalog below
is illustrative, not a naming authority.

### 1.5 Read-only, states, and data rules

- **Read-only** — the log and its indices never issue commands. Only the shared
  navigation and the shared emergency stop are interactive.
- **Controller time** — every timestamp comes from the event record, never the
  client clock; an invalid or missing controller clock is labeled, and the
  record is not presented as current.
- **Newest first** — the list is ordered newest first with a stable event
  identity. Server order is authoritative; the UI does not re-sort by field.
- **Paging** — the list is cursor-paged. `Load older` requests the next page; the
  UI stops at the end of retention, never duplicates or drops boundary records,
  and keeps a failed page retryable.
- **Stale/offline** — the last known rows remain visible with an explicit stale
  marker; `Load older` is disabled, and stale values are never presented as
  current.
- **Unknown is not zero** — a missing time, target, water amount, or count is
  shown as unknown/`—`, never as zero or as invented hardware.
- **New events while reading** — arriving events do not move the reader's
  position; a `new events` marker appears at the top and reveals them when
  activated.
- **No filters, search, or export in this draft** — this screen shows the event
  list itself. Filtering and export are part of the retained-history contract
  (`W16.filters`, `W16.export`); whether the logs screen gains filters is an open
  point.

## 2. View Draft

### 2.1 Full phone view

Phone web UI, connected, with mixed detailed events. The five index cards are
pinned above the scrollable event list; the bottom navigation is active on
`logs`.

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 05:41:35                  |
+-----------------------------------------------------------------------------+
|  Events            |  Irrigation          |  Valves                          |
|  128 loaded        |  9 runs · 1.8 L      |  21 opened · 20 closed           |
|  · 05:12 → 05:41   |                      |                                  |
+--------------------+----------------------+---------------------------------+
|  Tests             |  Failures                                                 |
|  12 steps · 1 fail |  1 failed · 3 warnings                                    |
+-----------------------------------------------------------------------------+
|  Scope: loaded events · coverage 2026-12-06 05:12 → 05:41                   |
+-----------------------------------------------------------------------------+
|  05:39:12  ✔ OK   Irrigation started                                        |
|  Irrigation · Automatic · line 1 V01 · 250 ml                               |
|  detail: schedule "daily 05:30" · step 1/4                                  |
+-----------------------------------------------------------------------------+
|  05:39:40  ✔ OK   Valve opened                                              |
|  Valve · Automatic · line 1 V01 · —                                         |
|  detail: main valve · trigger irrigation start                              |
+-----------------------------------------------------------------------------+
|  05:40:05  ⚠ WARN Test step                                                  |
|  Test · Test · line 1 V01 · —                                               |
|  detail: step 2/5 "pressure hold" · 0.8 bar, expected ≥ 1.0 bar             |
+-----------------------------------------------------------------------------+
|  05:40:31  ✖ FAILED Test step failed                                        |
|  Test · Test · line 1 V01 · —                                               |
|  detail: step 2/5 "pressure hold" · code E-204                              |
+-----------------------------------------------------------------------------+
|  05:41:02  ✔ OK   Irrigation stopped                                        |
|  Irrigation · Manual · line 1 V01 · 248 ml                                  |
|  detail: reason manual stop · duration 00:01:22                             |
+-----------------------------------------------------------------------------+
|  05:41:05  ✖ FAILED Failure raised                                          |
|  Failure · System · VC-A · —                                                |
|  detail: code E-311 · valve feedback missing · latched                      |
+-----------------------------------------------------------------------------+
|  [ 📄 Load older events ]                                                    |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | [📄logs] | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

The example shows the richer fields: a start, a valve open, test steps with
readings, a failed test step, a manual stop, and a failure. The cards summarize
only the loaded rows; the scope line says so. Values are illustrative.

### 2.2 Index card anatomy

```text
+---------------------------+---------------------------+---------------------+
|  Events                   |  Irrigation               |  Valves              |
|  128 loaded               |  9 runs · 1.8 L           |  21 opened · 20 closed |
|  · 05:12 → 05:41          |                           |                      |
+---------------------------+---------------------------+---------------------+
|  Tests                    |  Failures                                          |
|  12 steps · 1 fail        |  1 failed · 3 warnings                             |
+---------------------------+-------------------------------------------------+
```

Each card has a label, a primary value, and optional secondary text:

| Part | Role |
| --- | --- |
| Label | Fixed card name in the fixed order |
| Value | The primary count, or runs plus measured water for irrigation |
| Secondary | Time range, open/close split, failed steps, or warning count |

The cards are not buttons and have no pressed state. Missing data is `—` with a
short reason in the card, not a zero.

### 2.3 Event row anatomy

```text
+-----------------------------------------------------------------------------+
|  05:40:05  ⚠ WARN Test step                                                 |
|  Test · Test · line 1 V01 · —                                               |
|  detail: step 2/5 "pressure hold" · 0.8 bar, expected ≥ 1.0 bar             |
+-----------------------------------------------------------------------------+
```

- **First line** — `TIME`, `STATUS` (icon + word), and `EVENT`.
- **Second line** — `CATEGORY · SOURCE · TARGET · WATER`; `WATER` is `—` for
  events without a water amount.
- **Third line** — `detail:` plus `DETAIL`, shown only when the record has
  detail.

Fields wrap instead of truncating meaning; a long detail may take more than one
visual line. Unknown values are marked, and status always shows the word next to
the icon.

### 2.4 Paging, loading, empty, and stale states

- **Loading older** — a loading indicator (`S05.LOG.LOADING`) appears at the
  bottom while the next cursor page is fetched; existing rows stay in place.
- **Loaded end** — when the cursor is exhausted, the end marker
  (`S05.LOG.END`) reads that the start of the retained log was reached, with the
  coverage/retention note.
- **Page error** — a failed page shows an inline error (`S05.LOG.ERROR`) with
  `Retry`; already loaded rows are kept, and the UI never claims the load
  completed.
- **Empty log** — the empty state (`S05.LOG.EMPTY`) distinguishes "no events
  recorded" from "the query failed"; a failed query is not shown as an empty
  log.
- **Stale/offline** — a stale banner (`S05.LOG.STALE`) marks the last known
  rows; `Load older` and any refresh are disabled, and the shared top bar shows
  the connection/system state.
- **New events** — a marker (`S05.LOG.NEW`) at the top offers newly arrived
  events without moving the current scroll position.

## 3. Detailed Description

### 3.1 Identifier Index

| ID | Element | Type | Notes |
| --- | --- | --- | --- |
| `S05.LOG` | Logs content | Region | Between the shared shell bands |
| `S05.LOG.IDX` | Log summary indices | Region | Exactly five cards, fixed order |
| `S05.LOG.IDX.CARD` | Log index card | Repeated card | One card; stable identity `S05.LOG.IDX.CARD[i-events\|i-irrigation\|i-valves\|i-tests\|i-failures]` |
| `S05.LOG.IDX.EVENTS` | Events card | Card | Loaded event count and range |
| `S05.LOG.IDX.EVENTS.VALUE` | Events count | Text | Number of loaded events |
| `S05.LOG.IDX.EVENTS.SECONDARY` | Events range | Text | Covered time range |
| `S05.LOG.IDX.IRRIGATION` | Irrigation card | Card | Loaded irrigation runs and water |
| `S05.LOG.IDX.IRRIGATION.VALUE` | Irrigation runs | Text | Number of irrigation runs |
| `S05.LOG.IDX.IRRIGATION.WATER` | Irrigation water | Text | Sum of measured water in the loaded scope |
| `S05.LOG.IDX.VALVES` | Valves card | Card | Loaded valve actions |
| `S05.LOG.IDX.VALVES.VALUE` | Valve actions | Text | Opened plus closed actions |
| `S05.LOG.IDX.VALVES.SECONDARY` | Valve split | Text | Opened/closed counts |
| `S05.LOG.IDX.TESTS` | Tests card | Card | Loaded test steps and failures |
| `S05.LOG.IDX.TESTS.VALUE` | Test steps | Text | Number of test step events |
| `S05.LOG.IDX.TESTS.SECONDARY` | Failed steps | Text | Failed step count |
| `S05.LOG.IDX.FAILURES` | Failures card | Card | Loaded `FAILED` events |
| `S05.LOG.IDX.FAILURES.VALUE` | Failed events | Text | Count of `FAILED`-status events |
| `S05.LOG.IDX.FAILURES.SECONDARY` | Warnings | Text | Count of `WARN`-status events |
| `S05.LOG.SCOPE` | Scope/coverage label | Text | States that the cards summarize loaded events, with the coverage range |
| `S05.LOG.LIST` | Event log list | List (scroll) | Scrollable detailed events |
| `S05.LOG.ROW` | Event row | Repeated row | One event; stable identity `S05.LOG.ROW[e-<id>]` |
| `S05.LOG.ROW.TIME` | Event date/time | Text | Controller record time |
| `S05.LOG.ROW.STATUS` | Event status | Status text/icon | `OK` / `WARN` / `FAILED` |
| `S05.LOG.ROW.EVENT` | Event name | Text | Specific event name |
| `S05.LOG.ROW.CATEGORY` | Event category | Text | `Irrigation` / `Valve` / `Test` / `Failure` / `System` |
| `S05.LOG.ROW.SOURCE` | Event source | Text | `Automatic` / `Manual` / `Test` / `System` |
| `S05.LOG.ROW.TARGET` | Event target | Text | Line/VC/valve/device |
| `S05.LOG.ROW.DETAIL` | Event detail | Text | Step, reason, duration, code, readings |
| `S05.LOG.ROW.WATER` | Event water | Text | Recorded volume or `—` |
| `S05.LOG.EMPTY` | Empty state | Text | No events versus failed query |
| `S05.LOG.LOADING` | Loading indicator | Indicator | Older page in flight |
| `S05.LOG.LOAD-OLDER` | Load older | Button | Next cursor page |
| `S05.LOG.END` | End marker | Text | Start of retained log |
| `S05.LOG.ERROR` | Page error | Text/action | Inline failure with retry |
| `S05.LOG.NEW` | New events marker | Button/marker | Reveals arrived events without jumping |
| `S05.LOG.STALE` | Stale banner | Banner | Last known rows, disabled paging |

### 3.2 Functionality Features

| ID | Feature | Trigger | Behavior |
| --- | --- | --- | --- |
| `S05.LOG.IDX.F1` | Five-index display | Screen load / list update | Renders exactly five cards in fixed order: events, irrigation, valves, tests, failures |
| `S05.LOG.IDX.F2` | Loaded-scope aggregation | List update | Derives each card from the loaded records and labels the scope and coverage |
| `S05.LOG.IDX.F3` | Card fields | Per card | Shows label, primary value, and secondary text; unknown when not derivable |
| `S05.LOG.IDX.F4` | Read-only indices | Any change | Cards never issue commands |
| `S05.LOG.F1` | Detailed list display | Screen load / update | Renders detailed events newest-first in a scrollable list |
| `S05.LOG.F2` | Detailed row fields | Per row | Shows time, status, event, category, source, target, detail, and water |
| `S05.LOG.F3` | Main-screen field continuity | Per row | Keeps the five `S01.EVT` fields with the same meaning |
| `S05.LOG.F4` | Status vocabulary | Per row | Renders `OK`/`WARN`/`FAILED` with icon + word; the word is authoritative |
| `S05.LOG.F5` | Cursor paging | Load older / scroll | Continuation by cursor; no duplicates or drops; explicit end/error |
| `S05.LOG.F6` | Read-only log | Any change | The list never issues a command |
| `S05.LOG.F7` | Stale/offline handling | Age change / disconnect | Keeps last known rows with stale marker; disables paging |
| `S05.LOG.F8` | Unknown handling | Missing record field | Marks unknown values; never fabricates or substitutes zero |
| `S05.LOG.F9` | New-event marker | Arrival while reading | Shows a new-events marker without moving the reader |
| `S05.LOG.F10` | Shared-shell reuse | Screen entry | Uses `S01.HDR` and `S01.NAV` unchanged; `S01.NAV.LOGS` becomes active |

### 3.3 Log Summary Indices Detail

| ID | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- |
| `S05.LOG.IDX.EVENTS` | `Events` · `128 loaded` · `05:12 → 05:41` | Loaded event count and range | Count or unknown | Shows how many events are loaded and over what range | Unknown when the list is empty or not loaded; not lifetime total |
| `S05.LOG.IDX.IRRIGATION` | `Irrigation` · `9 runs · 1.8 L` | Loaded irrigation runs and measured water | Runs/water or unknown | Summarizes irrigation activity in the loaded scope | Water excludes unknown amounts; unknown shown as `—` |
| `S05.LOG.IDX.VALVES` | `Valves` · `21 opened · 20 closed` | Loaded valve open/close events | Counts or unknown | Summarizes valve actions in the loaded scope | Unknown when no valve events are loaded; not live valve state |
| `S05.LOG.IDX.TESTS` | `Tests` · `12 steps · 1 fail` | Loaded test step events and failures | Steps/failures or unknown | Summarizes test activity in the loaded scope | Unknown when no test events are loaded |
| `S05.LOG.IDX.FAILURES` | `Failures` · `1 failed · 3 warnings` | Loaded `FAILED`/`WARN` events | Counts or unknown | Summarizes problems in the loaded scope | No zero from a failed query; stale scope labeled |

### 3.4 Detailed Event Log Detail

| ID | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- |
| `S05.LOG.ROW.TIME` | `2026-12-06 05:40:05` | Event record controller time | Timestamp or unknown | When the event occurred | Unknown/stale marked; never client clock |
| `S05.LOG.ROW.STATUS` | `✔ OK` / `⚠ WARN` / `✖ FAILED` | Event outcome/severity | OK / WARN / FAILED | Shows the result | Icon + word; no color-only meaning |
| `S05.LOG.ROW.EVENT` | `Irrigation started`, `Valve opened`, `Test step`, `Failure raised` | Event type label | Text or unknown | Names the detailed event | Unknown label shown as-is |
| `S05.LOG.ROW.CATEGORY` | `Irrigation` / `Valve` / `Test` / `Failure` / `System` | Record category | Known category or unknown | Groups the event | Unknown category not guessed |
| `S05.LOG.ROW.SOURCE` | `Automatic` / `Manual` / `Test` / `System` | Trigger/actor | Known source or unknown | Distinguishes manual from automatic | Unknown source not inferred from category |
| `S05.LOG.ROW.TARGET` | `line 1 V01` / `VC-A` | Recorded target | Target or unknown | Identifies the affected line/VC/valve/device | Unknown when the record lacks it |
| `S05.LOG.ROW.DETAIL` | `step 2/5 · code E-204` | Structured record detail | Text or absent | Adds the step, reason, code, duration, readings | Hidden when absent; never synthesized |
| `S05.LOG.ROW.WATER` | `248 ml` or `—` | Recorded water volume | Value + unit, `—`, or unknown | Water used by an irrigation event | `—` for non-irrigation; unknown is not zero |

### 3.5 Event Vocabulary Catalog

The catalog is illustrative; the controller/service owns the final event names,
codes, and recorded fields.

| Category | Event | Source(s) | Detail carried |
| --- | --- | --- | --- |
| Irrigation | `Irrigation requested` | Automatic, Manual | Trigger, target, requested volume |
| Irrigation | `Irrigation started` | Automatic, Manual | Target, mode, schedule/trigger |
| Irrigation | `Irrigation stopped` | Manual, System, Failure | Reason, duration, measured water |
| Irrigation | `Irrigation completed` | Automatic, Manual | Duration, requested versus measured |
| Valve | `Valve opened` | Automatic, Manual, Test | Valve, target, trigger |
| Valve | `Valve closed` | Automatic, Manual, Test | Valve, target, reason |
| Test | `Test started` | Test | Test identity, scope |
| Test | `Test step` | Test | Step index, name, reading |
| Test | `Test step passed` | Test | Step, reading |
| Test | `Test step failed` | Test | Step, reading, error code |
| Test | `Test completed` / `Test failed` | Test | Result, duration |
| Failure | `Failure raised` | System, Test | Code, severity, device |
| Failure | `Failure cleared` | System | Code, recovery |
| System | `Mode changed` | Manual, System | Previous and new mode |

### 3.6 Open Points

| Label | Question | Tentative treatment |
| --- | --- | --- |
| 05-OP1 | Are the five indices the intended set and wording (events, irrigation, valves, tests, failures)? | Use exactly these five read-only cards until the user confirms or replaces them. |
| 05-OP2 | Do the indices summarize the loaded window, a fixed period (for example today), or service-provided retained counts? | Summarize the loaded rows and label the scope explicitly; switch to scoped counts only if the service provides them. |
| 05-OP3 | How should five cards lay out at the narrowest phone width? | Use one row when width permits, otherwise two rows (3 + 2) in the fixed order; confirm with the rendered layout. |
| 05-OP4 | What are the exact event names, categories, sources, codes, and recorded fields? | Treat the catalog as illustrative; map the real controller/service vocabulary before implementation. |
| 05-OP5 | What are the retention window, page size, cursor semantics, and eviction behavior? | Follow `W16.coverage`/`W16.more`; stop at the retained start and label coverage; never invent a retention promise. |
| 05-OP6 | Should new events prepend automatically or wait behind a new-events marker? | Keep the reader's position and show a marker; confirm live-update behavior. |
| 05-OP7 | Does the logs screen need category/status/time filters or search? | No filters in this draft; filtering/export belong to the retained-history contract (`W16`) until specified otherwise. |
| 05-OP8 | How do log rows link to operation, fault, or test detail (W10/W13/W19)? | This draft is a read-only list with no row action; add reviewed links only when the detail screens are specified. |
| 05-OP9 | What timestamp format, timezone, and clock-invalid labeling apply? | Use controller time with an explicit timezone; label invalid/stale records; never use the client clock. |
| 05-OP10 | The numbering map is now 01 main, 02 control, 03 status, 04 configuration, 05 logs; confirm it. | Keep `05`; the earlier missing-`03` gap is resolved by the control (02) and status (03) drafts. |
| 05-OP11 | Are valve events requested-state or reported-state (command echo versus actual movement)? | Keep the event's own wording/reading; do not present a command echo as verified movement. |
| 05-OP12 | Does the logs screen overlap the History screen, and which one owns export? | Logs shows the event list; History is the parameter graph/current-values view; export/usage is not defined in these drafts. |

## 4. Full Screen Examples

### 4.1 Normal operation — connected, mixed events

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 05:41:35                  |
+-----------------------------------------------------------------------------+
|  Events            |  Irrigation          |  Valves                          |
|  128 loaded        |  9 runs · 1.8 L      |  21 opened · 20 closed           |
|  · 05:12 → 05:41   |                      |                                  |
+--------------------+----------------------+---------------------------------+
|  Tests             |  Failures                                                 |
|  12 steps · 1 fail |  1 failed · 3 warnings                                    |
+-----------------------------------------------------------------------------+
|  Scope: loaded events · coverage 2026-12-06 05:12 → 05:41                   |
+-----------------------------------------------------------------------------+
|  05:39:12  ✔ OK   Irrigation started                                        |
|  Irrigation · Automatic · line 1 V01 · 250 ml                               |
|  detail: schedule "daily 05:30" · step 1/4                                  |
+-----------------------------------------------------------------------------+
|  05:40:31  ✖ FAILED Test step failed                                        |
|  Test · Test · line 1 V01 · —                                               |
|  detail: step 2/5 "pressure hold" · code E-204                              |
+-----------------------------------------------------------------------------+
|  05:41:02  ✔ OK   Irrigation stopped                                        |
|  Irrigation · Manual · line 1 V01 · 248 ml                                  |
|  detail: reason manual stop · duration 00:01:22                             |
+-----------------------------------------------------------------------------+
|  [ 📄 Load older events ]                                                    |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | [📄logs] | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

### 4.2 Loading older events — connected

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 05:42:10                  |
+-----------------------------------------------------------------------------+
|  Events            |  Irrigation          |  Valves                          |
|  256 loaded        |  17 runs · 3.4 L     |  40 opened · 39 closed           |
|  · 04:38 → 05:42   |                      |                                  |
+--------------------+----------------------+---------------------------------+
|  Tests             |  Failures                                                 |
|  24 steps · 2 fail |  2 failed · 5 warnings                                    |
+-----------------------------------------------------------------------------+
|  Scope: loaded events · coverage 2026-12-06 04:38 → 05:42                   |
+-----------------------------------------------------------------------------+
|  ... older rows above ...                                                    |
+-----------------------------------------------------------------------------+
|  04:40:18  ✔ OK   Valve closed                                              |
|  Valve · Automatic · line 2 V02 · —                                         |
|  detail: reason irrigation complete                                         |
+-----------------------------------------------------------------------------+
|  ◌ Loading older events…                                                     |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | [📄logs] | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

### 4.3 Disconnected — stale log, read-only

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✖ Disconnected   🤖 ? UNK   🕒 2026-12-06 05:39:58              |
+-----------------------------------------------------------------------------+
|  Events            |  Irrigation          |  Valves                          |
|  128 loaded        |  9 runs · 1.8 L      |  21 opened · 20 closed           |
|  · 05:12 → 05:39   |                      |                                  |
+--------------------+----------------------+---------------------------------+
|  Tests             |  Failures                                                 |
|  12 steps · 1 fail |  1 failed · 3 warnings                                    |
+-----------------------------------------------------------------------------+
|  ⚠ Stale — last known events; paging disabled                               |
+-----------------------------------------------------------------------------+
|  05:39:12  ✔ OK   Irrigation started                                        |
|  Irrigation · Automatic · line 1 V01 · 250 ml                               |
|  detail: schedule "daily 05:30" · step 1/4                                  |
+-----------------------------------------------------------------------------+
|  05:39:40  ✔ OK   Valve opened                                              |
|  Valve · Automatic · line 1 V01 · —                                         |
|  detail: main valve · trigger irrigation start                              |
+-----------------------------------------------------------------------------+
|  [ 📄 Load older events ]  (disabled)                                        |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | [📄logs] | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```
