# S02 Capability and Pin Matrix

Exact parts (fixed by user decision): STM32G030F6 (VC), STM32G030K6 (PSU),
STM32G030K8 (PC), Raspberry Pi Pico 2 W / RP2350 (CCU). Pins below are from the
input documents; items marked **UNVERIFIED** await schematic confirmation and do
not change the fixed parts.

> GP-01 baseline (2026-11-04, revision `e73a765`). Decisions D01-D15 from
> `requirements/gpt_requirements.md` are recorded as **adopted**; the commissioning register
> CP-01..CP-20 from the same document is owned below. No value marked
> UNVERIFIED/UNKNOWN may be used as a safe default.

## Capability profiles (baseline)

| Profile | Composition | Supported |
| --- | --- | --- |
| WC-controlled | 1 WC (CCU + independent PSU), 1 PC, up to 32 VCs on one RS-485 network | Baseline |
| PC-only | 1 externally powered PC, 4 Pyramid networks, no WC/VC | Baseline (standalone authority) |
| Multi-PC (>1 PC) | simulator extension only | **REJECTED by the baseline validator**; must be qualified separately, never silently expanded |

Scope identity is hierarchical: system -> PC -> line/network -> zone/device. The
PSU stays on its existing separate CCU link and is **not** counted in the 33-node
irrigation bus budget (PC + 32 VCs, excluding master/broadcast sentinels).

## Frozen decisions (D01-D15, adopted)

| Decision | Adopted policy |
| --- | --- |
| D01 authority | Persist `WC_CONTROLLED` or `STANDALONE`; uncommissioned/invalid boots unarmed; diagnostics read-only. |
| D02 self-test | Four domains: power/electronics, sensors, communications, hydraulics; minimal/medium/maximum as in `requirements/gpt_requirements.md`. |
| D03 moisture source | Only a commissioned soil-sensor binding governs moisture mode; PC air humidity is not a substitute. |
| D04 rail map | PC=PWR1, VC=PWR2 (pending wiring verification before enabling rail controls). |
| D05 pressure/pins | Verified interfaces/pins only; unresolved = measurement unavailable; dual-pressure only if both channels accessible. |
| D06 1-Wire | DS18B20 uses 1-Wire (UART technique permitted); not a normal UART sensor. |
| D07 VC diagnosis | Advertise only diagnoses supported by voltage/supply/soil evidence; ambiguous electrical faults reported as such. |
| D08 dual-pressure | Disagreement detects sensor/reference inconsistency only; not leak localisation. |
| D09 low flow | Exclude empty/blockage/air/sensor/leak/closed-path first; at most one justified reserve attempt. |
| D10 group target | Pyramid = plant count x commissioned per-plant dose; per-plant split estimated; only common-meter volume measured. |
| D11 tank ops | `tank refill/reconcile`, `line prime/load`, `line drain/blow-out` are distinct. |
| D12 retention | >=100 days at approved cadence + operation/event budget (see `resource-budgets.md`). |
| D13 battery | Report actual voltage/temperature/source + evidence-based estimates; unknown charge is acceptable. |
| D14 readiness | Irrigation readiness, communication reachability and UI connectivity are separate. |
| D15 config owner | WC owns the commissioned revision (WC-controlled); PC owns the standalone program (standalone); readback + conflict disarm. |

## Commissioning register (CP-01..CP-20)

Each item lists its owner/evidence source and the behaviour while the value is
unavailable. "Synthetic" values are test-only and must be labelled.

| ID | Required data | Owner / evidence | Unavailable behaviour |
| --- | --- | --- | --- |
| CP-01 | Part/pin/peripheral map, flash/SRAM/erase geometry | Schematic + assembly inspection | Blocks target drivers / resource claims |
| CP-02 | Tank geometry, capacity/usable reserve, LEVEL dead zone (ml/mm) | Reference fills/measurements | Blocks level-based inventory (unknown != full) |
| CP-03 | Meter ul/pulse, max frequency, debounce, air response | Meter datasheet + gravimetric/volumetric test | Blocks small-dose accuracy claims |
| CP-04 | Pump curves, PWM range, minimum drive, pressure setpoint | Pump/supply hydraulic bench | Blocks pressure control + feasibility |
| CP-05 | Valve open/close delays, feedback bands, isolation leakage | Valve tests | Blocks closure timing/diagnosis claims |
| CP-06 | Pipe hold-up, branch variability, siphon/gravity-drain | Installation survey + flow tests | Blocks per-destination attribution / unattended safety |
| CP-07 | Per-plant dose, substrate, moisture target, soak interval | Operator crop/substrate profile + calibration | No universal ml/plant default |
| CP-08 | Per-dose/campaign/rolling-24h caps, max duration, reserve | Commissioned hydraulic/plant limits | Blocks automatic arming |
| CP-09 | Soil dry/wet mapping, warm-up, range, sample/freshness | Installed sensor/soil trials | Blocks moisture control (not schedule-only zones) |
| CP-10 | PRESS full scale/accuracy, 5% threshold, reference tolerance | Sensor data + calibration | Blocks pressure cross-check |
| CP-11 | Fault detection/stop/isolation bounds + success evidence | Risk matrix + fault bench tests | Blocks unattended deployment |
| CP-12 | Rail voltage/current/inrush, CCU heartbeat/reset policy | PSU design/data + load tests | No speculative thresholds |
| CP-13 | Battery chemistry/capacity, charger control/status paths | Battery/charger spec + discharge tests | Blocks SoC/charging assertions |
| CP-14 | RS-485 loading, termination/bias, baud, poll/retry/lease budgets | Hardware verification + traffic measurement | Software address expansion != electrical capacity |
| CP-15 | Clock source/validity/holdover, fixed-offset policy | RTC + sync tests | Blocks calendar admission if unknown |
| CP-16 | Per-series sampling, retention, record/index size, media capacity | Storage budget at full inventory | Scalar one-minute slot count is insufficient |
| CP-17 | Update image sizes/staging/bootloader recovery per role | Complete linked images + loader constraints | Blocks remote activation if infeasible |
| CP-18 | Task stacks, heap/static buffers, service latency, headroom | Full firmware map + target measurements | 20% headroom is a design gate, not a fact |
| CP-19 | UI snapshot freshness/reconnect, history/export load | Measured local UI/API tests | UI latency distinct from safety deadlines |
| CP-20 | Fixture/model tolerances, sensor noise/delay, timestep convergence | Bench-calibrated models/sensitivity | Blocks claims outside validated envelope |

## Fault priority and observability (frozen)

1. **Command** (requested actuator state), **electrical evidence** (coil/voltage),
   **hydraulic response** (flow/pressure) and **mechanical observation** are four
   distinct, never-conflated levels. Missing feedback cannot be repaired by
   returning `true` from an adapter.
2. Fault priority, highest first: power/protection latch > empty supply > hard
   pressure trip > shared-manifold leak > sensor/reference disagreement >
   per-zone soil quality > advisory.
3. Shared hazard (Trunk/PC scope) inhibits every dependent zone, not just the
   originating destination.
4. Acknowledgement silences awareness only; it never clears a present condition.
   Clear requires evidence, requalification, and explicit re-arm.

## VC — STM32G030F6 (32 KiB flash / 8 KiB SRAM)

| Pin | Peripheral | Function |
| --- | --- | --- |
| PA0 | ADC | Valve voltage measurement (Umot) |
| PA1 | USART1 | RS-485 DE (ReadEnable) |
| PA2 | USART1 | RS-485 TX |
| PA3 | USART1 | RS-485 RX |
| PB3-PB6 | USART2 | 1-Wire Dallas DS18B20 temperature |
| PA11 | DO/PWM | Valve drive (12 V MOSFET) |
| PA12 | ADC | 12 V supply measurement |
| PA6 | DO/PWM | Soil moisture sensor supply |
| PA7 | ADC | Soil moisture analog input |
| PA5 | ADC | Light sensor analog input |
| PA4 | DO/PWM | Status LED drive |

## PC — STM32G030K8 (64 KiB flash / 8 KiB SRAM)

| Pin | Peripheral | Function |
| --- | --- | --- |
| PA0 | ADC1_IN0 | Pressure sensor (**UNVERIFIED**: pc.md §1 says PRESS on I2C) |
| PA1 | ADC1_IN1 | Enclosure wet sensor |
| PA2 | ADC1_IN2 | 12 V supply (100/33 k divider) |
| PA3-PA7, PB1, PB2, PB7 | ADC1_IN3..11 | M1..M6 analog test / GND / 2.48 V ref |
| PA8/PB3/PB6/PA11 | TIM1 CH1..4 | M4/M6/M1/M3 pump/valve PWM |
| PB4/PB5 | TIM3 CH1/2 | M2/M5 |
| PB0 | TIM3 CH3 | LED (labelled PA15) |
| PC6 | GPIO out | LED (labelled PB3) |
| PA15 | EXTI15 | Hall flow pulse counter (SINK) |
| PA9/PA10/PA12 | USART1 | TX / RX / DE |
| PB8/PB9 | I2C1 | SCL / SDA (FRAM, SENS, PRESS) |
| PA13/PA14 | SWD + ADC | 12 V current / 3.3 V ref |

## PSU — STM32G030K6 (32 KiB flash / 8 KiB SRAM)

| Pin | Peripheral | Function |
| --- | --- | --- |
| PC14 | DO | 3.3 V internal power enable |
| PC15 | DO | ACC12VEn1 |
| PC6 | DO | ACC12VEn2 |
| PA8 | DO | EnPWR12V (12 V internal rail) |
| PA0 | ADC1_IN0 | 2.7 V rail measure |
| PA1 | ADC1_IN1 | PWR1 current measure |
| PA6 | ADC1_IN6 | VAMsr |
| PA7 | ADC1_IN7 | 5.4 V rail measure |
| PB0 | ADC1_IN8 | 2.5 V reference self-check |
| PB1 | ADC1_IN9 | 12 V input measure |
| PB2 | ADC1_IN10 | Battery measure |
| PB7 | ADC1_IN11 | PWR2 current measure |
| PA14 | ADC1_IN18 | 12 V input current |
| PA2/PA3 | USART2 | 1-Wire tACC (2..5 DS18B20) |
| PA9/PA10 | USART1 | PSU <-> CCU UART TX/RX |
| PB4/PB5 | TIM3 CH1/2 | PWR1/PWR2 PWM enable |
| PB3 | TIM1 CH2 | LED RDY |
| PB6 | TIM16 CH1 | LED ACC |

## CCU — Pico 2 W / RP2350 (520 KiB SRAM / 4 MiB flash provisional)

| GPIO | Function |
| --- | --- |
| 0/1 | UART0 TX/RX to PSU |
| 8/9/7 | UART1 TX/RX/DE to RS-485 |
| 18/19/20 | I2C PCF8575 SDA/SCL/IRQ (buttons, buzzer, debug LED) |
| 2/3/4/6 | SPI0 SCK/MOSI/MISO, SD CS (6) |
| 5 | W25Q16 NOR CS |
| 10/11/12/13/14 | LCD SPI CLK/DIN/RESET/DC/CS |

The S39 `hal/mcu/rp2350/uart_driver_pico.c` uses UART1 GP8/GP9 with DE GP7 for
the RS-485 bus. The UART0 PSU link and the display/button/buzzer drivers remain
hardware bring-up items (no fabricated success).

## Known discrepancies (UNVERIFIED, require schematic)

1. PC pressure: pc.md §1 lists PRESS1/PRESS2 on I2C; pin table shows only PA0
   "Pressure Sensor" on ADC1_IN0. Source conflict.
2. PC LEVEL (ultrasonic tank) pins not explicitly mapped to a pin; needs
   schematic confirmation.
3. PC M1..M6 analog/power mapping (A1..A8 labels) and LED port labels
   (PA15 vs PB3) are inconsistent between tables.
4. VC alternate-pin functions and PSU timer assignments need schematic
   verification.
5. WC OLED/LCD controller/interface and orientation descriptions differ.
