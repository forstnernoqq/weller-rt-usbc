# WRT board v2 — design notes for the next run

Status: **proposal, rev 2**, 2026-11-18. Supersedes `board_spin_notes.md` (the v1.1 list, kept as history); rev 1 of this file is kept as `board_spin_v2_rev1.md`.
Rev 2 is rev 1 reviewed after the **MCU decision (CH32X035G8U6)** and checked against the CH32X035 datasheet V2.2 (2026-06), JLCPCB's fee and capability pages
(fee table dated 2026-10-22) and JLC's parts data (2026-11-18). Planned: **5 boards, JLCPCB Economic PCBA** (JLC places the SMT parts on the top side; OLED connector
and buttons by hand). Reference designators refer to `pcb/WRT_v1.kicad_pcb` unless marked *new*. Anything marked *(verify)* is an estimate that has not been simulated,
measured or checked against a datasheet. Companions: `../bom/WRT_v2_BOM_and_cost.md`, `../bom/WRT_v2_BOM_JLC.csv`, `../bom/WRT_v2_BOM_detail.csv`.

## Review summary (read first)

**Corrections to rev 1**

| Where | Rev 1 said | Now |
|---|---|---|
| §3.1 table | 12 V / 2.5 Ω → 29 W | **36 W** (P = V · I_avg = 12 V · 3 A, as the text under the table says) |
| §2 | "F7P6 has 48 KB flash, confirm" | all CH32X035 variants list 62 KB flash / 20 KB SRAM (datasheet V2.2 table) |
| §2 | debug "WCH-LinkE (single-wire)" | **2-wire SDI** (SWDIO = PC18, SWCLK = PC19); the QFN28 has **no NRST pin** |
| §7 | J3 "through-hole PJ-313D" | **SMD** (v1.0 footprint is SMD, JLC C668608 is SMD too); v2 uses your own old jack, hand-fitted |
| §7 | single-sided SMT as a cost preference | **mandatory**: a 50 × 12 mm board only qualifies for Economic PCBA, which places the top side only |
| §3.2 | capacitor ripple 1.8 A rms | that is the 9 V case; **12 V / 2.2 Ω gives ≈ 2.7 A rms** |
| §3.3 | Q3 gate network R8 10 k / R26 100 k / C38 100 n | the divider R26/(R8+R26) leaves V_GS ≈ −0.09·V: **Q3 would never turn on**. Now **R8 47 k / R26 10 k / C38 470 n** (V_GS ≈ −0.82·V, inrush ≈ 0.3 A, ramp ≈ 7 ms at 12 V); found while drawing the schematic |
| §3.4 | R15 1 kΩ "0603/0805" | 12 V² / 1 kΩ = **144 mW**: an 0805 (125 mW) is too small, use 1206 |
| §3.3 | spare half of DMN65D8LDW as Q3 driver | DMN65D8LDW has **2 pcs in stock** at JLC: use two SOT-23 2N7002K |
| §6 | show the buck-enable fix; D3 | EN may be **tied to VIN** (TI datasheet); **D3 is not needed** (TPS560430 is synchronous) |
| §6 | stale `I2C2` / `TIM14_CH1` / `ADC_IN10` labels, PA14/BOOT0 | STM32 items: gone with the STM32; the CH32 equivalent is §2.2 trap 2 |

**New findings from the CH32X035 datasheet** (details and actions in §2.2)
1. The **CC pins are only rated VDD + 0.3 V** and, as on WCH's own EVT board, take external 5.1 kΩ Rd resistors; the datasheet offers the CH211 chip for 28 V tolerance.
2. **PC17 is the ROM-bootloader entry pin** (high at power-up = bootloader). It is also USB D+, and v2 now wires USB data: a charger that biases D+ could trigger the bootloader. Keep the pull-down, test your chargers.
3. On the QFN28, **I2C exists only as a remap onto PC16–PC19** (USB D−/D+, SWD), and **I2C and ADC channels 3/7 do not work on parts of some lots**. Use software I2C; keep PA3/PA7 off analog signals.
4. The **ADC reference is VDD** (no VREF pin): 3V3 quality goes 1:1 into the temperature reading.
5. QFN28 = **0.4 mm pitch** (v1.0's STM32 footprint is 0.5 mm): new footprint, exactly at JLC's pitch limit.
6. Only **1 comparator** on this package; its output cannot drive a break input internally.

**Cost (details in the BOM file):** with the USB-C 16P and a 47 µF bank hand-fitted, the order (ex shipping and OLED) is **about €91 for 5 boards at a $35 PCB** (VAT and duty included, 1 EUR = $1.10),
€118 at a $60 PCB. The €100 target holds while the 5-board 6-layer PCB quote is below ≈ $44; 4 extended types = $12.3/order, JLC invoice excluding the PCB ≈ $41.

**Home inventory and your notes (BOM file §6, §8):** TPS62932 (buck), 4.7 µH 2520 inductor, old jacks, USBLC6 and 3 × 4 mm buttons are hand-fitted from stock; the 16-pin USB-C is hand-fitted from your stock; P-FET is now the DMP3017SFG-TP; 6-layer it is (no OSP with assembly).
Your CH32X035F8U chips are for the pre-fab bring-up (not for the board), the CH224K stays plan B.

## 0. Decisions to take before drawing

| # | Decision | Status / recommendation |
|---|---|---|
| 1 | MCU | **Decided: CH32X035G8U6** (QFN28). STM32G031 + CH224K (v1.0) stays the fallback. Option: G8R6 (QSOP28, C49118551, 693 in stock) has 0.635 mm pitch, NRST and 3 comparators but is 9.9 × 6 mm and has no free I2C pins either; the pin plan below is for the G8U6 |
| 2 | CC protection | **Recommend: Rd + 5 V TVS only** (what WCH's reference board does); a VBUS-to-CC short at the connector would likely kill the MCU. Alternative: CH211 (C49438114, $0.17, extended, I2C-controlled). Revisit for any 20 V / EPR variant |
| 3 | Heater power stage | Fast PWM + bulk capacitance + soft-started series switch (§3). Verify with a scope on v1.0 first |
| 4 | Jack J3 | Your **old 3.5 mm jacks**, hand-fitted. JLC lists the PJ-313D at 30 V / 500 mA; the heater path is ≈ 3.5 A rms. Test your jack with the dummy load and a thermocouple on it before the first real heat. Keep a footprint option for a different connector |
| 5 | Display | Keep the 0.49" 64×32; footprint from the real flex drawing (§5) |
| 6 | Layers | **Decided: 6-layer, ENIG** (4-layer rejected for layout reasons). OSP is not offered with JLC assembly, so the cheap bare-board OSP offer does not apply; take the real 6-layer quote (each $10 of PCB price = $2.4 per board) |
| 7 | Quantity | **Recommend 10 instead of 5**: about +$35 for 5 more boards at a $45 PCB (the fixed costs are already paid). 6-layer Economic PCBA lists 2–30 pcs |
| 8 | Assembly | **Economic PCBA, top side only** (§7). Bottom side = OLED connector and 3 buttons, hand-fitted |
| 9 | Home parts / assembly time | **Hand-fitted from your stock: USB-C 16P, 47 µF 1210 bank (4–6), TPS62932 (buck), L2 (4.7 µH 2520), J3 (jack), U6 (USBLC6), 3 buttons**; everything else placed by JLC. About 15 items and 30–40 min per board *(estimate; you allow 1 h)*; each item and what it saves is in the BOM file §3 |
| 10 | USB data | **Decided: 16-pin Type-C with D+/D− to the MCU** (PC16/PC17, §2.2 trap 2): USB firmware update without the Tag-Connect; BOOT-pin test with your chargers is a must |

## 1. What v1.0 bring-up showed (2026-11-17)

| Finding | Consequence |
|---|---|
| The assembled OLED is a **0.49" 64×32** panel (columns 32..95); the 0.69" 96×16 footprint/FPC pitch does not match it | Redo the footprint from the real panel |
| **U4 (AT24CS02) is not assembled**; settings now live in the MCU flash | Remove U4 |
| With no tip the thermocouple input floats (U5 + node: only R10); E01 latched once | Define the open-input state in hardware |
| Cold tip reads ~30 °C: the cold-junction estimate is the MCU die temperature | Real cold-junction sensor at the jack |
| ~100 °C water read 75 °C with the 16 µV/K guess (real ≈ 10 µV/K, probably non-linear) | Firmware/calibration; keep the front end quiet |
| I2C1 on PA9/PA10 needs the SYSCFG remap (`PA11_RMP`/`PA12_RMP`) | Gone with the STM32; the CH32X035 has its own I2C problem (§2.2, trap 3) |
| No LED, no test points | Add them |
| OLED RES# only pulled up by R12 | RC and a GPIO reset |
| RT tip heater ≈ 2.0–2.5 Ω: 3.6–4.5 A at 9 V, 4.8–6 A at 12 V; PWM frame is 50 ms, so the charger sees the full pulse | §3 |
| U3 EN pin is unconnected on the PCB (bodge wire on the built board) | Tie EN to VIN in the v2 schematic (§6) |
| Heater stage never seen on a scope (bring-up gates 5 and 7 open) | §11 |

## 2. MCU: CH32X035G8U6 (decided)

### 2.1 What the datasheet says (V2.2)

| Item | CH32X035G8U6 |
|---|---|
| Package | QFN28, 4.0 × 4.0 mm, **0.4 mm pitch**, pad 0.2 × 0.35 mm, exposed pad 2.7 ± 0.2 mm = GND. JLC **C7437027**, 8 643 in stock, $0.54, extended |
| Core / memory | QingKe RISC-V4C (RV32IMAC), 48 MHz internal RC (±1.1 %, no crystal), **62 KB flash, 20 KB SRAM** |
| Supply | one VDD pin (pin 2), 2.0–5.5 V; **3.0–5.3 V when PD/USB is used**; 2.5 V minimum with the ADC. 4.2 mA at 48 MHz. Datasheet fig. 3-1: **4.7 µF + 100 nF at the pin**. The 3V3 buck (U3) stays |
| PD | USB PD 2.0/3.0 sink/source/DRP in hardware (BMC, CRC): **CC1 = PC14 (pin 28), CC2 = PC15 (pin 1)**. WCH sink example `EVT/EXAM/USBPD/USBPD_SNK` with the closed library `libCH32_USBPD.a` (37 KB as an archive) |
| ADC | 12-bit, ≤ 470 kS/s, 0…VDD. External channels on this package: A0–A7 = PA0–PA7, A8 = PB0, A9 = PB1, A10 = PC0, A13 = PC3, plus 1 internal. INL ±4 typ / ±20 LSB max (at 5 V), no oversampler, R_AIN ≲ 6 kΩ at 8 MHz |
| Op-amps | 2 OPA, **offset ±3 mV typ / ±10 mV max**: unusable for the thermocouple (1 mV ≈ 60–100 K) → **keep the external OPA376** |
| Comparator | **1 comparator (CMP1)** on this package: + = PA0 (or PC19), − = PC3, output PA1 or internally to TIM2 capture channels 1–3; offset ±5 / ±18 mV, hysteresis ±24 mV, 15–50 ns |
| Timers | TIM1 and TIM2: 16-bit advanced (4 channels, 3 complementary, **break input**); TIM3: 2 channels; IWDG, WWDG |
| Debug | 2-wire SDI: SWDIO = PC18 (pin 25), SWCLK = PC19 (pin 24); on after reset, firmware may switch it off. **No NRST pin** |
| Other | 4 USART, SPI, I2C (see below), USB FS, PIOC, 27 GPIO, ±8 mA per pin recommended |

### 2.2 Traps on the QFN28 and what to do

1. **CC pins.** Absolute maximum for I/O pins is VDD + 0.3 V (datasheet §3.2); the datasheet offers the CH211 for 28 V CC tolerance and a switchable Rd (datasheet §1.4.18), and WCH's own EVT board
   (`EVT/PUB/CH32X035SCH.pdf`) wires CC1/CC2 straight to the MCU with **5.1 kΩ to GND on each**. I read that as: the bare pins need external Rd and are not high-voltage pins *(inference)*.
   → R6/R7 = 5.1 kΩ, D1/D2 = 5 V bidirectional TVS (ESD only; v1.0's 6.8 V zeners clamp above the pin's rating). A sustained VBUS-to-CC fault is not covered (decision 2).
2. **PC17 = BOOT detect** (datasheet §2.2, table note 8: PC17 high at power-up → ROM bootloader) and USB D+. With the 16-pin Type-C **D+/D− go to PC17/PC16** (USBLC6 ESD): this gives USB updates with `wchisp`
   (and optionally a USB device in firmware), but a charger or hub that biases D+ (BC1.2 / Apple-style dividers) at power-up would drop the board into the bootloader. → Keep the **10 kΩ pull-down on PC17**, a **series 0 Ω footprint** in the D+ line as an escape, and **test with every charger you own**; a BOOT pad pair (PC17 → 3V3) forces the bootloader on purpose *(verify)*. Never put an I2C pull-up on PC17.
3. **I2C.** On the QFN28 the I2C pins exist only as remaps on PC16–PC19 (USB DP/DM, SWD); PC16 additionally needs an external pull-up (table note 9) and PC17 is the BOOT pin. Separately, **I2C and
   ADC channels 3, 7, 11, 15 are not functional on parts whose lot number has a 0 as 5th digit from the end** (datasheet §1.4.16 and table note 3). → **Software I2C** on two free pins (§8):
   the SSD1306 64×32 frame is 256 bytes ≈ 6 ms at 400 kHz, sent in chunks outside the ADC window *(verify)*. No analog signal on PA3/PA7. Check the lot marking on the parts you receive.
4. **ADC reference = VDD** (no VREF pin). 4.7 µF + 100 nF at pin 2 as in the datasheet, buck switching node and inductor away from the MCU and the amplifier (§4),
   VREFINT (1.2 V, 1.16–1.24 V; no factory calibration value is documented) sampled every frame for the ratio; the absolute value is absorbed by the gain calibration.
5. **No NRST.** The probe cannot connect under reset; SDI is on after reset. → Do not disable SDI before a start-up delay (≈ 2 s), power-cycling is the recovery. Tag-Connect pin 3 stays unconnected.
6. **PB1/PB5 are bonded on pin 16** ("never configure both as outputs"): pin 16 is used as TIM1 break input only (§8). **CMP1 cannot feed a break input directly**: if the hardware over-temperature cutoff is built,
   route C1O (PA1) to the break pin with a trace (*verify in the reference manual*).
7. **0.4 mm pitch.** New footprint, not v1.0's: the KiCad library has `Package_DFN_QFN:QFN-28-1EP_4x4mm_P0.4mm_EP2.4x2.4mm` as a starting point (WCH's exposed pad is 2.7 ± 0.2 mm; pad 0.2 × 0.35 mm).
   JLC's Economic limit is exactly 0.4 mm: no via in the exposed pad unless filled/tented, keep the mask opening per JLC's rules, look at the stencil/paste preview.

### 2.3 What leaves and what enters the board
- **Out:** U1 CH224K, R9, R11, R19, C2, D4, the three CFG lines and PG (R21), U4 AT24CS02, R2 + C6 (NRST), R1/R4 (SWCLK/BOOT0), D3, L4 (ferrite), the TPS560430 and its 51k/22k network.
- **In:** R6/R7 (Rd), D1/D2 (TVS on CC), U6 (USBLC6 on D+/D−), R24 (PC17 pull-down), software-I2C pins, LED, NTC, Q3 stage (§3.3), VH sense, TPS62932 network (SS, VIN and extra output capacitors), R_BIAS and filter parts (§4).

### 2.4 Firmware port
- **Port scope:** only `src/bsp` is hardware specific (about 1.5k lines): clock, GPIO, timers/ADC/DMA, UART, watchdog, interrupts/critical sections, flash store (different page/erase rules), startup/linker, **software I2C**.
  Logic, simulator and tests carry over. No hardware oversampler: software sum with DMA (a 64–128 sample burst takes ≈ 0.2–0.4 ms at ~350 kS/s *(verify)*).
- **PD:** the WCH library is a closed binary. Put it behind a thin `pd_port` interface so the simulator and the PD state-machine tests keep working (v1.0 tests the CH224K path in the simulator).
- **Flash budget:** v1.0 is 50.7 KB flash / 5.4 KB RAM static; removing the 96×16 UI, display variants, EEPROM and CH224K drivers should free ~8–12 KB *(estimate)*; the PD library's linked size and the RISC-V code size are
  unknown → **measure on a CH32X035 dev board before ordering the PCBs** (§11). Tight against 62 KB, not impossible.
- **Hardware cutoff (optional):** CMP1 + TIM1 break (§3.6, §8): an over-temperature cut that does not depend on firmware. Offset/hysteresis (±18 / ±24 mV at the amplifier output ≈ a few K at the tip)
  make it a safety net set ≥ 50 K above the maximum setpoint, not a regulator.

## 3. Heater power stage

### 3.1 What matters: average current at the source
R_tip = 2.0–2.5 Ω. The charger's 3 A limit is about **average** current over milliseconds. Today the frame is 50 ms with the FET on for up to 47 ms, so the
source sees the full pulse. With a fast PWM carrier and local capacitance the source sees `I_avg = D · V / R`.

| V | R | peak I | D for 3 A average | power at that D |
|---|---|---|---|---|
| 9 V | 2.2 Ω | 4.1 A | 0.73 | 27 W |
| 12 V | 2.2 Ω | 5.5 A | 0.55 | 36 W |
| 12 V | 2.5 Ω | 4.8 A | 0.63 | **36 W** |

The 3 A average limit therefore caps power at `V · 3 A` (27 W at 9 V, 36 W at 12 V). Lower voltage with PPS (6–7 V so that V/R ≤ 3 A) needs no capacitors but caps
power at about 20 W and needs a PPS source.

### 3.2 Fast PWM
- **Carrier ~10 kHz** (not 25 kHz, see 3.4), TIM1 channel 1; duty from the existing controller; the **measurement hole stays once per 50 ms frame**: output forced off ≥ 600 µs, then the
  ADC burst (unchanged logic).
- **Ripple at the capacitor:** `ΔV ≈ I_pk · D(1−D) / (f · C)`: 4.1 A, D = 0.73, 10 kHz, 330 µF → ≈ 0.24 V (220 µF: 0.37 V). Capacitor RMS current `√(I_rms² − I_avg²)`:
  **1.8 A at 9 V, ≈ 2.7 A at 12 V / 2.2 Ω** (some of it is taken by the cable). Pick a bank rated **≥ 3 A rms at 100 kHz**, or two capacitors in parallel.
- **Heater supply capacitance (height matters): 4–6 × 47 µF / 50 V X5R 1210 from your stock, hand-fitted, + 2 × 10 µF ceramic at the FET.** 2.5 mm high instead of the 7.7 mm polymer can. 50 V X5R keeps roughly 60–70 % at 12 V, so 4 parts ≈ 120 µF *(verify with the part's DC-bias curve)*;
  leave pads for 5–6. No polarity or ripple-rating question, but also no ESR damping: with cable inductance and low-ESR ceramics watch VH for ringing on the scope (Q3 keeps the bank off the connector during attach). Ceramic 10 µF/25 V parts give only ~4 µF at 12 V.
  Polymer fallback if ringing is a problem and height allows: 220 µF / 25 V (C5246541, 7.7 mm tall, ripple rating unchecked), a JLC extended part (+$3.9/order).

### 3.3 USB inrush: soft-started series switch Q3
The Type-C/PD specs limit the bulk capacitance a sink may present on VBUS (order of 10 µF at attach; more only after the contract and with inrush control — check the
current spec text). So the big capacitor must sit **behind a slew-controlled switch**.

```
VBUS ──┬──────────────► 3V3 buck (TPS62932)               connector side: C4/C5 2×10 µF only
       │
       └─ Q3 (P-FET, source=VBUS) ─► VH ──┬─ 4–6 × 47 µF + 2×10 µF ─┐
            gate: R8 47k to VBUS          │                    └──► Q2 (heater FET) ──► OUT_CH1 (jack)
            R26 10k + Q4 (NMOS) to GND   └─ VH sense divider        gate: R15 1k to VH (not VBUS), Q1 pulls it down
            C38 470 nF (gate–drain)
```
- **Slew control** (Miller capacitor): with Q4 on, `I_g ≈ (V − V_plateau)/R26 − V_plateau/R8` and V_plateau ≈ 3 V, so `inrush ≈ C_load · I_g / C38` and the ramp takes ≈ `V · C38 / I_g`.
  **R8 47 k / R26 10 k / C38 470 n:** I_g ≈ 0.85 mA at 12 V → ≈ 0.3 A into ~190 µF nominal and a ramp of ≈ 7 ms; at 9 V ≈ 0.3 A, at 5 V ≈ 0.1 A. The gate level with Q4 on is `V · R26/(R8+R26)` = 0.18·V, i.e. V_GS ≈ −0.82·V (−4.1 V at 5 V, −9.9 V at 12 V; the plan's first values, 10 k / 100 k, gave only −0.09·V and would not have switched Q3 on).
  Switch-off is through R8 against C38: τ ≈ 47 k · 470 n ≈ 22 ms, so **Q3 is a slow second switch (tens of ms), not a fast interlock**. The same Miller action softens the bank charge at attach even with Q4 off *(all values: verify by simulation or on the bench)*.
- **Q4 (new)** is a 2N7002K (gate from an MCU enable pin, R27 100k pull-down): two discrete SOT-23 NMOS (Q1 for Q2's gate, Q4 for Q3's gate) replace the dual DMN65D8LDW, which has 2 pcs left at JLC.
  Both default **off** after reset or a hung MCU (R25, R27 pull-downs; R8 keeps Q3 off).
- **Safety bonus:** Q3 is a second, independent series switch: if Q2 fails short, opening Q3 still stops the heater. The firmware gets one more interlock (`Q3 enabled`
  only with PD good, no fault, heater requested; remember Q3 opens in tens of ms) and a stuck-FET check using the OUT/VH sense dividers.
- Gate clamp (12 V zener, gate to source) only if a 20 V contract is ever allowed (SiS443DN gate limit ±20 V).
- **P-FET: DMP3017SFG-TP** (C49452329, $0.20): −30 V (enough for the 12 V ceiling), 9 mΩ at −10 V, 30 nC at −4.5 V, C_iss 3.4 nF, 415 in stock; **PDFN 3×3 land pattern**, check the datasheet for the gate rating (JLC lists ±20 V for the sister part) and SOA. Backups: DMP3017SFGQ-MS (C51908841, 975 in stock)
  and SiS443DN-T1-GE3 (C142539, $1.16, −40 V, ±20 V gate, 11.7 mΩ, Qg 41.5 nC, PowerPAK 1212: a different footprint).

### 3.4 Gate drive of Q2: the part that decides the PWM frequency
Today: PA6 → R14 33 Ω → Q1A (NMOS) pulls Q2's gate down (fast); **turn-off is through R15 = 10 kΩ** pulling the gate up: with C_iss ≈ 4.4 nF that is τ = 44 µs, **too slow for a kHz carrier**
(period 100 µs). A weak drive also means high switching loss: `P ≈ ½ · V · I · t_sw · f` (12 V, 4.5 A, ≈ 2.5 µs overlap, 10 kHz ≈ 0.7 W *(verify)*).
- **Update 2026-12-17: R15 = 470 Ω (C4502) and a 20 kHz carrier**, tested on one board; with 1 kΩ stay at 10 kHz. The calculation below is for the original 1 kΩ.
- Start with **R15 = 1 kΩ**: τ = 4.4 µs, about 12 mA static at 12 V = **144 mW → 1206, not 0805** (BOM has C4410). R15 and C21 reference **VH** (Q2's source), not VBUS.
- If the loss is still too high: an active pull-up (small PNP speed-up) or a gate-driver stage. Decide with a measurement of the gate waveform: add a test pad on the gate node.
- Q1/Q4 are 2N7002K (JLC listing: 0.9 Ω at 10 V, 1.1 Ω at 4.5 V, a little more at the MCU's 3.3 V): fine for 12 mA. The L2N7002DW1T1G from your stock is an *extended* part at JLC and gains nothing. Recheck Rds(on) and Qg of the P-FET at your actual V_GS *(verify)*.

### 3.5 Filtering between VBUS and the FET
- Connector side: keep 2 × 10 µF (C4/C5). Heater side: the VH capacitor bank behind Q3.
- A series inductor between them (2.2 µH, Isat > 6 A) would reduce ripple at the charger but forms an LC with the bank (f0 ≈ 6 kHz) right next to the PWM frequency; it
  needs damping (an electrolytic leg or an RC damper). **Do not add it on spec**; add a footprint (0 Ω jumper) only if the scope on VBUS shows the charger objecting.
- A ferrite bead does nothing useful at these currents/frequencies.

### 3.6 Firmware for the stage
Carrier PWM on TIM1 with a periodic measurement hole; duty cap `D ≤ I_src_max · R / V` (R from the tip profile or a measurement); soft-start of the duty after the hole; Q3 enable
sequencing (off until PD good); OUT/VH sense checks (stuck-on, open heater); optional break input from CMP1 (§8); the heater-timing structure in `heater.c`/`tim_frame.c` changes, so this is
safety-relevant code (full test suite, dummy-load checklist again).

## 4. Analog front end (U5 OPA376, gain 1 + R16/R17)
Today: `IN_CH1 — R10 3k3 — U5(+)`, output `T_CH1` straight to the MCU, no capacitors, no bias, gain 403.

| Part | Value | Why |
|---|---|---|
| **R_BIAS**, U5(+) to +3.3VA | **3 × 10 MΩ in series (30 MΩ, basic 0603)** (22–47 M, *verify*) | Open input saturates high → "NO TIP". Adds a stable offset `3.3 V · R10 / R_BIAS` ≈ 0.36 mV so a tip slightly colder than the cold-junction estimate does not clip at 0 V; zero calibration removes it. A single 33 MΩ part is an extended part (+$3.07). Keep the pads clean. |
| **C_IN**, U5(+) to GND | **10 nF** | RC with R10: 4.8 kHz; the tip wires run along the heater and pick up PWM edges. With a **10 kHz carrier** the filter must also reject the carrier: measure, and sample only in the hole. |
| **R16 / R17** | **47k / 120 Ω** (both basic) | gain 1 + 47k/120 = **392.7** (v1.0: 403.5 with 33k/82 Ω; 82 Ω is an extended part). Full scale 3.3 V / 392.7 = 8.40 mV. The firmware gain constant changes. |
| **C_F** across R16 | **470 pF** (preferred part) | Noise at gain 393: τ = 47 kΩ · 470 pF = 22 µs. 1 nF would make τ = 47 µs and, together with the input pole, too slow (see below). |
| **C_ADC** at the MCU pin | 1 nF *(optional)* | ADC sampling kickback. |
| **3.3VA filter** | 10 Ω + 10 µF instead of the ferrite bead | OPA376 draws < 1 mA (≈ 8 mV drop); the bead is an extended part. |

Settling: the burst starts ≥ 600 µs after the output is off. Two poles are in series (input R10·C_IN = 33 µs, feedback 22 µs), so the settling is about 7 · (33 + 22) µs ≈ 390 µs: it fits. (Rev 1 counted only the
feedback pole; with 1 nF the sum would be ≈ 560 µs, too close to 600 µs.)
**Cold junction:** 10 kΩ NTC (NTCG163JX103DT1S, B3435, C524452) + 10 kΩ reference resistor, divider from **+3V3 (the ADC reference, so the ratio does not depend on VDD)**, 100 nF at the pin,
placed at the J3 thermocouple pins, away from Q2/Q3, the buck and the MCU.
**ADC resolution:** 3.3 V / 4096 / 393 ≈ 2 µV per LSB at the tip input (≈ 0.1–0.2 K); INL up to ±20 LSB → the multi-point calibration matters more than oversampling.

## 5. Display
- Choose the panel first; measure the flex (pitch, pin count, thickness) and use a **ZIF FPC connector** that matches it: no soldering of the flex, you insert it. BOM carries a 14-pin 0.5 mm bottom-contact
  connector (C262663) as a placeholder **(pitch not verified)**. Alternative: a module with a 2.54 mm / 4-pad I2C header.
- Keeping the **0.49" 64×32** needs no firmware change (variant 3 + 64×32 UI exist).
- **RES#:** 100 nF to GND (RC reset with R12) **and** a GPIO (PB12), so the firmware can reset a stuck panel. IREF R13 = **510k** (preferred part; the panel reference circuit probably says 560k, the contrast register
  absorbs the 10 %). **VCC/VCOMH capacitors 2.2 µF ≥ 16 V** (these pins sit at ~7.5 V; the basic 0402 2.2 µF is only 6.3 V). Check the panel datasheet.
- Fix the footprint/symbol naming (symbol says 0.49", layout says 0.69"). Software I2C pull-ups R3/R5 4.7 kΩ stay.

## 6. Other changes
- **Remove U4 (AT24CS02)**, the CH224K block (§2.3) and D3; the I2C bus is only the display. The firmware falls back to the flash store.
- **Status LED** (red 0603, 470 Ω, GPIO PA6) and **test pads**: +3V3, GND, T_CH1, FET_CH1 (gate), OUT_CH1, VH, SCL, SDA; J4 (UART) as pads or a 1.27 mm header; keep Tag-Connect J2:
  1 3V3, 2 SWDIO, 4 SWCLK, 5 GND, **6 = UART TX** (your WCH-LinkE/TC2030 adapter's default for pin 6 is TGT_TXD, so the console comes out of the same cable), 3 unconnected (no NRST).
- **PC17/BOOT:** R24 10 kΩ pull-down stays (replaces R1 and R4); BOOT pad pair PC17 → 3V3.
- **OUT/VH sense:** 120 kΩ over 15 kΩ from OUT_CH1 and from VH to ADC pins (20 V → 2.2 V), 100 nF each.
- **Buck: TPS62932DRLR (your stock), hand-fitted.** 3.8–30 V in, 2 A, synchronous. Design values from its datasheet: RT floating (500 kHz), SS capacitor ≥ 6.8 nF (10 nF), FB 0.8 V with 47k/15k (3.31 V), 100 nF at VIN, EN floating or tied to VIN,
  **≥ 15 µF effective** output capacitance (3 × 10 µF 0603 at 3.3 V), L2 = **4.7 µH, 2520 (2.5×2.0×1.2 mm), Isat 0.92 A, Irated ≈ 0.75 A, from your stock**, on the KiCad `L_1008_2520Metric_Pad1.43x2.20mm_HandSolder` footprint (4.7 µH is the datasheet's typical value). The ~30 mA load does not set the inductor current: at light load every PFM burst peaks at IPEAK_MIN (0.53 A typ.) plus about 0.1 A of comparator-delay overshoot at 12 V, so Isat ≳ 0.8–1 A is what is needed; the datasheet's 'Isat ≥ high-side limit (2.8–4 A)' only protects against a hard short on 3V3 and is accepted here (the 2–3 A valley limit still catches it). The CD32 6.8 µH (1.05 A) is the backup. **Catch:** at light load the TPS62932 runs **PFM with spread spectrum** (variable-frequency bursts, larger ripple), unlike v1.0's 2.1 MHz forced-PWM TPS560430, and 3V3 is the ADC reference:
  scope the 3V3 rail and `T_CH1` with the heater idle; if it shows, add a preload or fall back to the TPS560430 (different footprint: decide before layout).
- **Jack J3:** your old 3.5 mm jacks, hand-fitted (check the land pattern against the v1.0 footprint); decision 4 (500 mA class rating vs ≈ 3.5 A rms) applies to them too.
- **USB-C J1: 16-pin with data**, your own parts, hand-fitted (JLC equivalent TYPE-C-31-M-12, C165948; 12 fine-pitch pins + 4 shell legs). D+/D− → PC17/PC16 through U6 (USBLC6-2SC6, pin 5 to VBUS); tie the A6/B6 (D+) and A7/B7 (D−) pins together on the PCB. Details and the BOOT trap in §2.2 trap 2.
- Schematic housekeeping: new MCU sheet with the datasheet pin functions on the labels, note the PB1/PB5 bond, no stale labels, do not carry `WRT_v1.xml` or `.kicad_sch-bak` into the v2 project.

## 7. JLCPCB assembly plan
*Prices, stock and fees change: re-check JLC's pages and the BOM tool at order time. Everything below was read on 2026-11-18.*

- **Order type: Economic PCBA** — the only option for this board (Standard PCBA needs single boards of at least 70 × 70 mm). Limits (JLC capability page): 2/4/6 layers, 0.8–1.6 mm,
  10 × 10 to 470 × 500 mm, 2–50 pcs, **single-sided placement**, minimum part 0402, **minimum IC pitch 0.4 mm**, fiducials and rails not required, standard stack-ups only, delivered as single boards or a mouse-bite panel.
- **Fees (table of 2026-10-22):** setup $8.18, stencil $1.53, $0.0016 per SMT joint, **$3.07 per distinct extended part**; basic parts free; *preferred* extended parts exempt from the loading fee in Economic PCBA;
  X-ray $1.64/pc for QFN/BGA (the capability page says "only certain parts such as BGA": may or may not be charged). Hand soldering ($3.58 + $0.0164/joint) is not used.
- **Extended-part budget:** the baseline BOM has **4 extended types** (MCU, OPA376, P-FET, NTC = $12.3/order, $2.5/board). Substitutions already made to stay basic or free:
  47k/120 Ω gain pair, 3 × 10 MΩ bias, 510k IREF, two 2N7002K, 10 Ω instead of a ferrite, TVS, 120k and 470 pF as preferred parts; USB-C, bulk bank, buck, inductor, jack and USB ESD hand-fitted from stock. Standardise values (4k7, 10k, 100n, 1n share parts).
- **Single-sided SMT:** every JLC-placed part on the **top** side. v1.0 has parts on both sides (U1, U4, U5, R9, R10, R16, R17, C1, C2, C3, C7, C10, C12, C17, C19, C32, D4, J4, J5, SW1–SW3 on the bottom). v2: the bottom side
  carries the FPC connector and the 3 tactile switches only (hand-soldered), nothing else — which also moves U5, R10, R16, R17 and the other analog parts to the top: re-plan the amplifier placement.
- **Library parts:** add an `LCSC` field to every symbol so the BOM can be exported straight (BOM file: 74 parts, 34 lines). Footprints without parts (Tag-Connect J2, J4 pads, test pads) stay off the BOM; **L2, SW1–SW3, J5 and the OLED are hand-fitted:
  mark them DNP / exclude from the position file** so JLC's BOM and CPL match.
- **Critical parts, stock 2026-11-18:** MCU 8 643; OPA376 12 811; DMP3017SFG-TP **415** (backup DMP3017SFGQ-MS 975); NTC 7 228. DMN65D8LDW: 2 (not usable).
- **PCB:** standard JLC stack-up (v1.0's looks like JLC06161H-3313: check); **6-layer, ENIG** (JLC's assembly table lists only HASL/ENIG; **OSP is not offered with assembly**, so a cheap bare-board OSP offer cannot be combined with the assembly); QFN/thermal pad: follow JLC's stencil rules, no unfilled vias in the pad.
- **Orientation:** pin-1 marks in the silkscreen, check the CPL rotations in JLC's preview (QFN28, SOT-23-6, SC-70-5, PDFN 3×3, LED are the usual surprises). The USB-C 16P, the 47 µF 1210 bank, the buck, L2, J3 and U6 are hand-fitted: mark them DNP.
- **Hand-fitted (from your stock unless noted):** U3 TPS62932 (SOT-583), L2 (4.7 µH 2520), J3 (jack), U6 USBLC6, 3 buttons, J5 FPC connector (buy) and the OLED (buy), optional J4 header, a possible bodge. About 15–20 min per board *(estimate)*;
  mark them DNP / exclude from the position file. Home parts cannot go through JLC's Economic line unless consigned (shipped to their Hong Kong warehouse, deposit, ≥ $10 handling, extra days): not worth it.
- **Shipping to Austria:** EU rules since 2026-07: 20 % VAT, a flat €3 duty per HS code (≤ €150 parcels) and, from 2026-11-01, €2 handling per line; choose DDP at checkout.

## 8. Pin plan (CH32X035G8U6, QFN28)
Chosen from the datasheet's default functions where possible (no remaps); *(verify in the reference manual)*.

| Function | Pin (GPIO) | Why |
|---|---|---|
| CC1 / CC2 | 28 (PC14) / 1 (PC15) | fixed PD pins, adjacent at one corner of the package (turn that corner toward J1); Rd + TVS |
| SWDIO / SWCLK | 25 (PC18) / 24 (PC19) | fixed SDI; Tag-Connect only, no other load |
| T_CH1 (amplifier out) | 5 (PA0, ADC0, CMP1 +) | not ADC ch 3/7; comparator input for the optional cutoff |
| OUT_CH1 sense | 7 (PA2, ADC2) | |
| VH sense | 9 (PA4, ADC4) | |
| NTC | 10 (PA5, ADC5) | the NTC sits at J3, away from the heat: keep its trace short and away from Q2/Q3 |
| Heater PWM | 20 (PB9, TIM1_CH1) | default alternate function, far from the analog pins |
| Hardware cutoff (optional) | PA1 (pin 6, C1O) → trace → pin 16 (PB5 = T1BK); threshold on PC3 (pin 4, C1N0) | TIM1 break; leave PB1 unconfigured (bonded) |
| Q3 enable | 13 (PB0) → Q4 gate | |
| Software I2C | 14 (PB3) SDA, 15 (PB4) SCL | avoids PC16–PC19 and the lot-dependent I2C block |
| OLED RES# | 23 (PB12) | |
| Buttons | 17, 18, 19 (PB6, PB7, PB8) | |
| UART console (J4 and Tag-Connect pin 6) | 21 (PB10, TX1), 22 (PB11, RX1) | default alternate functions |
| LED | 11 (PA6) | |
| USB data (J1 16-pin) | 26 (PC16) D−, 27 (PC17) D+ via USBLC6 (U6); PC17: 10 kΩ pull-down; BOOT pad pair PC17 → 3V3 (forces the ROM bootloader); series 0 Ω footprint in the D+ line | PC17 high at power-up = bootloader: see §2.2 trap 2 |
| Spare | 8 (PA3), 12 (PA7), 3 (PC0) | PA3/PA7: digital only |

## 9. Firmware work for v2
1. `BOARD_REV` switch in `src/bsp/board.h` so v1.0 keeps building; new BSP for the CH32X035 (§2.4): clock, GPIO, TIM1 PWM + break, ADC + DMA sum, UART, IWDG, flash store, **software I2C**.
2. PD through the WCH sink library behind a thin interface (9 V / 12 V only; `PD_MAX_MV` 12 V stays; 20 V locked out).
3. Carrier PWM + measurement hole, duty cap by source current, soft duty ramp (§3.6).
4. Q3 enable interlock and OUT/VH sense checks (stuck-on, open heater).
5. Cold junction from the NTC (Steinhart–Hart or a small table) with the existing `cal cj`; amplifier gain constant 392.7.
6. OLED reset GPIO, LED patterns, treat an open thermocouple (saturated input) as `NO TIP`.
7. Remove the 96×16 UI, display variants, geometry commands, the EEPROM driver and the CH224K driver.

## 10. Not changing
12 V PD ceiling, Tag-Connect, button circuits, the flash store, the heater-safety rules, 50 × 12 mm outline. The 20 V option stays locked out. (The buck is now the TPS62932, see §6.)

## 11. Before sending to fab
- [ ] **CH32X035 dev-board bring-up** (any board with the same die, e.g. your 10 × CH32X035F8U QFN-20 on a breakout: CC1/CC2 = pins 19/20, SWDIO/SWCLK = 14/16, no comparator): PD sink at 9 V and 12 V with your own chargers/cables
      using WCH's `USBPD_SNK`, flash size with the PD library linked, TIM1 PWM + ADC burst on the dummy load, software-I2C OLED, check the lot marking (5th digit from the end ≠ 0; your sheet says the F8U chips are unmarked)
- [ ] v1.0 gates 4–7 done (thermocouple chain, dummy-load heater, PD, first heat) and the **VBUS waveform during heating** recorded with the real charger
- [ ] jack J3 (your old jacks) current/heating test with the dummy load (decision 4)
- [ ] gate-drive and carrier frequency decided from a measurement (§3.4), VH bank (4–6 × 47 µF 1210) DC-bias capacitance and ringing checked on the scope
- [ ] soft-start values (Rs, C_gd) simulated or bodged on v1.0
- [ ] OLED part chosen, flex drawing checked against a 1:1 print of the footprint; FPC pitch confirmed
- [ ] R_BIAS / C_IN / C_F checked on a v1.0 bodge (or simulated)
- [ ] QFN28 footprint checked against WCH's drawing (§2.2, trap 7); ENIG; real 6-layer quote taken (OSP is not offered with assembly)
- [ ] every JLC-placed part has an LCSC number, stock re-checked, extended-part count known (4), hand-fitted parts marked (J1, U3, L2, J3, U6, C50–C55, SW1–SW3, J5), BOM and CPL checked in JLC's preview (rotations, polarity); instant quote taken (PCB price, DDP shipping to Austria)
- [ ] hand-fit parts checked: L2 (4.7 µH 2520, Isat 0.92 A, land pattern vs `L_1008_2520Metric_Pad1.43x2.20mm_HandSolder`), jack J3 (land pattern, current rating), TPS62932 footprint (SOT-583) and its 3V3 ripple/noise on the scope with the thermocouple chain running
- [ ] USB data: your chargers do not drop the board into the bootloader (PC17); a PC enumerates / `wchisp` works with the BOOT pads shorted
- [ ] DMP3017SFG-TP datasheet checked (gate rating, SOA) and its PDFN 3×3 land pattern drawn
- [ ] single-sided SMT verified in the layout
- [ ] schematic clean-up done, PDF re-exported

## Sources
CH32X035 datasheet V2.2 (WCH: <https://www.wch-ic.com/downloads/CH32X035DS0_PDF.html>; LCSC copy for C7437027) · WCH EVT (<https://github.com/openwch/ch32x035>: `EVT/PUB/CH32X035SCH.pdf`, `EVT/EXAM/USBPD/USBPD_SNK`) ·
TPS62932/3 datasheet (TI, Rev. D) · TPS560430 datasheet (TI, Rev. B) · JLC: [assembly price](https://jlcpcb.com/help/article/pcb-assembly-price), [assembly capabilities](https://jlcpcb.com/capabilities/pcb-assembly-capabilities),
[assembly FAQ](https://jlcpcb.com/help/article/98-pcb-assembly-faqs), [EU tax reform FAQ](https://jlcpcb.com/help/article/eu-customs-reform-faq), [consignment](https://jlcpcb.com/help/article/How-to-consign-parts-to-JLCPCB) · parts data: jlcsearch.tscircuit.com (JLC mirror) · SiS443DN: Vishay product table and the JLC listing.
