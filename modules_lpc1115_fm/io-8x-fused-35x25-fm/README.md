# IO-8x fused 35x25 FM

Selfbus IO module with 8 fused inputs/outputs, 35 x 25 mm, flush mounting (FM).

## Board versions

| Version | Location | MCU | CAD | Status |
| ------- | -------- | --- | --- | ------ |
| Original | this folder (`IOmodule-8x_fused_35x25_fm.sch` / `.brd`) | LPC1115 | Eagle | original Selfbus design |
| v1.9 | [`io-8x-fused-35x25-fm_v1.9-Obsolete/`](io-8x-fused-35x25-fm_v1.9-Obsolete/) | RP2354A | KiCad 10 | **obsolete**, do not build (input protection not effective enough) |
| v2.0 | [`io-8x-fused-35x25-fm_v2.0/`](io-8x-fused-35x25-fm_v2.0/) | RP2354A | KiCad 10 | in progress |

## Firmware

| Folder | Purpose | Boards |
| ------ | ------- | ------ |
| [`firmware/io8_testsoftware/`](firmware/io8_testsoftware/) | hardware test software (interactive terminal) | v1.9, v2.0 (RP2354 only) |

The test firmware does not support the LPC1115-based original board.

## Other files

- `Header Mapping.odg` / `.pdf` – pin header mapping
- `bom/ibom.html` – interactive BOM of the original board
