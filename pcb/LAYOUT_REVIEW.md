# WRT v2 layout check after manual clean-up (2026-11-19)

**Board:** `WRT_v2.kicad_pcb`, saved 17:57. 4 layers, 56 × 18 mm.
It was compared with `route_job/final3/WRT_v2_routed3.kicad_pcb`.

**Method:**
- DRC with schematic parity, using the project rules as saved.
- DRC again with final3's net-class values, with and without a zone refill.
- Heuristics, an angle check, and copper renders.

`layout_review_netmap.png` shows each layer with the power nets coloured: VH red, VBUS orange, OUT_CH1 purple.

**Your intentional changes, both confirmed:**
- UART_TX/RX now go only to J4. J2 pin 6 (SWO) is unconnected. The CH32X035 debugs over 2-wire SDIO/SWCLK and, as far as I know, has no SWO, so leaving it unconnected is fine.
- Only one J1 shield pad is wired. This gives 3 of the 5 "unconnected" items.

**Verdict:**
- The clean-up is good. Schematic parity is 0.
- Off-angle segments dropped from 18 % to 6 % (36 mm of 880 mm).
- With the right net-class values and a zone refill there are **0 DRC errors**.
- Four things are left to fix, all small. Two of them are settings that F8 or "update footprint from library" put back.

## P1: before you export Gerbers

### 1. Net-class values in the project are stricter than the copper was routed to (107 clearance + 3 hole-clearance errors)
| Class | Project now (clearance / track / via) | Routed with (final3) |
|---|---|---|
| Default | 0.15 / 0.15 / 0.5 | 0.127 / 0.127 / 0.45 |
| Supply_3V3, USB_FS | 0.15 | 0.127 |
| Analog_sensitive, Buck_SW, PWM_gate, Power_heater | 0.2 | 0.15 |

The final3 patterns `/CMP_TH` → Analog_sensitive and `Net-(Q3-G)` → PWM_gate are also missing.
Every one of the 107 errors is the copper against these stricter values. With final3's values and refilled zones, DRC shows 0 errors. JLC 4-layer allows 0.09 mm, so 0.127 is safe.

**Change:** Board Setup → Net Classes: set the clearances from the right-hand column and add the two patterns. Track and via widths only affect new routing, so they are optional. Alternatively, close KiCad and let Claude copy `net_settings` over from final3.

### 2. J3 jumper flag is off again (2 unconnected: J3 T, J3 R)
The board footprint *and* the project library (`WRT_v2.pretty/Jack_3.5mm_PJ-313D_SMD.kicad_mod`, `duplicate_pad_numbers_are_jumpers no`) have it off. So the second T and R legs at (113.0, 66.6) and (116.5, 59.4) are flagged as unconnected.
**Change:** set "duplicate pad numbers are jumpers" in the library footprint, then update J3 from the library. The jack's legs are the same metal internally, so this is electrically true.

### 3. Refill zones before saving
The saved fill is stale around the USB area. Six DRC errors come from it, for example the USB_DP via at (74.51, 61.82) is only 0.03 mm from the GND fill. Press **B**, then save. The Gerber export uses the saved fill.

### 4. In2 GND fill lost a 40 mm² island under the analog runs
In2 GND went from 696 mm² in final3 to 657 mm² now. The re-routed In2 traces (BTN3 now runs 33 mm on In2, BTN1 16 mm) enclose an area around x 83–104, y 58–69 that has no GND via, so the fill deletes it. T_CH1, NTC_SENSE and VH_SENSE run there. In1 is still a solid GND reference underneath, so this is not critical, but it is free to fix.
**Change:** add 2 GND vias (0.6/0.3) at **(100.5, 65.5)** and **(99.75, 61.25)**. Tested on a copy: after refill In2 GND = 721 mm², 0 DRC errors.

## P2: should
- **Assembly flags were reset**, so all hand-fit parts are back in the position file and BOM:
  - J1, J3, J4, J5, SW1–3, C50–C55, U3, L2, U6;
  - J2, JP1, JP2 and TP1–TP9 are also in the position file.
  - Set the exclude flags on the *schematic symbols* (Symbol Properties → Exclude from board / position files / BOM), then press F8. This only matters if you order assembly from these files.
- **Via-in-pad on JLC-placed passives:** GND vias with 0.2 mm drill sit inside pads of C8.2 (67.47, 61.67), C11.2 (66.17, 61.67), C14.2 (94.25, 62.15), R17.2 (116.53, 70.06) and C48.2 (88.35, 63.77).
  - These were already in final3. I missed them in its report, which named only the U2 exposed-pad vias.
  - Open vias in small pads can wick solder and tombstone parts.
  - **Change:** either order filled and capped vias ("via-in-pad", which also covers the 5 U2 exposed-pad vias; check the price for 4-layer at order time), or drag these 5 vias just outside the pad edge.

## P3: clean-up
- `track_dangling` ×2:
  - +3V3 stub at (89.3, 66.0), 0.10 mm;
  - BTN2 stub at (81.2, 58.0), 0.005 mm.
  The second one is new and can be deleted. Delete the first only if DRC still shows the net connected afterwards.
- A 0.23 mm J1-SHIELD track on In2 at the SH pad (67.65, 67.32) leads nowhere. Delete it.
- **J1 shield, optional:** setting "duplicate pad numbers are jumpers" on J1 too tells KiCad the four SH pads are one shell. That clears the 3 shield "unconnected" items without wiring them.
- Silkscreen warnings (13 overlap, 4 over copper, 1 edge) and 5 × `lib_footprint_mismatch` are unchanged from final3.

## Still open from the earlier review
- Item 18: Q2/Q3 (PowerDI3333), U3 (SOT-583) and J2 footprints vs datasheets.
- Item 21: D5 is a top-side 0603.
- The analog runs are still long (T_CH1 44 mm, NTC 42, OUT_SENSE 38, VH_SENSE 30). This is accepted with the layout.

## Order of work
1. Net classes and patterns.
2. J3 library flag, then update the footprint.
3. The 2 GND vias and the stub clean-up.
4. Refill with **B**, save, and run DRC. Expect 0 errors, plus 3 unconnected for the J1 shield unless you set its flag.
5. Schematic assembly flags, then F8.
6. Gerbers.

## Re-check 18:14
- Done:
  - Default, Supply_3V3 and USB_FS clearances set to 0.127.
  - Zones refilled.
  - The 2 In2 GND vias added (In2 GND 721 mm²).
  - The 5 passive vias moved out of their pads.
  - Parity is 0, and 6 % of segments are off-angle.
- Still open:
  - Analog_sensitive, Buck_SW, PWM_gate and Power_heater clearance is still 0.2, and the two patterns are still missing. This causes **50 clearance errors** (all actual values are ≥ 0.150). Tested: with 0.15 and the patterns, there are 0 errors.
  - Assembly exclude flags are not set; the schematic was not saved after 16:52.
  - The BTN2 stub at (81.2, 58.0) and the In2 shield stub at (67.65, 67.32) are still there.
  - J3 is still waiting on its jumper flag.

## Re-check 18:30
- DRC: **0 errors**, 0 parity issues. The 3 unconnected items are the J1 shield pads (intentional). Warnings are only silk and lib-mismatch.
- J3 jumper flag: set on the board. The library file still says `no`.
- Exclude flags: BOM excludes are set. SW1–3 are still in the BOM. Nothing is excluded from the position file.
- The `/CMP_TH` and `Net-(Q3-G)` net-class patterns are still missing (tested: adding them keeps 0 errors).
