# WRT v2 bring-up plan: what to measure on the hardware (2026-11-22)

Scope: hardware measurements only. Firmware is handled by the AI; where a gate needs a firmware action, the AI supplies it.
Based on the board as exported to `production/` (net and refdes names taken from `WRT_v2.kicad_pcb`), `../docs/board_spin_v2.md` and `../firmware/README.md`.
Expected values marked *(est.)* are my estimates, not datasheet or measured values. Do the gates in order and stop at the first failure.
The "Result" columns are for you to fill in; copy the filled file into `../firmware/docs/bringup_log.md` entries afterwards.

**Not fitted on this build (check that they are really absent):** R1 (RT, floating = 500 kHz), R41/R42 (comparator threshold), C47, C54, C55 (bank = 4 × 47 µF, not 6), JP1 BOOT and JP2 CMP_OUT-T1BK open.
So there is **no hardware over-temperature cutoff** on this build; only firmware protects the tip.

**Test points:** TP1 +3V3, TP2 GND, TP3 T_CH1, TP4 GATE_H (Q2 gate), TP5 OUT_CH1, TP6 VH, TP7 SCL, TP8 SDA, TP9 VBUS.
Not on a test point: NTC_SENSE (RT1/C16), Q3 gate (R8/C38), CC1/CC2 (R6/R7), D+ at the MCU (JP1 pad 1), 3V3A (C10/C17), SW node (L2 pad 1).
TP2 is the only GND pad and sits at the heater end; for the MCU/USB end ground the scope on J4 pin 2 or J2 pin 5.

**Equipment:** bench supply with current limit (up to 12 V), DMM, 2 + channel scope with a short ground spring, current probe or 10 mΩ shunt, USB-C PD tester/power meter, 2.0–2.5 Ω dummy load rated for 12 V (65 W peak, 36 W average), mV source (≤ 100 Ω output), K-type thermometer or thermal camera, WCH-LinkE, every charger and cable you own, one real tip.

---

## Gate 0: unpowered (visual + DMM)

| # | Check | Expected | Result |
|---|---|---|---|
| 0.1 | Microscope: U2 (QFN28, 0.4 mm pitch) pin 1 and bridges; U5, Q1–Q4, D1/D2, D5 orientation vs. silk; hand-fitted U3, U6, L2, J1, J3, J5, C50–C53, SW1–3 orientation | no bridges, correct polarity | |
| 0.2 | Q2/Q3 (PDFN 3×3) and U3 (SOT-583): solder fillets, no skewed part (layout review item 18: footprints never compared with the datasheets) | clean | |
| 0.3 | DNP parts really absent (list above); 0 Ω R40 fitted in the D+ line | as listed | |
| 0.4 | Resistance to GND: VBUS (TP9), +3V3 (TP1), VH (TP6), OUT_CH1 (TP5) | none below ~1 kΩ (the caps charge, so watch the trend) | |
| 0.5 | VBUS to VH diode test (Q3 body diode, source = VBUS, drain = VH): red on VH, black on VBUS | conducts ~0.5 V one way, open the other | |
| 0.6 | VH to OUT_CH1 diode test (Q2 body diode, source = VH, drain = OUT): red on OUT, black on VH | conducts one way only | |
| 0.7 | CC1 / CC2 to GND (R6/R7 + D1/D2) | ≈ 5.1 kΩ each | |
| 0.8 | USB_DP_MCU (JP1 pad 1) to GND (R24); J1 A6/B6 to JP1 pad 1 (through R40); JP1 pads not bridged | 10 kΩ; ~0 Ω; open | |
| 0.9 | Bank C50–C53 capacitance across VH-GND (LCR meter at 0 V) | 4 × 47 µF ≈ 190 µF nominal (DC-bias derating comes later) | |

## Gate 1: first power, bench supply on TP9 / GND, no firmware dependence

Start at 5 V, current limit 50 mA, no USB cable, no probe on the MCU pins.

| # | Measure | Where | Expected | Abort if | Result |
|---|---|---|---|---|---|
| 1.1 | Supply current at 5 V (blank or flashed MCU) | PSU | a few mA, below ~20 mA *(est.)* | limit hit, or > 50 mA | |
| 1.2 | 3V3 | TP1 | 3.31 V (0.8 V × (1 + 47k/15k)), ±3 % | outside 3.2–3.4 V | |
| 1.3 | 3V3 at 3.8 V, 5 V, 9 V, 12 V in | TP1 | same value at every step (buck min. VIN is 3.8 V) | drift > 3 %, 3V3 starts to oscillate | |
| 1.4 | 3V3 start-up shape | TP1 + TP9 on the scope | monotonic rise in ms (SS 10 nF), no overshoot | overshoot > 3.6 V | |
| 1.5 | 3V3 and +3.3VA ripple, **idle** and with OLED on, AC-coupled, 20 MHz BW, tip-and-barrel | TP1, C10 | record Vpp; target ≤ 20 mV for +3.3VA *(est.)* | | |
| 1.6 | Buck SW node waveform (PFM bursts at light load, spread spectrum) | L2 pad 1 | bursts, no ringing above VIN + 3 V | | |
| 1.7 | +3.3VA drop over R37 10 Ω | TP1 vs C10 | ≈ 8 mV (OPA376 < 1 mA) | > 30 mV | |
| 1.8 | VH with Q3 off | TP6 | < 50 mV at 5 V and at 12 V in | VH follows VBUS | |
| 1.9 | OUT_CH1 with Q3 off and with the heater FET off | TP5 | 0 V | > 0.2 V (Q2 leaking) | |
| 1.10 | Gate level of Q2 with everything off | TP4 | ≈ 0 V while VH = 0 | | |

## Gate 2: MCU alive (SDI flash and basic life signs)

| # | Measure | Where | Expected | Result |
|---|---|---|---|---|
| 2.1 | **Before connecting the LinkE:** with VBUS off, connect the LinkE/TC2030 adapter and read 3V3 | TP1 | ~0 V. If it shows 3.3 V the adapter back-powers the rail: two sources on 3V3, do not continue that way | |
| 2.2 | SWDIO/SWCLK idle levels and the first flash working | J2 pins 2, 4 | high idle (3.3 V), flash succeeds | |
| 2.3 | Supply current with firmware running, OLED off/on | PSU at 5 V | record (the datasheet gives 4.2 mA for the MCU at 48 MHz) | |
| 2.4 | Console banner and `status` | J4 pins 2 (GND), 3 (TX), 4 (RX); **do not connect J4 pin 1 (3V3)** | `ver` prints | |
| 2.5 | Frequency accuracy of the 48 MHz RC: look at the 10 kHz carrier later (gate 6) or any firmware-made reference output | scope | ±1.1 % | |
| 2.6 | Chip lot marking, 5th digit from the end ≠ 0 (otherwise ADC ch 3/7/11/15 and I2C are broken; the board uses PA0/2/4/5 and software I2C, only VREFINT ch15 is affected) | U2 top | note it | |

## Gate 3: analog front end (heater off, Q3 off)

Feed IN_CH1 at J3 (ring = IN_CH1, sleeve = GND) with a plug or clip leads. Compare the scope/DMM value at TP3 with the firmware `adc` reading each time.

| # | Measure | Expected | Result |
|---|---|---|---|
| 3.1 | T_CH1 with J3 ring and sleeve shorted | ≈ 0.14 V + 393 × (op-amp offset); bias term = 3.3 V × 3.3k / 30 M × 392.7 ≈ 0.14 V | |
| 3.2 | T_CH1 with nothing connected ("NO TIP") | saturates near +3.3VA (≈ 3.2–3.3 V) | |
| 3.3 | Gain: 0 mV, 2 mV, 4 mV, 6 mV, 8 mV from a mV source (use the same source at 0 mV as the baseline; its resistance adds ~110 nA × R_source of error) | slope 392.7 V/V ±1.5 % (1 % resistors); full scale 8.40 mV | |
| 3.4 | Linearity and clipping at the top | straight line up to ~3.2 V | |
| 3.5 | Noise at TP3, input shorted, heater off, 20 MHz BW | below ~3 mVpp (≈ 1 K at the tip, *est.*) | |
| 3.6 | Step response: ~5 mV square wave at 1 kHz into IN_CH1 (via a 200:1 divider), time to 1 % | ≈ 400 µs *(est. from the two poles, 33 µs and 22 µs)*; must be below 600 µs | |
| 3.7 | NTC_SENSE (RT1 pad) at room temperature vs. a reference thermometer next to RT1 | V = 3.31 × Rntc / (10k + Rntc): 1.82 V at 20 °C, 1.655 V at 25 °C, 1.50 V at 30 °C | |
| 3.8 | NTC settles when warmed by a finger/hot air, firmware temperature follows | monotonic, same direction | |
| 3.9 | VH_SENSE and OUT_SENSE with 5 V on TP6/TP5 from the bench supply (**VBUS off, Q3 off**), then 12 V | ×1/9: 0.556 V at 5 V, 1.333 V at 12 V; ADC reading agrees within ~2 % | |

## Gate 4: display, LED, buttons

| # | Measure | Where | Expected | Result |
|---|---|---|---|---|
| 4.1 | OLED_VCC and OLED_VCOMH (SSD1306 charge pump) | C15, C14 pads | VCC ≈ 7–8 V *(est.)*; record VCOMH; both stay below the 16 V cap rating | |
| 4.2 | RES# pulse at boot and at `oled init` | R12 / C37 pad | clean low pulse then 3.3 V | |
| 4.3 | I2C edges (software I2C): rise time, clock speed | TP7 SCL, TP8 SDA | 4.7 kΩ pull-ups; rise < 300 ns at 400 kHz, levels 0 to 3.3 V | |
| 4.4 | `i2c scan` finds 0x3C or 0x3D; picture is correct, orientation right | | | |
| 4.5 | Supply current change when the OLED turns on | PSU | record | |
| 4.6 | Buttons: BTN1/2/3 idle and pressed | C1, C3, C19 pads | 3.3 V idle (R28/R38/R39 4.7 kΩ), 0 V pressed | |
| 4.7 | LED D5 current | R29 | (3.3 V − Vf) / 470 Ω ≈ 2–3 mA | |

## Gate 5: USB-C, PD and the BOOT trap (Q3 stays off, no heater)

For every charger and both cable orientations. Scope on VBUS (TP9), single-shot, trigger on the plug-in.

| # | Measure | Expected | Result |
|---|---|---|---|
| 5.1 | DC level on CC1 and CC2 with the charger attached, no firmware PD yet | one CC at 0.4–1.7 V (Rp from the source into 5.1 kΩ), the other ≈ 0 V; CC pins must stay < 3.6 V | |
| 5.2 | **D+ at the MCU (JP1 pad 1) during the first 100 ms after plug-in**, per charger (watch Apple/BC1.2 dividers) | stays low (≲ 1 V); board starts the application, **not** the ROM bootloader. Record the peak voltage per charger | |
| 5.3 | 3V3 rise time vs. VBUS rise time | 3V3 is up well before the firmware reads PC17; record | |
| 5.4 | VBUS plug-in peak and ring-down with the real cable | below the 25 V rating of C4/C5 with margin (5 V source, should be < 10 V) | |
| 5.5 | CC waveform during negotiation (Source_Capabilities, Request, Accept, PS_RDY), VBUS 5 V → 9/12 V: slew time, overshoot | contract reached, VBUS within ±5 % of the contract, overshoot ≤ 1 V *(est.)* | |
| 5.6 | PD tester: voltage and current agree with the board's `pd` output and with the DMM at TP9 | | |
| 5.7 | Step-down 12 V → 5 V (menu/`pd` target change) **with Q3 on and the bank charged**: VBUS on the scope | Q3's body diode runs from VH to VBUS (source = VBUS), so the bank can hold VBUS above 5 V after the charger drops it. Record how long VBUS stays high | |
| 5.8 | Unplug at 12 V: VBUS and VH decay (scope, single-shot) | record; the bank keeps the buck alive for a while through the body diode | |
| 5.9 | Bootloader and USB data: bridge JP1 while plugging into a PC, `lsusb` (WCH ISP, typically 4348:55e0); then, with firmware on the board, it must not enumerate as ISP without JP1 (a blank board does) | works / does not | |
| 5.10 | D+/D− on J1 reach PC17/PC16 (no scope needed; at most a continuity beep) and U6 pin 5 sees VBUS | | |

## Gate 6: heater stage on the dummy load

Needs the heater-enabled firmware build (`fw-heater`), which the project rules keep off until the dummy-load checklist has been passed: ask the AI for a build with a **low duty cap** and a `duty` command, and let it confirm that every §10.3 item is covered by what you measure here.
Dummy load between OUT_CH1 (J3 tip contact or TP5) and GND. Go 5 V → 9 V → 12 V, 10 s runs first, then 5 min. PSU/charger with its normal current limit.

| # | Measure | Where | Expected | Result |
|---|---|---|---|---|
| 6.1 | **Q3 soft-start** (Q3_EN on, Q2 off). At 5, 9 and 12 V: VH ramp time and dV/dt, VBUS dip | TP6, TP9 | ≈ 7 ms ramp at 12 V, ≈ 0.3 A *(est.)*; VBUS dip must stay > 4.75 V at the 5 V contract | |
| 6.2 | Q3 gate level with Q3 on (R8/C38 node vs. VBUS) | R8 pad | V_GS ≈ −0.82 × VBUS (−4.1 V at 5 V, −9.9 V at 12 V); never beyond ±20 V | |
| 6.3 | Q3 turn-off time after Q3_EN low (gate rises through R8 against C38) | R8 pad | tens of ms (τ ≈ 22 ms est.) | |
| 6.4 | Bank capacitance at 12 V DC bias from the ramp: C = I·dt/dV | | ≈ 60–70 % of 190 µF *(est.)* | |
| 6.5 | **Carrier:** PB9 / TP4 frequency and duty | U2 pin 20 or R14 pad, TP4 | 10 kHz ±1.5 %; duty follows the command | |
| 6.6 | **Measurement hole:** once per 50 ms frame, PB9 low, OUT_CH1 at 0 V | PB9, TP5 | ≈ 3.1 ms (2 ms blank + ADC + guard), every frame | |
| 6.7 | Q2 gate waveform and OUT_CH1 edges: 10–90 % rise/fall | TP4, TP5 | fall of the Q2 gate through R15 1 kΩ: τ ≈ 4.4 µs *(est.)*; OUT edges ≲ 3 µs | |
| 6.8 | **OUT_CH1 undershoot below GND at turn-off.** I found no freewheel or clamp diode on OUT_CH1 in the footprint list (D1, D2, D5 only), so inductive energy from the cable/tip has nowhere to go but Q2's avalanche. A resistive dummy load hides this: repeat with the real tip and cable in gate 7 | TP5, single-shot, 1 µs/div | undershoot as small as possible and well inside Q2 (−30 V) and the ADC pin limit (PA2 divider 135 kΩ) | |
| 6.9 | VBUS ripple at the carrier, AC-coupled | TP9 | record Vpp and the charger's behaviour (no OCP trip, no hard reset) | |
| 6.10 | VH ripple at the carrier; check against ΔV ≈ I_pk·D(1−D)/(f·C) | TP6 | use C_eff from 6.4 (the planning figure of 0.24 V assumed 330 µF; with the real ≈ 120–190 µF expect proportionally more); look for ringing (ceramic bank has no ESR damping) | |
| 6.11 | Average input current at full duty and VBUS minimum | USB meter, scope | I_avg ≤ the contract (3 A); VH minimum ≥ 80 % of the contract (E05 threshold is 70 %, IL_VH window 80–115 %) | |
| 6.12 | Voltage drops at full load: VBUS to VH (Q3 + copper), VH to OUT (Q2 + copper) | DMM at TP9, TP6, TP5 | Q3 ≈ I × 9 mΩ plus copper, tens of mV; Q2 similar | |
| 6.13 | **Heating:** Q2, Q3, R15, L2, J1 pads, J3 and the VH copper after 5 min at full power | thermal camera / thermocouple | ΔT < 40 K on the FETs *(est. limit)*; J3 is the 500 mA-class jack that decision 4 worries about: measure its temperature and the voltage across its contact | |
| 6.14 | **T_CH1 and 3V3 while the heater runs** (carrier pickup): zoom into the measurement hole | TP3, TP1 | T_CH1 flat inside the hole; 3V3 ripple at 10 kHz recorded (3V3 is the ADC reference) | |
| 6.15 | E09 stimulus: with the heater off, feed OUT_CH1 from VH through ~1 kΩ | TP5, `adc` | OUT_SENSE reads high, firmware latches E09 and opens Q3 | |
| 6.16 | VH collapse with a weak charger or a lowered PSU limit | TP6, TP9 | E05 / Q3 opens, heater stops | |

## Gate 7: first real heat (attended, tip in a holder)

| # | Measure | Expected | Result |
|---|---|---|---|
| 7.1 | Cold tip: T_CH1, NTC and the displayed temperature at room temperature | within ~3 K of the reference thermometer | |
| 7.2 | Real tip resistance: OUT_CH1 current and voltage at low duty | about 2.0–2.5 Ω (the planning range); the firmware's duty cap assumes 2.0 Ω | |
| 7.3 | Undershoot at turn-off with the real tip (6.8 again) | | |
| 7.4 | Tip temperature with the K-type probe at 150, 250, 350 °C setpoints vs. display | error and overshoot recorded; settles without oscillation | |
| 7.5 | Thermocouple at the hot tip: T_CH1 rises ~10 µV/K × 392.7 ≈ 3.9 mV/K | no clipping up to the highest setpoint (full scale 8.40 mV above cold junction) | |
| 7.6 | Hole timing with a hot tip; no bursts of noise in T_CH1 | | |
| 7.7 | Remove the tip while hot and while idle ("NO TIP"), re-insert | heater off within one frame, no stuck output | |
| 7.8 | Power consumption at standby / at full heat, charger temperature | | |

---

## Observations from reading the netlist (worth watching, not conclusions)

1. **No hardware over-temperature cutoff on this build** (R41/R42 not fitted, JP2 open). The firmware note that CMP_TH = 1.65 V is too low only matters if you fit them later (R41/R42 are both 100 kΩ on the board).
2. **No flyback/clamp diode at OUT_CH1** (see 6.8).
3. **Q3 is wired source = VBUS, drain = VH**, so its body diode lets the bank feed VBUS. That is what 5.7 and 5.8 measure.
4. **C4/C5 are 25 V parts**, Q2/Q3 are 30 V: fine at the 12 V ceiling, but this is why 5.4 matters on hot-plug and why 20 V stays locked out.
5. **J2 pin 6 is unconnected**: the console only works on J4, and J4 pin 1 is 3V3, so connect only GND/TX/RX.
6. **J1 shield is wired through one pad and 1 MΩ (R20) to GND**; ESD behaviour is untested.
