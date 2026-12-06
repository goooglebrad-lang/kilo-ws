# 01. Main Screen — Panels And Navigation (Draft)

Status: **draft design, not implementation evidence**. This document is a
per-screen UI draft that elaborates the product web UI at the control level. It
inherits the interaction contract, ID rules and state/evidence model from
`requirements/webui/screen-specification.md`. All sketches are ASCII/Unicode
schematics, not pixel-perfect artwork. Unicode icons are illustrative glyphs
that production may render with an icon font or SVG; some glyphs render
double-width, so frame alignment in the sketches is approximate. State names,
values and readings are illustrative, never fabricated live data.

## 1. Common Description

Screen 01 is the main screen — the default view the operator sees after the web
UI loads on a phone. Its top contains three stacked regions:

- the **top status bar** (`S01.HDR`), a single row of four facts;
- the **system status panel** (`S01.STS`), directly below it, a row of three
  system-health items; and
- the **local weather dashboard** (`S01.WX`), below that, whose first row shows
  air pressure and illuminance.

Between the weather dashboard and the bottom navigation, the main content area
shows the **irrigating-events list** (`S01.EVT`).

At the bottom, a **navigation bar** (`S01.NAV`) holds the section buttons and an
emergency-stop control.

### 1.1 Top status bar

The top bar gives, at a glance, four independent facts, ordered left to right.

1. **System identity** — the product name `TIS` with its brand icon, a green
   leaf.
2. **Web UI connection** — whether this browser session can reach the system,
   shown as a host icon, a connection-status icon, and a short word:
   `Connected`, `Disconnected`, or `Warning`.
3. **Controlled system status** — the health/activity of the irrigation system
   itself, shown as a robot icon, a status icon, and a short word: `OK`, `WARN`,
   `ERR`, `IRR`, or `UNK`.
4. **System date and time** — the irrigation system's own date and time
   (controller time, not the client's), shown on the right and updated every
   second.

The four clusters are deliberately independent:

- **Connection** describes the *transport* between this web UI and the system.
- **System status** describes the *system's own state*, which cannot be known
  without a working connection — it then becomes `UNK`.
- `Warning` on the connection means transport still works but is degraded
  (errors present, data still flowing); it must not be confused with `WARN`,
  which is a system-level health state.
- **Date and time** is the *controller's* clock, not the browser's; it ticks
  every second but shows only authoritative irrigation time (stale-marked when
  there is no fresh controller time).
- **Brand** is the only interactive element: clicking the leaf icon or the
  `TIS` text returns to the main first screen (screen 01).

The bar is informational and read-only apart from one control: the brand
(`S01.HDR.BRAND`) is a navigation link back to the main first screen. The bar
contains no actuator or editable control in this draft. It must remain readable
on a narrow phone width without wrapping to a second line. Icons and words are
the visible channels; color is a reinforcement only and never the sole signal
(no color-only meaning).

Traceability: these four clusters re-express the formal shell elements for the
phone form factor — `S01.HDR.BRAND` ↔ `W00.identity`, `S01.HDR.CONN` ↔
`W00.link`, `S01.HDR.SYS` ↔ `W00.ready`, `S01.HDR.DATETIME` ↔ `W00.clock`.
The approved screen decisions are the general UI requirements reconciled into
the formal specification; controller safety, evidence and capability constraints
remain mandatory. The shared shell is used by screens 01 through 07.

At narrow widths, compact localized labels and a compact controller date/time
may be used with the complete value available to assistive technology and in
the screen content. Never shrink text below readability or require horizontal
page scrolling. Navigation may wrap into a bounded panel while STOP remains
pinned, visible and reachable; the schematics do not prescribe literal widths.

### 1.2 System status panel

Directly below the top bar, the system status panel (`S01.STS`) shows three
quantitative system-health items, ordered left to right:

1. **System on-time** (`S01.STS.UPTIME`) — how long the system has been running,
   shown as days, hours, minutes and seconds using bare digits with delimiters
   (for example `15:03:24:51`).
2. **Main water tank** (`S01.STS.TANK`) — a tank image with blue fill, the
   percentage of remaining water, the remaining water in liters, and a forecast
   of how many days the available water will last for irrigation, generated from
   the previous few days' consumption.
3. **Main accumulator / battery** (`S01.STS.POWER`) — a battery image with fill,
   the charge percentage, an estimated working time when the system is
   discharging or a charging time when qualified PSU evidence reports charging,
   and a power-source sign showing whether the system runs on battery or
   on external power.

The panel is read-only and distinct from the `S01.HDR.SYS` status word in the
top bar: the bar gives a single health/activity verdict, while this panel shows
quantitative values. Every value is capability-gated: a tank or battery the
hardware does not measure is shown as unknown, never fabricated, and each value
carries its own source/quality/age and is stale-marked rather than silently kept
green.

Traceability: the panel re-expresses part of `W05.gauges` (uptime, tank level,
battery/accumulator charge) for the phone form factor.

### 1.3 Local weather dashboard

Below the system status panel, the local weather dashboard (`S01.WX`) shows
ambient conditions from a local weather source. Its first row has two items
ordered left to right:

1. **Air pressure** (`S01.WX.PRESSURE`) — an air-pressure (barometer) icon, the
   pressure value with unit, and a mini-histogram that places the current
   pressure on a range from "cloudy" (low) to "sunny" (high), with small cloud
   and sun icons marking the ends.
2. **Illuminance** (`S01.WX.LIGHT`) — an illuminance icon, the illuminance
   value in lux, and a range bar that places the current
   illuminance on a range from twilight (low) to full direct sunlight (high),
   with small night and sun icons marking the ends.

Its second row has two more items, ordered left to right:

3. **Humidity** (`S01.WX.HUMIDITY`) — a humidity icon, the humidity value, and a
   mini-histogram with small water-drop icons marking the minimum and maximum
   ends.
4. **Temperature** (`S01.WX.TEMP`) — a temperature (thermometer) icon, the
   temperature value with unit, and a thermometer-style mini-histogram showing
   the current temperature within its range.

The dashboard is read-only. Values are capability-gated: a reading the local
weather source does not provide is shown as unknown, never fabricated, and is
stale-marked rather than silently kept green. Units, ranges and calibration are
illustrative and must come from the commissioned sensor.

Traceability: the weather items refine the ambient environment readings in
`W05.environment` (light) and the draft's pressure/light readings; they are not
soil-moisture or hydraulic values.

### 1.4 Bottom navigation and emergency stop

At the bottom of screen 01, the navigation panel (`S01.NAV`) holds the section
buttons, ordered left to right, with an emergency-stop control at its right end:

1. **control** (`S01.NAV.CONTROL`) — control icon; opens the control screen.
2. **status** (`S01.NAV.STATUS`) — status icon; opens the status screen.
3. **cfg** (`S01.NAV.CFG`) — configuration icon; opens the configuration screen.
4. **logs** (`S01.NAV.LOGS`) — logs icon; opens the logs screen.
5. **history** (`S01.NAV.HISTORY`) — chart icon; opens the history screen.
6. **debug** (`S01.NAV.DEBUG`) — debug icon; opens the debug screen.
7. **STOP** (`S01.NAV.STOP`) — stop icon; emergency stop (see below).

Exactly one destination is active on screens 02 through 07 and their secondary
views. Screen 01 is home, reached through the brand, and has no active bottom
destination. Section buttons are navigation only and work offline for cached
views, which stay visibly stale.

`S01.NAV.STOP` is not navigation. It is a safety control that immediately
dispatches the global stop (`ABORT_ALL`) and opens the abort/suspension status,
without pre-confirmation and not blocked by an offline link, a dirty form, an
open dialog or an invalid clock. It reports dispatch failure or an unknown
outcome honestly; it never claims a physical stop that is not evidenced.

Global STOP is the only Web UI stop action: it aborts owned delivery work,
clears queued work and latches automatic watering suspended. Dismissal, ON,
fault acknowledgement and reconnection never clear that latch. A separate
readiness-gated review in Configuration deliberately re-enables automation.
No exact-operation Stop button is added in web operation details. This does
not remove backend or fixed-hardware local operation-specific stop semantics.

Traceability: `S01.NAV.CONTROL` and the other section buttons correspond to the
shell navigation (`W00.nav`) and its mobile menu equivalent (`W00.menu`).
`S01.NAV.STOP` corresponds to the safety action `W00.abort`; placing it in the
bottom bar is approved. Target sizing and separation still require accidental-
press and accessibility qualification; no pre-confirmation delays STOP.

### 1.5 Main content — irrigating events

Between the weather dashboard and the bottom navigation, the main content area
shows the irrigating-events list (`S01.EVT`): recent irrigation events, newest
first, in a scrollable list. Each event row has five fields, ordered left to
right:

1. **Date and time** (`S01.EVT.ROW.TIME`) — when the event occurred (controller
   time).
2. **Event text** (`S01.EVT.ROW.TEXT`) — a short label such as "Irrigation".
3. **Line / valve** (`S01.EVT.ROW.TARGET`) — the irrigation line index or the
   valve/zone the event concerns.
4. **Water consumed** (`S01.EVT.ROW.WATER`) — the water used by the event, with
   unit.
5. **Status** (`S01.EVT.ROW.STATUS`) — `OK`, `WARN`, or `FAILED`.

The list is read-only. Date/time and values come from the authoritative event
record with their quality/age; unknown values are marked, never fabricated, and
status uses icon plus text (no color-only meaning).

Traceability: `S01.EVT` refines the recent-log projection in `W05.log` for the
main content area. The exact meaning of the "line/valve" field is flagged in the
open points.

## 2. View Draft

### 2.1 Top status bar

Phone web UI, top of the screen. Single row, four clusters left to right; the
date/time is right-aligned.

```text
+----------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 05:41:35            |
+----------------------------------------------------------------------+
```

The brand cluster (`🌿 TIS`) is the only clickable element in the bar; clicking
it returns to the main first screen.

Symbol legend:

| Symbol | Meaning | ID |
| --- | --- | --- |
| `🌿` | Green leaf icon (system brand) | `S01.HDR.BRAND.ICON` |
| `TIS` | System name text | `S01.HDR.BRAND.TEXT` |
| `🖥` | Host icon (web UI connection) | `S01.HDR.CONN.ICON` |
| `✔` / `✖` / `⚠` | Connection status icon: connected / disconnected / warning | `S01.HDR.CONN.STATE.ICON` |
| `Connected` | Connection state word | `S01.HDR.CONN.STATE` |
| `🤖` | Robot icon (controlled system) | `S01.HDR.SYS.ICON` |
| `✔` / `⚠` / `✖` / `💧` / `❓` | Status icon per state: OK / WARN / ERR / IRR / UNK | `S01.HDR.SYS.STATE.ICON` |
| `OK` | System status word | `S01.HDR.SYS.STATE` |
| `🕒` | Clock icon (system time) | `S01.HDR.DATETIME.ICON` |
| `2026-12-06 05:41:35` | System (irrigation) date/time, updated every second | `S01.HDR.DATETIME.TEXT` |

State variants (the bar renders one value per cluster at a time):

```text
Connection (S01.HDR.CONN.STATE):    Connected ✔ | Disconnected ✖ | Warning ⚠
System status (S01.HDR.SYS.STATE):  OK ✔ | WARN ⚠ | ERR ✖ | IRR 💧 | UNK ❓
System date/time (S01.HDR.DATETIME.TEXT): controller time, ticks every second;
                                           stale-marked when no fresh controller time
```

```text
+----------------------------------------------------------------------+
| 🌿 TIS   🖥 ✖ Disconnected   🤖 ❓ UNK   🕒 2026-12-06 05:41:35        |
+----------------------------------------------------------------------+
```

### 2.2 System status panel

Directly below the top bar, a row of three items left to right. The order is
kept on narrow phones; the panels compress rather than reorder.

```text
+-----------------------------------------------------------------------------+
|  On time            |  🛢 Water tank             |  🔋 Accumulator            |
|  15:03:24:51        |  ██████░░░░  62% · 4.2 L   |  ████████░░  78%          |
|                     |  ≈ 3.2 days of irrigation  |  🔌 ext. power · 1h to full|
+-----------------------------------------------------------------------------+
```

Second example — running on battery, tank low:

```text
+-----------------------------------------------------------------------------+
|  On time            |  🛢 Water tank             |  🔋 Accumulator            |
|  03:11:07:46        |  ██░░░░░░░░  18% · 1.2 L   |  ███░░░░░░░  27%          |
|                     |  ≈ 0.9 days of irrigation  |  🔋 on battery · 6h left   |
+-----------------------------------------------------------------------------+
```

Icon legend: `🛢` water tank, `🔋` accumulator / battery, `🔌` external power.
The first example shows external power (charging time); the second shows on
battery (working time). Fill bars: `█` filled, `░` empty (blue water fill is a
color reinforcement only).

### 2.3 Local weather dashboard

Below the system status panel, the weather dashboard (`S01.WX`) with two rows:
air pressure and illuminance on the first row, humidity and temperature on the
second, each ordered left to right.

```text
+-----------------------------------------------------------------------------+
|  🌬 Air pressure                          |  💡 Illuminance                    |
|  1013 hPa                                 |  32 000 lx                         |
|  ☁ ▕████░░░░▏ ☀                           |  🌙 ▕██████░░▏ ☀                   |
|  💧 Humidity                              |  🌡 Temperature                    |
|  58%                                      |  +21.5 °C                          |
|  💧 ▕████░░░░▏ 💧                         |  🌡 ▕█████░░░▏                     |
+-----------------------------------------------------------------------------+
```

Icon legend: `🌬` air pressure, `💡` illuminance, `☁` cloudy (low pressure), `☀`
sunny / full sun (high), `🌙` night / twilight (low light), `💧` humidity (and
the min/max water-drop ends), `🌡` temperature (thermometer). The range bar marks
where the current reading sits between the two ends; it is a current-position
indicator, not a stored history.

### 2.4 Bottom navigation and emergency stop

At the bottom of the phone screen, a navigation bar with the control button
leftmost, the other section buttons, and the emergency-stop control at the right
end.

```text
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | 📈history | 🐞debug | 🛑STOP |
+-----------------------------------------------------------------------------+
```

Icon legend: `🎛` control, `🟢` status, `⚙` configuration, `📄` logs, `📈`
history (chart), `🐞` debug, `🛑` emergency stop (safety, red). The active
section button is highlighted; the text label remains the primary cue (no
color-only meaning). `🛑STOP` is visually distinct from the navigation buttons
because it is a safety action, not a destination.

### 2.5 Main content — irrigating events

Between the weather dashboard and the bottom navigation, the irrigating-events
list, newest first.

```text
+-----------------------------------------------------------------------------+
| Irrigating events                                                           |
+-----------------------------------------------------------------------------+
| Date/time            | Event      | Line/valve | Water  | Status            |
| 2026-12-06 05:39:12  | Irrigation | line 1 V01 | 250 ml | ✔ OK              |
| 2026-12-06 05:20:03  | Irrigation | line 2 V03 | 180 ml | ⚠ WARN            |
| 2026-12-05 21:10:44  | Irrigation | line 1 V02 | 0 ml   | ✖ FAILED          |
| ...                                                                         |
+-----------------------------------------------------------------------------+
```

Status icons: `✔` OK, `⚠` WARN, `✖` FAILED; the word is authoritative. The list
scrolls, and older events load on scroll (see open points). Event time is the
controller's event time.

## 3. Detailed Description

### 3.1 Identifier Index

| ID | Label | Type | Purpose |
| --- | --- | --- | --- |
| `S01.HDR` | Top status bar | Container | Persistent single-row status strip at the top of screen 01 |
| `S01.HDR.BRAND` | System identity cluster | Link cluster | Container for the brand icon and name; the whole cluster is clickable |
| `S01.HDR.BRAND.ICON` | Leaf icon | Icon | Green leaf (`🌿`); the system brand mark |
| `S01.HDR.BRAND.TEXT` | `TIS` | Text | Static system name |
| `S01.HDR.BRAND.LINK` | Brand link | Navigation link | Clicking the icon or `TIS` returns to the main first screen (screen 01) |
| `S01.HDR.CONN` | Web UI connection cluster | Cluster | Shows whether this browser reaches the system |
| `S01.HDR.CONN.ICON` | Host icon | Icon | Host/network glyph (`🖥`) for the web UI connection |
| `S01.HDR.CONN.STATE.ICON` | Connection status icon | Icon | `✔` / `✖` / `⚠` marker matching the connection word |
| `S01.HDR.CONN.STATE` | Connection word | Status text | `Connected` / `Disconnected` / `Warning` |
| `S01.HDR.SYS` | Controlled system status cluster | Cluster | Shows the system's own health/activity |
| `S01.HDR.SYS.ICON` | Robot icon | Icon | Robot glyph (`🤖`) for the controlled system |
| `S01.HDR.SYS.STATE.ICON` | Status icon | Icon | `✔` / `⚠` / `✖` / `💧` / `❓` marker matching the status word |
| `S01.HDR.SYS.STATE` | System status word | Status text | `OK` / `WARN` / `ERR` / `IRR` / `UNK` |
| `S01.HDR.DATETIME` | System date and time cluster | Cluster | Shows the controller's date and time, updated every second |
| `S01.HDR.DATETIME.ICON` | Clock icon | Icon | Clock glyph (`🕒`) for the system time |
| `S01.HDR.DATETIME.TEXT` | Date/time text | Text | Irrigation date and time; ticks every second |
| `S01.STS` | System status panel | Container | Quantitative status panel below the top bar |
| `S01.STS.UPTIME` | System on-time | Text | Runtime as days:hours:minutes:seconds digits |
| `S01.STS.TANK` | Main water tank | Cluster | Tank level display |
| `S01.STS.TANK.IMAGE` | Tank image | Graphic | Tank glyph with blue fill proportional to level |
| `S01.STS.TANK.PERCENT` | Tank percent | Text | Remaining water percent |
| `S01.STS.TANK.LITERS` | Tank liters | Text | Remaining water in liters |
| `S01.STS.TANK.FORECAST` | Tank days forecast | Text | Estimated days the available water lasts for irrigation, from recent consumption |
| `S01.STS.POWER` | Accumulator / battery | Cluster | Battery charge display |
| `S01.STS.POWER.IMAGE` | Battery image | Graphic | Battery glyph with fill proportional to charge |
| `S01.STS.POWER.PERCENT` | Battery percent | Text | Charge percent |
| `S01.STS.POWER.TIME` | Runtime / charge time | Text | Working time (discharging) or time to full (external power) |
| `S01.STS.POWER.SOURCE` | Power-source sign | Status icon/text | External power or on battery |
| `S01.WX` | Local weather dashboard | Container | Ambient weather panel below the status panel |
| `S01.WX.PRESSURE` | Air pressure item | Item | Pressure icon, value and range bar |
| `S01.WX.PRESSURE.ICON` | Air-pressure icon | Icon | Barometer-style glyph (`🌬`) |
| `S01.WX.PRESSURE.VALUE` | Pressure value | Text | Current pressure with unit |
| `S01.WX.PRESSURE.HIST` | Pressure range bar | Mini-histogram | Current pressure within cloudy→sunny range, cloud/sun end icons |
| `S01.WX.LIGHT` | Illuminance item | Item | Illuminance icon, value and range bar |
| `S01.WX.LIGHT.ICON` | Illuminance icon | Icon | Light glyph (`💡`) |
| `S01.WX.LIGHT.VALUE` | Illuminance value | Text | Current illuminance in lux |
| `S01.WX.LIGHT.HIST` | Illuminance range bar | Mini-histogram | Current illuminance within twilight→full-sun range, night/sun end icons |
| `S01.WX.HUMIDITY` | Humidity item | Item | Humidity icon, value and range bar |
| `S01.WX.HUMIDITY.ICON` | Humidity icon | Icon | Moisture glyph (`💧`) |
| `S01.WX.HUMIDITY.VALUE` | Humidity value | Text | Current relative humidity with unit |
| `S01.WX.HUMIDITY.HIST` | Humidity range bar | Mini-histogram | Current humidity between min/max water-drop ends |
| `S01.WX.TEMP` | Temperature item | Item | Thermometer icon, value and range bar |
| `S01.WX.TEMP.ICON` | Temperature icon | Icon | Thermometer glyph (`🌡`) |
| `S01.WX.TEMP.VALUE` | Temperature value | Text | Current temperature with unit |
| `S01.WX.TEMP.HIST` | Temperature range bar | Mini-histogram | Thermometer-style range with current temperature |
| `S01.NAV` | Bottom navigation | Navigation bar | Persistent navigation bar with section buttons and an emergency stop |
| `S01.NAV.CONTROL` | control button | Navigation button | Control icon + `control`; opens the control screen |
| `S01.NAV.STATUS` | status button | Navigation button | Status icon + `status`; opens the status screen |
| `S01.NAV.CFG` | cfg button | Navigation button | Configuration icon + `cfg`; opens the configuration screen |
| `S01.NAV.LOGS` | logs button | Navigation button | Logs icon + `logs`; opens the logs screen |
| `S01.NAV.HISTORY` | history button | Navigation button | Chart icon + `history`; opens the history screen |
| `S01.NAV.DEBUG` | debug button | Navigation button | Debug icon + `debug`; opens the debug screen |
| `S01.NAV.STOP` | STOP button | Safety button | Stop icon + `STOP`; dispatches ABORT_ALL and opens abort/suspension status |
| `S01.NAV.ACTIVE` | Active indicator | State | One active destination on 02-07, none on home 01 |
| `S01.EVT` | Irrigating events list | List (main content) | Scrollable recent irrigation events |
| `S01.EVT.ROW` | Event row | Repeated row | One event; stable identity `S01.EVT.ROW[e-<id>]` |
| `S01.EVT.ROW.TIME` | Event date/time | Text | When the event occurred (controller time) |
| `S01.EVT.ROW.TEXT` | Event text | Text | Short label, e.g. `Irrigation` |
| `S01.EVT.ROW.TARGET` | Line / valve target | Text | Irrigation line index or valve/zone |
| `S01.EVT.ROW.WATER` | Water consumed | Text | Water used by the event, with unit |
| `S01.EVT.ROW.STATUS` | Event status | Status text/icon | `OK` / `WARN` / `FAILED` |

### 3.2 Functionality Features

Each feature below maps to one or more controls in §3.1 and is described by its
trigger, behavior and outcome.

| Feature ID | Functionality | Trigger | Behavior / outcome |
| --- | --- | --- | --- |
| `S01.HDR.F1` | Brand display | Screen load | Always renders `S01.HDR.BRAND` (leaf + `TIS`) with no dependency on transport or system state |
| `S01.HDR.F2` | Connection indication | Transport event / snapshot age change | `S01.HDR.CONN` renders its status icon and word from live link state; `Connected` requires a recent complete snapshot, `Disconnected` means no transport, `Warning` means data still flows with errors |
| `S01.HDR.F3` | System status indication | System state publication | `S01.HDR.SYS` reflects the authoritative system state; without a working connection it shows `UNK` |
| `S01.HDR.F4` | State icon/text pairing | Any state change | Each state renders its icon and word together; color is a reinforcement, never the sole channel |
| `S01.HDR.F5` | Non-interference | Any change | Apart from the brand navigation (`S01.HDR.F7`), the bar is read-only and never issues a command or blocks a safety action |
| `S01.HDR.F6` | System clock display | Screen load + 1 s tick | `S01.HDR.DATETIME` shows the controller's irrigation date/time (never the client clock) and advances every second; stale-marked when no fresh controller time is available |
| `S01.HDR.F7` | Brand navigation | Click/tap or keyboard activation on `S01.HDR.BRAND` | Returns to the main first screen (screen 01); from the main screen itself it returns to its top/root without side effects |
| `S01.STS.F1` | On-time display | Screen load + 1 s tick | Shows WC/CCU boot-scoped monotonic runtime; extrapolate only while its uptime anchor is fresh, independent of civil-clock validity |
| `S01.STS.F2` | Tank level display | Tank telemetry / ledger update | `S01.STS.TANK` renders fill, percent and liters from one commissioned source; unknown when unsupported |
| `S01.STS.F3` | Battery charge display | Battery telemetry update | `S01.STS.POWER` renders fill and percent from a real source; unknown when unsupported |
| `S01.STS.F4` | Power source / time estimate | Power-state change | Shows supply and qualified PSU state: time-to-full while charging, runtime while discharging, full/idle/unknown otherwise |
| `S01.STS.F5` | Non-interference | Any change | The panel is read-only and never issues a command |
| `S01.STS.F6` | Tank days-of-water forecast | Tank / usage-history update | Estimates how many days the available water will last for irrigation from the previous few days' consumption; unknown when level or usage history is insufficient |
| `S01.WX.F1` | Weather dashboard display | Weather source update | Renders the weather items from the commissioned local weather source; read-only |
| `S01.WX.F2` | Air pressure indication | Pressure update | Shows the pressure value and a range bar placing it between cloudy (low) and sunny (high) |
| `S01.WX.F3` | Illuminance indication | Light update | Shows the illuminance value and a range bar placing it between twilight (low) and full sun (high) |
| `S01.WX.F4` | Unknown / stale handling | Update / age change | Unknown when the source lacks the reading; stale-marked, never fabricated |
| `S01.WX.F5` | Non-interference | Any change | The dashboard is read-only and never issues a command |
| `S01.WX.F6` | Humidity indication | Humidity update | Shows the humidity value and a range bar with min/max water-drop ends |
| `S01.WX.F7` | Temperature indication | Temperature update | Shows the temperature value and a thermometer-style range bar |
| `S01.NAV.F1` | Section navigation | Click/tap or keyboard on a nav button | Switches destination; one active on 02-07, none on home 01 |
| `S01.NAV.F2` | Active indication | Screen change | Marks the current screen's button; label plus style, not color-only |
| `S01.NAV.F3` | Offline navigation | Offline + click | Opens cached views (kept visibly stale); no controller command |
| `S01.NAV.F4` | Non-interference | Any change | Issues no actuator command; it is navigation only |
| `S01.NAV.F5` | Emergency stop | Click/tap or keyboard on `S01.NAV.STOP` | Immediately dispatches the global stop (ABORT_ALL) then opens abort/suspension status; not blocked by offline link, dirty form, dialog or clock; reports dispatch failure/unknown honestly |
| `S01.EVT.F1` | Event list display | Event-log update / screen load | Renders recent irrigation events newest-first in a scrollable list |
| `S01.EVT.F2` | Event row fields | Per row | Shows date/time, event text, line/valve, water consumed and status |
| `S01.EVT.F3` | Status vocabulary | Per row | Renders `OK`/`WARN`/`FAILED` with icon + text; the word is authoritative |
| `S01.EVT.F4` | Unknown / stale handling | Update / age change | Event time from the controller; unknown values marked, never fabricated |
| `S01.EVT.F5` | Non-interference | Any change | The list is read-only and never issues a command |

### 3.3 Top Bar Cluster Detail

#### 3.3.1 `S01.HDR.BRAND` — System identity

```text
🌿 TIS
```

| ID | Type | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- | --- |
| `S01.HDR.BRAND.ICON` | Icon | Green leaf glyph (`🌿`) | Brand mark inside the link; static | Always rendered | Identifies the product visually | Always available; part of the clickable brand |
| `S01.HDR.BRAND.TEXT` | Text | `TIS`, left-aligned | System name inside the link; static | `TIS` | Identifies the product by name | Always available; part of the clickable brand |
| `S01.HDR.BRAND.LINK` | Navigation link | Whole cluster is the hit area | Returns to the main first screen | Click / tap / Enter / Space | Activates navigation | Works offline for cached views (kept visibly stale); no controller command |

Functionality: `S01.HDR.F1`, `S01.HDR.F7`. No transport or system dependency; the
brand renders even when disconnected or `UNK`. Activating the brand returns to
the main first screen; on screen 01 it returns to the top/root with no side
effect. It is a navigation control only and never issues an actuator command.

#### 3.3.2 `S01.HDR.CONN` — Web UI connection

```text
🖥 ✔ Connected
```

| ID | Type | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- | --- |
| `S01.HDR.CONN.ICON` | Icon | Host/network glyph (`🖥`) | Reinforces the connection concept | Static glyph | Visual anchor for the connection cluster | Always available |
| `S01.HDR.CONN.STATE.ICON` | Icon | `✔` / `✖` / `⚠` | Mirrors the connection word | One per connection state | Reinforces the connection state at a glance | Always paired with the word |
| `S01.HDR.CONN.STATE` | Status text | Short word | Live transport state and snapshot freshness | See table below | Reports whether this web UI reaches the system | Never defaults to `Connected` on a failed fetch |

Connection state values (`S01.HDR.CONN.STATE`):

| Value | Meaning | Icon/color hint (reinforcement only) |
| --- | --- | --- |
| `Connected` | Transport active; a recent complete snapshot received | `✔` green |
| `Disconnected` | No transport; no recent snapshot | `✖` gray |
| `Warning` | Transport works but degraded: retries, intermittent errors, stale/partial data | `⚠` amber |

Functionality: `S01.HDR.F2`, `S01.HDR.F4`. `Warning` describes the transport,
not the system; it never flips to `Disconnected` merely because one reading is
old. Staleness is shown separately from transport loss.

#### 3.3.3 `S01.HDR.SYS` — Controlled system status

```text
🤖 ✔ OK
```

| ID | Type | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- | --- |
| `S01.HDR.SYS.ICON` | Icon | Robot glyph (`🤖`) | Identifies the controlled system | Static glyph | Visual anchor for the system status | Always available |
| `S01.HDR.SYS.STATE.ICON` | Icon | `✔` / `⚠` / `✖` / `💧` / `❓` | Mirrors the status word | One per state | Reinforces the status at a glance | Always paired with the word |
| `S01.HDR.SYS.STATE` | Status text | Short word | Authoritative system state | See table below | Reports the system's health/activity | `UNK` when the web UI has no connection |

System status values (`S01.HDR.SYS.STATE`):

| Value | Meaning | Icon/color hint (reinforcement only) |
| --- | --- | --- |
| `OK` | Required summary evidence is fresh and reports no errors/warnings; not an actuation permission | `✔` green |
| `WARN` | Warnings present, but the system can operate | `⚠` amber |
| `ERR` | The system cannot operate | `✖` red |
| `IRR` | Authoritative activity is irrigating with no higher-priority fault hidden | `💧` blue |
| `UNK` | Required summary evidence is unknown/stale or the browser is disconnected | `❓` gray |

Functionality: `S01.HDR.F3`, `S01.HDR.F4`, `S01.HDR.F5`. The word is
authoritative; the icon is redundant, not a replacement. Missing/stale summary
evidence produces `UNK` even while transport is connected. Health, activity
and readiness remain independently inspectable; `IRR` never hides a fault.

#### 3.3.4 `S01.HDR.DATETIME` — System date and time

```text
🕒 2026-12-06 05:41:35
```

| ID | Type | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- | --- |
| `S01.HDR.DATETIME.ICON` | Icon | Clock glyph (`🕒`) | Identifies the value as time | Static glyph | Visual anchor for the date/time | Always available |
| `S01.HDR.DATETIME.TEXT` | Text | `YYYY-MM-DD HH:MM:SS`, right-aligned | Authoritative controller date/time | Live ticking value | Shows irrigation date/time, updated every second | Stale-marked (never client time) when controller time is unavailable |

Functionality: `S01.HDR.F6`. The value is the irrigation controller's clock, not
the browser's. The display advances once per second; each authoritative update
corrects the value, so a local tick never overrides controller time. When there
is no fresh controller time (e.g. `Disconnected`), the last value is retained
only with a stale/unknown marker and is never presented as a live authoritative
clock, nor silently replaced by client time.

### 3.4 Status Panel Detail

#### 3.4.1 `S01.STS.UPTIME` — System on-time

```text
15:03:24:51
```

| ID | Type | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- | --- |
| `S01.STS.UPTIME` | Text | Days:hours:minutes:seconds, `:` delimited | WC/CCU monotonic uptime and boot identity | Fresh anchored tick or frozen/stale | Shows owner uptime, not civil-time difference | Unknown/stale when uptime anchor unavailable/expired |

Functionality: `S01.STS.F1`. Digits are bare with `:` delimiters: days, hours,
minutes, seconds, with a programmatic unit description. The value is anchored
to WC/CCU monotonic uptime and boot identity, not controller civil time. Local
monotonic extrapolation stops when the anchor expires; missing/stale evidence
is marked and never replaced by browser wall-clock elapsed time.

#### 3.4.2 `S01.STS.TANK` — Main water tank

```text
🛢 [██████░░░░] 62% · 4.2 L
≈ 3.2 days of irrigation
```

| ID | Type | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- | --- |
| `S01.STS.TANK.IMAGE` | Graphic | Tank fill proportional to known level | Level visualization | Known fill 0-100% or explicit unknown | Shows qualified level | Unknown pattern/label distinct from measured empty |
| `S01.STS.TANK.PERCENT` | Text | `62%` | Commissioned tank level / estimate | 0-100% or unknown | Percentage remaining | Unknown when no tank source; never fabricated |
| `S01.STS.TANK.LITERS` | Text | `4.2 L` | Volume from capacity / estimate | Non-negative or unknown | Remaining water in liters | Absolute amount shown beside percent; unsupported = unknown |
| `S01.STS.TANK.FORECAST` | Text | `≈ 3.2 days` | Estimate from the previous few days' irrigation consumption | Positive estimate or unknown | Forecast of how many days the available water lasts | Unknown when level or usage history is insufficient; always labeled as an estimate |

Functionality: `S01.STS.F2`, `S01.STS.F6`. The image fill, percent and liters all
derive from one source and stay consistent. When no tank sensor or capacity
exists, the item shows unknown rather than a fabricated level; stale data is
marked. The days forecast is computed from recent consumption (the previous few
days) and the remaining level; it is an estimate, not a guarantee, and is
affected by schedule and season changes. It is shown only when both a current
level and enough usage history exist.

#### 3.4.3 `S01.STS.POWER` — Accumulator / battery

```text
🔋 [████████░░] 78% · 🔌 ext. power · 1h to full
```

| ID | Type | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- | --- |
| `S01.STS.POWER.IMAGE` | Graphic | Battery fill proportional to qualified charge | Charge visualization | Known fill 0-100% or unknown | Shows qualified charge | Unknown pattern/label distinct from known empty |
| `S01.STS.POWER.PERCENT` | Text | `78%` | Battery state of charge | 0-100% or unknown | Charge percentage | Not inferred from voltage without a model; unknown otherwise |
| `S01.STS.POWER.TIME` | Text | `1h to full` (external) / `6h left` (battery) | Estimated charge time or runtime | Duration or unknown | Charge time on external power; working time when discharging | Estimate with basis; unknown when not estimable |
| `S01.STS.POWER.SOURCE` | Status icon/text | `🔌 external power` / `🔋 on battery` | Power-source sign | External power / battery | Shows whether running on external power or battery | Unknown when source undetermined |

Functionality: `S01.STS.F3`, `S01.STS.F4`. Supply and qualified PSU operating
state select the estimate: charging time only while charging, runtime while
discharging, and full/idle/unknown as applicable. External power alone does not
prove charging. One accumulator is shown; no second battery is invented.

### 3.5 Weather Panel Detail

#### 3.5.1 `S01.WX.PRESSURE` — Air pressure

```text
🌬 1013 hPa   ☁ ▕████░░░░▏ ☀
```

| ID | Type | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- | --- |
| `S01.WX.PRESSURE.ICON` | Icon | Barometer-style glyph (`🌬`) | Identifies the value as pressure | Static glyph | Visual anchor | Always available |
| `S01.WX.PRESSURE.VALUE` | Text | `1013 hPa` | Local pressure sensor | Value + unit or unknown | Current air pressure | Unknown when unsupported; stale-marked |
| `S01.WX.PRESSURE.HIST` | Range bar | `☁ ▕████░░░░▏ ☀` | Pressure sensor and declared scale | Current position, not forecast | Places reading in scale | Unknown pattern/label distinct from minimum |

Functionality: `S01.WX.F2`, `S01.WX.F4`. The bar marker shows the current
pressure's position between the cloudy (low) and sunny (high) ends; it is a
position indicator, not a stored history. End thresholds and the pressure unit
are illustrative and must come from the commissioned sensor.

#### 3.5.2 `S01.WX.LIGHT` — Illuminance

```text
💡 32 000 lx   🌙 ▕██████░░▏ ☀
```

| ID | Type | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- | --- |
| `S01.WX.LIGHT.ICON` | Icon | Light glyph (`💡`) | Identifies the value as illuminance | Static glyph | Visual anchor | Always available |
| `S01.WX.LIGHT.VALUE` | Text | `32 000 lx` | Local light sensor | Value + unit or unknown | Current illuminance in lux | Unsupported when absent; unknown/stale according to evidence |
| `S01.WX.LIGHT.HIST` | Range bar | `🌙 ▕██████░░▏ ☀` | Light sensor and declared scale | Current position | Places illuminance in scale | Unknown pattern/label distinct from minimum |

Functionality: `S01.WX.F3`, `S01.WX.F4`. The bar marker shows the current
illuminance between twilight (low) and full direct sunlight (high); it is a
position indicator, not a stored history. Thresholds and the unit are
illustrative and must come from the commissioned sensor.

#### 3.5.3 `S01.WX.HUMIDITY` — Humidity

```text
💧 58%   💧 ▕████░░░░▏ 💧
```

| ID | Type | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- | --- |
| `S01.WX.HUMIDITY.ICON` | Icon | Moisture glyph (`💧`) | Identifies the value as humidity | Static glyph | Visual anchor | Always available |
| `S01.WX.HUMIDITY.VALUE` | Text | `58%` | Local humidity sensor | Value + unit or unknown | Current relative humidity | Unknown when unsupported; stale-marked |
| `S01.WX.HUMIDITY.HIST` | Range bar | `💧 ▕████░░░░▏ 💧` | Ambient relative-humidity source and declared bounds | Current position | Places reading in scale | Unknown pattern/label distinct from measured zero |

Functionality: `S01.WX.F6`, `S01.WX.F4`. The bar marker shows the current
humidity between the minimum (left drop) and maximum (right drop) ends; it is a
position indicator, not a stored history. Thresholds and the unit are
illustrative and must come from the commissioned sensor.

#### 3.5.4 `S01.WX.TEMP` — Temperature

```text
🌡 +21.5 °C   🌡 ▕█████░░░▏
```

| ID | Type | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- | --- |
| `S01.WX.TEMP.ICON` | Icon | Thermometer glyph (`🌡`) | Identifies the value as temperature | Static glyph | Visual anchor | Always available |
| `S01.WX.TEMP.VALUE` | Text | `+21.5 °C` | Local temperature sensor | Value + unit or unknown | Current temperature | Unknown when unsupported; stale-marked |
| `S01.WX.TEMP.HIST` | Range bar | `🌡 ▕█████░░░▏` | Temperature sensor and declared scale bounds | Current position | Thermometer-style reading in range | Unknown pattern/label distinct from scale minimum |

Functionality: `S01.WX.F7`, `S01.WX.F4`. The thermometer-style bar shows the
current temperature within its range; it is a position indicator, not a stored
history. Thresholds and the unit are illustrative and must come from the
commissioned sensor. Ambient temperature is never treated as soil moisture.

### 3.6 Bottom Navigation Detail

```text
🎛control  🟢status  ⚙cfg  📄logs  📈history  🐞debug  🛑STOP
```

| ID | Type | Visual | Source / action / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- | --- |
| `S01.NAV.CONTROL` | Navigation button | `🎛` + `control` | Opens the control screen | Active / inactive | Switches to control | Works offline (stale); no command |
| `S01.NAV.STATUS` | Navigation button | `🟢` + `status` | Opens the status screen | Active / inactive | Switches to status | Works offline (stale); no command |
| `S01.NAV.CFG` | Navigation button | `⚙` + `cfg` | Opens the configuration screen | Active / inactive | Switches to configuration | Works offline (stale); no command |
| `S01.NAV.LOGS` | Navigation button | `📄` + `logs` | Opens the logs screen | Active / inactive | Switches to logs | Works offline (stale); no command |
| `S01.NAV.HISTORY` | Navigation button | `📈` + `history` | Opens the history screen | Active / inactive | Switches to history | Works offline (stale); no command |
| `S01.NAV.DEBUG` | Navigation button | `🐞` + `debug` | Opens the debug screen | Active / inactive | Switches to debug | Works offline (stale); no command |
| `S01.NAV.STOP` | Safety button | `🛑` + `STOP` | Emergency stop; dispatches ABORT_ALL | Idle / sending / unknown | Safety stop, not navigation | Not blocked by offline/dirty form/dialog; honest dispatch failure/unknown |
| `S01.NAV.ACTIVE` | Active indicator | Highlight on one section button | Marks the current screen | Exactly one active (or none if unmapped) | Indicates the current section | Never active on `S01.NAV.STOP` |

Functionality: `S01.NAV.F1`, `S01.NAV.F2`, `S01.NAV.F3`, `S01.NAV.F4`, and
`S01.NAV.F5` for the STOP button. The section buttons preserve the return target
and scroll per the shell contract and never issue an actuator command.
`S01.NAV.STOP` is the only button in the bar that acts on the system; it sends
the global stop immediately and opens the abort/suspension status.

### 3.7 Main Content — Irrigating Events Detail

```text
2026-12-06 05:39:12 | Irrigation | line 1 V01 | 250 ml | ✔ OK
```

| ID | Type | Visual | Source / purpose | States | Functionality | Enabled / failure |
| --- | --- | --- | --- | --- | --- | --- |
| `S01.EVT.ROW.TIME` | Text | `2026-12-06 05:39:12` | Recorded event time and validity/basis | Recorded timestamp or unknown | When event occurred | Invalid/unknown-time explicit; live disconnect does not invalidate recorded time |
| `S01.EVT.ROW.TEXT` | Text | `Irrigation` | Event type label | Text | Describes the event | Unknown label shown as-is |
| `S01.EVT.ROW.TARGET` | Text | `line 1 V01` | Line index / valve/zone from the record | Target or unknown | Identifies the irrigated line/valve | Unknown when the record lacks it |
| `S01.EVT.ROW.WATER` | Text | `250 ml` | Metered/recorded water | Value + unit or unknown | Water consumed by the event | Unknown is not zero; never fabricated |
| `S01.EVT.ROW.STATUS` | Status text/icon | `✔ OK` / `⚠ WARN` / `✖ FAILED` | Event outcome | OK / WARN / FAILED | Shows the event result | Icon + word; no color-only meaning |

Functionality: `S01.EVT.F1`–`S01.EVT.F5`. Rows are read-only, newest first, and
use the record's own time and quality. Water consumed is the event's recorded
amount (metered or reported), never inferred from the requested dose. A missing
value is shown as unknown, not zero.

Event status values (`S01.EVT.ROW.STATUS`):

| Value | Meaning | Icon/color hint (reinforcement only) |
| --- | --- | --- |
| `OK` | Event completed normally | `✔` green |
| `WARN` | Event completed with warnings | `⚠` amber |
| `FAILED` | Event failed | `✖` red |

### 3.8 Resolved Decisions And Remaining Dependencies

The following rules resolve the draft ambiguities; the table below records
remaining service/qualification dependencies, not alternative approved designs.

- Home is 01; Control 02; Status 03; Configuration 04; Logs 05; History 06;
  Debug 07. Detailed checks belong to Status, firmware updates to Debug,
  retained operations/usage to Logs and operation filters/exports to History.
- The header remains informational except the brand. Language/help, detailed
  connection/fault/readiness information and network/time editing live in the
  appropriate secondary views, not additional header buttons.
- A fresh system summary is service-projected from health, activity and scoped
  readiness. Errors/warnings must not be hidden by IRR. Missing/stale evidence
  is UNK, with last-known evidence identified separately; OK is not permission
  to actuate. The browser does not infer a healthy controller from connectivity.
- On-time is WC/CCU monotonic uptime since the identified boot, not elapsed civil
  clock time or accumulated uptime of all devices. Extrapolate only while its
  authoritative anchor is fresh; freeze and mark stale otherwise.
- External power does not establish charging. Show charge time only with a
  qualified charging state/model; otherwise show full, idle, unknown or the
  supported power state. Runtime estimates require a qualified discharge model.
- Tank forecast requires usable inventory, qualified recent consumption,
  coverage and an identified averaging window. Zero/insufficient consumption
  yields unavailable, never infinite reserve. No forecast algorithm is invented.
- Weather bars show current position in declared scale bounds, not history or
  reliable weather prediction. Cloud/sun icons are illustrative, not a forecast.
  Illuminance is measured in lux, not luminous-flux intensity. Ambient relative
  humidity is distinct from soil moisture. Unknown fill is visually distinct
  from a known zero; unsupported capability is distinct from unknown data.
- Event targets use historic stable zone/device/binding identity plus the
  human-readable path. Water means recorded measured/estimated consumption with
  basis, never requested dose. Unknown/stopped/aborted outcomes are not forced
  into OK; preserve typed outcomes and reason in Logs detail. Historical records
  do not become invalid merely because the live browser disconnects.

| Label | Question | Tentative treatment |
| --- | --- | --- |
| 01-OP1 | Service summary projection and priority | Resolved UI rule above: preserve separate underlying health/activity/readiness evidence; IRR never masks a fault; absent fresh evidence is UNK. Service schema and target qualification remain dependencies. |
| 01-OP2 | Exact thresholds that flip `Connected` → `Warning` (retry count, latency, snapshot age). | Follow the service-published transport quality; do not hard-code in the UI. |
| 01-OP3 | Localized time fit qualification | Full controller date/time and offset remain available; compact header presentation may omit seconds/date parts at narrow widths without changing the source or accessible full value. Qualify actual font/layout. |
| 01-OP4 | Behavior when the brand is activated while already on the main first screen. | Return to the top/root without reload; never discard an unsaved draft without W23 review. |
| 01-OP5 | Exact on-time delimiter/format and day range (e.g. `D:HH:MM:SS` vs `DD:HH:MM:SS`, or total hours). | Use four groups days:hours:minutes:seconds as bare digits with `:`; confirm locale/rollover rules. |
| 01-OP6 | Is the tank level measured by a sensor or derived from a configured capacity estimate? | Show percent and liters from the commissioned source; unknown if absent; never fabricate. |
| 01-OP7 | Are "accumulator" and "battery" one device or two, and what is the basis for runtime/charge-time estimates? | Treat as one capability-gated accumulator; do not invent a second; confirm estimate model/basis. |
| 01-OP8 | Forecast window and method for the tank days-of-water estimate (how many previous days, smoothing, handling of zero-irrigation days). | Show a recent-days average consumption estimate (e.g. last 3-7 days) marked with `≈`; confirm the window and method before implementation. |
| 01-OP9 | Units and end thresholds for the pressure (cloudy→sunny) and illuminance (twilight→full-sun) range bars. | Use hPa and lx with illustrative thresholds; source actual ranges/units from the commissioned weather sensor; confirm before implementation. |
| 01-OP10 | Should the mini-histogram show only the current position or a short history of recent samples? | Treat as a current-position range bar in this draft; add history only if later specified. |
| 01-OP11 | Source scale metadata for ambient humidity/temperature bars | Use declared scale bounds with %RH and degrees Celsius, not implicit recent observed extrema. Exact qualified source bounds remain a service dependency. |
| 01-OP12 | Navigation presentation qualification | Resolved: home has no active bottom destination; screens 02-07 have one. Final localized labels/icons must fit accessible responsive layouts. |
| 01-OP13 | Safety target qualification | Resolved: one shared bottom STOP dispatches ABORT_ALL with no confirmation; no second top-bar Abort button. Qualify accidental-press separation without delaying dispatch. |
| 01-OP14 | Resolved: event target | Historic stable zone/device/binding plus human-readable PC/line/VC path; flower count is separate metadata, not target identity. |
| 01-OP15 | Event-list ordering, page size, whether rows are clickable to an event detail, and the exact water unit (ml or L). | Newest first, scroll to older; read-only rows in this draft; confirm unit and any row-detail navigation before implementation. |

## 4. Full Screen Examples

Complete phone screens combining the top bar (`S01.HDR`), the system status
panel (`S01.STS`), the local weather dashboard (`S01.WX`), the irrigating-events
list (`S01.EVT`) in the main content area, and the bottom navigation (`S01.NAV`)
with its emergency-stop control. Icons and frame alignment are illustrative (see
the note at the top of this document).

### 4.1 Normal operation — connected, OK, external power

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 05:41:35                  |
+-----------------------------------------------------------------------------+
|  On time            |  🛢 Water tank             |  🔋 Accumulator            |
|  15:03:24:51        |  ██████░░░░  62% · 4.2 L   |  ████████░░  78%          |
|                     |  ≈ 3.2 days of irrigation  |  🔌 ext. power · 1h to full|
+-----------------------------------------------------------------------------+
|  🌬 Air pressure                          |  💡 Illuminance                    |
|  1013 hPa                                 |  32 000 lx                         |
|  ☁ ▕████░░░░▏ ☀                           |  🌙 ▕██████░░▏ ☀                   |
|  💧 Humidity                              |  🌡 Temperature                    |
|  58%                                      |  +21.5 °C                          |
|  💧 ▕████░░░░▏ 💧                         |  🌡 ▕█████░░░▏                     |
+-----------------------------------------------------------------------------+
|                                                                             |
| Irrigating events                                                           |
| 2026-12-06 05:39:12 | Irrigation | line 1 V01 | 250 ml | ✔ OK             |
| 2026-12-06 05:20:03 | Irrigation | line 2 V03 | 180 ml | ⚠ WARN           |
| 2026-12-05 21:10:44 | Irrigation | line 1 V02 | 0 ml   | ✖ FAILED         |
| ...                                                                         |
|                                                                             |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | 📈history | 🐞debug | 🛑STOP |
+-----------------------------------------------------------------------------+
```

### 4.2 Irrigating now — connected, IRR, external power

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 💧 IRR   🕒 2026-12-06 05:41:35                |
+-----------------------------------------------------------------------------+
|  On time            |  🛢 Water tank             |  🔋 Accumulator            |
|  15:03:24:51        |  █████░░░░░  54% · 3.7 L   |  ████████░░  76%          |
|                     |  ≈ 2.8 days of irrigation  |  🔌 ext. power · 1h to full|
+-----------------------------------------------------------------------------+
|  🌬 Air pressure                          |  💡 Illuminance                    |
|  1010 hPa                                 |  61 000 lx                         |
|  ☁ ▕███░░░░░▏ ☀                           |  🌙 ▕████████░▏ ☀                  |
|  💧 Humidity                              |  🌡 Temperature                    |
|  41%                                      |  +28.3 °C                          |
|  💧 ▕███░░░░░▏ 💧                         |  🌡 ▕███████░▏                     |
+-----------------------------------------------------------------------------+
|                                                                             |
| Irrigating events                                                           |
| 2026-12-06 05:39:12 | Irrigation | line 1 V01 | 250 ml | ✔ OK             |
| 2026-12-06 05:20:03 | Irrigation | line 2 V03 | 180 ml | ⚠ WARN           |
| 2026-12-05 21:10:44 | Irrigation | line 1 V02 | 0 ml   | ✖ FAILED         |
| ...                                                                         |
|                                                                             |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | 📈history | 🐞debug | 🛑STOP |
+-----------------------------------------------------------------------------+
```

### 4.3 Running on battery — connected, OK, tank low

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ✔ OK   🕒 2026-12-06 05:41:35                  |
+-----------------------------------------------------------------------------+
|  On time            |  🛢 Water tank             |  🔋 Accumulator            |
|  03:11:07:46        |  ██░░░░░░░░  18% · 1.2 L   |  ███░░░░░░░  27%          |
|                     |  ≈ 0.9 days of irrigation  |  🔋 on battery · 6h left   |
+-----------------------------------------------------------------------------+
|  🌬 Air pressure                          |  💡 Illuminance                    |
|  1015 hPa                                 |  12 000 lx                         |
|  ☁ ▕█████░░░▏ ☀                           |  🌙 ▕███░░░░░▏ ☀                   |
|  💧 Humidity                              |  🌡 Temperature                    |
|  72%                                      |  +16.0 °C                          |
|  💧 ▕█████░░░▏ 💧                         |  🌡 ▕███░░░░░▏                     |
+-----------------------------------------------------------------------------+
|                                                                             |
| Irrigating events                                                           |
| 2026-12-06 05:39:12 | Irrigation | line 1 V01 | 250 ml | ✔ OK             |
| 2026-12-06 05:20:03 | Irrigation | line 2 V03 | 180 ml | ⚠ WARN           |
| 2026-12-05 21:10:44 | Irrigation | line 1 V02 | 0 ml   | ✖ FAILED         |
| ...                                                                         |
|                                                                             |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | 📈history | 🐞debug | 🛑STOP |
+-----------------------------------------------------------------------------+
```

### 4.4 Disconnected — UNK, values stale/unknown

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✖ Disconnected   🤖 ❓ UNK   🕒 2026-12-06 05:41:35              |
+-----------------------------------------------------------------------------+
|  On time            |  🛢 Water tank             |  🔋 Accumulator            |
|  --:--:--:--        |  ·· unknown ··             |  ·· unknown ··            |
|                     |  forecast unavailable      |  power source unknown      |
+-----------------------------------------------------------------------------+
|  🌬 Air pressure                          |  💡 Illuminance                    |
|  ·· unknown ··                            |  ·· unknown ··                     |
|  ☁ ▕░░░░░░░░▏ ☀                           |  🌙 ▕░░░░░░░░▏ ☀                   |
|  💧 Humidity                              |  🌡 Temperature                    |
|  ·· unknown ··                            |  ·· unknown ··                     |
|  💧 ▕░░░░░░░░▏ 💧                         |  🌡 ▕░░░░░░░░▏                     |
+-----------------------------------------------------------------------------+
|                                                                             |
| Irrigating events                                                           |
| 2026-12-06 05:39:12 | Irrigation | line 1 V01 | 250 ml | ✔ OK             |
| 2026-12-06 05:20:03 | Irrigation | line 2 V03 | 180 ml | ⚠ WARN           |
| 2026-12-05 21:10:44 | Irrigation | line 1 V02 | 0 ml   | ✖ FAILED         |
| ...                                                                         |
|                                                                             |
+-----------------------------------------------------------------------------+
| 🎛control | 🟢status | ⚙cfg | 📄logs | 📈history | 🐞debug | 🛑STOP |
+-----------------------------------------------------------------------------+
```
