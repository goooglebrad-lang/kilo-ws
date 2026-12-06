# Main Dashboard UI Draft 0 — Requirements Description

Status: **source-draft analysis, planned design**. This file describes the first
Web UI screenshot; it is not implementation evidence and does not certify the
current `webui/` build.

Source: the first screenshot of the project Web UI draft, titled
**TIS Web FrontEnd**, main dashboard, timestamp `21/07/23 11:30`. The **right side**
of the screenshot is the front UI. The **left side** is a callout/explanation
legend. The grid background, blue annotation boxes, red spell-check underlines and
hand-drawn leader lines are drafting artifacts, not product UI.

Related owners: [UI-F-005](functional.md) (dashboard), [W05](screen-specification.md)
(dashboard and gauges), [W00](screen-specification.md) (shell, clock, connection,
abort), [UI-F-018](functional.md) (STOP/ABORT), and `UI-D03` (ambiguous draft
gauges). The draft covers only the W05 status/log area: it omits the W00 shell
navigation and the other W05 content (automatic state, zone cards, next occurrence,
queue, fault summary).

The local labels `D0-xx` below are **document-local inventory labels**. They do
not allocate new `UI-F-*` / `UI-T-*` numbers; promotion to normative requirements
must follow [../README.md](../README.md).

---

## 1. How To Read The Screenshot

| Region | Interpretation |
| --- | --- |
| Right-hand frame | Product front UI: header/status widgets, summary card, log, action row. |
| Left-hand boxes | Design callouts only. They must not be rendered as a permanent left column in the product. |
| Leader lines | Approximate annotation pointers. The mapping below is by callout text and element position, not by pixel-precise line endpoints. |
| `TIS Web FrontEnd` title | Draft/sheet title in the annotation area. Whether the product shell renders this brand text is unresolved (see D0-Q09). |
| `21/07/23`, `11:30`, log rows, `15d`, `68%`, `750`, `92%`, `400`, `21` | Illustrative values, never product defaults or fabricated live readings. |
| Red underlines and grid | Drafting/spell-check artifacts. Not required styling or content. |

The draft shows a single dashboard surface. There is no footer clock; the only
visible clock is the top-right date/time pair. This supersedes the earlier
`ui_draft.md` footnote-timestamp assumption for this screenshot.

---

## 2. Product Layout

Product-only schematic (the left annotation column is omitted):

```text
+--------------------------------------------------------------------------+
| (connection widget)                          [ 21/07/23 ]  [ 11:30 ]     |
| +----------------------------------------------------------------------+ |
| | (ok ico)   |  15d  68%  [water tank]  |  7d  98%  [battery]          | |
| | OK         |                          |                              | |
| +---------------------------------+------------------------------------+ |
| | (outdoor air pressure) 750 mmHg | (sun ico)  400 lk                  | |
| | (humidity ico) 92%              | (temperature ico) 21 °C            | |
| +---------------------------------+------------------------------------+ |
| Log                                                                      |
| 20/07/23 18:00  Lane #1                  250ml  OK                       |
| 20/07/23 18:02  Lane #2                  250ml  OK                       |
| 20/07/23 18:05  Lane #3                  250ml  OK                       |
| 20/07/23 18:08  Lane #4 (1,2,3,4...)     326ml  OK                       |
|                                                                          |
+--------------------------------------------------------------------------+
| [ gear ]   [ document+gear ]   [ STOP ]              [ empty ]           |
+--------------------------------------------------------------------------+
```

### D0-01 — Single dashboard surface

The product shall render the dashboard as one responsive region without the
left-hand annotation column. The annotation legend is design documentation only.
The surface shall contain, in order: connection widget, date/time, summary card,
log, action row. On wide layouts the summary card shall preserve the draft's
two-row grouping: overall status/uptime/battery on the first row and
pressure/water/light/temperature on the second. On narrow layouts those rows may
stack.

### D0-02 — Responsive stacking

On narrow screens the header, summary rows, log and action row shall stack without
horizontal scrolling. The log shall keep a bounded height with internal scrolling.
The action row, including STOP, shall remain reachable without scrolling past a
long log. Candidate breakpoints are mobile `<768` CSS px and wide `>=1024` CSS px;
the final values remain open (`UI-D08`).

### D0-03 — Visual language

The dashboard shall use the draft's industrial monitoring style: rounded bordered
cards, restrained neutral background, clear grouping and generous spacing. Status
meaning shall never rely on color alone: every state shall have text and/or a
distinct shape. The page shall remain readable in high-contrast and reduced-motion
settings.

---

## 3. Callout Legend And Intended Mapping

| Left callout (English translation) | Intended target | Requirement |
| --- | --- | --- |
| `TIS Web FrontEnd` (draft title) | Whole sheet / product identity | D0-07, D0-Q09 |
| `Connection status.` | Top-left double-arrow widget | D0-04 |
| `Device status.` | `OK` / `Wrn` / `Err` in the summary card | D0-05 |
| `Emergency system stop.` | Red `STOP` button | D0-21 |
| `Extended debug information. Go to a separate page.` | Document-with-gear icon | D0-20 |
| `Change setting. Go to a separate page.` | Gear icon | D0-19 |

The original draft callouts are written in Russian; the table gives their English
translations. The two status callouts are **legends**, not three simultaneous
controls. The product shows one current connection state and one current device
state, not all three variants side by side.

---

## 4. Header, Identity And Status

### D0-04 — Connection status

The header shall show one browser/transport connection state using the draft's
double-arrow glyph family:

- normal: plain/grey double arrow;
- warning: double arrow with yellow warning triangle;
- error: double arrow with red cross.

The state shall also have a visible text label and an accessible name. It is a
transport/browser-link state, not device health. A disconnected or stale link
shall not be shown green, and shall not silently reuse a stale `OK`. If the widget
is interactive, it shall open connection details; it shall not be a clickable
no-op. It shall remain distinct from the overall device status below.

### D0-05 — Device / overall status

The summary card shall show one overall device/system health state using the
draft's `OK` / `Wrn` / `Err` family: green check, yellow warning triangle, red
cross, each with a visible text label. This state is separate from D0-04.
It shall not be inferred from a successful HTTP response alone. When the state is
unknown, stale, partially known or degraded, the UI shall say so and shall not
render a green check. Where multiple devices contribute, the aggregate state shall
be accompanied by the reason or a drill-down; one aggregate shall not claim that
every sensor and actuator is healthy.

### D0-06 — Date and time

The header shall show the controller's date and time in the draft format
`DD/MM/YY` and `HH:MM`, as two visually grouped boxes or one logical clock group.
The date/time shall identify its source and validity (controller clock versus
browser clock), and the timezone/offset when known. The browser clock shall not
silently replace the controller clock. An invalid controller clock shall be
visible and shall inhibit schedule-dependent claims. Editing time is not part of
this dashboard; it belongs to the time/network configuration view.

### D0-07 — Product identity

The screenshot's `TIS Web FrontEnd` text sits in the annotation area and does not
appear inside the right-hand product frame. The product still needs stable
identity in its shell per W00 (product/controller identity, build environment and
a visible simulated-host badge when applicable). Before implementation, decide
whether the title is only the draft heading, a full-width page brand, or both.
Do not infer a product header from a design-sheet title.

---

## 5. Summary Card And Gauges

### D0-08 — Common gauge rules

Every gauge in the summary card shall expose:

- a visible human-readable label, not only an icon;
- a unit, with a space before it where appropriate (`21 °C`, `400 lx`, `250 ml`);
- the source device/role and freshness/quality where the value can change;
- an explicit `Unknown`, `Unsupported`, `Invalid` or `Stale: last seen ...` state;
- no fabricated zero, no stale green, and no silent substitution of a modeled or
  simulated value for a measured one.

An unavailable capability shall be explained or omitted, not shown as a working
value. Percentages shall be accompanied by the absolute quantity where the
quantity exists (for example tank percent plus liters/milliliters). Values from
different sensors shall not be averaged or merged into one unlabeled reading.
Summary gauges are read-only observations; a drill-down may be navigational or
read-only but shall not mutate the system.

### D0-09 — Uptime (`15d`)

`15d` shall be labeled as system uptime and formatted from the controller's
runtime evidence. It shall not be presented as battery reserve or as a promise of
future availability. The value shall not tick locally unless the service supplies
a trustworthy monotonic basis; stale/rebooted evidence shall be labeled.

### D0-10 — Primary battery (`68%`)

The first battery reading (`68%`) shall show a labeled battery level and, only if
the source supports it, an estimated remaining time. A battery percentage shall not be
duplicated into a second gauge for the same physical battery. A missing battery
reading shall render unknown, not `0%`. A remaining-time estimate shall show its
basis or be omitted.

### D0-11 — Secondary pair (`7d`, `98%`, second battery icon)

The draft shows a second pair with a second battery icon. Its meaning is
**unresolved**. Plausible readings are a reserve battery/PSU accumulator, a second
battery level, or a reserve-time estimate. The UI shall not invent a second
battery, duplicate one battery reading, or display two unlabeled battery gauges.
This pair shall remain unresolved until a product decision is recorded; until then
show at most one labeled battery or label both sources explicitly with distinct
identities and evidence. See `UI-D03` and D0-Q01.

### D0-12 — Pressure (`750 mmHg`)

The circular gauge with `750 mmHg` shall be treated as **pressure**, not flow.
The draft value is illustrative. The target shall show a pressure label, unit and
source, and shall distinguish measured pressure from inferred/model pressure.
Fixed VC hardware has no pressure sensor; a VC pressure value shall not be shown as
a measured capability. If pressure is unsupported, show `Unsupported` rather than
a fabricated number. Flow, if required, is a separate quantity in `ml/min` and
shall not be inferred from this gauge. The earlier textual `ui_draft.md` reading
of `750 ml/min` as flow conflicts with the drawing; for this screenshot, treat the
drawing as the primary visual source. Confirm the target unit (`mmHg` versus
`kPa`) before implementation (D0-Q03).

### D0-13 — Tank / water level (`92%`)

The droplet gauge shall be labeled as tank/water capacity or usage, not left as an
unlabeled percentage. It shall show the absolute available quantity and capacity
where available, plus freshness/quality. It shall not be confused with soil
moisture; if the product intends soil moisture instead, it shall identify the
zone/sensor and use a moisture label. Percent alone is insufficient for an
irrigation inventory decision (D0-Q02).

### D0-14 — Illuminance (`400 lk`)

The sun gauge shall be labeled as illuminance and use the correct unit `lx`
(`400 lx`), not `lk`. It shall identify the source VC/location and freshness.
Ambient light shall not be presented as soil moisture or tank state.

### D0-15 — Ambient temperature (`21 °C`)

The thermometer gauge shall be labeled as ambient temperature, with the source
device/location and freshness. It is not water temperature, soil temperature or a
pressure reading. Unsupported or stale temperature shall be labeled.

---

## 6. Log

### D0-16 — Log panel

The `Log` panel shall show recent retained irrigation/event records in a scrollable
container. It shall have a distinct empty state and a distinct failed-read state;
a failed query shall not look like "no events". It shall not display fabricated
demo entries in the product. The panel shall expose its data age and coverage or
retention limits.

### D0-17 — Log row semantics

Each row shall provide, at minimum:

- timestamp with date and time (`DD/MM/YY HH:MM`);
- stable lane/zone identity, not a transient list index;
- volume value and unit;
- outcome/status text, with color as a supplement;
- requested versus measured/estimated volume where the service distinguishes them;
- the meaning of grouped notation such as `Lane #4 (1,2,3,4...)` (plant subset?
  valve group? line group?). The draft does not explain it (D0-Q05).

Unknown timestamps, unknown volumes and unknown outcomes shall be labeled, not
rendered as zero or `OK`. Row status shall not imply verified physical delivery
when only a command echo exists.

### D0-18 — Ordering and paging

The panel shall define and keep a stable order (newest-first or oldest-first).
Paging shall use explicit cursor-based continuation, shall not drop or duplicate
rows at boundaries, and shall not silently mix channels or units. The draft shows
four ascending-time rows; whether that is the intended target order remains open.
The list shall be keyboard-scrollable and shall not steal focus while live data
arrives.

---

## 7. Action Row

### D0-19 — Settings navigation

The gear button shall have a visible or accessible label meaning "Change settings"
and shall navigate to the separate Configuration view. It shall preserve a useful
return target. It shall not expose simulator-only world editing or dead controls.

### D0-20 — Extended debug navigation

The document-with-gear button shall have a visible or accessible label meaning
"Extended debug information" and shall navigate to the separate Diagnostics/debug
view. Debug content is read-only observation unless the destination explicitly
supports a bounded diagnostic action. It shall not imply simulator access.

### D0-21 — STOP / emergency stop

The red `STOP` control is the draft's emergency system stop. It shall be visually
and semantically distinct from ordinary pause/stop controls and shall not be
ambiguous with stopping a single run. Because the callout identifies it as the
emergency system stop, it shall dispatch the system-wide abort semantics already
defined for ABORT_ALL (`UI-F-018`, W00/W11):

- available and reachable at all times, including on mobile and with an open
  dialog or dirty form;
- no pre-confirmation and no dependence on form validity;
- immediate dispatch of the safety intent, followed by honest
  requested/accepted/observed feedback;
- no automatic resume; re-enable is a separate, deliberate, readiness-gated action;
- timeout or lost response shown as "outcome unknown", never as success;
- physical isolation not claimed from a command echo.

The draft label `STOP` alone may understate the system-wide effect. The product
shall expose the actual scope in its label, accessible description or immediate
feedback. Final label and latch policy remain an open decision (D0-Q06).

### D0-22 — Empty action slot

The empty rounded slot at the right of the action row is unspecified. It shall be
removed or given a defined, working purpose before release. A visible empty or
clickable no-op control shall not ship.

---

## 8. Cross-Cutting Requirements

### D0-23 — Freshness and failure

Live values shall use ordered snapshots/events with declared freshness budgets.
A transport connection alone shall not prove current process state. Stale values
shall retain their last value with age and a non-green state; missing values shall
be unknown. Reconnection shall resynchronize the complete snapshot before ordinary
control recovers. The connection state (D0-04) and individual gauge freshness shall
be independent; one healthy link shall not turn every sensor green.

### D0-24 — Accessibility and localization

All status variants, icon-only buttons and gauges shall have accessible names,
keyboard focus and non-color cues. The layout shall work with 200% zoom and
reasonable text expansion. The product shall preserve EN/RU support, with safe
English fallback and no clipping of units, dates or STOP. The source draft's
Russian text belongs to the annotation/callout layer; the product label language
shall follow the user's locale, not the design sheet.

### D0-25 — No fabricated data or simulator controls

The illustrative values (`15d`, `68%`, `7d`, `98%`, `750`, `92%`, `400`, `21` and
the log rows) shall not ship as defaults. A host/simulated build shall visibly
identify simulated observations. Fault injection, synthetic sensor writes, world
editing, pause/step/speed and scenario controls shall not appear on this product
dashboard.

### D0-26 — Relationship to the full W05 dashboard

This draft is a **partial** dashboard. W05 additionally requires the effective
automatic state, next occurrence, zone cards with policy and queue, fault/readiness
summary, and navigation links. This screenshot shall not be used to silently reduce
that scope. Either those elements are added in a later dashboard revision, or the
reduction is recorded as an explicit product decision. The draft also omits the
W00 shell navigation; that shell still applies around this surface.

---

## 9. Acceptance Criteria For This Draft

| ID | Criterion |
| --- | --- |
| D0-AC-01 | The product renders the right-hand dashboard surface only; the left annotation column is absent. |
| D0-AC-02 | Connection and device status are visibly separate; each has normal/warning/error variants with text/shape cues and accessible names; stale/unknown is never green. |
| D0-AC-03 | The clock is labeled as controller time, shows `DD/MM/YY HH:MM`, and exposes validity/timezone; an invalid clock is visible. |
| D0-AC-04 | Every gauge has a label, unit, source/freshness and an explicit unknown/unsupported/stale state; no fabricated zeros. |
| D0-AC-05 | `15d` is labeled uptime; primary battery is labeled; the second battery pair is resolved or explicitly withheld; no battery reading is duplicated. |
| D0-AC-06 | `750 mmHg` is pressure, not flow; pressure is capability-gated; `92%` is explicitly labeled tank/water or moisture; `400 lx` uses `lx`; `21 °C` is labeled ambient temperature. |
| D0-AC-07 | The log has defined columns, stable order, cursor paging, distinct empty/failure states, outcome text plus color, and no fabricated entries. |
| D0-AC-08 | The settings and debug buttons navigate to their separate views and have accessible labels; the empty action slot is removed or implemented. |
| D0-AC-09 | STOP is always reachable, dispatches the defined system-wide abort semantics without confirmation, reports pending/unknown/observed honestly, and does not auto-resume. |
| D0-AC-10 | Mobile/tablet layouts stack without horizontal scrolling; STOP remains reachable; the log scrolls internally. |
| D0-AC-11 | Illustrative values are not defaults; a fresh/unknown installation shows setup/unknown states rather than plausible fake readings. |
| D0-AC-12 | EN/RU labels, units, dates and STOP render without clipping; status is not conveyed by color alone. |

---

## 10. Open Decisions

| ID | Issue | Candidate / treatment | Gate |
| --- | --- | --- | --- |
| D0-Q01 | Meaning of `15d/68%` and `7d/98%` | Treat `15d` as uptime, `68%` as primary battery; treat `7d/98%` as distinct reserve evidence only if a real second source exists. Never duplicate one battery. | Product/hardware confirmation; `UI-D03` |
| D0-Q02 | Is `92%` tank/water level or soil moisture? | Label it tank/water if it is the water inventory; otherwise show moisture with zone/sensor. Add absolute quantity. | Product/data-source decision |
| D0-Q03 | Pressure unit and flow | Drawing says `750 mmHg`; W05/UI-D03 use `kPa` as the candidate pressure unit and keep `ml/min` flow separate. Confirm sensor capability and display unit. | Controller/sensor owner |
| D0-Q04 | `400 lk` spelling | Use `400 lx`; confirm source is ambient illuminance. | UI copy review |
| D0-Q05 | `Lane #4 (1,2,3,4...)` notation | Define whether it is a plant subset, valve group or line group; use stable identities and plain language. | Data model/API owner |
| D0-Q06 | STOP label and scope | Use STOP only if the accessible description states the system-wide abort; otherwise label ABORT ALL / EMERGENCY STOP. Confirm latch and re-enable. | Safety/product review; `UI-F-018` |
| D0-Q07 | Is the connection widget interactive? | Either a read-only status indicator or a button opening connection details; never a no-op. | UX decision |
| D0-Q08 | Empty action slot | Remove it, or assign a defined function before implementation. | UX decision |
| D0-Q09 | Placement of `TIS Web FrontEnd` | Draft-sheet title versus product brand in the shell. | UX/identity decision |
| D0-Q10 | Clock source and timezone | Controller clock with validity/offset; browser time only as an explicit draft/fallback. | W00.clock |
| D0-Q11 | Log order and volume meaning | Define newest-first/oldest-first; distinguish requested, common-meter and estimated volume. | W05.log / history contract |
| D0-Q12 | Responsive breakpoints and action-row behavior | Candidate `<768` / `>=1024`; make STOP sticky/reachable on mobile. | `UI-D08` |
| D0-Q13 | Label language | The source draft callouts are Russian; the product UI must follow EN/RU locale with English fallback. | `UI-F-003`, `UI-F-025` |
| D0-Q14 | Dashboard completeness | This draft omits W05 zone/automatic/queue/fault content. Decide whether to add it or record a scope reduction. | Product review |
| D0-Q15 | Are callouts a deliverable? | Keep them as design documentation only; do not ship a permanent annotation column. | UX/design review |

---

## 11. Traceability

| Draft element | Existing requirement / source | Data or action |
| --- | --- | --- |
| Connection widget | W00.link, UI-F-002, UI-T-008 | Transport state and snapshot age; `status` / events |
| Device `OK/Wrn/Err` | W05, UI-F-005 | Authoritative status (`degraded`/`ok`), not HTTP success |
| Date/time | W00.clock, UI-F-005 | Controller time, validity, offset |
| Uptime, battery, tank | W05.gauges, `UI-D03` | `telemetry/current` (`uptime_s`, `battery_pct`, `capacity_pct`, `capacity_ml`, `water_ml`) |
| Pressure, light, temperature | W05.gauges, W05.environment, `UI-D03` | `telemetry/devices` (`pressure_pa`, `light_lux`, `temp_mc`); pressure capability caveat |
| Log | W05.log, UI-T-001 | `history/logs`, cursor paging, retained coverage |
| Settings gear | W00.nav, W05.config-debug | Configuration view |
| Debug document-gear | W05.config-debug | Diagnostics/debug view |
| STOP | W00.abort, UI-F-018, UI-T-007 | ABORT_ALL / W11; no pre-confirmation; explicit re-enable |
| Responsive, accessible, localized | UI-F-025, UI-T-005 | Desktop/mobile/keyboard and EN/RU acceptance |
| No fabricated data | UI-F-002, UI-T-006, UI-D07 | Freshness, unknown/unsupported states, no simulator controls |
| Source sketch | `input_documents/webui2.md` §4.1, `input_documents/ui_draft.md` Screen A, `input_documents/web ui draft.pdf` page 1 | Historical source; conflicts resolved in favor of the drawing where noted |

---

## 12. Out Of Scope

- The Watering Configuration screen (draft Screen B) is not covered here.
- No new API endpoint, sensor, battery, pressure source or hardware capability is
  introduced by this description.
- No simulator world-editing, fault-injection or scenario control is part of the
  product dashboard.
- No pixel-perfect visual specification is intended; responsive and visual details
  remain implementation choices within the constraints above.
- This file does not modify the append-only `UI-F` / `UI-T` requirement sequences.
