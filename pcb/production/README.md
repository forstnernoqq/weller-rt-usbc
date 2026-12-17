# WRT v2: JLCPCB production files (2026-11-19)

Made from `../WRT_v2.kicad_pcb` (saved 18:34) and `../WRT_v2.kicad_sch` (saved 18:31). Re-export these files after any change to the board or the schematic.

| File | Upload where |
|---|---|
| `WRT_v2_jlcpcb_gerbers.zip` | PCB order: 4-layer copper, mask, paste, silk, outline, PTH drill and NPTH drill. The individual files are in `gerbers/` |
| `WRT_v2_BOM_JLC.csv` | Assembly → BOM (35 lines, 76 parts) |
| `WRT_v2_CPL_JLC.csv` | Assembly → CPL (76 parts, all on the top side) |

## Order settings
- Layers: 4. Thickness: 1.6 mm. Stackup: JLC04161H-7628, which the board was designed for.
- Surface finish: ENIG, recommended for the 0.4 mm-pitch QFN.
- Via covering: tented vias are fine. "Epoxy filled & capped" is optional. It would plug the 5 vias in U2's exposed pad and the hand-fit pad vias (J4, J5, J3, TP9), so check the price.
- Assembly: top side only, Economic, 76 parts. No bottom stencil is needed.
- Tick "remove order number", or choose a position for it. There is little free silk area.
- **Check the rotation preview** for U2 (pin-1 dot), U5, Q1–Q4, D1, D2 and D5 (polarity). KiCad and JLC sometimes differ by 90° or 180°.

## Not assembled by JLC (hand-fit or DNP)
- **Hand-fit:** U3 TPS62932, L2 4.7 µH, U6 USBLC6, C50–C53 47 µF, J1 USB-C, J3 jack, J5 OLED FPC, SW1–3.
- **Not placed (DNP):** C47, C54, C55, R1, R41, R42.
- **No part:** J2 (TC2030), J4 (UART pads), JP1, JP2, TP1–TP9.

## Final DRC (18:34)
- 0 errors and 0 schematic-parity issues.
- 5 unconnected items, all cosmetic:
  - 3 on the J1 shield (one shield pin wired, by intent);
  - 2 on the second J3 legs (the jumper flag is off on the board).
- Warnings: silkscreen 18, `lib_footprint_mismatch` 5 (J1, J2, Q2, Q3, U3).
