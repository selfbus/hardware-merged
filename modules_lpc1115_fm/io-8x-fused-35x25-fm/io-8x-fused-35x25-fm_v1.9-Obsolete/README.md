# IO-8x fused 35x25 FM – v1.9 (obsolete)

> **Do not use for new builds.** This version is superseded by
> [`io-8x-fused-35x25-fm_v2.0`](../io-8x-fused-35x25-fm_v2.0/).
> It is kept for reference only.

## Why obsolete

The input protection circuit of v1.9 is not effective enough.

| Version | Input circuit (per channel) |
|---------|-----------------------------|
| v1.9    | INx → ferrite → PTC → 1k → node (3V3 zener DDZ9684 to GND) → 100R → GPIO, 8k2 pull-down |
| v2.0    | INx → PTC → 10k + TVS to GND → BAT46W (cathode to INx) → 150R → GPIO, 100k pull-up to +3V3 |

The MCU pin mapping (RP2354A) is identical in both versions, so the firmware
supports both. It tells them apart by the RP2350 stepping (A2 = v1.9),
see `../firmware/io8_testsoftware/src/board.h`.

## Contents

- `IOmodule-8x_fused_35x25_fm.kicad_pro` / `.kicad_sch` / `.kicad_pcb` – KiCad 10 project
- `IOmodule-8x_fused_35x25_fm_ibom.html` – interactive BOM
