# Irrigation System Simulation (WC / PC / VC)

Host (PC) simulation of the automatic irrigation system, plus a portable firmware
core that compiles unchanged for the target microcontrollers. See `plan.md` for
the full system design.

## What is here

- `shared/os/` — OS abstraction (pthread on host, maps to FreeRTOS on target).
- `shared/comm/` — unified RS-485/UART protocol library (`comm_lib`) + port adapter.
- `shared/proto/` — application message types and payload structures.
- `shared/storage/` — portable event-log and time-series data-registration libraries.
- `hal/` — Hardware Abstraction Layer contract + host backend (+ target template).
- `controllers/` — `WC`, `PC`, `VC` firmware (FreeRTOS tasks, portable).
- `sim/` — RS-485 bus model, world/plant/hydraulic model, fault injection, entry point.
- `webui/` — WC embedded HTTP server + JSON API + dashboard page (host only).
- `tests/` — unit tests for comm, storage, bus.

## Build

Requires `gcc` and `make` (pthread + libm).

```sh
make          # build the simulation -> build/irrigation-sim
make test     # build + run unit tests
make clean
```

## Run

```sh
./build/irrigation-sim --vc 4 --scale 2000 --dur 15
```

Options:

| Flag | Meaning |
| --- | --- |
| `--vc N` | number of VC controllers (default 4, max 32) |
| `--scale P` | simulation time scale in % (default 100; 2000 = 20x) |
| `--dur S` | run for S seconds, print summary, exit (default: run forever) |

The WC serves the Web UI at `http://127.0.0.1:8080` (override with `SIM_HTTP_PORT`).
Endpoints: `/` (dashboard), `/api/status`, `/api/logs`, `POST /api/water/<vc>`.

## Simulation model

Each controller runs as an OS task over the shared RS-485 bus model. The WC is the
bus master: it discovers `PC`/`VC` by broadcast, polls telemetry, and waters any VC
whose soil moisture falls below 40% until it reaches 60%. The world model computes
tank level, pump flow/pressure, soil moisture, light and temperature. Fault injection
is available through `sim/fault.h` (e.g. `fault_set(FAULT_BUS_DROP)`).

## Porting to target MCU

The portable core (`shared/`, `controllers/`) only uses the HAL and OS interfaces:

1. **OS** — compile `shared/os/os_freertos.c` instead of `os_host.c`; it maps the
   `os_*` API onto FreeRTOS (`task.h`, `queue.h`, `semphr.h`).
2. **HAL** — compile `hal/hal_target.c` instead of `hal/hal_host.c` and implement it
   against STM32 LL / Pico SDK. The pin mapping for `WC`/`PC`/`VC` is documented in
   `hal/hal_target.c`.
3. **WebUI** — excluded on target (`HAL_HOST` guard); serve the same API via LwIP.
4. **comm_lib / storage** — used as-is (pure C, no OS or hardware dependencies).

---

# System Description

## 1. Purpose

The project is a **host (PC) simulation** of the automatic irrigation system plus a
**portable firmware core** that compiles unchanged for the target microcontrollers
(`WC` = watering/irrigation controller, `PC` = pump controller, `VC` = valve/flower
controller). The simulation runs the *same* protocol, algorithm, and state-machine
code that will later run on the MCUs, with only the hardware layer replaced by
simplified models. This satisfies the requirement that testing/debugging on the model
is itself a first-class functional requirement.

## 2. Architectural layers

```mermaid
flowchart TB
  subgraph PORTABLE["Portable core (shared/, controllers/)"]
    APP["WC / PC / VC firmware tasks"]
    COMM["comm_lib (RS-485 protocol)"]
    STOR["log + data-registration libs"]
    PROTO["proto (message types)"]
  end
  OS["OS abstraction<br/>os_* API"]
  HAL["HAL contract<br/>hal_* API"]
  subgraph HOST["Host backend"]
    OSH["os_host.c (pthread)"]
    HALH["hal_host.c (files / virt I/O)"]
  end
  subgraph TARGET["Target backend (future)"]
    OST["os_freertos.h (FreeRTOS)"]
    HALT["hal_target.c (STM32 LL / Pico SDK)"]
  end
  subgraph SIM["Simulation environment (host only)"]
    BUS["RS-485 bus model"]
    WORLD["world: tank/pump/soil/light/temp"]
    FAULT["fault injection"]
  end
  APP --> COMM --> PROTO
  APP --> STOR
  APP --> OS
  COMM --> OS
  STOR --> OS
  COMM --> HAL
  OS --> OSH
  OS --> OST
  HAL --> HALH
  HAL --> HALT
  HALH <--> BUS
  HALH <--> WORLD
  BUS <-.-> FAULT
  WORLD <-.-> FAULT
```

The portable core calls **only** the `os_*` and `hal_*` interfaces. Concurrency and
timing go through the OS layer; all I/O goes through the HAL layer. This is what makes
the firmware compilable for both host and target.

## 3. Directory layout

```
.
├── Makefile                     # build (all / test / clean / run)
├── plan.md                      # system design plan
├── input_documents/             # source requirements (read-only reference)
├── shared/
│   ├── os/                      # OS abstraction (os.h, os_host.c, os_freertos.h)
│   ├── comm/                    # comm_lib + port (comm.c, comm_port.c)
│   ├── proto/                   # message types (proto.h)
│   └── storage/                 # log.c, data.c (ring buffers)
├── hal/                         # hal.h, hal_host.c, hal_target.c (template)
├── controllers/                 # wc.c, pc.c, vc.c (portable firmware)
├── sim/                         # bus.c, world.c, fault.c, main.c (host only)
├── webui/                       # webui.c (HTTP server + JSON API + page)
└── tests/                       # test_comm.c, test_storage.c, test_bus.c
```

## 4. Build system

A single `Makefile` builds:

| Target | Product |
| --- | --- |
| `all` | `build/irrigation-sim` (the simulation executable) |
| `test` | `build/test_comm`, `build/test_storage`, `build/test_bus`, then runs them |
| `run` | build + launch the simulation |
| `clean` | remove `build/` |

Compile flags: `-std=c11 -Wall -Wextra -Wshadow -DHAL_HOST`, linked with `-pthread -lm`.
`HAL_HOST` selects the simulated HAL backend and enables the Web UI inside the WC.

## 5. Concurrency model

- Every controller and the world model run as **OS tasks** (pthreads on the host).
- On the host the OS layer provides: tasks (detached pthreads), binary semaphores,
  counting queues, mutexes, and a monotonic tick clock — all FreeRTOS-shaped.
- The **world ticker** runs `world_step()` every 100 ms of real time, advancing the
  simulation clock by `100 ms × scale/100`, so the physical model can run faster than
  real time (e.g. `--scale 2000` → 20×).
- Controllers use real-time `os_tick_ms()` for their own polling cadence (telemetry,
  presence, watering state machine); the physical model time is the accelerated
  `hal_sim_time_ms()`.

### OS abstraction API (`shared/os/os.h`)

| Category | Functions |
| --- | --- |
| Scheduler | `os_init`, `os_start_scheduler`, `os_task_create`, `os_task_delay`, `os_task_delay_until`, `os_tick_ms` |
| Queue | `os_queue_create`, `os_queue_send`, `os_queue_recv`, `os_queue_count` |
| Semaphore | `os_sem_create`, `os_sem_give`, `os_sem_take` |
| Mutex | `os_mutex_create`, `os_mutex_lock`, `os_mutex_unlock` |

Return codes: `OS_OK = 0`, `OS_TIMEOUT = 1`, `OS_ERR = 2`; `OS_WAIT_FOREVER = 0xFFFFFFFF`.
Host queues/semaphores use `pthread_cond_t` with `CLOCK_MONOTONIC` for correct
timed waits.

## 6. Communication protocol (`comm_lib`)

### 6.1 Frame format

```
SOF | DST | SRC | TYPE | LEN | SEQ_LO | SEQ_HI | FLAGS | PAYLOAD[0..LEN-3] | CRC_LO | CRC_HI | EOF
```

- `SOF = EOF = 0x7E`, `ESC = 0x7D`, escape XOR = `0x20` (HDLC-style byte stuffing).
- `LEN` = 3 (transport header: SEQ + FLAGS) + application payload length.
- CRC-16/CCITT-FALSE (poly `0x1021`, init `0xFFFF`) over `DST..PAYLOAD`.

### 6.2 Addresses

| Constant | Value | Meaning |
| --- | --- | --- |
| `COMM_ADDR_BROADCAST` | `0xFF` | broadcast |
| `COMM_ADDR_WC` | `0x01` | irrigation controller (bus master) |
| `COMM_ADDR_PC` | `0x02` | pump controller |
| `COMM_VC_ADDR_BASE` | `0x10` | first VC; VC `i` = `0x10 + i` (max 32) |

### 6.3 Transport flags

| Flag | Value | Meaning |
| --- | --- | --- |
| `COMM_FLAG_REQ` | `0x01` | request |
| `COMM_FLAG_RSP` | `0x02` | response |
| `COMM_FLAG_ACK` | `0x04` | positive acknowledgement |
| `COMM_FLAG_NAK` | `0x08` | negative acknowledgement / error |

### 6.4 API

- `comm_encode(pkt, out, cap)` — encode a `comm_packet_t` into a stuffed frame.
- `comm_decode(frame, len, out)` — decode a complete frame.
- `comm_crc16(data, len)` — integrity check.
- `comm_parser_init/feed` — incremental byte-stream parser (for UART reception),
  resynchronizes on `SOF`, unstuffs, checks CRC, and returns the decoded packet.

### 6.5 Port adapter (`comm_port.c`)

Each controller creates one `comm_port_t` bound to its RS-485 address. The port:

1. Feeds received UART bytes into the parser.
2. **Filters frames by destination address** (only `self` or broadcast are enqueued).
3. Queues decoded packets (thread-safe, capacity 32).
4. `comm_port_poll(wait_ms)` blocks for a matching packet and dispatches it to the
   controller's handler; returns `1` (dispatched), `0` (timeout), `-1` (error).
5. `comm_port_send(dst, type, flags, seq, payload, len)` encodes and transmits.

## 7. Application protocol (`proto.h`)

Message types (request/response pairs):

| Type | Value | Direction | Payload |
| --- | --- | --- | --- |
| `REQ/RSP_HELLO` | `0x01/0x02` | WC→all / device→WC | `proto_hello_t` (version, kind, serial, capabilities) |
| `REQ/RSP_TELEMETRY` | `0x03/0x04` | WC→device / device→WC | `proto_telemetry_t` |
| `REQ/RSP_VALVE` | `0x05/0x06` | WC→PC/VC | `proto_valve_t` (index, state) |
| `REQ/RSP_PUMP` | `0x07/0x08` | WC→PC | `proto_pump_t` (pump, state) |
| `REQ/RSP_MODE` | `0x09/0x0A` | WC→PC | `proto_mode_t` (TEST/AUTO/SLAVE) |
| `REQ/RSP_SELFTEST` | `0x0B/0x0C` | WC→device | `proto_selftest_t` |
| `REQ/RSP_CONFIG_GET` | `0x0D/0x0E` | WC→device | — |
| `REQ/RSP_CONFIG_SET` | `0x0F/0x10` | WC→device | — |
| `EVT_ALARM` | `0x11` | device→WC | `proto_alarm_t` (code, severity, value) |
| `REQ/RSP_LOG_GET` | `0x12/0x13` | WC→device | — |
| `REQ/RSP_POWER` | `0x14/0x15` | WC→PSU | — |
| `REQ/RSP_WATERING` | `0x16/0x17` | WC→PC | `proto_watering_t` |

Device kinds: `WC = 1`, `PC = 2`, `VC = 3`. PC modes: `TEST = 0`, `AUTO = 1`,
`SLAVE = 2`. Error codes: `NONE/UNKNOWN/BUSY/RANGE`.

## 8. Hardware Abstraction Layer (`hal/hal.h`)

The HAL contract groups hardware by function, not by pin, so firmware is board-agnostic.

### 8.1 Non-volatile storage

`HAL_FLASH_NOR` (W25Q16), `HAL_FLASH_SD`, `HAL_FLASH_FRAM` (1 Mbit) are opened with
`hal_flash_open(kind, name, size)` and accessed via `hal_flash_read/write/erase/close`.
On the host each is a **file** under `sim_data/` (`<name>_<kind>.bin`), so log/config
read/write is exercised exactly as it will be on target.

### 8.2 RS-485 / UART

`hal_uart_open(addr)` attaches a node to the shared bus; `hal_uart_set_rx_cb` registers
a receive callback; `hal_uart_write` transmits to the bus.

### 8.3 Analog inputs (sensor channels)

| Channel | Meaning |
| --- | --- |
| `HAL_ADC_PC_PRESSURE1/2` | main pressure sensors (kPa) |
| `HAL_ADC_PC_FLOW_RATE` | flow (ml/min) |
| `HAL_ADC_PC_TANK_LEVEL` | tank level (%) |
| `HAL_ADC_PC_WET` | leak sensor |
| `HAL_ADC_PC_UMOT` | 12 V supply (mV) |
| `HAL_ADC_VC_SOIL_MOIST` | soil moisture (‰, indexed by VC) |
| `HAL_ADC_VC_LIGHT` | illuminance (lux) |
| `HAL_ADC_VC_VALVE_V` | valve coil voltage (mV) |
| `HAL_ADC_VC_TEMP` | ambient temperature (0.1 °C) |
| `HAL_ADC_WC_BATT_V` | battery voltage (mV) |
| `HAL_ADC_WC_TEMP` / `HAL_ADC_WC_HUMID` | CCU environment |

`hal_adc_read(ch)` and `hal_adc_read_indexed(ch, vc_index)` read a channel.

### 8.4 Digital / PWM outputs (actuators)

| Output | Meaning |
| --- | --- |
| `HAL_OUT_PC_PUMP1/2` | main / reserve pump |
| `HAL_OUT_PC_VALVE1..4` | output line valves (normally closed) |
| `HAL_OUT_VC_VALVE` | per-VC valve (indexed 0..31) |
| `HAL_OUT_PC_LED_RED/GREEN`, `HAL_OUT_VC_LED`, `HAL_OUT_WC_LED_RDY/ACC` | indicators |
| `HAL_OUT_WC_PWR1/2` | power lines to PC / VC |

`hal_output_set/get` and `hal_output_set_indexed/get_indexed` drive them (value
`0..1000` = 0–100 %; used as on/off for relays and duty for PWM). The world model reads
these outputs back to compute its physical state.

### 8.5 Clock

`hal_sim_time_ms()` returns the accelerated simulation time; `hal_sim_scale_set/get`
control the time scale (100 = real time).

## 9. Storage libraries (`shared/storage/`)

### 9.1 Event log (`log.c`)

Thread-safe ring buffer of formatted records (`tick`, `level`, `tag[16]`, `msg[96]`).
Levels: `DEBUG/INFO/WARN/ERROR`. API: `log_create/write/read/count/clear/destroy`.
The WC keeps a 1024-record log; `PC`/`VC` keep their own. On target the same records are
flushed to NOR/SD/FRAM through the HAL flash interface.

### 9.2 Data registration (`data.c`)

Thread-safe time-series ring buffer (`tick`, `value`) with a label. Used for sensor
history (e.g. one series per VC for soil moisture). API: `data_create/append/read/latest/
count/label/clear/destroy`. Retention is fixed capacity; oldest samples are overwritten
first (matching the required ring storage).

## 10. Controllers (portable firmware)

### 10.1 `WC` — irrigation controller (`controllers/wc.c`)

The RS-485 **bus master**. Responsibilities:

- Boots, logs "booted", starts the Web UI (host only).
- Puts `PC` into `SLAVE` mode (retries until confirmed).
- Discovers devices with a **broadcast** `REQ_HELLO`; marks devices present on
  `RSP_HELLO`/`RSP_TELEMETRY`; declares them absent after 10 s without traffic.
- Polls telemetry every 500 ms **only from known devices**.
- **Watering state machine**: if a present VC's soil moisture < 40 % (`400`), it opens
  the corresponding PC line valve + main pump and opens the VC valve; it stops when the
  soil reaches 60 % (`600`) or after a 15 s cap, then closes everything. Volume is
  estimated from PC flow. `total_watered_ml` accumulates.
- Registers per-VC soil history, logs watering events, aggregates a thread-safe status
  snapshot (`wc_status_snapshot`) for the Web UI.
- Exposes `wc_manual_water(vc)` for the Web UI control endpoint.

### 10.2 `PC` — pump controller (`controllers/pc.c`)

- Mode `TEST`/`AUTO`/`SLAVE` (power-on default `AUTO`), switchable over RS-485.
- Responds to `HELLO`, `TELEMETRY`, `PUMP`, `VALVE`, `MODE`, `SELFTEST`.
- **Pump redundancy**: if the active pump is on but produces no flow/pressure
  (`flow < 50 ml/min`, `pressure < 20 kPa`, tank not empty), it switches to the reserve
  pump and logs the failure.
- **AUTO schedule** (Minimalist configuration): every 5 s cycles lines 1→4 (pump on,
  line valve open, 2 s, close) for autonomous operation.
- Keeps an event log.

### 10.3 `VC` — valve/flower controller (`controllers/vc.c`)

- One task per instance (`--vc N`), address `0x10 + index`, serial `0x0000C000 | index`.
- Responds to `HELLO`, `TELEMETRY` (soil/light/temp/voltage), `VALVE` (open/close its
  valve via the indexed HAL output), `SELFTEST`.

## 11. Simulation environment (`sim/`)

### 11.1 RS-485 bus model (`bus.c`)

- Shared medium: `bus_send(src, data, len)` delivers the bytes to **every** node except
  the sender (all nodes see all traffic, as on a real RS-485 line).
- Up to 40 nodes; address filtering happens in `comm_port`.
- Deterministic fault injection via a seeded xorshift64* PRNG: per-mille `drop_permille`
  and `corrupt_permille` (corruption flips one bit in a copy of the frame).
- Statistics: `tx_count`, `delivered_count`, `drop_count`, `corrupt_count`.

### 11.2 World / physical model (`world.c`)

A simplified model advanced by `world_step(dt_ms)`:

- **Hydraulics**: 50 L tank, 0.75 L/min nominal pump, 300 kPa head. When the pump runs
  and any valve is open, flow and pressure are produced; otherwise pressure decays.
  Tank drains by `flow × dt`, and empties at 0 L.
- **Soil**: 32 VC pots, initial 30 % moisture, field capacity 60 %. Open VC valves add
  water (equal split); evapotranspiration dries soil faster when warm/bright.
- **Environment**: daylight/temperature follow a 24 h cycle (day starts at 08:00).
- **Battery**: slow self-discharge, voltage proportional to state of charge.
- `world_adc_read`/`world_vc_soil_read` publish sensor values to the HAL.

### 11.3 Fault injection (`fault.c`)

`fault_set(id)` / `fault_clear(id)` toggle injected failures:

| Fault | Effect |
| --- | --- |
| `FAULT_ADC_REF_DRIFT` | ADC bias applied to all readings |
| `FAULT_SENSOR_OPEN` | sensors read full-scale |
| `FAULT_SENSOR_SHORT` | sensors read zero |
| `FAULT_PUMP1_FAIL` / `FAULT_PUMP2_FAIL` | pump builds no pressure |
| `FAULT_VALVE_STUCK_CLOSED/OPEN` | valve does not change state |
| `FAULT_TANK_EMPTY` | tank forced empty |
| `FAULT_LEAK` / `FAULT_CLOG` | reduced flow / raised pressure |
| `FAULT_BUS_DROP` / `FAULT_BUS_CORRUPT` | RS-485 frames dropped / corrupted |

`fault_attach_bus()` lets bus-level faults drive the bus model directly.

### 11.4 Entry point (`main.c`)

Parses `--vc`, `--scale`, `--dur`; initializes the bus, world, and HAL; starts the world
ticker and the `PC` + N `VC` + `WC` tasks (slaves before master so initial discovery
works); then runs. With `--dur` it prints a summary and exits; otherwise it blocks.

## 12. Web UI (`webui/`)

Host-only stand-in for the WC's embedded web server (LwIP on target):

- `GET /` — single-page dashboard (auto-refresh, status dots, per-VC cards with a
  "water" button, log table).
- `GET /api/status` — JSON system snapshot (uptime, PC mode, PC telemetry, all 32 VC
  entries).
- `GET /api/logs` — JSON of the last 200 WC log records.
- `POST /api/water/<vc>` — triggers manual watering of a VC.

Port `8080` (override `SIM_HTTP_PORT`); CORS enabled.

## 13. Runtime data flow

```mermaid
sequenceDiagram
    participant WC
    participant PC
    participant VC
    participant WORLD as World model
    WC->>PC: REQ_MODE(SLAVE)
    WC->>PC: REQ_HELLO (broadcast)
    WC->>VC: REQ_HELLO (broadcast)
    PC-->>WC: RSP_HELLO
    VC-->>WC: RSP_HELLO
    loop every 500 ms
        WC->>PC: REQ_TELEMETRY
        WC->>VC: REQ_TELEMETRY
        PC-->>WC: RSP_TELEMETRY (pressure/flow/level)
        VC-->>WC: RSP_TELEMETRY (soil/light/temp)
    end
    Note over WC: soil < 40% ?
    WC->>PC: REQ_VALVE(line, open) + REQ_PUMP(main, on)
    WC->>VC: REQ_VALVE(open)
    PC->>WORLD: pump/valve state via HAL outputs
    VC->>WORLD: valve state via HAL output
    WORLD-->>PC: pressure/flow via HAL ADC
    WORLD-->>VC: soil moisture via HAL ADC
    VC-->>WC: RSP_TELEMETRY (soil rising)
    Note over WC: soil >= 60% ?
    WC->>PC: REQ_VALVE(close) + REQ_PUMP(off)
    WC->>VC: REQ_VALVE(close)
```

The closed loop is: firmware sets HAL outputs → world model updates its physical state →
firmware reads HAL ADC values → firmware reacts over the bus. This is the same loop the
target firmware will execute with real peripherals.

## 14. Tests (`tests/`)

- `test_comm.c` — CRC known-vector, encode/decode round-trip, byte-stuffing of
  `SOF`/`EOF`/`ESC`, byte-stream parser assembly + resync, corrupted-frame rejection.
- `test_storage.c` — log wrap/eviction/clear, data-series wrap/latest/clear.
- `test_bus.c` — delivery to all nodes except source, deterministic drop, fault-driven
  drop/corrupt.

Run with `make test`; all binaries exit non-zero on any failure.

## 15. Key constants

| Constant | Value | Where |
| --- | --- | --- |
| Soil start threshold / stop target | 40 % / 60 % | `wc.c` |
| Watering safety cap | 15 s | `wc.c` |
| Telemetry / hello / presence period | 500 ms / 5 s / 10 s | `wc.c` |
| Pump nominal flow / head | 0.75 L/min / 300 kPa | `world.c` |
| Tank capacity | 50 L | `world.c` |
| Soil initial / field capacity | 30 % / 60 % | `world.c` |
| World tick / default scale | 100 ms / 100 % | `world.c`, `main.c` |
| RS-485 max nodes / VC count | 40 / 32 | `bus.h`, `world.h` |
| Frame / payload limits | 320 / 128 bytes | `comm.h` |
