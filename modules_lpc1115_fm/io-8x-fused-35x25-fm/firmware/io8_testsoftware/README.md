# IO-8x fused 35x25 FM – Hardware Test Software

Test firmware for the Selfbus IO module **IO-8x fused 35x25 FM** (RP2354A).
It provides an interactive terminal (English) on the serial pins of the
debug connector **JP7**.

## Supported hardware

| Board version | Folder | MCU | Supported |
| ------------- | ------ | --- | --------- |
| Original (Eagle) | `../../` (`*.sch` / `*.brd`) | LPC1115 | **no** |
| v1.9 (obsolete) | [`io-8x-fused-35x25-fm_v1.9-Obsolete`](../../io-8x-fused-35x25-fm_v1.9-Obsolete/) | RP2354A, stepping A2 | yes |
| v2.0 | [`io-8x-fused-35x25-fm_v2.0`](../../io-8x-fused-35x25-fm_v2.0/) | RP2354A, stepping A3/A4 | yes |

The firmware is built with the Pico SDK for the RP2350 and cannot run on the
LPC1115-based original board.

v1.9 and v2.0 share the same MCU pin mapping but have different input
circuits. The firmware picks the board version at runtime from the RP2350
chip stepping (`board_is_v1()` in `src/board.h`): stepping A2 is treated as
v1.9, everything newer as v2.0. **Limitation:** this only holds as long as
v1.9 boards are assembled with A2 chips. A v1.9 board with a newer RP2354
would be detected as v2.0.

## Terminal connection (JP7 "SWD/ISP", 2x5)

| JP7 pin | Signal  | MCU    | connect to USB-UART |
| ------- | ------- | ------ | ------------------- |
| 5       | ISP_TXD | GPIO16 | RXD                 |
| 3       | ISP_RXD | GPIO17 | TXD                 |
| 9       | GND     | –      | GND                 |
| 1       | +3V3    | –      | (supply, optional)  |

Settings: **115200 baud, 8N1, no flow control**, 3.3 V levels.
Example: `picocom -b 115200 /dev/ttyUSB0` (exit `Ctrl-A Ctrl-X`).

After reset the Prog LED blinks 3x and a version banner is printed.

## Menu

| Key       | Test                                                                                                                                                                                          |
| --------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| 1         | IO input – live view of IN1..IN8 (X3), change log, ADC for IN1..IN3                                                                                                                           |
| 2         | IO output – drive IN1..IN8 (toggle 1..8, all on/off, running light, blink)                                                                                                                    |
| 3         | I2C – SDA/SCL idle check, bus recovery, scan 0x08..0x77 (I2C1), sensor identification: SHT4x (0x44–0x46, serial + T/RH), SGP4x (0x59, serial + self test), BME68x/BME280 (0x76/0x77, chip ID) |
| 4         | FRAM – FM24CL64B @ 0x50: size check, quick/full test (content preserved), hex dump                                                                                                            |
| 5         | UART – debug UART1 on JP6: loopback 9600..921600 baud, test string, bridge mode (exit: ESC 3x or Ctrl-X)                                                                                      |
| 6         | KNX – JP3: BUS_V (ADC), EIB_IN monitor (edges, pulse width, bursts), transmit test                                                                                                            |
| 7         | Prog – button (JP8) toggles Prog LED                                                                                                                                                          |
| 8         | SHT4x – T/RH live view with min/max, heater test (200 mW / 1 s), soft reset                                                                                                                   |
| 9         | SGP4x – serial, self test, raw VOC signal (SGP41: VOC + NOx), humidity compensation from SHT4x                                                                                                |
| 0         | BME68x – forced mode temperature, pressure, humidity, gas resistance (BME680/BME688)                                                                                                          |
| a         | Automatic self test (no interaction)                                                                                                                                                          |
| i         | System info (version, chip rev, unique ID, clock, temperature, pin map)                                                                                                                       |
| t         | On-chip temperature, ADC reference (measured 3V3) and offset calibration (RAM only)                                                                                                           |
| h / m / r | Help / menu / reboot                                                                                                                                                                          |

Inside a test: `q` or `ESC` returns to the main menu. CR/LF sent by the terminal are ignored in menus.

## Pin map (from KiCad netlist)

| GPIO                          | Signal                              | Connector     |
| ----------------------------- | ----------------------------------- | ------------- |
| 2                             | PROG (LED + button, active low)     | JP8           |
| 4 / 5                         | DBG_TXD / DBG_RXD (UART1)           | JP6.1 / JP6.2 |
| 16 / 17                       | ISP_TXD / ISP_RXD (UART0, terminal) | JP7.5 / JP7.3 |
| 18 / 19                       | SDA / SCL (I2C1)                    | JP1, JP5, U1  |
| 23                            | ISP_EN                              | JP7.7         |
| 24                            | EIB_OUT                             | JP3.1         |
| 29                            | BUS_V (ADC3)                        | JP3.2         |
| 25                            | EIB_IN                              | JP3.3         |
| 27, 28, 26, 22, 21, 6, 20, 11 | IO1..IO8 → IN1..IN8                 | X3.3..X3.10   |

## Build

Requires the Pico SDK 2.2.0 toolchain (as installed by the Raspberry Pi Pico
VS Code extension in `~/.pico-sdk`). The project can be opened directly in
VS Code, or built on the command line:

```bash
export PICO_SDK_PATH=~/.pico-sdk/sdk/2.2.0
export PATH=~/.pico-sdk/toolchain/14_2_Rel1/bin:~/.pico-sdk/ninja/v1.12.1:$PATH
cmake -S . -B build -G Ninja
cmake --build build
```

Output: `build/io8_testsoftware.uf2 / .elf / .bin`. The custom board
definition is in `boards/selfbus_io8_rp2354.h` (2 MB flash, UART0 on
GPIO16/17). The version is set in `CMakeLists.txt` (`project(... VERSION ...)`).

## Flashing

USB is not connected on this board, so flash via SWD (JP7: pin 2 SWDIO,
pin 4 SWCLK, pin 9 GND, pin 10 RESET), e.g. with a Raspberry Pi Debug Probe:

```bash
~/.pico-sdk/openocd/0.12.0+dev/openocd -s ~/.pico-sdk/openocd/0.12.0+dev/scripts \
  -f interface/cmsis-dap.cfg -f target/rp2350.cfg -c "adapter speed 5000" \
  -c "program build/io8_testsoftware.elf verify reset exit"
```
