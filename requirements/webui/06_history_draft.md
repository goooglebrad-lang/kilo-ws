# 06. History Screen — Telemetry And Retained Operations (Draft)

Status: **draft design, not implementation evidence**. This document is a
per-screen UI draft that elaborates the product web UI at the control level. It
inherits the interaction contract, ID rules and state/evidence model from
`requirements/webui/screen-specification.md`. All sketches are ASCII/Unicode
schematics, not pixel-perfect artwork. Unicode icons are illustrative glyphs
that production may render with an icon font or SVG; some glyphs render
double-width, so frame alignment in the sketches is approximate. State names,
values and readings are illustrative, never fabricated live data.

Screen 06 is the **history screen**, opened from the main screen's `history`
button (`S01.NAV.HISTORY`). It reuses the same top status bar (`S01.HDR`) and
bottom navigation (`S01.NAV`) as screen 01; those shared shell regions are
defined in `01_main_draft.md` and are not redefined here.

The middle of the screen has two clearly separate contexts selected by
`S06.CONTEXT`: **Telemetry** and **Operations**. Telemetry retains these two parts:

1. a **view-control toolbar** (`S06.VIW.TOOLBAR`) with, left to right, the mode
   control, the history scale buttons, the edit-parameters control, and the
   download-data button;
2. a **data display** (`S06.VIW.DISPLAY`) that is either a multi-parameter
    graph (`S06.GRAPH`) with its equivalent graph-data table (`S06.GRAPH.DATA`),
    or a current-values data table (`S06.TABLE`).

The **parameter-selection modal** (`S06.PARAM`) and the **download menu**
(`S06.DOWNLOAD`) open over Telemetry from the toolbar. Operations has its own
query, coverage, retained record/details, usage and export controls (§1.10).
It is not a fourth telemetry mode and never reuses a telemetry download's scope.

Traceability: the graph, its table alternative, the visible range and the
series metadata refine `W18` (`W18.graph`, `W18.table`, `W18.range`, `W18.meta`);
retained data and gaps follow `W16` (`W16.rows`, `W16.coverage`); the download
action refines `W16.export`/`W18.export`; the parameter and device lists use the
inventory and diagnostics of `W17`.
Operations refines `W16.filters`, `W16.rows`, `W16.summary`, `W16.export` and
retained `W10` evidence, querying the same retained dataset shown in Logs (§3.7
of `05_logs_draft.md`). These are approved additions, not new service endpoints.

## 1. Common Description

### 1.1 Shared top bar and bottom navigation

Screen 06 uses the **same top status bar** (`S01.HDR`) and **same bottom
navigation** (`S01.NAV`) as screen 01, unchanged:

- The top bar keeps the four facts — system identity (`S01.HDR.BRAND`), Web UI
  connection (`S01.HDR.CONN`), controlled-system status (`S01.HDR.SYS`), and
  system date/time (`S01.HDR.DATETIME`). See `01_main_draft.md` §3.3.
- The bottom navigation keeps the order `control | status | cfg | logs |
  history | debug | STOP` with the emergency-stop control at the right end. See
  `01_main_draft.md` §3.6.
- On this screen the `history` button (`S01.NAV.HISTORY`) carries the active
  indicator (`S01.NAV.ACTIVE`); exactly one section button is active, and the
  active state is never shown on `S01.NAV.STOP`.
- Navigation, offline behavior and the emergency stop behave exactly as on
  screen 01; this screen adds no shell behavior.

### 1.2 View-control toolbar

Directly under the top bar, the **view-control toolbar** (`S06.VIW.TOOLBAR`)
controls the display. Its controls appear **left to right** in this fixed order:

1. **Mode** (`S06.VIW.MODE`) — a button with a mode icon and the active mode
   label; tapping it opens the mode menu.
2. **Scale buttons** (`S06.VIW.SCALE`) — shown **only in History mode**:
   `Year`, `Month`, `Week`, `Day`, `Hour`.
3. **Edit parameters** (`S06.VIW.PARAMS`) — a button with a list icon and the
   selected-parameter count; opens the parameter modal.
4. **Download** (`S06.VIW.DOWNLOAD`) — a button with a download icon; opens the
   download menu for the currently displayed data. It shows `⬇ Download` when
   width allows and icon-only `⬇` when narrow, with the accessible label
   `Download`.

The toolbar is not an irrigation command surface. It changes only what is
displayed or exported; no control here starts, stops, or acknowledges anything. On a narrow
phone the toolbar may scroll horizontally, but the left-to-right order is
preserved and controls never reorder.

### 1.3 View modes

Within Telemetry, the mode control selects exactly one of three modes:

| Mode | Icon | Display | Scale buttons |
| --- | --- | --- | --- |
| `History` (`S06.VIW.MODE.HISTORY`) | `📈` | Long-time history graph of retained data | Shown |
| `Now` (`S06.VIW.MODE.NOW`) | `⏱` | Recent graph of the last seconds/minutes | Hidden |
| `Table` (`S06.VIW.MODE.TABLE`) | `▦` | Current-values data table | Hidden |

- The mode button shows the active mode's icon and label. Tapping it opens the
  mode menu (`S06.VIW.MODE.MENU`) with the three options; exactly one option is
  active.
- Switching modes preserves the selected parameters.
- `Now` shows a rolling recent window (default: the last 60 s; the exact window
  is an open point), advancing automatically. Interacting with the graph pauses
  the rolling window; a `LIVE`/`PAUSED` indicator with a resume action returns
  it to live.
- `Table` shows only current values; it has no time range and no scale buttons.
- `History` shows retained data; the selected scale and the zoom/pan window
  apply to this mode only.

### 1.4 History scale buttons

In **History** mode only, the scale group (`S06.VIW.SCALE`) offers five buttons
in fixed order:

1. `Year` (`S06.VIW.SCALE.YEAR`) — a one-year span.
2. `Month` (`S06.VIW.SCALE.MONTH`) — a one-month span.
3. `Week` (`S06.VIW.SCALE.WEEK`) — a seven-day span.
4. `Day` (`S06.VIW.SCALE.DAY`) — a 24-hour span.
5. `Hour` (`S06.VIW.SCALE.HOUR`) — a one-hour span.

Exactly one scale is active; the default is `Day` (open point). The scale sets
the coarse visible span, ending at the latest retained record; pan and zoom
refine that window, and the graph's reset control restores the scale window.
Scale buttons do not change the selected parameters, and they are hidden in
`Now` and `Table` modes.

### 1.5 Edit parameters

The edit-parameters button (`S06.VIW.PARAMS`, list icon `☰`) shows the number of
selected parameters and opens the **parameter-selection modal** (`S06.PARAM`).
The modal lists a **retained typed-series catalog**, grouped by stable device
identity, including historic, offline and retired sources as well as connected
devices. Historical series can be newly selected even when the device is no
longer online; a current value may be unavailable. A live-only capability is
clearly labeled and never invented as retained history. Each
parameter item has a checkbox and can be checked or unchecked. The
selection is a draft until `Apply`; `Cancel` or closing the modal discards the
draft.

The modal provides two shortcut-filter groups:

- **Dimension** (`S06.PARAM.FILTER.DIM`) — `All`, `kPa`, `°C`, `%RH`, `lux`, and
  `Other`; `Other` covers special dimensions such as `kBytes`, `counts`, and
  similar units.
- **Device** (`S06.PARAM.FILTER.DEVICE`) — `All` plus catalog devices, with
  online/offline/retired state and stable source identity.

The filters only narrow the list shown in the modal. They never change which
parameters are checked, so checks made under one filter survive switching to
another filter. Each item shows its name, device, dimension/unit, and current
value to make selection concrete. The modal also shows the selected count.
Series/item/row identities include stable source/device, typed parameter and
historic binding where applicable, not an address, label or list position alone.
Source replacement and parameter/calibration epochs remain identifiable in data
and exports; identical display names do not merge unrelated series.

A parameter that remains selected after its device disconnects stays in the
view; current/live values are marked stale while valid historical samples retain
their recorded quality. Unavailable current values appear in an `unavailable`
section without removing selectable retained history or preventing unchecking.
Bulk select/clear and search are not part of this draft and are open points.

### 1.6 Download data

The download button (`S06.VIW.DOWNLOAD`) exports the **currently displayed
data**; it is not a command to the controller. Pressing it opens the download
menu (`S06.DOWNLOAD`) with a scope summary and two formats:

- **CSV** (`S06.DOWNLOAD.CSV`) — formula-safe tabular output.
- **JSON** (`S06.DOWNLOAD.JSON`) — structured output with metadata.

The scope follows the active mode:

- **History** — the selected parameters over the visible time window (after
  scale, pan, and zoom).
- **Now** — the selected parameters over the recent window currently shown.
- **Table** — a snapshot of the current values shown.

The export carries the parameter names/IDs, devices, values, units/dimensions,
quality, timestamps, timezone, and gap/invalid markers, plus the mode, scale,
and window metadata. It is a snapshot of the same data the screen displays; a
live update during the download does not mix into it. CSV is formula-safe; the
filename is safe and predictable; a bounded or partial download is marked
partial and never presented as complete.

Choosing CSV or JSON, not merely opening the menu, freezes the telemetry query:
mode, stable series/source IDs, range, bucket/aggregation, units/calibration
revisions, quality and coverage plus the snapshot/generation supported by the
service. Freeze the rolling Now window at that instant. Telemetry output exports
the visible sample/bucket representation, not an unlabeled full-range/raw export.
Any separately supported raw schema must be explicitly named with its own
coverage and precision. Preserve exact decimal wide IDs/quantities and null
unknowns. Partial telemetry output, where the qualified schema permits it, must
include truncation/gap metadata and a partial filename/status; this rule NEVER
permits publishing an incompletely assembled owner operation file (§1.10).

The button is disabled when no parameters are selected, when there is no data,
or when the connection is offline/stale; the reason stays visible. Downloading
does not change irrigation state.

### 1.7 Graph display

In `History` and `Now` modes the display is a **multi-parameter graph**
(`S06.GRAPH`):

- **One shared time axis** (`S06.GRAPH.TIME-AXIS`) for the whole graph.
- **One separate y-axis per compatible typed dimension/unit group**
  (`S06.GRAPH.LANE.Y-AXIS`), not one per series. Source metadata defines dimension,
  quantity kind, unit/scale, calibration revision and quality. Same text/unit
  does not make unrelated `%RH`, battery percent, counters or byte quantities
  interchangeable. Share axes only for the same typed quantity and compatible
  units with a qualified explicit conversion; otherwise separate lanes. Each
  axis labels quantity/unit, and series remain identifiable without color.
- The graph is drawn as one **lane per compatible typed quantity/unit group** (`S06.GRAPH.LANE`), stacked
  vertically and sharing the time axis, so every dimension keeps its own scale
  and unit. Whether lanes or one overlaid multi-axis plot is preferred is an
  open point.
- **History** draws retained data with visible gaps for missing or invalid
  samples; the line is not interpolated across a gap. **Now** draws recent
  samples in a rolling window.
- **Pan and zoom** — drag to pan, pinch or wheel to zoom; the time axis and the
  value axes can be scaled and shifted. A `Reset` control
  (`S06.GRAPH.RESET`) restores automatic scaling and the mode's default window.
  Keyboard alternatives for zoom/pan are required for accessibility (open
  point on exact keys).
- **Legend** (`S06.GRAPH.LEGEND`) lists each series by parameter name, device,
  and color; meaning is never carried by color alone.
- **Cursor readout** (`S06.GRAPH.CURSOR`) shows the time and each dimension's
  value under a tap/drag; it is optional and an open point.
- **No parameters selected** shows the view empty state (`S06.VIW.EMPTY`) with
  a prompt to open Parameters. **No data** for selected parameters is distinct
  from a failed query.

### 1.8 Table display

In `Table` mode the display is a **current-values data table** (`S06.TABLE`):

- One row per selected parameter, showing the parameter name, device, current
  value, unit/dimension, quality, and last update time.
- The table scrolls in both directions when needed; the header stays visible.
- Values are current values only; this mode is not a historical table and is
  NOT the historical graph's equivalent accessible alternative. That is the
  graph-data table below, separate from `S06.TABLE`.
- Rows keep a stable order (device, then parameter) unless a sort is added later
  (open point). Unknown values show `—`, never zero; quality is shown as text,
  not only as color.
- No parameters selected shows `S06.TABLE.EMPTY` with the same prompt; no data
  or a failed query is labeled distinctly.

In both graph modes, `S06.GRAPH.SHOW-DATA` opens the always keyboard-readable
`S06.GRAPH.DATA` alternative. It uses exactly the graph query, visible window,
series, source, buckets/sample times and numeric precision, not latest values.
Rows include stable series/device ID, interval/time basis, unit, calibration
revision, min/mean/max and sample count for bucketed data (or supported raw
values), quality and explicit gap/invalid markers. Changing graph scope updates
both from the same query. State the bucket size/aggregation and retain source
precision; format rounding never invents different table data. Calibration,
source/boot epochs and invalid-time boundaries are marked discontinuities,
not smoothed/interpolated into a continuous calibrated curve. Unknown is not 0.

### 1.9 Read-only, states, and data rules

- **Read-only display** — this screen never issues an irrigation command. Mode,
  scale, zoom/pan, parameter selection, and download change only the view or the
  exported snapshot.
- **Retained catalog** — historic/offline/retired series remain addable for
  history, with original identity, quantity metadata and recorded quality.
  Current availability is separate from historical data validity. Offline
  editing uses the last known catalog without claiming a fresh server query.
- **No fabricated data** — gaps are gaps; invalid samples are not connected;
  unknown is not zero; measured values are never inferred from requests.
- **Units and dimensions** — typed quantity, compatible unit/scale and source
  metadata determine grouping; incompatible or unknown types never merge.
- **Time** — the time axis uses controller time with an explicit timezone;
  invalid or stale data is labeled.
- **Selection scope** — selected parameters are a view preference, not
  controller configuration; whether the selection persists across reloads is an
  open point.
- **Accessibility** — the graph-data table mirrors historical/recent graph data;
  current Table remains separate. Legend is not color-only; all controls and
  data alternatives are keyboard-operable.

### 1.10 Operations Context: Filters, Details, Usage And Atomic Export

`S06.CONTEXT.OPERATIONS` opens a clearly labeled **Operations** view, separate
from Telemetry's History/Now/Table modes and parameter selection. Preserve each
context's draft/query when switching, without issuing actuator commands. A Logs
record/scope link lands here with the same retained dataset and supported scope;
there is no independent event-row-derived operation store. Operations is
read-only, and the only web stop is shell global `ABORT_ALL`. No exact-operation
Stop or separate Cancel-as-stop appears in retained record/details views.

`S06.OPS.FILTER` offers service-supported record/channel, UTC time range with
explicit display timezone, historic zone/path/device, trigger/source and outcome
filters. Unknown-time inclusion/exclusion is explicit; bounds are valid ordered
half-open `[from, to)` values under the selected service schema. Unsupported
filters are unavailable with reasons, never silently client-emulated over one
page. `Apply` starts a new bounded query, preserving supported URL/view state.
Failed queries keep prior results labeled with their prior scope, not the new
draft filters. The backend owns filtering, canonical ordering and coverage;
the UI invents no endpoint, retention duration or aggregation algorithm.

`S06.OPS.COVERAGE` states selected source/schema, actual retained range,
authority/generation/high-water where supported, ordering, gaps, eviction,
truncation and unknown-time counts. Hot/SD, legacy scalar and owner-operation
sources are not silently merged or promoted to equivalent evidence. Pages and
browser retained windows are bounded. Continue the same query/snapshot by cursor,
deduplicate stable authority-scoped operation IDs, stop at exhaustion, and show
retryable page errors. A changed pin/source or eviction invalidates continuation
and offers restart, never mixed generations. `End of retained query` does not
mean complete history, complete media or a complete lifetime operation archive.

Rows and read-only details use the same strict operation identities, historical
bindings, requested/measured/estimated/uncertain volume distinctions, units,
outcome/rejection, revision, timing and isolation evidence as Logs §3.7. Preserve
rejection integer 0..12, isolation quality integer 0..3, and effective revision
as canonical uint32 decimal string; malformed/missing evidence is unknown, not
healthy. Electrical ACK/isolation is not hydraulic or mechanical proof or live
permission. A scalar/event record cannot become a full operation record. Where
supported, an explicit retained-ID lookup reads beyond the recent projection
without changing current query/export; pre/post exact typed authority must
match, and typed verified absence differs from unavailable/corrupt evidence.
Input edits, superseding reads, hidden/disposed view or authority changes discard
stale lookup responses. No automatic replay, rerun or recovery follows a lookup.

`S06.OPS.USAGE` uses the qualified canonical contribution/settlement or service
summary contract shared with Logs, never sums repeated event-row water. It labels
filtered retained scope versus loaded projection, includes/excludes categories
and unknown times, source/coverage, units/meter scope and known/unknown counts.
Requested/measured/estimated/uncertain quantities stay separate. Partial-known
subtotals are not complete totals. Known empty count/known measured zero differ
from unavailable volume; no measurements means undefined min/max/mean, not 0.

`S06.OPS.EXPORT` opens a context-specific scope review with CSV/JSON choices.
On format selection freeze filters, source/schema, range/unknown-time policy,
exact authority, generation and high-water plus supported pin/cursor contract.
Owner recent-operation export validates EVERY page and strict record schema
under that one exact nonzero authority/generation/high-water before offering ANY
file. Validate page boundaries, stable IDs, ordering, limits and terminal cursor;
do not equate protocol exhaustion with complete retained history. Conflict,
refresh, malformed response, failure, navigation, hidden/disposed context or
source change discards the incomplete assembly. Show failed/invalidated with
reason; never offer an incomplete assembled owner operation file or mix pages.
If the service cannot provide this contract, operation export is unavailable,
not replaced by a lossy scalar/telemetry download.

Both formats preserve exact decimal strings for wide identities/quantities
(never JavaScript-rounded numbers); unknown measurements/timestamps remain
JSON null or empty CSV cells, not 0 or invented UTC dates. Include explicit
schema/version, source, authority/generation/high-water, filter snapshot, units,
monotonic owner/boot time basis and clock validity, historic bindings/revisions,
requested/common-meter/estimate/uncertainty distinctions, meter scope (not exact
destination delivery), outcomes and strict recorded evidence. CSV is formula-safe
for textual cells without changing exact numeric-string identity semantics;
filenames are safe and identify scope/coverage. A fully validated atomic file
may still cover only a recent retained/incomplete projection: metadata must say
so. Atomic assembly is not a claim of complete history, media authenticity or
physical delivery. Legacy/scalar/telemetry schemas retain their separate qualified
coverage/partial semantics; they are not relabeled as owner-operation exports.

## 2. View Draft

### 2.1 History graph view

Connected, `History` mode, `Day` scale, three selected parameters in three
dimensions (`°C`, `%RH`, `kPa`). Each dimension has its own lane and y-axis;
all lanes share the time axis.

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 09:41:35                  |
+-----------------------------------------------------------------------------+
|  [📈 History ▾]  [Year] [Month] [Week] [Day] [Hour]  [☰ Parameters (3)]  [⬇]  |
+-----------------------------------------------------------------------------+
|  °C   30 ┤                                              ╱╲                  |
|       20 ┤                          ╱╲╱╲╱╲            ╱  ╲                 |
|       10 ┤            ╱╲╱╲╱╲╱╲╱╲╱╲╱      ╲╱╲╱╲╱╲╱╲╱                      |
|  %RH  80 ┤                                                                  |
|       60 ┤       ╱╲╱╲                                                       |
|       40 ┤  ╱╲╱╲     ╲╱╲╱╲                                                 |
|  kPa 120 ┤                                                                  |
|       80 ┤             ╱╲╱╲                                                |
|       40 ┤  ╱╲╱╲╱╲╱╲╱      ╲╱                                              |
|          └─────────────────────────────────────────────────── time         |
|  ● soil °C   ● air %RH   ● pressure kPa                            [Reset]  |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | [📈history] | 🐞debug | 🛑STOP     |
+-----------------------------------------------------------------------------+
```

The scale buttons set the day-long window; the sketch's curves are
illustrative. The lane labels and colors tie each series to its dimension axis.

### 2.2 Now graph view

`Now` mode, last 60 s, live. The scale group is hidden; the parameter button
stays in the same left-to-right position after the mode control.

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 09:41:35                  |
+-----------------------------------------------------------------------------+
|  [⏱ Now ▾]                              [☰ Parameters (3)]  [⬇]    |
+-----------------------------------------------------------------------------+
|  Now · last 60 s                                              ● LIVE        |
|  °C   25 ┤                                        ╱╲╱╲╱╲                    |
|       22 ┤              ╱╲╱╲╱╲╱╲╱╲╱╲╱╲╱╲╱╲╱╲╱╲                            |
|  %RH  65 ┤                    ╱╲╱╲                                         |
|       60 ┤  ╱╲╱╲╱╲╱╲╱╲╱╲╱╲╱╲  ╲╱╲╱╲╱                                      |
|  kPa 118 ┤                                                                  |
|      112 ┤        ╱╲╱╲                                                      |
|      106 ┤  ╱╲╱╲╱    ╲╱                                                     |
|          └─────────────────────────────────────────────────── time         |
|  ● soil °C   ● air %RH   ● pressure kPa                            [Reset]  |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | [📈history] | 🐞debug | 🛑STOP     |
+-----------------------------------------------------------------------------+
```

Interacting with the plot pauses the live follow and shows `PAUSED` with a
resume action; the exact window and interaction rules are open points.

### 2.3 Current-values table view

`Table` mode: one row per selected parameter, current values only, scrollable.
The scale group is hidden.

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 09:41:35                  |
+-----------------------------------------------------------------------------+
|  [▦ Table ▾]                              [☰ Parameters (5)]  [⬇]  |
+-----------------------------------------------------------------------------+
|  Parameter           | Device | Value | Unit  | Quality | Updated           |
+----------------------+--------+-------+-------+---------+-------------------+
|  Soil temperature    | VC-A   | 21.4  | °C    | ✔ OK    | 09:41:30          |
|  Air humidity        | WC-01  | 62    | %RH   | ✔ OK    | 09:41:28          |
|  Line pressure       | PC-01  | 118   | kPa   | ⚠ WRN   | 09:41:25          |
|  Light               | WC-01  | 320   | lux   | ✔ OK    | 09:41:20          |
|  SD free space       | WC-01  | 1.8   | kBytes| ✔ OK    | 09:41:18          |
|  Valve cycles        | VC-B   | 412   | counts| ✔ OK    | 09:41:10          |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | [📈history] | 🐞debug | 🛑STOP     |
+-----------------------------------------------------------------------------+
```

The table scrolls both ways when the viewport is narrow. Unknown values show
`—`; quality and time come from the record.

### 2.4 Toolbar anatomy

```text
+-----------------------------------------------------------------------------+
|  [📈 History ▾]  [Year] [Month] [Week] [Day] [Hour]  [☰ Parameters (3)]  [⬇]  |
+-----------------------------------------------------------------------------+
```

- **Mode** — icon + active label + menu affordance; opens the three-mode menu.
- **Scale** — five mutually exclusive buttons; visible only in History; the
  active one is marked by style and text, not color alone.
- **Parameters** — list icon + label + selected count; opens the modal.
- **Download** — download icon + label (`⬇` when narrow); opens the download
  menu; disabled when nothing is selected, no data, or offline/stale.
- The Telemetry toolbar contains only these controls and never reorders;
  download stays at the far right. The separate context selector sits above
  this toolbar; graph-data disclosure is part of the display, not a new mode.

### 2.5 Graph anatomy

```text
+-----------------------------------------------------------------------------+
|  °C  30 ┤                                              ╱╲                    |
|      20 ┤                          ╱╲╱╲╱╲            ╱  ╲                   |
|      10 ┤            ╱╲╱╲╱╲╱╲╱╲╱╲╱      ╲╱╲╱╲╱╲╱╲╱                        |
|  ● soil °C   ● air %RH   ● pressure kPa                            [Reset]  |
+-----------------------------------------------------------------------------+
```

| Part | Role |
| --- | --- |
| Time axis | One shared horizontal axis for all lanes |
| Dimension lane | One vertical lane per compatible typed quantity/unit group, with its own y-axis |
| Y-axis | Dimension/unit label and scale; color-matched to its series |
| Series | One line per selected parameter; gaps are not bridged |
| Legend | Parameter name, device, color |
| Reset | Restores auto-scale and the mode's default window |

### 2.6 Table anatomy

```text
+-----------------------------------------------------------------------------+
|  Parameter           | Device | Value | Unit  | Quality | Updated           |
+----------------------+--------+-------+-------+---------+-------------------+
|  Soil temperature    | VC-A   | 21.4  | °C    | ✔ OK    | 09:41:30          |
+----------------------+--------+-------+-------+---------+-------------------+
```

- Sticky header; scrollable body; columns keep their meaning at narrow widths
  by horizontal scrolling.
- Current values only; no historical rows.
- `Quality` uses icon + word; `Updated` is controller time.

### 2.7 Parameter-selection modal

The modal (`S06.PARAM`) covers the display area and dims the shell behind it.
Dimension filters, device filters, and the grouped checkbox list are in one
scrollable panel; `Cancel` and `Apply` stay reachable at the bottom.

```text
+-----------------------------------------------------------------------------+
|  Parameters (4 selected)                                             [✕]    |
+-----------------------------------------------------------------------------+
|  Dimension  [All] [kPa] [°C] [%RH] [lux] [Other]                            |
|  Device     [All] [PC-01] [WC-01] [VC-A] [VC-B]                            |
+-----------------------------------------------------------------------------+
|  ☑ Soil temperature         VC-A · °C · 21.4                               |
|  ☑ Air humidity             WC-01 · %RH · 62                                |
|  ☐ Line pressure            PC-01 · kPa · 118                               |
|  ☑ Light                    WC-01 · lux · 320                               |
|  ☐ Valve cycles             VC-B · counts · 412                             |
|  ☑ SD free space            WC-01 · kBytes · 1.8                            |
|  ...                                                                        |
+-----------------------------------------------------------------------------+
|  [Cancel]                                                     [Apply]       |
+-----------------------------------------------------------------------------+
```

- Checking/unchecking changes the draft only; the count updates live.
- Filters narrow the list; checked items outside the filter stay checked.
- `Apply` closes the modal and updates the graph/table; `Cancel` or `Escape`
  discards the draft.
- No matches shows a list-level empty state; no catalog/history capability shows
  a reason. No connected devices does not hide retained offline/retired series.

### 2.8 States

- **No parameters selected** — the display shows a prompt to open Parameters.
- **No data / gaps** — the graph shows gaps without interpolation; the table
  marks unknown values. An empty series is not an empty query.
- **Loading** — a loading indicator while the selected series load; existing
  data remains visible where possible.
- **Query error** — an inline error with retry; previous data stays labeled as
  previous rather than presented as current.
- **Stale/offline** — a stale banner marks last-known series and table values;
  selection/zoom/pan work on the last-known catalog/data without a new server
  query. Historical sample quality is not rewritten merely because live transport
  disconnected; current value freshness remains separately stale.
- **Many dimensions** — lanes may need vertical scrolling; axis/lane behavior
  with many dimensions is an open point.
- **Download progress** — Telemetry shows preparing/downloading/partial/failed
  under its qualified schema; Operations validates all owner pages before ANY
  file, with failed/invalidated assembly discarded, never a partial owner file.

### 2.9 Download menu

The download menu (`S06.DOWNLOAD`) is a small popover/menu anchored to the
download button (a sheet on narrow screens). It summarizes the scope and offers
the formats.

```text
+-----------------------------------------------------------------------------+
|  Download                                                                    |
+-----------------------------------------------------------------------------+
|  Scope: History · Day · visible window · 3 parameters                       |
|  Range: 2026-12-06 00:00 → 2026-12-06 09:41 UTC+03                         |
|                                                                             |
|  [CSV]                                                       [JSON]         |
|                                                                             |
|  [Cancel]                                                                    |
+-----------------------------------------------------------------------------+
```

- The scope line names the mode, scale/window, and selected parameter count; in
  Table mode the range line reads `current values`.
- `CSV` and `JSON` export the same snapshot; the menu stays open while preparing
  and shows `STATE` progress, partial delivery, or failure.
- `Cancel` closes the menu; closing while a server-side export runs is not a
  guaranteed server-side transfer cancellation; it never stops irrigation.
  Leaving an in-progress Operations context discards its unfinished assembly.

## 3. Detailed Description

### 3.1 Identifier Index

| ID | Element | Type | Notes |
| --- | --- | --- | --- |
| `S06.CONTEXT` | History context | Tab group | Telemetry and Operations, separate query/control scope |
| `S06.CONTEXT.TELEMETRY` | Telemetry | Tab | Existing parameter graph/current-table viewer |
| `S06.CONTEXT.OPERATIONS` | Operations | Tab | Same retained operation dataset as Logs |
| `S06.OPS` | Operations view | Region | Filters, coverage, rows/details, usage, export |
| `S06.OPS.FILTER` | Operation query | Form | Supported channel/range/historic target/trigger/outcome |
| `S06.OPS.APPLY` | Apply filters | Button | New bounded authoritative query |
| `S06.OPS.COVERAGE` | Query coverage | Text | Source/schema, retention/gaps/pin/unknown time |
| `S06.OPS.ROWS` | Operation records | List/table | Stable authority-scoped operation IDs |
| `S06.OPS.DETAIL` | Retained details | Disclosure | Strict recorded evidence, read-only |
| `S06.OPS.MORE` | Load older operations | Button | Same bounded query/pinned continuation |
| `S06.OPS.STATE` | Query/export state | Status | Loading/empty/failed/stale/invalidated with reason |
| `S06.OPS.USAGE` | Canonical usage | Region | Same source/contribution rules as Logs |
| `S06.OPS.EXPORT` | Operation export review | Button/sheet | Explicit operation query scope, not telemetry scope |
| `S06.OPS.EXPORT.CSV` | CSV operations | Button | Frozen query, validated atomic owner file |
| `S06.OPS.EXPORT.JSON` | JSON operations | Button | Same exact data/metadata; no partial owner file |
| `S06.VIW` | History view content | Region | Between the shared shell bands |
| `S06.VIW.TOOLBAR` | View-control toolbar | Region | Mode, scale, parameters, left to right |
| `S06.VIW.MODE` | Mode button | Button | Shows active mode icon + label; opens menu |
| `S06.VIW.MODE.ICON` | Mode icon | Icon | Reflects the active mode |
| `S06.VIW.MODE.LABEL` | Mode label | Text | `History` / `Now` / `Table` |
| `S06.VIW.MODE.MENU` | Mode menu | Menu | Three options; exactly one active |
| `S06.VIW.MODE.HISTORY` | History mode | Menu option | Long-time history graph |
| `S06.VIW.MODE.NOW` | Now mode | Menu option | Recent rolling graph |
| `S06.VIW.MODE.TABLE` | Table mode | Menu option | Current-values table |
| `S06.VIW.SCALE` | Scale group | Group | Visible in History only |
| `S06.VIW.SCALE.YEAR` | Year scale | Button | One-year span |
| `S06.VIW.SCALE.MONTH` | Month scale | Button | One-month span |
| `S06.VIW.SCALE.WEEK` | Week scale | Button | Seven-day span |
| `S06.VIW.SCALE.DAY` | Day scale | Button | 24-hour span |
| `S06.VIW.SCALE.HOUR` | Hour scale | Button | One-hour span |
| `S06.VIW.PARAMS` | Edit parameters | Button | List icon; opens the parameter modal |
| `S06.VIW.PARAMS.ICON` | List icon | Icon | `☰` |
| `S06.VIW.PARAMS.COUNT` | Selected count | Text | Number of selected parameters |
| `S06.VIW.DOWNLOAD` | Download button | Button | Download icon + label; opens the download menu |
| `S06.DOWNLOAD` | Download menu | Menu/popover | Scope summary and format choices |
| `S06.DOWNLOAD.SCOPE` | Scope summary | Text | Mode, scale/window, selected count |
| `S06.DOWNLOAD.RANGE` | Range text | Text | Visible time range or `current values` |
| `S06.DOWNLOAD.CSV` | CSV download | Button | Formula-safe tabular snapshot |
| `S06.DOWNLOAD.JSON` | JSON download | Button | Structured snapshot with metadata |
| `S06.DOWNLOAD.STATE` | Download state | Status | Preparing / downloading / partial / failed |
| `S06.DOWNLOAD.CANCEL` | Cancel/close | Button | Closes the menu |
| `S06.VIW.DISPLAY` | Telemetry data display | Region | Graph with equivalent graph-data table, or separate current Table |
| `S06.VIW.EMPTY` | No-selection empty state | Text | Prompt to open Parameters |
| `S06.VIW.LOADING` | Loading indicator | Indicator | Selected series loading |
| `S06.VIW.ERROR` | Query error | Text/action | Inline failure with retry |
| `S06.VIW.ERROR.RETRY` | Retry | Button | Retries the failed query |
| `S06.VIW.STALE` | Stale banner | Banner | Last-known data; no new devices |
| `S06.GRAPH` | Parameter graph | Chart region | History and Now modes |
| `S06.GRAPH.PLOT` | Plot area | Chart | Series and lanes |
| `S06.GRAPH.TIME-AXIS` | Time axis | Axis | One shared horizontal axis |
| `S06.GRAPH.LANE` | Dimension lane | Repeated lane | One per compatible typed quantity/unit group; stable identity `S06.GRAPH.LANE[d-<dimension>]` includes qualified quantity/unit grouping |
| `S06.GRAPH.LANE.Y-AXIS` | Dimension y-axis | Axis | One per lane; dimension/unit label |
| `S06.GRAPH.SERIES` | Series | Repeated line | One per parameter; identity `S06.GRAPH.SERIES[s-<param>]` |
| `S06.GRAPH.LEGEND` | Legend | Legend | Parameter, device, color |
| `S06.GRAPH.CURSOR` | Cursor readout | Readout | Time and values under the cursor |
| `S06.GRAPH.RESET` | Reset view | Button | Restores auto-scale/default window |
| `S06.GRAPH.LIVE` | Live/paused indicator | Status | `LIVE` or `PAUSED` in Now mode |
| `S06.GRAPH.RESUME` | Resume live | Button | Returns Now mode to live follow |
| `S06.GRAPH.EMPTY` | Graph empty state | Text | No data versus empty query |
| `S06.GRAPH.SHOW-DATA` | Show graph data | Button/disclosure | Keyboard-readable equivalent, not current Table |
| `S06.GRAPH.DATA` | Graph-data table | Table | Same query/window, buckets, precision, gaps and metadata |
| `S06.GRAPH.META` | Series/query metadata | Text | Typed quantity/unit/scale, calibration, source/epochs, bucket and quality |
| `S06.TABLE` | Current-values table | Table | Table mode |
| `S06.TABLE.HEADER` | Table header | Header | Sticky column labels |
| `S06.TABLE.ROW` | Table row | Repeated row | One per parameter; identity `S06.TABLE.ROW[p-<param>]` |
| `S06.TABLE.ROW.NAME` | Parameter name | Text | Display name |
| `S06.TABLE.ROW.DEVICE` | Device | Text | Source device |
| `S06.TABLE.ROW.VALUE` | Current value | Text | Value or unknown |
| `S06.TABLE.ROW.UNIT` | Unit/dimension | Text | Unit label |
| `S06.TABLE.ROW.QUALITY` | Quality | Status text/icon | Quality label |
| `S06.TABLE.ROW.TIME` | Updated time | Text | Controller time |
| `S06.TABLE.EMPTY` | Table empty state | Text | No data versus empty query |
| `S06.PARAM` | Parameter modal | Modal | Over the display area |
| `S06.PARAM.TITLE` | Modal title | Text | `Parameters` + selected count |
| `S06.PARAM.CLOSE` | Close | Button | Discards the draft |
| `S06.PARAM.FILTER` | Filter region | Region | Dimension and device shortcuts |
| `S06.PARAM.FILTER.DIM` | Dimension filters | Group | `All`/`kPa`/`°C`/`%RH`/`lux`/`Other` |
| `S06.PARAM.FILTER.DEVICE` | Device filters | Group | `All` + retained catalog devices, including offline/retired |
| `S06.PARAM.LIST` | Parameter list | List (scroll) | Grouped by device |
| `S06.PARAM.ITEM` | Parameter item | Repeated item | Identity `S06.PARAM.ITEM[p-<param>]` |
| `S06.PARAM.ITEM.CHECK` | Checkbox | Checkbox | Selects/deselects the parameter |
| `S06.PARAM.ITEM.NAME` | Parameter name | Text | Display name |
| `S06.PARAM.ITEM.DEVICE` | Device | Text | Source device |
| `S06.PARAM.ITEM.DIM` | Dimension/unit | Text | Unit label |
| `S06.PARAM.ITEM.VALUE` | Current value | Text | Current value or unknown |
| `S06.PARAM.UNAVAILABLE` | Current unavailable | Section | Current-value absence; retained series remain addable |
| `S06.PARAM.COUNT` | Selected count | Text | Live draft count |
| `S06.PARAM.EMPTY` | Empty list state | Text | No matches / catalog unavailable, not merely no connected devices |
| `S06.PARAM.APPLY` | Apply | Button | Commits the draft selection |
| `S06.PARAM.CANCEL` | Cancel | Button | Discards the draft selection |

### 3.2 Functionality Features

| ID | Feature | Trigger | Behavior |
| --- | --- | --- | --- |
| `S06.VIW.F1` | Toolbar order | Screen load | Mode, scale (history only), parameters, download, left to right |
| `S06.VIW.F2` | Shared-shell reuse | Screen entry | Uses `S01.HDR` and `S01.NAV` unchanged; `S01.NAV.HISTORY` active |
| `S06.VIW.F3` | View-only controls | Any change | Mode/scale/selection/download never issue an irrigation command |
| `S06.VIW.MODE.F1` | Three modes | Mode selection | Exactly one of History, Now, Table is active |
| `S06.VIW.MODE.F2` | Mode preservation | Mode switch | Selected parameters persist across modes |
| `S06.VIW.SCALE.F1` | History-only scale | Mode change | Scale group shown only in History |
| `S06.VIW.SCALE.F2` | Scale span | Scale click | Sets the coarse visible span and re-queries/zooms |
| `S06.VIW.PARAMS.F1` | Open modal | Button click | Opens the parameter modal with the current draft |
| `S06.VIW.PARAMS.F2` | Selected count | Selection change | Shows the number of selected parameters |
| `S06.VIW.DOWNLOAD.F1` | Open download menu | Button click | Shows the current scope and CSV/JSON choices; does not export by itself |
| `S06.DOWNLOAD.F1` | Snapshot export | CSV/JSON click | Exports the displayed snapshot with units/quality/timezone metadata |
| `S06.DOWNLOAD.F2` | Mode-dependent scope | Mode | History visible window, Now recent window, Table current values |
| `S06.DOWNLOAD.F3` | Telemetry partial/failure handling | Export flow | Qualified partial telemetry is labeled; never authorizes partial owner operation files |
| `S06.DOWNLOAD.F4` | Download gating | Offline/stale/empty | Disables download with the reason preserved |
| `S06.GRAPH.F1` | History graph | History mode | Draws retained series over the selected window |
| `S06.GRAPH.F2` | Now graph | Now mode | Draws a rolling recent window and follows live |
| `S06.GRAPH.F3` | Lanes and axes | Series set | One lane/axis per compatible typed quantity/unit group; no label-only merges |
| `S06.GRAPH.F4` | Pan and zoom | Drag/pinch/wheel | Scales and shifts the time and value axes |
| `S06.GRAPH.F5` | Reset | Reset click | Restores auto-scale and the default window |
| `S06.GRAPH.F6` | Gaps/unknown | Data update | Gaps stay gaps; no interpolation over invalid samples |
| `S06.GRAPH.F7` | Legend/accessibility | Series set | Names, devices, colors; not color-only |
| `S06.GRAPH.F8` | Live pause/resume | Interaction | Pauses live follow; resume returns to live |
| `S06.TABLE.F1` | Current-values rows | Table mode | One row per selected parameter |
| `S06.TABLE.F2` | Scroll/sticky header | Overflow | Scroll both ways; header remains visible |
| `S06.TABLE.F3` | Unknown/quality | Data update | `—` and text quality; unknown is not zero |
| `S06.PARAM.F1` | Retained series catalog | Modal open | Lists supported typed series including historic/offline/retired devices; no current value required |
| `S06.PARAM.F2` | Checkbox draft | Item toggle | Checks/unchecks without applying |
| `S06.PARAM.F3` | Dimension filter | Filter click | Narrows the list; selection is unchanged |
| `S06.PARAM.F4` | Device filter | Filter click | Narrows the list; selection is unchanged |
| `S06.PARAM.F5` | Apply/cancel | Buttons/Escape | Apply commits; Cancel/Escape discards |
| `S06.PARAM.F6` | Unavailable selected | Disconnect | Keeps selected series, marked stale, and allows unchecking |
| `S06.VIW.F4` | Empty/error/stale | Data state | Distinguishes no selection, no data, failed query, and stale |
| `S06.CONTEXT.F1` | Separate contexts | Context switch | Preserves Telemetry/Operations scope independently; no actuator commands |
| `S06.GRAPH.F9` | Equivalent graph-data table | Show data | Same historical/recent query, buckets, precision, gap and calibration metadata |
| `S06.OPS.F1` | Retained operation query | Apply / Logs link | Same dataset as Logs, supported authoritative filters, bounded paging and coverage |
| `S06.OPS.F2` | Details and usage | Open / query update | Strict exact retained evidence and canonical contributions, known/unknown explicit |
| `S06.OPS.F3` | Atomic owner export | CSV/JSON selection | Freezes query/pin; validates all pages before ANY exact-schema file; incomplete assembly discarded |

### 3.3 Toolbar Detail

| ID | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- |
| `S06.VIW.MODE` | `[📈 History ▾]` | Mode switch | History / Now / Table | Opens the mode menu; shows the active mode | Always available; no command |
| `S06.VIW.SCALE` | `[Year] [Month] [Week] [Day] [Hour]` | History window | Exactly one active | Sets the coarse span | Hidden outside History; unavailable ranges explained |
| `S06.VIW.PARAMS` | `[☰ Parameters (3)]` | Parameter selection | Count; modal open | Opens the modal | Available offline for the last known inventory |

### 3.4 Graph Detail

| ID | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- |
| `S06.GRAPH.TIME-AXIS` | `time` | Shared time range | Range or unknown | Anchors all lanes | Invalid time labeled; no fabricated axis |
| `S06.GRAPH.LANE` | `°C` lane | Compatible typed quantity/unit group | Active series / empty | Shows qualified compatible series | Unknown/incompatible quantity types never merged |
| `S06.GRAPH.LANE.Y-AXIS` | `30 / 20 / 10` | Dimension scale | Auto / zoomed | Labels the dimension and scale | Incompatible units never merged |
| `S06.GRAPH.SERIES` | Colored line | Retained/recent samples | Data / gaps / unknown | Draws the parameter values | Gaps not bridged; unknown not zero |
| `S06.GRAPH.LEGEND` | `● soil °C` | Series identity | Text + color | Maps series to axes | Not color-only |
| `S06.GRAPH.RESET` | `[Reset]` | View recovery | Enabled when modified | Restores auto-scale/default window | Never changes data |
| `S06.GRAPH.LIVE` | `LIVE` / `PAUSED` | Now-mode follow | Live / paused | Shows live-follow state | Paused until resume |
| `S06.GRAPH.CURSOR` | `09:41:30 · 21.4 °C` | Readout | Visible / hidden | Shows values under the pointer | Optional; no command |

### 3.5 Table Detail

| ID | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- |
| `S06.TABLE.ROW.NAME` | `Soil temperature` | Parameter inventory | Name or unknown | Identifies the row | Unknown name shown as-is |
| `S06.TABLE.ROW.DEVICE` | `VC-A` | Source device | Device or unknown | Identifies the source | Missing device marked |
| `S06.TABLE.ROW.VALUE` | `21.4` / `—` | Current value | Value or unknown | Shows the current reading | Unknown is not zero |
| `S06.TABLE.ROW.UNIT` | `°C` | Dimension/unit | Unit or unknown | Labels the value | No inferred unit |
| `S06.TABLE.ROW.QUALITY` | `✔ OK` / `⚠ WRN` | Quality | Known quality or unknown | Shows data quality | Icon + word |
| `S06.TABLE.ROW.TIME` | `09:41:30` | Controller time | Time or unknown | Shows freshness | Invalid/stale labeled |

### 3.6 Parameter Modal Detail

| ID | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- |
| `S06.PARAM.FILTER.DIM` | `[All] [kPa] [°C] [%RH] [lux] [Other]` | Dimension shortcuts | One active filter | Narrows the list by dimension | Selection unchanged; `Other` groups special units |
| `S06.PARAM.FILTER.DEVICE` | `[All] [PC-01] [WC-01] [VC-A retired]` | Catalog device shortcuts | One active filter | Narrows the list by stable source device | Retained offline/retired series addable |
| `S06.PARAM.ITEM.CHECK` | `☑` / `☐` | Selection | Checked / unchecked | Toggles the draft | Not applied until Apply |
| `S06.PARAM.ITEM.VALUE` | `21.4` | Current value | Value or unknown | Makes selection concrete | Unknown marked |
| `S06.PARAM.UNAVAILABLE` | `SD free space (WC-01 offline)` | Current availability | Current unknown; retained history may exist | Allows selection/unchecking retained series | Missing current value does not exclude historical catalog |
| `S06.PARAM.APPLY` | `[Apply]` | Commit | Enabled when changed | Applies the selection and closes | No irrigation effect |
| `S06.PARAM.CANCEL` | `[Cancel]` | Discard | Always | Discards the draft | Escape/close behaves the same |

### 3.7 Download Detail

| ID | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- |
| `S06.VIW.DOWNLOAD` | `[⬇ Download]` | Entry to export the displayed data | Enabled / disabled | Opens `S06.DOWNLOAD` | Disabled with no selection, no data, or offline/stale |
| `S06.DOWNLOAD.SCOPE` | `History · Day · visible window · 3 parameters` | Scope summary | Text | States what the snapshot covers | Follows the active mode and selection |
| `S06.DOWNLOAD.RANGE` | `2026-12-06 00:00 → 09:41 UTC+03` | Range summary | Text or `current values` | States the time range | Table mode shows `current values` |
| `S06.DOWNLOAD.CSV` | `[CSV]` | Tabular export | Preparing / done / partial / failed | Downloads the snapshot | Formula-safe; bounded; partial marked |
| `S06.DOWNLOAD.JSON` | `[JSON]` | Structured export | Preparing / done / partial / failed | Downloads the snapshot | Includes metadata; bounded; partial marked |
| `S06.DOWNLOAD.STATE` | `Preparing…` / `Partial` / `Failed` | Export state | Idle / progress / partial / failed | Shows delivery state | Failure reason retained; no silent completion |
| `S06.DOWNLOAD.CANCEL` | `[Cancel]` | Close | Enabled | Closes the menu | Does not guarantee canceling a server-side export |

### 3.8 Open Points

| Label | Question | Tentative treatment |
| --- | --- | --- |
| 06-OP1 | Should dimensions stack as lanes (this draft) or overlay in one plot with multiple y-axes? | Use lanes for readability and unambiguous separate axes; confirm the visual preference. |
| 06-OP2 | What are the exact spans of Year/Month/Week/Day/Hour, and which scale is the default? | Use 1y/1mo/7d/24h/1h with `Day` as the default; confirm. |
| 06-OP3 | What is the Now-mode window (seconds/minutes), and how do pause/resume and live follow behave? | Use a 60 s rolling window; pause on interaction, resume explicitly; confirm. |
| 06-OP4 | Where does the parameter list come from, and how often is it refreshed? | Resolved scope: retained typed-series catalog includes historic/offline/retired devices; current inventory enriches availability, never restricts history. Actual source/refresh bounds remain capability dependencies. |
| 06-OP5 | How are dimensions/units defined, and should special units (`kBytes`, `counts`) get their own filter chips or stay under `Other`? | Typed quantity/unit/scale metadata governs axes, not text alone; only qualified conversions permit sharing. Special units stay under Other in shortcut filters. |
| 06-OP6 | How should many dimensions/lanes behave (vertical scroll, max axes, hiding empty lanes)? | Allow the lane area to scroll vertically; hide or label empty dimensions; confirm limits. |
| 06-OP7 | What exact pan/zoom gestures, keyboard controls, per-lane vertical zoom, and reset semantics apply? | Drag/pinch/wheel with a reset; add keyboard equivalents; reset restores auto-scale and the scale window. |
| 06-OP8 | Does the table need sorting, column selection, or frozen columns beyond the sticky header? | Current Table stays current-only. Approved equivalent graph-data table uses identical historical/recent query, buckets and precision. Additional sorting/column options remain open. |
| 06-OP9 | Does the parameter selection persist across mode switches, reloads, or sessions? | Persist across modes in the session; confirm reload/session persistence and URL encoding. |
| 06-OP10 | How are selected parameters of a disconnected device handled in the modal and axes? | Keep original recorded historical quality and catalog selection; current values may be stale/unavailable. Retired/offline retained series remain addable; no fabricated live value. |
| 06-OP11 | Does History use raw samples or bucketed min/mean/max, and how are buckets chosen per scale? | Follow `W18.graph` bucketing; label the bucket/aggregation; no smoothing across gaps. |
| 06-OP12 | What are the gap, invalid-sample, timezone, and stale rules on the graph? | Show gaps, label invalid/stale data, use explicit controller timezone; no interpolation. |
| 06-OP13 | Should the dimension/device filters be multi-select, and does the modal need bulk select/clear or search for long lists? | Use single-select filters and no bulk actions in this draft; revisit if the real parameter count makes per-item checking impractical. |
| 06-OP14 | The numbering map is now 01 main, 02 control, 03 status, 04 configuration, 05 logs, 06 history; confirm it. | Keep `06`; the earlier missing-`03` gap is resolved by the control (02) and status (03) drafts. |
| 06-OP15 | Should download offer CSV/JSON or a default format? | Approved: explicit CSV/JSON choices; Telemetry and Operations have separate scope reviews. Query freezes on format selection. |
| 06-OP16 | Does download mean the current view or the full retained range? | Approved split: Telemetry exports visible series/window or current values; Operations exports its supported filtered retained query snapshot, not graph scope. Neither claims full lifetime coverage. |
| 06-OP17 | What are transfer/schema/coverage rules? | Approved: §1.6 visible-scope telemetry semantics and §1.10 exact-authority atomic owner operation export. All owner pages must validate before ANY file; partial telemetry rules do not weaken that invariant. Service bounds and capability qualification remain explicit. |
| 06-OP18 | Does History also own operation-record filters and export? | Resolved by approval: separate Operations context uses the same retained dataset as Logs, with filters, coverage, details, canonical usage and atomic owner CSV/JSON export (§1.10). No new algorithms/endpoints or unqualified capabilities implied. |

## 4. Full Screen Examples

### 4.1 History graph — Day scale, three dimensions

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 09:41:35                  |
+-----------------------------------------------------------------------------+
|  [📈 History ▾]  [Year] [Month] [Week] [Day] [Hour]  [☰ Parameters (3)]  [⬇]  |
+-----------------------------------------------------------------------------+
|  °C   30 ┤                                              ╱╲                  |
|       20 ┤                          ╱╲╱╲╱╲            ╱  ╲                 |
|       10 ┤            ╱╲╱╲╱╲╱╲╱╲╱╲╱      ╲╱╲╱╲╱╲╱╲╱                      |
|  %RH  80 ┤                                                                  |
|       60 ┤       ╱╲╱╲                                                       |
|       40 ┤  ╱╲╱╲     ╲╱╲╱╲                                                 |
|  kPa 120 ┤                                                                  |
|       80 ┤             ╱╲╱╲                                                |
|       40 ┤  ╱╲╱╲╱╲╱╲╱      ╲╱                                              |
|          └─────────────────────────────────────────────────── time         |
|  ● soil °C   ● air %RH   ● pressure kPa                            [Reset]  |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | [📈history] | 🐞debug | 🛑STOP     |
+-----------------------------------------------------------------------------+
```

### 4.2 Now graph — last 60 seconds

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 09:41:35                  |
+-----------------------------------------------------------------------------+
|  [⏱ Now ▾]                              [☰ Parameters (3)]  [⬇]    |
+-----------------------------------------------------------------------------+
|  Now · last 60 s                                              ● LIVE        |
|  °C   25 ┤                                        ╱╲╱╲╱╲                    |
|       22 ┤              ╱╲╱╲╱╲╱╲╱╲╱╲╱╲╱╲╱╲╱╲╱╲                            |
|  %RH  65 ┤                    ╱╲╱╲                                         |
|       60 ┤  ╱╲╱╲╱╲╱╲╱╲╱╲╱╲╱╲  ╲╱╲╱╲╱                                      |
|  kPa 118 ┤                                                                  |
|      112 ┤        ╱╲╱╲                                                      |
|      106 ┤  ╱╲╱╲╱    ╲╱                                                     |
|          └─────────────────────────────────────────────────── time         |
|  ● soil °C   ● air %RH   ● pressure kPa                            [Reset]  |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | [📈history] | 🐞debug | 🛑STOP     |
+-----------------------------------------------------------------------------+
```

### 4.3 Current-values table

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 09:41:35                  |
+-----------------------------------------------------------------------------+
|  [▦ Table ▾]                              [☰ Parameters (5)]  [⬇]  |
+-----------------------------------------------------------------------------+
|  Parameter           | Device | Value | Unit   | Quality | Updated          |
+----------------------+--------+-------+--------+---------+------------------+
|  Soil temperature    | VC-A   | 21.4  | °C     | ✔ OK    | 09:41:30         |
|  Air humidity        | WC-01  | 62    | %RH    | ✔ OK    | 09:41:28         |
|  Line pressure       | PC-01  | 118   | kPa    | ⚠ WRN   | 09:41:25         |
|  Light               | WC-01  | 320   | lux    | ✔ OK    | 09:41:20         |
|  SD free space       | WC-01  | 1.8   | kBytes | ✔ OK    | 09:41:18         |
|  Valve cycles        | VC-B   | 412   | counts | ✔ OK    | 09:41:10         |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | [📈history] | 🐞debug | 🛑STOP     |
+-----------------------------------------------------------------------------+
```

### 4.4 Parameter modal with dimension and device filters

```text
+-----------------------------------------------------------------------------+
|  Parameters (4 selected)                                             [✕]    |
+-----------------------------------------------------------------------------+
|  Dimension  [All] [kPa] [°C] [%RH] [lux] [Other]                            |
|  Device     [All] [PC-01] [WC-01] [VC-A] [VC-B]                            |
+-----------------------------------------------------------------------------+
|  ☑ Soil temperature         VC-A · °C · 21.4                               |
|  ☑ Air humidity             WC-01 · %RH · 62                                |
|  ☐ Line pressure            PC-01 · kPa · 118                               |
|  ☑ Light                    WC-01 · lux · 320                               |
|  ☐ Valve cycles             VC-B · counts · 412                             |
|  ☑ SD free space            WC-01 · kBytes · 1.8                            |
+-----------------------------------------------------------------------------+
|  [Cancel]                                                     [Apply]       |
+-----------------------------------------------------------------------------+
```

### 4.5 Download menu

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 09:41:35                  |
+-----------------------------------------------------------------------------+
|  [📈 History ▾]  [Year] [Month] [Week] [Day] [Hour]  [☰ Parameters (3)]  [⬇]  |
+-----------------------------------------------------------------------------+
|  Download                                                                    |
|  Scope: History · Day · visible window · 3 parameters                       |
|  Range: 2026-12-06 00:00 → 2026-12-06 09:41 UTC+03                         |
|                                                                             |
|  [CSV]                                                       [JSON]         |
|                                                                             |
|  [Cancel]                                                                    |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | [📈history] | 🐞debug | 🛑STOP     |
+-----------------------------------------------------------------------------+
```

The menu is anchored to the download button and overlays the display; `CSV` and
`JSON` export the same visible snapshot. In `Table` mode the range line reads
`current values`, and in `Now` mode it shows the recent window.

### 4.6 Equivalent graph-data table and historic series

```text
[Telemetry selected] [Operations]
[History] [Day] [Parameters (2)] [Download telemetry]
Graph: pressure / PC stable-id, calibration rev 7; visible gaps
[Show graph data] (expanded; same query and precision)
Bucket UTC        Series             Min    Mean   Max    N   Unit Quality
09:40..09:41      pressure / PC-id    117.2  118.1  119.0  6   kPa  valid
09:41..09:42      pressure / PC-id    --     --     --     0   kPa  gap
09:40..09:41      temp / VC-retired   21.3   21.4   21.5   4   C    valid
Catalog: PC-id online; VC-retired retained history available, current --
```

`N=0` is reported sample-count metadata, not an invented measured zero.
The graph-data alternative is not the current-values `Table` mode. Typed
quantity/unit and calibration/source discontinuities are visible in both.
Existing Telemetry sketches in §§2 and 4 omit the context selector for space;
it precedes the toolbar and is always labeled in the actual screen.

### 4.7 Operations filters, retained evidence and atomic export

```text
[Telemetry] [Operations selected]
Source/channel [supported owner retained projection]
Range [from UTC] [to UTC exclusive] Unknown times [explicit policy]
Historic target [All] Trigger [All] Outcome [All] [Apply]
Coverage: recent retained subset; gaps/unknown time disclosed; not full history
Operation ID             Requested  Common-meter  Destination  Outcome
9007199254740993         250 ml     248 ml        unknown      stopped
[Open exact recorded details] [Load older operations]
Usage: canonical measured 248 ml known; missing/excluded counts shown
[Export operations] -> Scope review [CSV] [JSON]
Preparing: authority A / generation G / high-water H, all pages validated
Conflict: assembly discarded, NO file offered; retry requires fresh review
Global STOP: ABORT_ALL remains shell-only
```

The wide example ID must remain the exact decimal string in both formats.
Successful file delivery requires all pages to validate under one exact pin;
even then coverage metadata identifies this as a retained subset, never complete
history. Requested volume, ACK and electrical isolation do not prove measured
destination delivery or mechanical closure.
