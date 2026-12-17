# WRT v2 — draft BOM and cost (JLCPCB Economic PCBA, 5 boards)

Status: **draft, 2026-11-18 (rev 4: hand-fitted USB-C and 47 µF bank, €100 target)**. Companion to `../docs/board_spin_v2.md`. Not accurate yet, by design:
- Designators are provisional (v1.0 designators kept where the part survives, new parts use free numbers). Regenerate the BOM from the KiCad schematic once it exists (add an `LCSC` field to every symbol; mark hand-fitted parts DNP).
- Prices are quantity-1 snapshots of JLC's parts database (via jlcsearch.tscircuit.com, 2026-11-18); stock changes daily.
- PCB, shipping and import costs are estimates (section 7); everything else follows JLC's published fee table (page dated 2026-10-22).

Files: `WRT_v2_BOM_JLC.csv` (upload format, JLC-placed parts only), `WRT_v2_BOM_detail.csv` (all columns, incl. hand-fitted parts).

## 1. Cost of the order (rev 4: USB-C 16P and the 47 µF bank hand-fitted from your stock)

Target: **order total below €100 (€20 per board), ignoring shipping and the OLED.** I assumed 1 EUR = $1.10 (check the rate).

| | 5 boards, PCB $35 | 5 boards, PCB $60 | 10 boards, PCB $45 |
|---|---:|---:|---:|
| PCB (JLC fab, 6-layer ENIG) | $35 | $60 | $45 |
| Components (JLC, +10 % attrition) | $17 | $17 | $35 |
| Assembly fees (setup, stencil, 4 extended types) | $22 | $22 | $22 |
| SMT joints (192/board × $0.0016) | $1.5 | $1.5 | $3.1 |
| VAT 20 % on the JLC goods | $15 | $20 | $21 |
| EU duty / handling | $8 | $8 | $8 |
| FPC connector (bought) | $1 | $1 | $1 |
| **Total, ex shipping and OLED** | **$100** | **$130** | **$135** |
| **in EUR** | **€91** | **€118** | **€123** |
| **EUR per board** | **€18.1** | **€23.6** | **€12.3** |

**Everything except the 6-layer PCB price is now fixed at about $41 of JLC invoice (parts, assembly, stencil) for 5 boards. The €100 target holds if the 5-board PCB quote is below about $44 (≈ €40); if VAT and duty are not part of your budget it holds up to ≈ $68.**
At the $60 PCB price you are at €118 for 5 boards; 10 boards would be €123 (€12 per board), so a larger run is the way to get below €20 per board if the PCB stays expensive. Add shipping (~$25) and the OLED (~$3 per board) on top.

## 2. What drives it
- **Extended parts: 4 types × $3.07 = $12.3 per order**: CH32X035G8U6, OPA376, DMP3017SFG-TP (one type for Q2 and Q3), NTC. Basic parts are free; *preferred* extended parts are exempt from the loading fee in Economic PCBA (JLC FAQ), 5 types here.
- Per board the JLC-placed parts cost **$3.17** (74 parts, 34 BOM lines, 192 joints). The MCU, OPA376, P-FETs and NTC are $2.40 of that.
- Economic PCBA is the only option for a 50 × 12 mm board (Standard needs ≥ 70 × 70 mm boards); it places the **top side only**; for 6-layer boards its finish table lists **ENIG only**; OSP is not offered with assembly.

## 3. What is hand-fitted, and what each item saves (per order, before VAT)

| Item (all from your stock) | Saves vs JLC-placed | Catch |
|---|---:|---|
| 47 µF 1210 bank instead of the 220 µF polymer | $3.9 | 4 parts per board; height 2.5 mm instead of 7.7 mm |
| USB-C 16P (your 50 pcs) | $4.1 | 12 fine-pitch pins + 4 shell legs |
| TPS62932 buck | $7.5 | SOT-583; PFM + spread-spectrum noise |
| L2 4.7 µH 2520 inductor | ~$1 | 2 pads, 2.5×2.0 mm |
| Jack J3 | $3.6 | 6 pads; check current rating |
| USBLC6 on D+/D− | $3.4 | SOT-23-6 |
| 3 buttons | – | already planned |

Hand work per board: about 15 items (U3, L2, J3, J1, U6, 4 × 47 µF, 3 buttons, FPC connector, OLED insertion). You said up to 1 h per board is fine; I estimate 30–40 min.

## 4. BOM — JLC-placed, top side (74 parts, 34 lines)
Type: basic = no fee, preferred = no fee in Economic PCBA, **extended** = $3.07 per type and order.

| Ref (draft) | Qty | Part | Package | LCSC | Type | $ each | Function |
|---|---:|---|---|---|---|---:|---|
| U2 | 1 | CH32X035G8U6 | QFN-28(4x4) 0.4mm | [C7437027](https://www.lcsc.com/product-detail/C7437027.html) | **extended** | 0.539 | MCU, PD sink inside |
| U5 | 1 | OPA376AIDCKR | SC-70-5 | [C2057475](https://www.lcsc.com/product-detail/C2057475.html) | **extended** | 1.044 | thermocouple amplifier |
| Q2,Q3 | 2 | DMP3017SFG-TP | PDFN-8L 3x3 | [C49452329](https://www.lcsc.com/product-detail/C49452329.html) | **extended** | 0.203 | heater FET (Q2) + soft-start switch (Q3), P-FET 30 V, 9 mΩ. Stock 415; backups DMP3017SFGQ-MS (C51908841, 975) and SiS443DN (C142539, $1.16) |
| Q1,Q4 | 2 | 2N7002K | SOT-23 | [C22379475](https://www.lcsc.com/product-detail/C22379475.html) | preferred | 0.016 | gate drivers for Q2 / Q3 |
| D1,D2 | 2 | H5VHD3BC | SOD-323 | [C20615804](https://www.lcsc.com/product-detail/C20615804.html) | preferred | 0.030 | 5 V bidirectional ESD on CC1/CC2 |
| D5 | 1 | KT-0603R | 0603 | [C2286](https://www.lcsc.com/product-detail/C2286.html) | basic | 0.007 | status LED (red) |
| RT1 | 1 | NTC 10k B3435 | 0603 | [C524452](https://www.lcsc.com/product-detail/C524452.html) | **extended** | 0.214 | cold-junction sensor at J3 |
| R6,R7 | 2 | 5.1k 1 % | 0402 | [C25905](https://www.lcsc.com/product-detail/C25905.html) | basic | 0.001 | CC1/CC2 Rd (sink) |
| R3,R5,R28,R38,R39 | 5 | 4.7k 1 % | 0402 | [C25900](https://www.lcsc.com/product-detail/C25900.html) | basic | 0.001 | I2C pull-ups (2) + button pull-ups (3) |
| R12,R23,R24,R25,R26 | 5 | 10k 1 % | 0402 | [C25744](https://www.lcsc.com/product-detail/C25744.html) | basic | 0.003 | OLED RES# pull-up, NTC reference, PC17 BOOT pull-down, Q2 gate pull-down, Q3 slew Rs |
| R27 | 1 | 100k 1 % | 0402 | [C25741](https://www.lcsc.com/product-detail/C25741.html) | basic | 0.004 | Q4 gate pull-down |
| R14 | 1 | 33R 1 % | 0402 | [C25105](https://www.lcsc.com/product-detail/C25105.html) | basic | 0.001 | PWM pin to Q1 gate |
| R29 | 1 | 470R 1 % | 0402 | [C25117](https://www.lcsc.com/product-detail/C25117.html) | basic | 0.001 | LED series |
| R15 | 1 | 470R 1 % **1206** (250 mW) | 1206 | [C4502](https://www.lcsc.com/product-detail/C4502.html) | check | 0.004 | Q2 gate pull-up to VH; 1k (C4410) on the first 5 boards, changed 2026-12-17 for the 20 kHz carrier. 306 mW at 12 V x duty, about 150 mW at the 50 % limit of the firmware |
| R10 | 1 | 3.3k 1 % | 0402 | [C25890](https://www.lcsc.com/product-detail/C25890.html) | basic | 0.001 | thermocouple series R |
| R8,R16,R18 | 3 | 47k 1 % | 0402 | [C25792](https://www.lcsc.com/product-detail/C25792.html) | basic | 0.001 | Q3 gate pull-up; amplifier feedback (gain 392.7 with R17); buck FB top |
| R17 | 1 | 120R 1 % | 0402 | [C25079](https://www.lcsc.com/product-detail/C25079.html) | basic | 0.001 | amplifier gain resistor |
| R30,R31,R32 | 3 | 10M 1 % | 0603 | [C7250](https://www.lcsc.com/product-detail/C7250.html) | basic | 0.002 | R_BIAS, 3 in series = 30 MΩ |
| R33,R34 | 2 | 120k 1 % | 0402 | [C25750](https://www.lcsc.com/product-detail/C25750.html) | preferred | 0.001 | OUT / VH sense divider, top |
| R22,R35,R36 | 3 | 15k 1 % | 0402 | [C25756](https://www.lcsc.com/product-detail/C25756.html) | basic | 0.001 | OUT / VH sense divider, bottom (2); buck FB bottom (47k/15k → 0.8 V × 4.13 = 3.31 V) |
| R13 | 1 | 510k 1 % | 0402 | [C11616](https://www.lcsc.com/product-detail/C11616.html) | preferred | 0.001 | OLED IREF |
| R20 | 1 | 1M 1 % | 0402 | [C26083](https://www.lcsc.com/product-detail/C26083.html) | basic | 0.001 | USB shield RC |
| R37 | 1 | 10R 1 % | 0402 | [C25077](https://www.lcsc.com/product-detail/C25077.html) | basic | 0.001 | 3.3VA filter |
| C1,C3,C7,C10,C12,C16,C19,C31,C35,C36,C37 | 11 | 100 nF 16 V X7R | 0402 | [C1525](https://www.lcsc.com/product-detail/C1525.html) | basic | 0.006 | decoupling, button debounce, ADC pins, buck boot, OLED RES# |
| C45 | 1 | 100 nF 50 V X7R | 0402 | [C307331](https://www.lcsc.com/product-detail/C307331.html) | basic | 0.008 | 100 nF at the buck VIN |
| C38 | 1 | 470 nF 25 V X7R | 0603 | [C1623](https://www.lcsc.com/product-detail/C1623.html) | basic | 0.009 | Q3 Miller capacitor (gate–drain), was 100 nF in rev 1: see board_spin_v2.md §3.3 |
| C21,C32,C42 | 3 | 1 nF 50 V X7R | 0402 | [C1523](https://www.lcsc.com/product-detail/C1523.html) | basic | 0.002 | Q2 gate, USB shield, C_ADC |
| C41 | 1 | 470 pF 50 V X7R | 0402 | [C1537](https://www.lcsc.com/product-detail/C1537.html) | preferred | 0.004 | C_F across R16 (τ = 22 µs) |
| C43,C44 | 2 | 10 nF 50 V X7R | 0402 | [C15195](https://www.lcsc.com/product-detail/C15195.html) | basic | 0.004 | C_IN at the amplifier input; buck soft-start (≥ 6.8 nF) |
| C29,C30 | 2 | 1 µF 25 V X5R | 0402 | [C52923](https://www.lcsc.com/product-detail/C52923.html) | basic | 0.014 | OLED charge-pump flying capacitors |
| C14,C15 | 2 | 2.2 µF 16 V X5R | 0603 | [C23630](https://www.lcsc.com/product-detail/C23630.html) | basic | 0.009 | OLED VCOMH / VCC (~7.5 V) |
| C13 | 1 | 4.7 µF 16 V X5R | 0603 | [C19666](https://www.lcsc.com/product-detail/C19666.html) | basic | 0.024 | MCU VDD bulk (datasheet: 4.7 µF + 0.1 µF) |
| C8,C11,C17,C46 | 4 | 10 µF 10 V X5R | 0603 | [C19702](https://www.lcsc.com/product-detail/C19702.html) | basic | 0.082 | 3V3 output (3, TPS62932 wants ≥ 15 µF effective) + 3.3VA (1) |
| C4,C5,C33,C34 | 4 | 10 µF 25 V X5R | 0805 | [C15850](https://www.lcsc.com/product-detail/C15850.html) | basic | 0.077 | VBUS input (2) + at the heater FET (2); only ~4 µF each at 12 V |

## 5. Hand-fitted (not in the JLC order; mark DNP / exclude from the position file)

| Ref | Qty | Part | Package | Source | Function |
|---|---:|---|---|---|---|
| J1 | 1 | USB-C 16P receptacle (JLC equivalent: TYPE-C-31-M-12, C165948) | SMD 16P + 4 shell legs | home stock (50) | Type-C with D+/D− to PC17/PC16; tie A6/B6 and A7/B7 together |
| C40–C43 | 4 | 47 µF 50 V X5R 1210 | 1210 | home stock | heater bank behind Q3, ≈ 120 µF at 12 V *(verify)*, 2.5 mm high; leave pads for 5–6 |
| U3 | 1 | TPS62932DRLR | SOT-583, 8 pins, 0.5 mm pitch | home stock (49) | 3V3 buck |
| L2 | 1 | 4.7 µH 2520 (2.5×2.0×1.2 mm), Isat 0.92 A, Irated ≈ 0.75 A (Isat ≳ 0.8–1 A needed, see 6) | `Inductor_SMD:L_1008_2520Metric_Pad1.43x2.20mm_HandSolder` | home stock | buck inductor |
| J3 | 1 | 3.5 mm jack | SMD, v1.0 PJ-313D footprint if it matches | home stock | iron connector |
| U6 | 1 | USBLC6-2SC6 | SOT-23-6 | home stock (45) | ESD on D+ / D− (pin 5 to VBUS) |
| SW1–SW3 | 3 | SMT button 3.0 × 4.0 mm | SMD | home stock (60) | buttons, user side |
| J5 | 1 | FPC 14P 0.5 mm bottom-contact ZIF, [C262663](https://www.lcsc.com/product-detail/C262663.html) | SMD 0.5 mm | buy ($0.13) | OLED flex connector; pitch to be confirmed against the panel |
| DS1 | 1 | 0.49" OLED 64×32 SSD1306 | flex 14P | buy (~$3, estimate) | display |

Not on the BOM: Tag-Connect J2, the J4 UART pads, test pads, a BOOT jumper pad pair, the TC2030 cable (reused). Hand work per board: 15 items (section 3).

## 6. Decisions from your notes
| Your note | Decision |
|---|---|
| TPS62932 instead of TPS560430 | **Yes, hand-fitted.** It is a 3.8–30 V, 2 A synchronous buck with RT and SS pins. Design values (datasheet): RT floating = 500 kHz, SS ≥ 6.8 nF (use 10 nF), FB 0.8 V (47k/15k = 3.31 V), 100 nF at VIN, EN left floating or tied to VIN, **≥ 15 µF effective output capacitance** (3 × 10 µF 0603), L 4.7 µH typical; the inductor current is set by IPEAK_MIN (0.53 A typ.) plus overshoot, not by the ~30 mA load, so Isat ≳ 0.8–1 A is needed; your 2520 4.7 µH (Isat 0.92 A) does that. TI's 'Isat ≥ high-side limit (2.8–4 A)' only protects against a hard short on 3V3 (accepted). **Catch:** at light load it runs **PFM with spread spectrum** (variable-frequency bursts, larger ripple), unlike the 2.1 MHz forced-PWM TPS560430. The 3V3 rail is the ADC reference, so look at it on the scope with the heater idle and the thermocouple chain running; if the noise shows up, add a load or fall back to the TPS560430 (its footprint is different, decide before layout) |
| Your old 3.5 mm jacks | **Yes, hand-fitted.** Footprint = v1.0's if they are PJ-313D-type; the rating question (JLC lists the PJ-313D at 500 mA vs ≈ 3.5 A rms heater current) applies to yours too: test with the dummy load |
| 16-pin USB-C with data | **Yes, now hand-fitted from your 50 pcs** (saves $4.1/order). D+ / D− go to PC17 / PC16 with USBLC6 ESD. **Trap:** PC17 is the ROM-bootloader pin (high at power-up = bootloader). A charger that biases D+ (BC1.2 / Apple-style dividers) could drop the board into the bootloader: keep the 10 k pull-down, test with your chargers, leave a series 0 Ω footprint in the D+ line as an escape. With the data lines you get firmware updates over USB (`wchisp`); a BOOT pad pair (PC17 → 3V3) forces the bootloader |
| L2N7002DW1T1G instead of 2N7002K | **No.** 2N7002K is *preferred* (no fee, $0.016); L2N7002DW1T1G is *extended* at JLC (C383161), so JLC-placed it costs a $3.07 fee, and hand-fitted it saves nothing; its Vgs(th) is up to ~2.5 V against the MCU's 3.3 V drive. Keep two 2N7002K |
| 4-layer | **Dropped, 6-layer it is.** OSP is not offered with JLC assembly (assembly options are HASL/ENIG; the 6-layer row lists ENIG only), so the €2 OSP offer is for bare boards and cannot be combined with the assembly. Plan with the real 6-layer ENIG quote (table in section 1) |
| Heater bank, height matters | **47 µF 1210 / 50 V from your stock instead of the polymer** (2.5 mm vs 7.7 mm). 50 V X5R keeps roughly 60–70 % at 12 V, so 4 parts ≈ 120 µF *(verify with the part's DC-bias curve)*; leave pads for 5–6. Ceramics have no polarity or ripple-rating question but also no ESR damping: watch VH for ringing with the scope |
| Alternate P-FET | **Yes, DMP3017SFG-TP** for Q2 and Q3 ($0.20 each instead of $1.16, saves $9.6/order). 30 V is enough for a 12 V ceiling. Check its datasheet for the gate rating and SOA, and design the PDFN 3×3 land pattern for it (stock 415; backup DMP3017SFGQ-MS) |

## 7. Assumptions and what to check at the quote
- **PCB:** I have no current JLC price for 6-layer 5 pcs 50 × 12 mm. $35 is JLC's advertised price from Sept. 2025, $60 its earlier list price; use your real quote. ENIG is what JLC lists for 6-layer assembly (the layer column of their table did not survive extraction, so the layer mapping is my reading).
- **Fees:** setup $8.18, stencil $1.53, $0.0016 per SMT joint, $3.07 per extended type (JLC table, 2026-10-22; a third-party page claims the extended fee was cut to ~$1.50 in Dec 2025). The table also lists "pre-reflow soldering $0.016/joint"; I assumed it applies only to parts placed by hand before reflow.
- **X-ray:** the fee page says it is required for QFN/BGA ($1.64/pc for 1–10 pcs); the capability page says "only certain parts such as BGA". Only the pessimistic column includes it.
- **EU import (Austria):** 20 % VAT; since 2026-07-01 a flat €3 customs duty per HS code (≤ €150 parcels) and, since 2026-11-01, €2 handling per line. Choose DDP at checkout to avoid the carrier's disbursement fee (DHL: 3 %, minimum €15).
- **Shipping** $25 is an assumption. **Components** carry +10 % for attrition and minimum purchase multiples.
- **Stock snapshot:** all JLC parts in stock on 2026-11-18. Tightest: DMP3017SFG-TP (415; fine for 10 pcs).
- **Not included:** the JLC "confirm parts placement" option ($0.45), a Tag-Connect cable, a WCH-LinkE, spares. Home-stock parts are counted as free.

## 8. Home inventory check (`../parts_inventory_all.csv`, 247 rows)
Rule applied: in Economic PCBA JLC machine-places only parts from its own library; a home part is hand-fitted (consigning means shipping to JLC's Hong Kong warehouse: slow, ≥ $10 handling).

| Home part | Verdict |
|---|---|
| TPS62932DRLR (49), 4.7 µH 2520, Isat 0.92 A (or CD32 6.8 µH 1.05 A), USBLC6-2SC6 (45), old 3.5 mm jacks, 3 × 4 mm buttons (60) | **used**, hand-fitted (section 5) |
| 16P USB-C (50) | **used for J1**, hand-fitted (16 pins per board) |
| CH32X035F8U (QFN-20, ×10) | pre-fab bring-up on a breakout (CC1/CC2 = pins 19/20, SWDIO/SWCLK = 14/16, no comparator). Not for the board: 19 GPIO in total against the pin plan's 15 + CC + SWD, which would also use PC16/PC17; and JLC cannot place it. Your sheet says the chips are unmarked: read the lot code (5th digit from the end must not be 0 for I2C / ADC ch 3, 7) |
| CH224K (×50), STM32G031G8U6 (×1) | plan B (v1.0 PD route) if WCH's PD library fails the dev-board test |
| 47 µF 1210 50 V | **used** as the heater bank (4–6 per board, so 20–30 pcs for 5 boards: check the box); 22 µF 1210 / 10 µF 1206 as spares |
| 78L33 / 78L05 (×50) | no: 78L33 needs ≥ 5.0–5.3 V in (dropout 1.7 V typ), so at USB's 4.75–5.25 V attach VDD would sag below the 3.0 V the PD block needs |
| MCP1703T-3302E (×5), generic 3.3 V LDOs | no: 16 V-class input, 0.28 W at 12 V in SOT-23 (336 °C/W) ≈ +95 °C |
| P-FET 30 V 8.5 A 20 mΩ (×4) | no: 4 pieces = 2 boards, hand-fitted DFN with exposed pad |
| L2N7002DW1T1G, BSS138, 1N5819 types, TVS 5 V SOD-523 (×8) | no (section 6 / JLC preferred parts do it for free) |
| 0402 resistors, MLCC, 0 Ω | no: JLC basic parts cost cents; ~60 hand-placed 0402 per board is hours |
| OPA376 | 0 at home: the JLC part is needed |
| INA180, shunts, MMA8652, ESP32-C3, FUSB302, CYPD3177, FT234X, CH343P, boost/charger ICs, isolators, shift registers, RTC, EEPROM | no role in v2 |
