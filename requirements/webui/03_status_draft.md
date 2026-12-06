# 03. Status Screen — Indices, System Components And Checks (Draft)

Status: **draft design, not implementation evidence**. This document is a
per-screen UI draft that elaborates the product web UI at the control level. It
inherits the interaction contract, ID rules and state/evidence model from
`requirements/webui/screen-specification.md`. All sketches are ASCII/Unicode
schematics, not pixel-perfect artwork. Unicode icons are illustrative glyphs
that production may render with an icon font or SVG; some glyphs render
double-width, so frame alignment in the sketches is approximate. State names,
values and readings are illustrative, never fabricated live data.

Screen 03 is the **status screen**, opened from the main screen's `status`
button (`S01.NAV.STATUS`). It reuses the same top status bar (`S01.HDR`) and
bottom navigation (`S01.NAV`) as screen 01; those shared shell regions are
defined in `01_main_draft.md` and are not redefined here.

The main content has three parts:

1. a compact one-line summary of the three status indices (`S03.IDX`): on-time,
   water tank, and accumulator/power;
2. a scrollable **system component list** (`S03.CMP`): each connected PC, the
    WC, and each connected VC, with the status of every peripheral;
3. detailed **system checks** (`S03.CHECK`): explicit scope, review, bounded
   execution and recorded phase results. Checks refine `W19` and do not start
   merely by visiting Status.

Traceability: the summary indices are the detailed form of the main screen's
status panel (`S01.STS`) and refine `W05.gauges`; the component list refines the
inventory and diagnostic detail in `W17` of
`requirements/webui/screen-specification.md`.

## 1. Common Description

### 1.1 Shared top bar and bottom navigation

Screen 03 uses the **same top status bar** (`S01.HDR`) and **same bottom
navigation** (`S01.NAV`) as screen 01, unchanged:

- The top bar keeps the four facts — system identity (`S01.HDR.BRAND`), Web UI
  connection (`S01.HDR.CONN`), controlled-system status (`S01.HDR.SYS`), and
  system date/time (`S01.HDR.DATETIME`). See `01_main_draft.md` §3.3.
- The bottom navigation keeps the order `control | status | cfg | logs |
  history | debug | STOP` with the emergency-stop control at the right end. See
  `01_main_draft.md` §3.6.
- On this screen the `status` button (`S01.NAV.STATUS`) carries the active
  indicator (`S01.NAV.ACTIVE`); exactly one section button is active, and the
  active state is never shown on `S01.NAV.STOP`.
- Navigation, offline behavior and the emergency stop behave exactly as on
  screen 01; this screen adds no shell behavior.

### 1.2 Three status indices

Between the shared top bar and the component list, the main content starts with
exactly three read-only **status index cards** (`S03.IDX`) on one line, left to
right:

1. **On time** (`S03.IDX.UPTIME`) — how long the controlled system has been
   running since its last restart, as a formatted duration.
2. **Water tank** (`S03.IDX.TANK`) — main tank level as a percentage plus an
   absolute amount, a level bar, and an estimated days-of-irrigation figure.
3. **Accumulator** (`S03.IDX.POWER`) — accumulator/battery charge as a
   percentage, a charge bar, the external-power state, and a time-to-full
   estimate.

The three cards share one horizontal row. On a narrow phone they remain on that
single line with compact values; the labels stay visible.

### 1.3 System component list

Below the summary indices, the main content is a scrollable **system component
list** (`S03.CMP`). It shows the connected PCs first, then the WC, then the
connected VCs. Each component is a block with:

- a **header** line: role icon, address/identity, and the block's summary status;
- one **peripheral row** per peripheral: name, status (`OK`, `WRN`, `FAIL`, or
  `UNK`, each with an icon and the word), on-time value, and the percentage of
  the peripheral's resource consumed.

Peripheral status vocabulary for this list:

| Value | Meaning | Icon |
| --- | --- | --- |
| `OK` | Peripheral healthy | `✔` |
| `WRN` | Peripheral degraded / warning | `⚠` |
| `FAIL` | Peripheral failed | `✖` |
| `UNK` | Peripheral state unknown / not fresh | `❓` |

The block's summary status is the worst of its peripheral statuses (FAIL, then
WRN, then UNK, then OK); unknown is never shown as OK. Text and word carry the
meaning; color is only reinforcement.

Each PC, WC, and VC block additionally shows RS-485 communication statistics
(received and sent bytes, received and sent packets, receive-packet errors, and
timeout counters). The Configuration EEPROM peripheral row shows **write
cycles** instead of on-time. All values are illustrative and read-only.

The peripheral status palette here (`OK`/`WRN`/`FAIL`/`UNK`) is the one specified
for components; the top-bar system status keeps its own vocabulary from screen
01. See the open points.

## 2. View Draft

### 2.1 Full phone view

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ⚠ WARN 🕒 2026-12-06 05:41:35                  |
+-----------------------------------------------------------------------------+
|  ◷ On time         |  🛢 Water tank        |  🔋 Accumulator                |
|  15:03:24:51       |  ██████░░░░  62%       |  ████████░░  78%               |
|  since 2026-11-21  |  4.2 L · ≈ 3.2 days    |  🔌 ext. · 1h to full          |
+-----------------------------------------------------------------------------+
|  System components                                              (scroll)    |
+-----------------------------------------------------------------------------+
|  🖥 PC  addr 0x10                                   ⚠ WRN                   |
|  Main software                ✔ OK     15d 03h       —                     |
|  Pump main                    ✔ OK     12d 04h     38%                      |
|  Pump second                  ✔ OK      0d 00h      1%                      |
|  Valve line 1                 ✔ OK      3d 02h     22%                      |
|  Valve line 2                 ✔ OK      2d 11h     19%                      |
|  Valve line 3                 ✔ OK      1d 06h     11%                      |
|  Valve line 4                 ⚠ WRN     0d 22h     47%                      |
|  Water flow sensor            ✔ OK     15d 03h      9%                      |
|  Atmospheric P/H/T sensor     ✔ OK     15d 03h      7%                      |
|  RS-485 connection            ✔ OK     15d 03h      4%                      |
|  Configuration EEPROM         ✔ OK     1 204 writes     6%                  |
|  Water leak sensor            ✔ OK     15d 03h      2%                      |
|  Water pressure sensor        ✔ OK     15d 03h      8%                      |
|  Light sensor                 ✔ OK     15d 03h      3%                      |
|  Voltage reference / ADC      ✔ OK     15d 03h      5%                      |
|  RS-485: RX 1 024 B · TX 2 048 B · RX 512 pkt · TX 510 pkt                 |
|          RX errors 3 · timeouts 1                                           |
+-----------------------------------------------------------------------------+
|  🧠 WC  local                                       ✔ OK                  |
|  Main software                ✔ OK     15d 03h       —                     |
|  SD flash and file system     ✔ OK     15d 03h     12%                     |
|  Power line 1                 ✔ OK     15d 03h     31%                     |
|  Power line 2                 ✔ OK     15d 03h     29%                     |
|  Voltage reference / ADC      ✔ OK     15d 03h      5%                     |
|  Accumulator temperature      ✔ OK     15d 03h      7%                     |
|  Accumulator temp. sensors    ✔ OK     15d 03h      6%                     |
|  Accumulator                  ✔ OK     15d 03h     41%                     |
|  Wi-Fi                        ✔ OK     15d 03h      3%                     |
|  RS-485: RX 4 096 B · TX 2 048 B · RX 1 024 pkt · TX 980 pkt              |
|          RX errors 0 · timeouts 0                                           |
+-----------------------------------------------------------------------------+
|  🚰 VC  addr 0x21                                  ✔ OK                   |
|  Main software                ✔ OK      9d 12h       —                     |
|  Lighting sensor              ✔ OK      9d 12h      4%                     |
|  Main valve                   ✔ OK      2d 03h     34%                     |
|  Main temperature sensor      ✔ OK      9d 12h      6%                     |
|  Voltage reference / ADC      ✔ OK      9d 12h      5%                     |
|  Power voltage                ✔ OK      9d 12h     27%                     |
|  RS-485: RX 512 B · TX 256 B · RX 128 pkt · TX 120 pkt                    |
|          RX errors 1 · timeouts 0                                           |
+-----------------------------------------------------------------------------+
| [🎛control] | [🟢status] | ⚙cfg | 📄logs | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

Each connected PC and VC gets its own block; the example shows one of each.
Long peripheral names are abbreviated in the schematic; the full names are in
§3.4.1.

### 2.2 Index card anatomy

```text
+------------------+------------------+------------------+
|  ICON  LABEL     |  ICON  LABEL     |  ICON  LABEL     |
|  PRIMARY VALUE   |  PRIMARY VALUE   |  PRIMARY VALUE   |
|  [bar] secondary |  [bar] secondary |  [bar] secondary |
|  age/qualifier   |  age/qualifier   |  age/qualifier   |
+------------------+------------------+------------------+
```

### 2.3 Component block and peripheral row anatomy

```text
+-----------------------------------------------------------------------------+
|  ICON ROLE  address/identity                         SUMMARY STATUS         |
|  Peripheral name              STATUS     on-time       resource %          |
|  ...                                                                       |
+-----------------------------------------------------------------------------+
```

- **Role icon**: WC, PC, or VC.
- **Address/identity**: stable source/device identity with current RS-485 address
  for PCs and VCs; identified WC owner with `local` as location, not identity.
  Address reuse, replacement and reboot must not merge unrelated counters.
- **Summary status**: aggregate of the block's peripheral statuses.
- **Peripheral row**: name, status icon + word, on-time, consumed resource %.
- The EEPROM row replaces on-time with a write-cycle count.

## 3. Detailed Description

### 3.1 Identifier Index

Shared shell identifiers (`S01.HDR`, `S01.NAV` and their children) are defined
in `01_main_draft.md`; they are listed here only where this screen's active
state matters.

| Label | Element | Type | Purpose |
| --- | --- | --- | --- |
| `S03.IDX` | Status index cards | Region | Exactly three read-only status cards |
| `S03.IDX.CARD` | Status index card | Repeated card | One index; stable identity `S03.IDX.CARD[i-uptime\|i-tank\|i-power]` |
| `S03.IDX.UPTIME` | On-time card | Card | System on-time index |
| `S03.IDX.UPTIME.VALUE` | On-time value | Text | Formatted running duration |
| `S03.IDX.TANK` | Water-tank card | Card | Main tank index |
| `S03.IDX.TANK.VALUE` | Tank percent | Text | Percent full |
| `S03.IDX.TANK.BAR` | Tank level bar | Bar | Relative level |
| `S03.IDX.TANK.AMOUNT` | Tank amount | Text | Absolute remaining volume |
| `S03.IDX.TANK.DAYS` | Days remaining | Text | Estimated days of irrigation |
| `S03.IDX.POWER` | Accumulator card | Card | Accumulator/power index |
| `S03.IDX.POWER.VALUE` | Charge percent | Text | Percent charge |
| `S03.IDX.POWER.BAR` | Charge bar | Bar | Relative charge |
| `S03.IDX.POWER.EXT` | External power | Text | External-power state |
| `S03.IDX.POWER.CHARGE` | Time to full | Text | Charge time estimate |
| `S03.CMP` | System component list | Region | Scrollable PC / WC / VC blocks |
| `S03.CMP.PC` | PC block | Repeated block | One PC; stable device/binding identity, address is display metadata |
| `S03.CMP.WC` | WC block | Block | The WC component |
| `S03.CMP.VC` | VC block | Repeated block | One VC; stable device/binding identity, address is display metadata |
| `S03.CMP.HDR` | Component header | Row | Role icon, address, summary status |
| `S03.CMP.HDR.ICON` | Role icon | Icon | WC / PC / VC glyph |
| `S03.CMP.HDR.ADDR` | Address/identity | Text | RS-485 address or `local` |
| `S03.CMP.HDR.STATUS` | Summary status | Status text/icon | Aggregate of peripheral statuses |
| `S03.CMP.PERIPH` | Peripheral row | Repeated row | One peripheral; identity `[<periph-id>]` |
| `S03.CMP.PERIPH.LABEL` | Peripheral name | Text | e.g. `Pump main` |
| `S03.CMP.PERIPH.STATUS` | Peripheral status | Status text/icon | `OK` / `WRN` / `FAIL` / `UNK` |
| `S03.CMP.PERIPH.ONTIME` | Peripheral on-time | Text | Operating time |
| `S03.CMP.PERIPH.RESOURCE` | Resource consumed | Text | % of the peripheral's resource |
| `S03.CMP.PERIPH.WRITES` | EEPROM write cycles | Text | Replaces on-time for the EEPROM |
| `S03.CMP.PC.RS485` | RS-485 statistics (PC) | Block | Communication counters for the PC link |
| `S03.CMP.WC.RS485` | RS-485 statistics (WC) | Block | Communication counters for the WC link |
| `S03.CMP.VC.RS485` | RS-485 statistics (VC) | Block | Communication counters for the VC link |
| `S03.CMP.PC.RS485.RX_BYTES` | Received bytes | Value | Bytes received |
| `S03.CMP.PC.RS485.TX_BYTES` | Sent bytes | Value | Bytes sent |
| `S03.CMP.PC.RS485.RX_PACKETS` | Received packets | Value | Packets received |
| `S03.CMP.PC.RS485.TX_PACKETS` | Sent packets | Value | Packets sent |
| `S03.CMP.PC.RS485.RX_ERRORS` | Receive-packet errors | Value | Corrupt/rejected packets |
| `S03.CMP.PC.RS485.TIMEOUTS` | Timeouts | Value | Timeout counter |
| `S03.CHECK` | Detailed system checks | Region | Setup, review, progress and retained results |
| `S03.CHECK.PRESET` | Check scope preset | Select | Minimal / medium / maximum / custom; no implicit start |
| `S03.CHECK.LIST` | Exact checklist | Checkboxes | Service check IDs, supported effects and reasons |
| `S03.CHECK.PATH` | Target path | Select | Stable target/binding identity and current route |
| `S03.CHECK.VOLUME` | Maximum water | Number + unit | Service-supported water bound |
| `S03.CHECK.RUNTIME` | Maximum runtime | Number + unit | Service-supported duration bound |
| `S03.CHECK.CONSENT` | Physical-effects consent | Checkbox | Initially unchecked for each hazardous request |
| `S03.CHECK.RUN` | Review and run | Button | Reviewed, bounded, exclusive admission |
| `S03.CHECK.OPERATION` | Run identity and phase | Status | Request/check-run/operation IDs and observed phase |
| `S03.CHECK.RESULTS` | Phase results | Table/disclosure | Result, reason, readings, units and evidence |
| `S03.CHECK.HISTORY` | Retained check history | Link | Read-only recorded results in Logs/History |

WC and VC statistics use the same six counter suffixes under
`S03.CMP.WC.RS485` and `S03.CMP.VC.RS485`.

On screen 03, `S01.NAV.STATUS` carries `S01.NAV.ACTIVE`; all other shell
identifiers behave as defined in `01_main_draft.md`.

### 3.2 Functionality Features

| ID | Function | Trigger | Behavior |
| --- | --- | --- | --- |
| `S03.IDX.F1` | Three-index display | Screen load / telemetry update | Renders exactly the three index cards in fixed order: on-time, water tank, accumulator |
| `S03.IDX.F2` | On-time index | Uptime update | Formats the running duration; resets only on a real restart; unknown when not reported |
| `S03.IDX.F3` | Tank index | Tank update | Shows percent, absolute amount, level bar and estimated days; unknown/stale marked |
| `S03.IDX.F4` | Power index | Power update | Shows charge percent, bar, external-power state and time-to-full; unknown when not reported |
| `S03.IDX.F5` | Read-only / no command | Any change | Cards never issue commands; navigation and stop stay on the shared shell |
| `S03.IDX.F6` | Shared-shell reuse | Screen entry | Uses `S01.HDR` and `S01.NAV` unchanged; `S01.NAV.STATUS` becomes active |
| `S03.CMP.F1` | Component list display | Screen load / inventory update | Renders PC blocks, then the WC block, then VC blocks |
| `S03.CMP.F2` | Peripheral status | Per-row update | Renders `OK`/`WRN`/`FAIL`/`UNK` with icon + word; word is authoritative |
| `S03.CMP.F3` | Summary status | Per-block update | Aggregates peripheral statuses worst-first: FAIL, WRN, UNK, OK |
| `S03.CMP.F4` | On-time and resource | Per-row update | Shows the peripheral's on-time and consumed-resource percentage; unknown marked |
| `S03.CMP.F5` | EEPROM write cycles | Per-row update | Shows write cycles instead of on-time for `Configuration EEPROM` |
| `S03.CMP.F6` | RS-485 statistics | PC/WC/VC block update | Shows RX/TX bytes, RX/TX packets, receive-packet errors and timeouts |
| `S03.CMP.F7` | Missing device / read-only | Inventory update | Distinguishes "none connected" from unknown; rows never issue commands |
| `S03.CHECK.F1` | Scope and bounds | Preset/custom edit | Expands exact service checks, paths, water and runtime bounds; unsupported checks explained |
| `S03.CHECK.F2` | Reviewed admission | Review and run | Fresh eligibility, explicit physical-effects consent and exclusive owner admission; no duplicate start |
| `S03.CHECK.F3` | Run evidence | Progress/result update | Keeps operation identity and observed phases/results; ACK is not physical proof |
| `S03.CHECK.F4` | Stop and interruption | Global STOP / disconnect / reboot | Only shell ABORT_ALL stops; pending/uncertain/incomplete remains until authoritative readback |

### 3.3 Status Index Cards Detail

| ID | Label | Visual | Source / purpose | States | Functionality | Failure behavior |
| --- | --- | --- | --- | --- | --- | --- |
| `S03.IDX.UPTIME` | `On time` | `15:03:24:51` | Uptime counter from the status source | Duration or unknown | Shows how long the system has run | Unknown when not reported; never inferred from page age |
| `S03.IDX.TANK` | `Water tank` | `62% · 4.2 L` + bar | Tank ledger / telemetry with percent and absolute amount | Level or unknown | Shows tank level, amount and estimated days | `—` for missing; stale clearly marked; no zero substitution |
| `S03.IDX.POWER` | `Accumulator` | `78%` + bar + `🔌 ext. power` | Battery/PSU telemetry | Charge, external-power state, or unknown | Shows charge, external power and time-to-full | Second/unsupported gauge not invented; unknown marked |

Card details:

- **On time** (`S03.IDX.UPTIME`) — the value is a duration (days/hours/minutes/
  seconds) derived from the identified WC/CCU owner's monotonic uptime counter
  and boot epoch, not page age or subtraction of civil timestamps. Other device
  uptime is separate; reconnect does not reset uptime. A confirmed owner restart
  resets its epoch. Missing owner/epoch evidence is unknown. The "since" line is the last start time when
  the clock is valid; otherwise it is omitted or marked unknown.
- **Water tank** (`S03.IDX.TANK`) — percent and absolute amount come from the
  tank source; the bar is a level indicator, not a history. `≈` marks the
  days-remaining estimate. Capability-gated: if the tank is not measured, show
  unknown rather than a fabricated level.
- **Accumulator** (`S03.IDX.POWER`) — percent and the charge bar come from the
  battery/PSU source; the external-power state is independent of the charge
  level. Time-to-full is an estimate and is shown only when the source supports
  it. An unsupported second gauge is not duplicated.

All three cards sit on one horizontal row; keep each value short so the row
fits a phone width. The cards are read-only. They do not issue actuator
commands, do not navigate on their own in this draft, and do not claim a
physical state that the source has not reported.

External power alone does not establish charging: show source-reported charging,
discharging, full or idle independently. Render time-to-full only for a qualified
charging estimate. Unknown tank/charge bars are explicitly unavailable, not an
empty bar implying a measured zero.

### 3.4 System Component List Detail

#### 3.4.1 PC block and peripherals

A PC block starts with a header (`S03.CMP.HDR`): `🖥` role icon, the RS-485
address, and the block summary status. Each of the following 15 peripherals
then has its own row (`S03.CMP.PERIPH`): name, status (`S03.CMP.PERIPH.STATUS`),
on-time (`S03.CMP.PERIPH.ONTIME`), and consumed resource
(`S03.CMP.PERIPH.RESOURCE`).

| # | Peripheral ID | Label | Status source | On-time | Resource consumed |
| --- | --- | --- | --- | --- | --- |
| 1 | `main-software` | Main software | PC software health / self-check | Software run time | `—` (no consumable) |
| 2 | `pump-main` | Pump main | Pump drive / health channel | Cumulative run time | % of pump service life |
| 3 | `pump-second` | Pump second | Pump drive / health channel | Cumulative run time | % of pump service life |
| 4 | `valve-1` | Valve line 1 | Valve / actuator health | Cumulative open time | % of valve service life |
| 5 | `valve-2` | Valve line 2 | Valve / actuator health | Cumulative open time | % of valve service life |
| 6 | `valve-3` | Valve line 3 | Valve / actuator health | Cumulative open time | % of valve service life |
| 7 | `valve-4` | Valve line 4 | Valve / actuator health | Cumulative open time | % of valve service life |
| 8 | `flow` | Water flow monitoring sensor | Sensor health | Powered / active time | % of sensor service or calibration allowance |
| 9 | `env` | Atmospheric pressure, humidity and temperature sensor | Sensor health | Powered / active time | % of sensor service or calibration allowance |
| 10 | `rs485` | RS-485 connection | Link health | Link up time | % of link error/retry budget |
| 11 | `eeprom` | Configuration EEPROM | Storage health | **Write cycles** (not on-time) | % of write endurance |
| 12 | `leak` | Water leak sensor | Sensor health | Powered / active time | % of sensor service or calibration allowance |
| 13 | `pressure` | Water pressure sensor | Sensor health | Powered / active time | % of sensor service or calibration allowance |
| 14 | `light` | Light sensor | Sensor health | Powered / active time | % of sensor service or calibration allowance |
| 15 | `adc` | Internal voltage reference and ADC | Self-test health | Powered / active time | % of calibration interval |

Peripheral status is one of `OK`, `WRN`, `FAIL`, `UNK` (icon + word). The PC
block summary status is the worst of these. A peripheral that the PC cannot
report is `UNK`, not `OK`.

The `eeprom` row is the exception to the on-time column: it shows a write-cycle
count in `S03.CMP.PERIPH.WRITES`. Its resource percentage is the consumed
portion of the EEPROM's write endurance.

#### 3.4.2 WC block

The WC block uses the same header and peripheral-row structure. Its header is
`🧠 WC  local` with the aggregate summary status, followed by nine peripherals:

| # | Peripheral ID | Label | Status source | On-time | Resource consumed |
| --- | --- | --- | --- | --- | --- |
| 1 | `main-software` | Main software | WC software health / self-check | Software run time | `—` (no consumable) |
| 2 | `sd` | SD flash and file system | Storage health | Powered time | % of SD write endurance |
| 3 | `power-1` | Power line 1 | Power-rail health | Powered time | % of power-line service budget |
| 4 | `power-2` | Power line 2 | Power-rail health | Powered time | % of power-line service budget |
| 5 | `adc` | Voltage reference / ADC | Self-test health | Powered time | % of calibration interval |
| 6 | `acc-temp` | Accumulator temperature | Sensor health | Sensor active time | % of sensor calibration allowance |
| 7 | `acc-temp-sensors` | Accumulator temperature sensors | Sensor health | Sensor active time | % of sensor calibration allowance |
| 8 | `accumulator` | Accumulator | Battery/PSU health | Powered / active time | % of accumulator cycle life |
| 9 | `wifi` | Wi-Fi | Link health | Link up time | % of link error/retry budget |

The WC block also shows its own RS-485 statistics (§3.4.4).

#### 3.4.3 VC block

Each connected VC gets a block with the same header and peripheral-row
structure: `🚰` role icon, RS-485 address, and summary status. Its six
peripherals are:

| # | Peripheral ID | Label | Status source | On-time | Resource consumed |
| --- | --- | --- | --- | --- | --- |
| 1 | `main-software` | Main software | VC software health / self-check | Software run time | `—` (no consumable) |
| 2 | `light` | Lighting sensor | Sensor health | Powered / active time | % of sensor service or calibration allowance |
| 3 | `main-valve` | Main valve | Valve / actuator health | Cumulative open time | % of valve service life |
| 4 | `temp` | Main temperature sensor | Sensor health | Powered / active time | % of sensor service or calibration allowance |
| 5 | `adc` | Voltage reference / ADC | Self-test health | Powered time | % of calibration interval |
| 6 | `power` | Power voltage | Power-rail health | Powered time | % of power-line service budget |

Each VC block also shows its own RS-485 statistics (§3.4.4).

#### 3.4.4 RS-485 communication statistics

Each PC, WC, and VC block shows a read-only RS-485 statistics section after its
peripheral rows: `S03.CMP.PC.RS485`, `S03.CMP.WC.RS485`, and
`S03.CMP.VC.RS485`. Each section has the same six counters:

| Suffix | Counter |
| --- | --- |
| `.RX_BYTES` | Receive bytes |
| `.TX_BYTES` | Send bytes |
| `.RX_PACKETS` | Receive packets |
| `.TX_PACKETS` | Send packets |
| `.RX_ERRORS` | Receive-packet errors |
| `.TIMEOUTS` | Timeouts |

Full IDs are the block prefix plus the suffix, e.g.
`S03.CMP.PC.RS485.RX_PACKETS` or `S03.CMP.WC.RS485.TIMEOUTS`. These are
cumulative counters from each device's RS-485 channel, shown as numbers with no
inferred health claim beyond that device's `rs485` peripheral status (where
present).

#### 3.4.5 Counter and resource qualification

Every counter identifies its source, stable device/binding, unit, counter scope
(powered, active, cumulative or since service), and boot/reset/service epoch.
Counter decreases or source replacement are discontinuities, not negative use.
The resource bases in the peripheral tables are possible source meanings, not
assertions that all devices expose service-life models. Show a percentage only
when a qualified source supplies its basis, numerator/denominator or rated limit,
relevant calibration/service revision, scope and epoch. Never infer life consumed
from uptime, error counts or an invented sensor/link allowance. Missing basis is
`unavailable`/`unsupported`, not 0%. EEPROM write endurance needs a qualified
write-count definition and rated limit. Illustrative percentages assume those
qualified sources; they do not prove installed support.

Aggregate only fresh authoritative peripheral states: FAIL, then WRN, then UNK,
then OK. An all-OK set is required for OK; a WRN child makes the header WRN.
A browser disconnect invalidates freshness, not hardware: keep last evidence
explicitly stale or show UNK. Do not invent Wi-Fi or RS-485 FAIL from transport
loss. A separately fresh hardware FAIL remains a FAIL with its own provenance.

### 3.5 Detailed System Checks

`S03.CHECK` is the approved Status home for detailed checks, separate from the
read-only indices/components. Presets `Minimal`, `Medium`, `Maximum`, `Custom`
expand into an exact, inspectable checklist using service-supported check IDs.
Show electronic/read-only versus bus-load, actuator and hydraulic effects per
check; a maximum preset does not imply all hardware exists or all tests pass.
Unsupported items remain visible with reasons. The UI defines no test algorithm,
threshold, preset membership or endpoint not supplied by the qualified service.

Before submission show stable device/path bindings, check IDs, configuration and
calibration revisions, requested maximum water volume and maximum runtime with
units and service bounds. Pure reads need no hydraulic consent. Any physical
output/water use requires fresh, initially unchecked consent to the displayed
effects and preparation; scope/revision changes invalidate that consent. Review
must identify exclusivity and the current operation owner. Busy/rejected admission
preserves the draft and reason; unsafe/unknown eligibility inhibits affected
checks, not unrelated supported read-only diagnostics.

Admission returns request, check-run and operation identities as provided by the
service. Pending admission prevents duplicate starts; an ambiguous timeout means
`Outcome unknown` and read-only identity reconciliation, never blind replay.
Display observed phase, target, limits and phase-result matrix. Results are
`PASS`, `FAIL`, `UNSUPPORTED`, `SKIPPED`, `INCOMPLETE`; running and not-run are
distinct transient states, not PASS. Each result includes reason, readings/units,
timestamps/time basis, source and threshold/calibration provenance when present.
ACK/accepted proves only its documented electrical/command stage, not water
delivery, hydraulic isolation or mechanical closure. Retain incomplete/check
records across interruptions/reboot where the service supports retention; missing
retention remains explicit rather than reconstructed as success.

The shared shell `S01.NAV.STOP` dispatches global `ABORT_ALL` and remains reachable
during review, progress, overlays and mobile keyboard use under the shell contract.
There is no exact-operation Stop or separate Cancel-as-stop in this screen.
Closing an unsubmitted review discards only the draft; navigation/closing progress
does not stop a run. STOP shows pending/accepted/observed termination and isolation
evidence; disconnect or missing completion leaves uncertainty/INCOMPLETE, not a
fabricated terminal result. Retained details are read-only and grant no permission
to rerun, recover or bypass current admission gates.

### 3.6 Open Points

| Label | Question | Tentative treatment |
| --- | --- | --- |
| 03-OP1 | Resolved: three summary indices | The shared quantitative indices are WC/CCU monotonic uptime, tank and accumulator; not three irrigation lines. |
| 03-OP2 | Card layout on a phone: one three-across row vs stacked cards; whether any card is tappable to a detail page. | One three-across row per the latest request; read-only cards in this draft; confirm readability at 320 CSS px and any detail navigation. |
| 03-OP3 | Exact units/format for tank amount (ml vs L) and charge time, and whether the tank/power indices may be unsupported on some configurations. | Use source units with explicit unit text; capability-gate each index and show unknown when unsupported; confirm formats. |
| 03-OP4 | WC rows 6 (`Accumulator temperature`) and 7 (`Accumulator temperature sensors`) look related; is row 6 a temperature value and row 7 the sensor-health row, or are both health rows? | Keep both rows with distinct IDs; clarify what row 6 reports before implementation. |
| 03-OP5 | WC and VC also expose RS-485 statistics; confirm they use the same six counters as the PC and whether the WC's own channel is the master side. | Use the same six counters under `S03.CMP.WC.RS485` and `S03.CMP.VC.RS485`; confirm semantics. |
| 03-OP6 | Resolved: typed domain vocabularies | Preserve peripheral OK/WRN/FAIL/UNK separately from system summary, link, readiness, sample quality and operation/check results; use explicit mappings, not one shared enum. |
| 03-OP7 | Exact meaning and source of "resource consumed %" per peripheral (service life, calibration allowance, error budget, write endurance), and the EEPROM write-cycle limit. | Take the percentage from the source model; never infer it from on-time alone; confirm each basis and the EEPROM endurance. |
| 03-OP8 | Component ordering (PCs first, then WC, then VCs), ordering within PCs/VCs, empty-state wording, and whether blocks collapse/expand. | PCs, then WC, then VCs; by address within a role; "none connected" distinct from unknown; confirm ordering and any collapsing. |
| 03-OP9 | Definition of each peripheral's on-time (powered vs active vs since last reset/service) and the PC/VC summary aggregation rule. | Use the source's own on-time counter; aggregate summary worst-first (FAIL, WRN, UNK, OK); confirm. |
| 03-OP10 | Detailed checks location and stop behavior. | Approved: Status owns detailed checks per §3.5; shared global ABORT_ALL is the only web stop; no exact-operation Stop or Cancel-as-stop. Service preset contents, limits and evidence remain capability dependencies. |

## 4. Full Screen Examples

Complete phone screens combining the shared top bar (`S01.HDR`), the three
status index cards (`S03.IDX`), the system component list (`S03.CMP`), and the
shared bottom navigation (`S01.NAV`) with its emergency-stop control and the
`status` button active. Icons and frame alignment are illustrative.

### 4.1 Connected — peripheral warning, external power

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✔ Connected   🤖 ⚠ WARN 🕒 2026-12-06 05:41:35                  |
+-----------------------------------------------------------------------------+
|  ◷ On time         |  🛢 Water tank        |  🔋 Accumulator                |
|  15:03:24:51       |  ██████░░░░  62%       |  ████████░░  78%               |
|  since 2026-11-21  |  4.2 L · ≈ 3.2 days    |  🔌 ext. · 1h to full          |
+-----------------------------------------------------------------------------+
|  System components                                              (scroll)    |
+-----------------------------------------------------------------------------+
|  🖥 PC  addr 0x10                                   ⚠ WRN                   |
|  Main software                ✔ OK     15d 03h       —                     |
|  Pump main                    ✔ OK     12d 04h     38%                      |
|  Pump second                  ✔ OK      0d 00h      1%                      |
|  Valve line 1                 ✔ OK      3d 02h     22%                      |
|  Valve line 2                 ✔ OK      2d 11h     19%                      |
|  Valve line 3                 ✔ OK      1d 06h     11%                      |
|  Valve line 4                 ⚠ WRN     0d 22h     47%                      |
|  Water flow sensor            ✔ OK     15d 03h      9%                      |
|  Atmospheric P/H/T sensor     ✔ OK     15d 03h      7%                      |
|  RS-485 connection            ✔ OK     15d 03h      4%                      |
|  Configuration EEPROM         ✔ OK     1 204 writes     6%                  |
|  Water leak sensor            ✔ OK     15d 03h      2%                      |
|  Water pressure sensor        ✔ OK     15d 03h      8%                      |
|  Light sensor                 ✔ OK     15d 03h      3%                      |
|  Voltage reference / ADC      ✔ OK     15d 03h      5%                      |
|  RS-485: RX 1 024 B · TX 2 048 B · RX 512 pkt · TX 510 pkt                 |
|          RX errors 3 · timeouts 1                                           |
+-----------------------------------------------------------------------------+
|  🧠 WC  local                                       ✔ OK                  |
|  Main software                ✔ OK     15d 03h       —                     |
|  SD flash and file system     ✔ OK     15d 03h     12%                     |
|  Power line 1                 ✔ OK     15d 03h     31%                     |
|  Power line 2                 ✔ OK     15d 03h     29%                     |
|  Voltage reference / ADC      ✔ OK     15d 03h      5%                     |
|  Accumulator temperature      ✔ OK     15d 03h      7%                     |
|  Accumulator temp. sensors    ✔ OK     15d 03h      6%                     |
|  Accumulator                  ✔ OK     15d 03h     41%                     |
|  Wi-Fi                        ✔ OK     15d 03h      3%                     |
|  RS-485: RX 4 096 B · TX 2 048 B · RX 1 024 pkt · TX 980 pkt              |
|          RX errors 0 · timeouts 0                                           |
+-----------------------------------------------------------------------------+
|  🚰 VC  addr 0x21                                  ✔ OK                   |
|  Main software                ✔ OK      9d 12h       —                     |
|  Lighting sensor              ✔ OK      9d 12h      4%                     |
|  Main valve                   ✔ OK      2d 03h     34%                     |
|  Main temperature sensor      ✔ OK      9d 12h      6%                     |
|  Voltage reference / ADC      ✔ OK      9d 12h      5%                     |
|  Power voltage                ✔ OK      9d 12h     27%                     |
|  RS-485: RX 512 B · TX 256 B · RX 128 pkt · TX 120 pkt                    |
|          RX errors 1 · timeouts 0                                           |
+-----------------------------------------------------------------------------+
| [🎛control] | [🟢status] | ⚙cfg | 📄logs | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

### 4.2 Disconnected — UNK, values stale/unknown

```text
+-----------------------------------------------------------------------------+
| 🌿 TIS   🖥 ✖ Disconnected   🤖 ⚠ UNK   🕒 2026-12-06 05:41:35              |
+-----------------------------------------------------------------------------+
|  ◷ On time         |  🛢 Water tank        |  🔋 Accumulator                |
|  —                 |  ░░░░░░░░░░  —         |  ░░░░░░░░░░  —                 |
|  no fresh status   |  stale, 2 min         |  stale, 2 min                  |
+-----------------------------------------------------------------------------+
|  System components                                              (scroll)    |
+-----------------------------------------------------------------------------+
|  🖥 PC  addr 0x10                                   ❓ UNK                  |
|  Main software                ❓ UNK     —          —                       |
|  Pump main                    ❓ UNK     —          —                       |
|  Pump second                  ❓ UNK     —          —                       |
|  Valve line 1                 ❓ UNK     —          —                       |
|  Valve line 2                 ❓ UNK     —          —                       |
|  Valve line 3                 ❓ UNK     —          —                       |
|  Valve line 4                 ❓ UNK     —          —                       |
|  Water flow sensor            ❓ UNK     —          —                       |
|  Atmospheric P/H/T sensor     ❓ UNK     —          —                       |
|  RS-485 connection            ❓ UNK     —          —                       |
|  Configuration EEPROM         ❓ UNK     —          —                       |
|  Water leak sensor            ❓ UNK     —          —                       |
|  Water pressure sensor        ❓ UNK     —          —                       |
|  Light sensor                 ❓ UNK     —          —                       |
|  Voltage reference / ADC      ❓ UNK     —          —                       |
|  RS-485: RX — · TX — · RX — pkt · TX — pkt                                 |
|          RX errors — · timeouts —                                           |
+-----------------------------------------------------------------------------+
|  🧠 WC  local                                       ⚠ UNK                  |
|  Main software                ⚠ UNK     —          —                       |
|  SD flash and file system     ⚠ UNK     —          —                       |
|  Power line 1                 ⚠ UNK     —          —                       |
|  Power line 2                 ⚠ UNK     —          —                       |
|  Voltage reference / ADC      ⚠ UNK     —          —                       |
|  Accumulator temperature      ⚠ UNK     —          —                       |
|  Accumulator temp. sensors    ⚠ UNK     —          —                       |
|  Accumulator                  ⚠ UNK     —          —                       |
|  Wi-Fi                        ❓ UNK     —          —                       |
|  RS-485: RX — · TX — · RX — pkt · TX — pkt                                 |
|          RX errors — · timeouts —                                           |
+-----------------------------------------------------------------------------+
|  🚰 VC  addr 0x21                                  ❓ UNK                   |
|  Main software                ❓ UNK     —          —                       |
|  Lighting sensor              ❓ UNK     —          —                       |
|  Main valve                   ❓ UNK     —          —                       |
|  Main temperature sensor      ❓ UNK     —          —                       |
|  Voltage reference / ADC      ❓ UNK     —          —                       |
|  Power voltage                ❓ UNK     —          —                       |
|  RS-485: RX — · TX — · RX — pkt · TX — pkt                                 |
|          RX errors — · timeouts —                                           |
+-----------------------------------------------------------------------------+
| [🎛control] | [🟢status] | ⚙cfg | 📄logs | 📈history | 🐞debug | 🛑STOP      |
+-----------------------------------------------------------------------------+
```

In example 4.2 the blocks keep their last known structure but mark values
unknown or stale; they never show stale values as if fresh and never substitute
zero. The top bar's connection and system state are authoritative for freshness.

### 4.3 Detailed checks — reviewed scope and incomplete run

```text
Status: Indices | Components | System checks
Preset: [Custom]  Exact checks: [electronic] [pressure check]
Path: PC stable-id / line 1 / binding revision (source reported)
Water maximum: [source-supported ml]  Runtime maximum: [source-supported s]
[ ] I acknowledge the displayed physical effects and preparation
[Review and run] (disabled until current gates and consent are satisfied)
Run check-41 / operation 812: observed phase pressure check
electronic       PASS          reported evidence available
pressure check   INCOMPLETE    link lost; completion unknown
other sensor     UNSUPPORTED   absent capability
dependent phase  SKIPPED       prerequisite incomplete
Prior run phase  FAIL          recorded threshold failure; open details
[Retained results]                  [global STOP: ABORT_ALL]
```

Bounds and IDs above are illustrative source values, not commissioning defaults.
Global STOP remains available under the shell's connection rules; no response
while disconnected is presented as delivery or physical-stop proof.
