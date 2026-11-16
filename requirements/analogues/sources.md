# Analogue Source Register

All entries were accessed on **2026-11-14** using online retrieval. URLs are exact retrieved source addresses. An accessible URL is not evidence for a claim unless its relevant text or symbol is identified below. Documentation is not a field test; source inspection is not execution evidence.

## Verified Sources

| ID | Exact URL | Evidence scope |
| --- | --- | --- |
| OS-1 | https://opensprinkler.github.io/OpenSprinkler-Firmware/2.2.1/221_7_manual/ | Official Firmware 2.2.1(7) manual, dated Oct 30, 2026. Sections Introduction; Installation; Web Interface Overview; Station Cards; Cycle and Soak; Footer Menu; Built-in Sensors; Advanced Settings. Retrieved text includes detailed claims used in the profiles; later output was truncated, so unseen portions are not relied upon. |
| OS-2 | https://opensprinkler.github.io/OpenSprinkler-Firmware/faq/ | Official FAQ: programs/start times, offline operation, local-first access, optional services, nonvolatile settings, RTC and timekeeping. Hardware-specific statements are not transferred to this project. |
| OS-3 | https://opensprinkler.github.io/OpenSprinkler-Firmware/firmware-update/ | Official update procedure: one-click vs manual upload, compatible images, backups, reset/log migration, recovery methods. |
| OS-4 | https://openthings.freshdesk.com/support/solutions/articles/5000716364-opensprinkler-user-manuals | Official migration notice pointing to current GitHub-hosted documentation. Not a substantive behavior source. |
| OS-5 | https://opensprinkler.github.io/OpenSprinkler-Firmware/manual/ | Official manual index identifies current 2.2.1(7) manual and links the public OpenSprinkler/OpenSprinkler-Firmware repository. |
| ESP-1 | https://raw.githubusercontent.com/esphome/esphome.io/current/src/content/docs/components/sprinkler.mdx | First-party sprinkler documentation source: actions, queue, multiplier/divider, pump coordination, direct GPIO warning, moisture-trigger example. Moving `current`; substantial retrieved text is visible, but final tail was truncated and is not relied upon. Rendered page also fetched at https://esphome.io/components/sprinkler/ but navigation dominated its truncated response. |
| ESP-2 | https://raw.githubusercontent.com/esphome/esphome/2026.10.2/esphome/components/sprinkler/sprinkler.cpp | Tagged implementation: `setup`, `set_divider`, `queue_valve`, `load_next_valve_run_request_`, `start_full_cycle`, `prep_full_cycle_`, `shutdown`, `pause`, `resume`, `pump_in_use`, `set_pump_state`, `SprinklerValveOperator::start/stop`. Final tail truncated; only visible symbols support claims. |
| ESP-3 | https://raw.githubusercontent.com/esphome/esphome/2026.10.2/esphome/components/sprinkler/__init__.py | Tagged configuration validation and generated action registrations; mutually exclusive delays/overlap; per-valve runtime requirements and restore defaults. |
| ESP-4 | https://raw.githubusercontent.com/esphome/esphome/2026.10.2/esphome/components/wifi/__init__.py | `DEFAULT_REBOOT_TIMEOUT = "15min"`, configurable `reboot_timeout`, AP validation/configuration. Establishes configuration defaults, not every runtime network failure path. |
| ESP-5 | https://raw.githubusercontent.com/esphome/esphome/2026.10.2/esphome/components/api/__init__.py | Native API schema has `DEFAULT_REBOOT_TIMEOUT = "15min"`; independent of WiFi timeout. |
| ESP-6 | https://raw.githubusercontent.com/esphome/esphome/2026.10.2/esphome/components/web_server/__init__.py | `default_url`, `build_index_html`, `local`, `js_include`, `css_include`, optional auth, separate OTA platform. Default browser JS URLs use `oi.esphome.io`. |
| ESP-7 | https://raw.githubusercontent.com/esphome/esphome.io/current/src/content/docs/components/ota/esphome.mdx | First-party current OTA docs: network updates, automatic safe-mode inclusion, encryption/password distinctions, migration, compression/staging and hardware-specific recovery cautions. Not assumed identical across all historical releases. |
| ESP-8 | https://raw.githubusercontent.com/esphome/esphome/2026.10.2/esphome/components/safe_mode/__init__.py | Tagged safe-mode schema: default 10 attempts, 1-minute boot-good interval, 5-minute recovery reboot timeout; early-return generation for safe-mode entry. |
| SIP-1 | https://raw.githubusercontent.com/Dan-in-CA/SIP/master/README.md | Primary maintainer repository: Python 3 Raspberry Pi controller, browser UI, supplied dependencies, HTTP interface, optional plugins, git/plugin updates. Moving `master`. |
| SIP-2 | https://raw.githubusercontent.com/Dan-in-CA/SIP/master/helpers.py | `prog_match`, `schedule_stations`, `run_program`, `run_once`, `stop_stations`, `stop_onrain`, `reboot`, `poweroff`, `restart`, `load_programs`, `check_login`, `run_schedule_logger`. Moving `master`. |
| SIP-3 | https://raw.githubusercontent.com/Dan-in-CA/SIP/master/sip.py | `timing_loop`: local thread, minute program selection, per-second timing, sequential/concurrent modes, master timing, rain handling and web application startup. Moving `master`. |
| SIP-4 | https://raw.githubusercontent.com/Dan-in-CA/SIP/master/plugins/system_update.py | `StatusChecker.update_rev_data`, `perform_update`, protected update/status pages: fetch revision/changelog, git pull, then redirect to restart. Moving `master`. |
| SIP-5 | https://raw.githubusercontent.com/Dan-in-CA/SIP/master/templates/options.html | Browser station table: names, enable/show, master selection, rain/plugin-adjustment ignores, field errors, restart/reboot actions. Moving `master`. |

## Inaccessible Candidate Evidence

| Exact URL | Result on 2026-11-14 | Research treatment |
| --- | --- | --- |
| https://www.hydrawise.com/content/predictive-watering | HTTP 404 | Legacy candidate address unavailable; no behavior inferred. |
| https://www.hunterindustries.com/support/hydrawise-operating-controller-offline | HTTP 403 | Official content inaccessible; no offline policy verified. |
| https://support.hydrawise.com/hc/en-us/articles/360008293054-Offline-Adjustments | HTTP 403 | Official content inaccessible; no offline adjustment or fault policy verified. |

Some guessed historical ESPHome and SIP documentation paths also returned 404 before accessible primary sources were located. They are not cited as evidence. A fetch failure is an observation about access in this environment, not about product support, availability or capabilities.
