
# UI Design Specification: TIS Web FrontEnd

## 📋 Overview
- **Application Name:** TIS Web FrontEnd
- **Type:** Web-based irrigation/watering system management dashboard
- **Style:** Industrial monitoring interface with device status, logs, and configuration controls
- **Date/Time Stamp:** 21/07/23 11:30

---

## 🖥️ SCREEN A: MAIN DASHBOARD (Draft 0)

### Layout & Structure

```
┌──────────────────────────────────────────────────────────────────────┐
│ HEADER: TIS Web FrontEnd                                            │
├──────────────────────────────────────────────────────────────────────┤
│                                                      [Status Indicator] │
│                                                      ● Connected    │
│                                                      [Device Status]│
│                                                      ● OK  ⚠ Wrn  ✕ Err │
├──────────────────────────────────────────────────────────────────────┤
│                                                                      │
│  ┌──────────────────┐      ┌────────────────────────────────────┐  │
│  │ [STATUS CARD]    │      │ [EXTENDED DEBUG PANEL]            │  │
│  │ System: Online   │      │ ▶ Expand for detailed info        │  │
│  │ 15d uptime       │      │ → Navigate to separate debug page │  │
│  │ Battery: 68%     │      │                                    │  │
│  │ Flow: 750ml/min  │      │ [CHANGE SETTINGS BUTTON]          │  │
│  │ Usage: 92%       │      │ → Navigate to settings page       │  │
│  └──────────────────┘      └────────────────────────────────────┘  │
│                                                                      │
│  ┌──────────────────────────────────────────────────────────────┐  │
│  │ LOG SECTION                                                │  │
│  │ ─────────────────────────────────────────────────────────── │  │
│  │ 20/07/23 18:00 Lane #1  250ml OK                          │  │
│  │ 20/07/23 18:02 Lane #2  250ml OK                          │  │
│  │ 20/07/23 18:05 Lane #3  250ml OK                          │  │
│  │ 20/07/23 18:08 Lane #4 (1,2,3,4...) 326ml OK             │  │
│  │ ─────────────────────────────────────────────────────────── │  │
│  │ [Scrollable Container - Show more entries]                │  │
│  └──────────────────────────────────────────────────────────────┘  │
│                                                                      │
│  FOOTER: 21/07/23 11:30                                            │
└──────────────────────────────────────────────────────────────────────┘
```

### Detailed Components

#### 1. **Header Bar**
| Element | Description | Behavior |
|---------|-------------|----------|
| **Brand** | "TIS Web FrontEnd" | Static header text, left-aligned |
| **Connection Status** | • Indicator dot + text | Show: `OK` (green) / `Wrn` (yellow) / `Err` (red) - visual status of system connectivity |
| **Device Status** | • Three-state indicator | `OK` / `Wrn` / `Err` - reflects current device health |

#### 2. **Status Card (Left Panel)**
| Field | Value | Notes |
|-------|-------|-------|
| **System Uptime** | `15d` | 15 days of continuous operation |
| **Battery Level** | `68%` | Visual progress bar recommended |
| **Flow Rate** | `750 ml/min` | Current water flow rate |
| **Usage Capacity** | `92%` | Tank/filter capacity remaining |

#### 3. **Extended Debug Panel (Right Panel)**
| Element | Description |
|---------|-------------|
| **Title** | "Расширенная отладочная информация" (Extended Debug Info) |
| **Interaction** | Click to expand/collapse detailed debug data |
| **Navigation** | "Переход в отд. страницу" (Go to separate page) - link to detailed debug view |
| **Settings Action** | "Изменить настройку" (Change setting) - navigates to configuration page |

#### 4. **Log Section**
- **Title:** "Log" (implied)
- **Table Structure:**

| Timestamp | Lane | Volume | Status |
|-----------|------|--------|--------|
| 20/07/23 18:00 | Lane #1 | 250ml | OK |
| 20/07/23 18:02 | Lane #2 | 250ml | OK |
| 20/07/23 18:05 | Lane #3 | 250ml | OK |
| 20/07/23 18:08 | Lane #4 (1,2,3,4...) | 326ml | OK |

- **Features:** Scrollable list, shows recent entries, status color-coded

---

## 🌱 SCREEN B: WATERING CONFIGURATION (Draft 1)

### Layout & Structure

```
┌──────────────────────────────────────────────────────────────────────┐
│ HEADER: TIS Web FrontEnd                                            │
├──────────────────────────────────────────────────────────────────────┤
│                                                                      │
│  ┌──────────────────────────────────────────────────────────────┐  │
│  │ WATERING MODE SELECTOR                                       │  │
│  │                                                              │  │
│  │  ○ [Humidity Maintenance Mode]   40%    [▼]                  │  │
│  │     → Maintains soil moisture at target level                │  │
│  │                                                              │  │
│  │  ● [Portion-Based Mode]   50ml    [▼]                       │  │
│  │     → Water each plant with fixed amount                    │  │
│  │     → 💡 Icon appears showing number of plants              │  │
│  └──────────────────────────────────────────────────────────────┘  │
│                                                                      │
│  ┌──────────────────────────────────────────────────────────────┐  │
│  │ SCHEDULE SETTINGS                                            │  │
│  │                                                              │  │
│  │  ┌────────────────────┐  ┌───────────────────────────────┐ │  │
│  │  │ Time/Period:      │  │ HELP                         │ │  │
│  │  │ ○ Night (22:00-06:00)│  │ [❓] Click for tooltip    │ │  │
│  │  │ ○ Day (06:00-22:00)  │  │                            │ │  │
│  │  │ ○ All Day (24h)      │  │  Popup content:            │ │  │
│  │  │ ───────────────────  │  │  • Mode descriptions       │ │  │
│  │  │ For PORTION mode:    │  │  • Period details          │ │  │
│  │  │ Time: [18:05]       │  │  • Best practices           │ │  │
│  │  │ If <1/day:          │  │                            │ │  │
│  │  │ Frequency: [1] per [2] days │  │                            │ │  │
│  │  └────────────────────┘  └───────────────────────────────┘ │  │
│  └──────────────────────────────────────────────────────────────┘  │
│                                                                      │
│  ┌──────────────────────────────────────────────────────────────┐  │
│  │ LANE CONTROL                                                │  │
│  │                                                              │  │
│  │  ┌──────────┐  ┌──────────┐  ┌──────────┐                 │  │
│  │  │ LANE #1  │  │ LANE #2  │  │ HELP     │                 │  │
│  │  │ V01      │  │ V02      │  │ [❓]    │                 │  │
│  │  │ 20ml     │  │ 15ml     │  │          │                 │  │
│  │  │ 18:05    │  │ 18:05    │  │          │                 │  │
│  │  │ 1/2      │  │ 1/2      │  │          │                 │  │
│  │  └──────────┘  └──────────┘  └──────────┘                 │  │
│  └──────────────────────────────────────────────────────────────┘  │
│                                                                      │
│  FOOTER: 21/07/23 11:30                                            │
└──────────────────────────────────────────────────────────────────────┘
```

### Detailed Components

#### 1. **Watering Mode Selector**
Two mutually exclusive modes:

##### **Mode A: Humidity Maintenance Mode**
- **Label:** "Виды полива" (Watering Types) → "Поддерживающий влажность полив" (Humidity Maintenance)
- **Visual Indicator:** Radio button ○
- **Target:** `40%` soil moisture (editable via dropdown [▼])
- **Description:** Keeps soil at consistent moisture level, adjusts automatically

##### **Mode B: Portion-Based Mode**
- **Label:** "Порционный полив" (Portion-Based Watering)
- **Visual Indicator:** Radio button ● (selected)
- **Amount:** `50ml` per plant (editable via dropdown [▼])
- **Description:** "Поливать по 50ml" (Water 50ml each)
- **Special Feature:** 💡 Icon appears showing number of plants in the system
- **Behavior:** Fixed volume per plant, regardless of soil conditions

#### 2. **Schedule Settings Panel**

##### **Time/Period Selection** (Left Column)
- **Applicable to:** Humidity Maintenance mode only
- **Options:**
  - `Night` (22:00-06:00) 
  - `Day` (06:00-22:00)
  - `All Day` (24 hours)

##### **Time Configuration** (Left Column - extended for Portion mode)
- **Applicable to:** Portion-Based mode only
- **Fields:**
  - `Start Time:` [18:05] (time picker)
  - `Frequency:` Less than once per day option:
    - `[1]` time(s) per `[2]` day(s)
    - Example: 1 time every 2 days

##### **Help Panel** (Right Column)
- **Trigger:** ❓ Help icon
- **Behavior:** Opens popup with contextual information
- **Content:** 
  - Description of selected watering mode
  - Period explanations
  - Recommended settings
  - Best practices

#### 3. **Lane Control Cards**
Each lane (irrigation zone) has an individual control card:

| Element | Lane #1 | Lane #2 | Notes |
|---------|---------|---------|-------|
| **Lane Label** | LANE #1 | LANE #2 | Zone identifier |
| **Valve ID** | V01 | V02 | Valve number |
| **Water Amount** | 20ml | 15ml | Per watering session |
| **Time** | 18:05 | 18:05 | Scheduled time |
| **Status** | 1/2 | 1/2 | Partial/full cycle indicator |
| **Help** | HELP button | HELP button | Contextual help for that lane |

- **Visual Style:** Cards with borders, organized horizontally
- **Future State:** Can add more lanes dynamically
- **HELP button:** Per-lane specific help overlay

#### 4. **Footer**
- **Timestamp:** 21/07/23 11:30
- Consistent across both screens

---

## 📊 Data Model & State Management

### System State
```json
{
  "system": {
    "status": "online",
    "uptime": "15d",
    "battery": 68,
    "flowRate": 750,
    "capacity": 92,
    "lastUpdated": "2023-07-21T11:30:00"
  },
  "watering": {
    "mode": "portion", // or "maintenance"
    "humidityTarget": 40,
    "portionAmount": 50,
    "schedule": {
      "period": "night", // night/day/allday
      "startTime": "18:05",
      "frequency": {
        "times": 1,
        "perDays": 2
      }
    }
  },
  "lanes": [
    {
      "id": 1,
      "valve": "V01",
      "volume": 20,
      "time": "18:05",
      "status": "partial"
    },
    {
      "id": 2,
      "valve": "V02",
      "volume": 15,
      "time": "18:05",
      "status": "partial"
    }
  ],
  "logs": [
    {
      "timestamp": "2023-07-20T18:00:00",
      "lane": 1,
      "volume": 250,
      "status": "OK"
    }
  ]
}
```

---

## 🎯 UI Interactions & Behaviors

| Action | Element | Behavior |
|--------|---------|----------|
| Switch Mode | Radio buttons | Toggle between Maintenance/Portion, update UI fields |
| Edit Values | Dropdowns (▼) | Change target %, volume, time |
| Get Help | ❓ buttons | Open popover with contextual help text |
| View Debug | Debug Panel | Expand/collapse, navigate to separate page |
| Change Settings | Settings button | Navigate to configuration page |
| View Logs | Log section | Scrollable list, auto-updates |
| Lane Help | Lane HELP buttons | Contextual help per irrigation zone |
| Set Time | Time picker | Select start time (portion mode) |
| Set Frequency | Number inputs | Configure days between watering |

---

## 🎨 Visual Design Notes

| Element | Style |
|---------|-------|
| **Layout** | Two-column grid on main screen, one-column with cards on config screen |
| **Status Indicators** | Color-coded: Green (OK), Yellow (Wrn), Red (Err) |
| **Cards** | Bordered containers with subtle shadows |
| **Typography** | Clean, sans-serif; labels in Russian |
| **Icons** | Status dots, help icons (❓), plant count icon |
| **Date/Time** | Format: DD/MM/YY HH:MM (e.g., 21/07/23 11:30) |
| **Responsive** | Adapts to desktop/mobile views |

---

## 🚀 Implementation Suggestions for LLM

When programming this UI, instruct the LLM to:

1. **Use a modern framework** like React, Vue, or Svelte
2. **Implement state management** for watering modes, schedules, and lane controls
3. **Add real-time updates** for logs and status indicators
4. **Make it responsive** with CSS Grid/Flexbox
5. **Use component-based architecture** with separate components for:
   - `DashboardHeader`
   - `StatusCard`
   - `DebugPanel`
   - `LogList`
   - `WateringModeSelector`
   - `ScheduleSettings`
   - `LaneControl`
   - `HelpPopover`

---
