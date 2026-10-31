# S02 Capability and Pin Matrix

Exact parts (fixed by user decision): STM32G030F6 (VC), STM32G030K6 (PSU),
STM32G030K8 (PC), Raspberry Pi Pico 2 W / RP2350 (CCU). Pins below are from the
input documents; items marked **UNVERIFIED** await schematic confirmation and do
not change the fixed parts.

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
