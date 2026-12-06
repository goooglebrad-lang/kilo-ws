# 06. History Screen — Parameter Graph And Current Values (Draft)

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

The middle of the screen has exactly two parts:

1. a **view-control toolbar** (`S06.VIW.TOOLBAR`) with, left to right, the mode
   control, the history scale buttons, the edit-parameters control, and the
   download-data button;
2. a **data display** (`S06.VIW.DISPLAY`) that is either a multi-parameter
   graph (`S06.GRAPH`) or a current-values data table (`S06.TABLE`).

The **parameter-selection modal** (`S06.PARAM`) and the **download menu**
(`S06.DOWNLOAD`) open over the screen from the toolbar. No other middle panels
are defined: the screen is a data viewer with its view controls.

Traceability: the graph, its table alternative, the visible range and the
series metadata refine `W18` (`W18.graph`, `W18.table`, `W18.range`, `W18.meta`);
retained data and gaps follow `W16` (`W16.rows`, `W16.coverage`); the download
action refines `W16.export`/`W18.export`; the parameter and device lists use the
inventory and diagnostics of `W17`.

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

The mode control selects exactly one of three modes:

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
The modal lists parameters from **all connected devices**, grouped by device;
each parameter item has a checkbox and can be checked or unchecked. The
selection is a draft until `Apply`; `Cancel` or closing the modal discards the
draft.

The modal provides two shortcut-filter groups:

- **Dimension** (`S06.PARAM.FILTER.DIM`) — `All`, `kPa`, `°C`, `%RH`, `lux`, and
  `Other`; `Other` covers special dimensions such as `kBytes`, `counts`, and
  similar units.
- **Device** (`S06.PARAM.FILTER.DEVICE`) — `All` plus one button per connected
  device.

The filters only narrow the list shown in the modal. They never change which
parameters are checked, so checks made under one filter survive switching to
another filter. Each item shows its name, device, dimension/unit, and current
value to make selection concrete. The modal also shows the selected count.

A parameter that remains selected after its device disconnects stays in the
view, marked stale; previously selected parameters from an unavailable device
are listed in a separate `unavailable` section so they can still be unchecked.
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

The button is disabled when no parameters are selected, when there is no data,
or when the connection is offline/stale; the reason stays visible. Downloading
does not change irrigation state.

### 1.7 Graph display

In `History` and `Now` modes the display is a **multi-parameter graph**
(`S06.GRAPH`):

- **One shared time axis** (`S06.GRAPH.TIME-AXIS`) for the whole graph.
- **One separate y-axis per dimension** (`S06.GRAPH.LANE.Y-AXIS`), not one per
  series. Parameters with the same dimension share that dimension's axis;
  different dimensions never share an axis. Each axis is labeled with its
  dimension/unit and is color-matched to its series.
- The graph is drawn as one **lane per dimension** (`S06.GRAPH.LANE`), stacked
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
- Values are current values only; this mode is not a historical table. It is
  the accessible, keyboard-readable alternative to the graph.
- Rows keep a stable order (device, then parameter) unless a sort is added later
  (open point). Unknown values show `—`, never zero; quality is shown as text,
  not only as color.
- No parameters selected shows `S06.TABLE.EMPTY` with the same prompt; no data
  or a failed query is labeled distinctly.

### 1.9 Read-only, states, and data rules

- **Read-only display** — this screen never issues an irrigation command. Mode,
  scale, zoom/pan, parameter selection, and download change only the view or the
  exported snapshot.
- **Connected devices only for adding** — the parameter modal lists devices that
  are connected. A selected parameter whose device later disconnects stays
  selected and is marked stale.
- **No fabricated data** — gaps are gaps; invalid samples are not connected;
  unknown is not zero; measured values are never inferred from requests.
- **Units and dimensions** — a parameter's dimension/unit determines its axis;
  incompatible units never share an axis.
- **Time** — the time axis uses controller time with an explicit timezone;
  invalid or stale data is labeled.
- **Selection scope** — selected parameters are a view preference, not
  controller configuration; whether the selection persists across reloads is an
  open point.
- **Accessibility** — the table mode mirrors the graph, the legend does not rely
  on color alone, and the graph and modal are keyboard-operable.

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
- The bar contains only these controls and never reorders; download stays at the
  far right.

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
| Dimension lane | One vertical lane per dimension, with its own y-axis |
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
- No matches shows a list-level empty state; no connected devices shows the
  reason.

### 2.8 States

- **No parameters selected** — the display shows a prompt to open Parameters.
- **No data / gaps** — the graph shows gaps without interpolation; the table
  marks unknown values. An empty series is not an empty query.
- **Loading** — a loading indicator while the selected series load; existing
  data remains visible where possible.
- **Query error** — an inline error with retry; previous data stays labeled as
  previous rather than presented as current.
- **Stale/offline** — a stale banner marks last-known series and table values;
  the parameter list cannot add new devices, and zoom/pan still work on the last
  known data.
- **Many dimensions** — lanes may need vertical scrolling; axis/lane behavior
  with many dimensions is an open point.
- **Download progress** — the download menu shows preparing/downloading/partial/
  failed; a partial file is marked partial, never complete.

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
  guaranteed cancel (open point).

## 3. Detailed Description

### 3.1 Identifier Index

| ID | Element | Type | Notes |
| --- | --- | --- | --- |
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
| `S06.VIW.DISPLAY` | Data display | Region | Graph or table |
| `S06.VIW.EMPTY` | No-selection empty state | Text | Prompt to open Parameters |
| `S06.VIW.LOADING` | Loading indicator | Indicator | Selected series loading |
| `S06.VIW.ERROR` | Query error | Text/action | Inline failure with retry |
| `S06.VIW.ERROR.RETRY` | Retry | Button | Retries the failed query |
| `S06.VIW.STALE` | Stale banner | Banner | Last-known data; no new devices |
| `S06.GRAPH` | Parameter graph | Chart region | History and Now modes |
| `S06.GRAPH.PLOT` | Plot area | Chart | Series and lanes |
| `S06.GRAPH.TIME-AXIS` | Time axis | Axis | One shared horizontal axis |
| `S06.GRAPH.LANE` | Dimension lane | Repeated lane | One per dimension; identity `S06.GRAPH.LANE[d-<dimension>]` |
| `S06.GRAPH.LANE.Y-AXIS` | Dimension y-axis | Axis | One per lane; dimension/unit label |
| `S06.GRAPH.SERIES` | Series | Repeated line | One per parameter; identity `S06.GRAPH.SERIES[s-<param>]` |
| `S06.GRAPH.LEGEND` | Legend | Legend | Parameter, device, color |
| `S06.GRAPH.CURSOR` | Cursor readout | Readout | Time and values under the cursor |
| `S06.GRAPH.RESET` | Reset view | Button | Restores auto-scale/default window |
| `S06.GRAPH.LIVE` | Live/paused indicator | Status | `LIVE` or `PAUSED` in Now mode |
| `S06.GRAPH.RESUME` | Resume live | Button | Returns Now mode to live follow |
| `S06.GRAPH.EMPTY` | Graph empty state | Text | No data versus empty query |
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
| `S06.PARAM.FILTER.DEVICE` | Device filters | Group | `All` + connected devices |
| `S06.PARAM.LIST` | Parameter list | List (scroll) | Grouped by device |
| `S06.PARAM.ITEM` | Parameter item | Repeated item | Identity `S06.PARAM.ITEM[p-<param>]` |
| `S06.PARAM.ITEM.CHECK` | Checkbox | Checkbox | Selects/deselects the parameter |
| `S06.PARAM.ITEM.NAME` | Parameter name | Text | Display name |
| `S06.PARAM.ITEM.DEVICE` | Device | Text | Source device |
| `S06.PARAM.ITEM.DIM` | Dimension/unit | Text | Unit label |
| `S06.PARAM.ITEM.VALUE` | Current value | Text | Current value or unknown |
| `S06.PARAM.UNAVAILABLE` | Unavailable selected | Section | Selected parameters of disconnected devices |
| `S06.PARAM.COUNT` | Selected count | Text | Live draft count |
| `S06.PARAM.EMPTY` | Empty list state | Text | No matches / no connected devices |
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
| `S06.DOWNLOAD.F3` | Partial/failure handling | Export flow | Marks partial delivery and failures; never claims complete |
| `S06.DOWNLOAD.F4` | Download gating | Offline/stale/empty | Disables download with the reason preserved |
| `S06.GRAPH.F1` | History graph | History mode | Draws retained series over the selected window |
| `S06.GRAPH.F2` | Now graph | Now mode | Draws a rolling recent window and follows live |
| `S06.GRAPH.F3` | Lanes and axes | Series set | One lane/axis per dimension; same dimension shares |
| `S06.GRAPH.F4` | Pan and zoom | Drag/pinch/wheel | Scales and shifts the time and value axes |
| `S06.GRAPH.F5` | Reset | Reset click | Restores auto-scale and the default window |
| `S06.GRAPH.F6` | Gaps/unknown | Data update | Gaps stay gaps; no interpolation over invalid samples |
| `S06.GRAPH.F7` | Legend/accessibility | Series set | Names, devices, colors; not color-only |
| `S06.GRAPH.F8` | Live pause/resume | Interaction | Pauses live follow; resume returns to live |
| `S06.TABLE.F1` | Current-values rows | Table mode | One row per selected parameter |
| `S06.TABLE.F2` | Scroll/sticky header | Overflow | Scroll both ways; header remains visible |
| `S06.TABLE.F3` | Unknown/quality | Data update | `—` and text quality; unknown is not zero |
| `S06.PARAM.F1` | All connected parameters | Modal open | Lists parameters from all connected devices |
| `S06.PARAM.F2` | Checkbox draft | Item toggle | Checks/unchecks without applying |
| `S06.PARAM.F3` | Dimension filter | Filter click | Narrows the list; selection is unchanged |
| `S06.PARAM.F4` | Device filter | Filter click | Narrows the list; selection is unchanged |
| `S06.PARAM.F5` | Apply/cancel | Buttons/Escape | Apply commits; Cancel/Escape discards |
| `S06.PARAM.F6` | Unavailable selected | Disconnect | Keeps selected series, marked stale, and allows unchecking |
| `S06.VIW.F4` | Empty/error/stale | Data state | Distinguishes no selection, no data, failed query, and stale |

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
| `S06.GRAPH.LANE` | `°C` lane | One per dimension | Active series / empty | Shows one dimension's series | Empty dimension hidden or labeled |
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
| `S06.PARAM.FILTER.DEVICE` | `[All] [PC-01] [WC-01] [VC-A]` | Device shortcuts | One active filter | Narrows the list by device | Connected devices only |
| `S06.PARAM.ITEM.CHECK` | `☑` / `☐` | Selection | Checked / unchecked | Toggles the draft | Not applied until Apply |
| `S06.PARAM.ITEM.VALUE` | `21.4` | Current value | Value or unknown | Makes selection concrete | Unknown marked |
| `S06.PARAM.UNAVAILABLE` | `SD free space (WC-01 offline)` | Previously selected | Stale selected | Allows unchecking | Not addable while disconnected |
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
| 06-OP4 | Where does the parameter list come from, and how often is it refreshed? | Use the connected-device inventory/telemetry metadata; refresh on modal open and on inventory change. |
| 06-OP5 | How are dimensions/units defined, and should special units (`kBytes`, `counts`) get their own filter chips or stay under `Other`? | Treat the dimension/unit as the axis identity; never merge incompatible units; group special units under `Other` until specified. |
| 06-OP6 | How should many dimensions/lanes behave (vertical scroll, max axes, hiding empty lanes)? | Allow the lane area to scroll vertically; hide or label empty dimensions; confirm limits. |
| 06-OP7 | What exact pan/zoom gestures, keyboard controls, per-lane vertical zoom, and reset semantics apply? | Drag/pinch/wheel with a reset; add keyboard equivalents; reset restores auto-scale and the scale window. |
| 06-OP8 | Does the table need sorting, column selection, or frozen columns beyond the sticky header? | No sorting in this draft; sticky header and two-way scroll; confirm needs. |
| 06-OP9 | Does the parameter selection persist across mode switches, reloads, or sessions? | Persist across modes in the session; confirm reload/session persistence and URL encoding. |
| 06-OP10 | How are selected parameters of a disconnected device handled in the modal and axes? | Keep them as stale series, list them under `unavailable`, and allow unchecking. |
| 06-OP11 | Does History use raw samples or bucketed min/mean/max, and how are buckets chosen per scale? | Follow `W18.graph` bucketing; label the bucket/aggregation; no smoothing across gaps. |
| 06-OP12 | What are the gap, invalid-sample, timezone, and stale rules on the graph? | Show gaps, label invalid/stale data, use explicit controller timezone; no interpolation. |
| 06-OP13 | Should the dimension/device filters be multi-select, and does the modal need bulk select/clear or search for long lists? | Use single-select filters and no bulk actions in this draft; revisit if the real parameter count makes per-item checking impractical. |
| 06-OP14 | The numbering map is now 01 main, 02 control, 03 status, 04 configuration, 05 logs, 06 history; confirm it. | Keep `06`; the earlier missing-`03` gap is resolved by the control (02) and status (03) drafts. |
| 06-OP15 | Should the download button open a CSV/JSON menu (this draft) or download one default format directly? | Use one button that opens the two-format menu; confirm the preferred default and whether a menu is wanted. |
| 06-OP16 | Does "download data" mean the current view (selected parameters and visible window) or the full retained range? | Export the current view as shown; confirm whether a full-range export is also needed and how it is bounded. |
| 06-OP17 | What are the size bounds, aggregation, partial-download, offline/stale, filename, and schema rules for download? | Follow `W16.export`/`W18.export`: bounded snapshot, units/schema/quality, formula-safe CSV, partial marked, disabled offline. |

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
