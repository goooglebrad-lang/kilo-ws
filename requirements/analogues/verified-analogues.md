# Verified Irrigation Analogues

Access date: **2026-11-14**. Source IDs resolve to exact URLs in [sources.md](sources.md). Evidence labels and scope are defined in [research-brief.md](research-brief.md). No hardware was tested. Recommendations are unapproved software design input.

## 1. OpenSprinkler

### Principle and Scheduling

**E-DOC [OS-1, OS-2]:** A packaged open-source controller runs stored programs, drives zone valves, and optionally activates software-defined master/pump zones. The v3/v4 and Raspberry Pi product families have different hardware. The current manual is firmware 2.2.1(7), not a generic guarantee for older firmware.

Programs support per-station durations, weekly/monthly/single-run/interval dates, fixed start times or repeating starts. The FAQ documents up to 40 programs, up to four arbitrary fixed starts per program, and second-resolution durations. Weather adjustment scales durations when enabled; rain/soil inputs can inhibit runs. Built-in digital soil input is a binary wet/dry inhibit, not proof of a complete per-plant analog closed-loop controller [OS-1 Built-in Sensors; OS-2 program and sensor questions].

**E-DOC [OS-1 Cycle and Soak]:** Each station may set maximum cycle and minimum soak, both 1-240 minutes. Total runtime is divided into balanced pieces: 17 minutes with maximum 5 minutes becomes four 4-minute-15-second cycles. Other stations may run during soak; actual gaps can exceed the minimum. Program and Run-Once runs use enabled cycle/soak; individually started manual runs bypass it unless the operator selects Apply Cycle and Soak. Paused time counts toward soak. Stopping cancels remaining cycles but retains the station cooldown. Edits affect new runs, not already queued runs. Remote Extension mode bypasses local cycle/soak.

**INFERENCE:** The balance/maximum/minimum model is useful for bounded plant doses, but minute-scale defaults and manual bypass are unsuitable assumptions for small-pot milliliter dosing. Use project-calibrated units and never let a manual path bypass mandatory safety/cooldown constraints.

### Arbitration and Stop Behavior

**E-DOC [OS-1 Station Cards, Footer Menu]:** Stations within sequential groups A-D run in sequence; different groups and group P can overlap. A manual request can queue or run immediately while pausing others in its group. Stop All terminates runs and clears the queue. Pause stops active outputs temporarily, resumes automatically when its timer expires, shifts queued starts, and queues programs due during the pause. Disable Operation disables automatic watering but leaves manual runs available.

Masters use OR demand across associated station windows. Bundle stations aggregate several physical outputs under one logical leader; bundle-derived members have no independent queue/log entry, and cannot be stopped individually while the leader still claims them [OS-1 Bundle Stations, Configure Master]. This is not redundant-pump arbitration.

**INFERENCE:** Keep human meanings explicit, but do not copy parallel groups, bundle attribution, or automatic pause-resume into this project's single common-meter domain. SYS-F-001 ABORT_ALL is intentionally stronger than OpenSprinkler Stop All because it latches automatic suspension. Every delivered subdose still needs project operation identity and history.

### Offline, Cloud and Time

**E-DOC [OS-2]:** Stored schedules run without Internet. Local IP access and AP mode are supported; cloud remote access, weather and one-click updates are optional Internet-dependent features. Programs/settings survive power loss. The FAQ describes a battery-backed RTC on its controller hardware. **This RTC claim does not apply to the project's Pico 2 W.**

The manual distinguishes local access from OTC remote access, and app-local display preferences from controller options. Photos/notes and site synchronization are cloud-synced features. NTP can be disabled for manual time setting; automatic timezone/DST determination via location/weather requires Internet [OS-1 Web Interface Overview, Cloud-Synced Features, Network, System Settings].

**UNKNOWN:** The retrieved evidence does not independently prove every browser asset loads from the device with an empty cache or define exact clock-quality behavior after all reset types. Local scheduling and cold-browser offline usability must be tested separately.

### Flow and Faults

**E-DOC [OS-1 Built-in Sensors]:** Flow pulses provide real-time flow, station average and program-cycle totals. Station average begins after a 90-second settling period; short runs without two post-settle pulses report zero average even though pulses still contribute to totals. One meter measures combined flow; overlapping runs cannot reliably attribute per-station rates/alerts. The implementation's documented pulse-frequency ceiling is 50 Hz. These are OpenSprinkler limitations, not calibration values to copy.

**E-DOC [OS-1 Station Cards]:** A station-name numeric suffix configures a high-flow notification assessed after the station finishes. This is evidence for an alert, **not verified immediate leak shutoff**. **E-DOC [OS-1 Advanced Settings]:** Supported current-sensing AC/DC models shut off an affected station on start overcurrent, or all active stations on mid-run system overcurrent. Programs may continue afterward; the alert remains until cleared/rebooted. Undercurrent is a notification at run end. Current sensing is hardware/model-specific.

**UNKNOWN:** The reviewed sections do not establish guaranteed off-state leak isolation, dry-run recovery, common-meter stuck-pulse diagnosis, latched hydraulic inhibit, or redundant-pump failover. No such capability is assumed absent or present.

### UI, Commissioning and Updates

**E-DOC [OS-1]:** First setup uses AP WiFi, a configuration page, then local IP/browser or mobile app. Device password is separate from router credentials. The UI exposes station cards, settings, manual duration, status priorities, diagnostics, export/import and logs. WiFi reset is separate from factory reset. These flows show that discovery, mapping and test execution are distinct tasks, not proof of hydraulic installation correctness.

**E-DOC [OS-3]:** Update documentation requests a configuration backup, warns that dotted-version upgrades erase programs/settings/logs, and documents a build-specific log migration. One-click updates require Internet and local-IP access, not OTC/AP; manual upload and AP upload are available. Images differ by hardware, and recovery is hardware-specific. The document does not establish an atomic multi-device update protocol or universal rollback.

**Applicability without hardware changes:** Adopt clear run/queue/soak displays, explicit scope of stop/disable, config export, update compatibility/migration warnings and separate optional networking. Retain the project's passwordless local UI policy rather than copying OpenSprinkler authentication; never expose it through public port forwarding.

## 2. ESPHome Sprinkler Component

### Principle, Scheduling and Cycle Splitting

**E-DOC [ESP-1]; E-CODE [ESP-2, ESP-3]:** The sprinkler component coordinates existing switch objects representing downstream valves and upstream pumps/masters. It is a local embedded runtime state machine configured through YAML/code generation, not an out-of-the-box irrigation commissioning application. Multiple instances and shared pump switches are supported.

Full-cycle, single-valve and explicit queue actions are distinct. Auto-advance runs enabled valves in order; reverse, repeat and multiplier modify iteration and duration. Repeat is additional repeats, so repeat 2 means three total cycles. `set_divider(4)` sets multiplier 0.25 and repeat 3. Documentation demonstrates moisture-threshold events queuing only dry zones, followed by a morning `start_from_queue` from Home Assistant **or the device itself** [ESP-1 queue and action sections]. Calendar occurrence generation is provided by surrounding automations, not the sprinkler schema alone.

**INFERENCE:** Divider/repeat is cycle splitting, but is not evidence of a per-zone minimum-soak guarantee. A single valve can repeat with no useful absorption gap. Use an explicit `next_eligible` cooldown independent of other zones, not merely a repeat count. Minimum runtime adjustments for coordination in `valve_run_duration_adjusted` [ESP-2] also mean splitting cannot be assumed to conserve exact requested water/time for every configuration.

### Arbitration and Hydraulic Coordination

**E-DOC [ESP-1]; E-CODE [ESP-2]:** An enabled queue takes precedence over auto-advance at valve transitions. Documentation specifies 100 queue entries; source inserts at the beginning and consumes from the back, implementing FIFO. The visible queue-full path simply does not insert; it does not provide the project's explicit acceptance/rejection contract. `start_full_cycle` disables queue use; if no valves are enabled it automatically enables all. Explicit queue/single-valve requests ignore per-valve enable switches. These enable switches select cycle participation, not a safety lockout.

Pump start/stop delays and valve overlap/open-delay options are configurable; validation rejects incompatible combinations [ESP-1, ESP-3]. Shared-pump demand prevents one controller from turning a pump off while another instance still uses it [ESP-2 `pump_in_use`, `set_pump_state`]. This is demand coordination, not mutual exclusion or primary/backup failover. Multiple instances can still run simultaneously.

**E-DOC [ESP-1 GPIO warning]:** Direct control of the underlying switch bypasses coordinated behavior and can leave a pump on with no distribution valve open. Documentation recommends hiding the raw hardware switches. **E-CODE [ESP-2]:** `setup` turns valves and pumps off; operator states sequence STARTING, ACTIVE and STOPPING. `shutdown` respects configured stop delays. `pause` records active valve/remaining time and calls `shutdown(false)`; `resume` uses that runtime state. The prose says pause immediately turns valves off, while the implementation enters the configured shutdown path. Do not interpret prose alone as a hard immediate-output deadline.

**Applicability:** Adopt hidden raw outputs, validated timing combinations, visible transition states and explicit bounded queues. Do not copy automatic re-enabling, bypass of disabled valves, parallel controllers, or queue precedence that could starve scheduled plants. Safety inhibits must govern every request mode in this project.

### Offline and Browser Dependency

**E-CODE [ESP-2]:** Local state machine timing does not require a browser transaction for every tick. **E-DOC [ESP-1]:** Local automations can initiate queued runs. However, choosing Home Assistant-based scheduling creates that external dependency.

**E-CODE [ESP-4, ESP-5]:** WiFi and native API schemas each default `reboot_timeout` to 15 minutes. This verifies a default configuration policy, not a guarantee about every runtime failure. It is a warning against assuming that locally compiled irrigation automatically remains undisturbed during networking/client loss. **E-CODE [ESP-6]:** The web-server defaults reference external `oi.esphome.io` JavaScript; local/include options also exist. Device-local HTTP and fully local browser resources are separate properties.

**INFERENCE:** Require autonomous controller scheduling, no network-loss reboot policy that disrupts irrigation, locally served assets and no dependence on a live Home Assistant instance. Verify WiFi loss and client loss independently for longer than default reconnect/reboot windows. This does not require installing ESPHome on the fixed boards.

### Flow Faults, UI and Updates

**UNKNOWN:** Reviewed sprinkler schema/actions do not establish a built-in flow-learning model, off-state leak detector, guaranteed dry-run shutdown, redundant-pump selector, RS-485 lease protocol or validated moisture-controller hysteresis. ESPHome supports composition with other components, but that possibility is not evidence that a particular installation implements these protections.

**E-DOC [ESP-1]:** Front ends expose logical zone switches and adjustable runtime/multiplier/repeat number entities; selected values can be restored after reset. The document explicitly warns that standby and zero multiplier are confusing without visible indication. YAML configuration and integration setup are the evidenced commissioning mechanism, not a verified graphical topology wizard or hydraulic self-test.

**E-DOC [ESP-7]; E-CODE [ESP-8]:** Network OTA and recovery safe mode are documented. Tagged safe-mode configuration defaults include 10 failed attempts, a one-minute boot-good interval and five-minute recovery reboot timeout. Current OTA docs distinguish encryption from password-only transport and warn about plaintext alternate upload surfaces and platform-specific bootloader/partition risks. Recovery mode is not proof of A/B rollback or safe updating of WC, PSU, PC and VC as one transaction.

**Applicability:** Expose configured/effective values, inhibit reasons and firmware identity, with controller-side validation. Keep update authorization/recovery separate from ordinary passwordless plant-control UI access. Any specific update protocol and staging sizes still require target-specific design and measurement.

## 3. SIP: Sustainable Irrigation Platform

### Principle and Scheduling

**E-DOC [SIP-1]:** SIP is a Python 3 irrigation controller primarily for Linux Raspberry Pi, with browser access from desktop/mobile, GPIO/interface options and plugins. Most required Python dependencies are supplied in its repository. Its architecture is useful for comparing local control and simulation workflows, but cannot be deployed unchanged on the project's MCU stack.

**E-CODE [SIP-2 `prog_match`, SIP-3 `timing_loop`]:** A local timing thread checks matching programs at minute changes and advances active station timing approximately once per second. Programs can select weekdays, odd/even days or interval days, and include start/stop windows, recurrence intervals, station masks and durations. Per-station timing is scaled by water-level/plugin adjustments unless opted out. The clock uses `time.time`/local calendar conversion, not the project's monotonic safety-time abstraction.

**E-CODE [SIP-2 `schedule_stations`]:** Sequential mode accumulates station start/stop times with interstation delay; concurrent mode permits overlap. Rain delay or a rain sensor inhibits stations unless their ignore mask allows them. Scheduling an already-started interval can retain only its remaining time. This demonstrates a late-start policy, but not exactly-once durable occurrence identity.

**UNKNOWN:** A recurring program interval alone does not verify bounded subdoses with a guaranteed per-zone soak minimum, soil-moisture hysteresis, daily volume reservations, or crash-safe dose continuation. No such guarantees are attributed to the core.

### Arbitration and Fault Response

**E-CODE [SIP-2]:** `run_program` can preempt existing program activity; `run_once` has explicit bump behavior that depends on sequential/concurrent mode. Special Node-RED activity receives separate treatment. `stop_stations` turns outputs off and clears schedules; `stop_onrain` stops non-ignoring stations. `restart`, `reboot` and `poweroff` request zero outputs before the software/system operation. These are software actions, not mechanical closure verification.

**E-CODE [SIP-3]:** Master timing follows station demand using configured on/off offsets. This is not evidence of redundant-pump mutual exclusion. Source establishes multiple command paths and extension hooks, not a single uniformly enforced safety arbiter covering all plugins.

**UNKNOWN:** The inspected core does not establish flow/leak shutdown, dry-run diagnosis, off-state isolation evidence or pump failover. Third-party plugins may add behavior; no uninspected plugin feature is credited to the platform. Rain shutdown is the verified sensor response here, and must not be relabeled as leak protection.

### Offline, Commissioning and UI

**E-CODE [SIP-2, SIP-3]:** Programs load from local JSON; the timing thread and local web application operate in the process without a cloud call in the reviewed scheduling path. **INFERENCE:** Ordinary core scheduling is locally executable if the Linux host and its time are usable. This is narrower than a verified unconditional offline guarantee: plugins, time synchronization, installation/update dependencies and browser assets require separate audit.

**E-DOC [SIP-1]; E-CODE [SIP-5]:** Browser configuration includes station names, enabled/display selections, master membership, rain/plugin-adjustment exceptions, inline errors and restart/reboot actions. JSON/HTTP interfaces and plugins support integrations. `check_login` permits password bypass when configured [SIP-2]; this is an access-control feature, not a proof of safe exposure to the public Internet.

**E-CODE [SIP-2 `run_schedule_logger`]:** Run logs record station, program, duration, start/date and adjustment, and use a record-count limit. These are helpful explanations of executed actions but do not prove destination volume, complete sensor histories or power-loss atomicity. The writer batches records, so an accepted log event is not necessarily already durable.

### Updates and Applicability

**E-DOC [SIP-1]; E-CODE [SIP-4]:** Command-line git pull and a System Update plugin are supported. The plugin shows running/available revision and changes, performs git pull, then redirects to restart. This is source-tree updating on Linux, not an MCU image protocol with target binding, chunk checksums, staged activation or proven rollback. The inspected update function does not itself establish exclusive hydraulic maintenance admission before pulling files.

**Applicability without hardware changes:** Adopt local preview/configuration, explanatory logs, explicit run-once preemption decisions and update change visibility. Reject reliance on wall-clock safety deadlines, ungoverned plugins/raw-output hooks, mutable live-source updates and unconstrained Linux resource assumptions. The project's host simulation can emulate these interactions, but deployment remains portable bounded C/C++ on existing boards.
