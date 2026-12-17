# WRT v1.0 — Firmware Draft

| | |
|---|---|
| **Status** | Draft 0.2. The first firmware implementation (v0.1.0) now exists in `firmware/` (see `firmware/README.md` for what is verified and the deviations from this spec). 0.2 of this document incorporates your answers (Weller RT tip, generic OLED, firmware-first, stack decision) and adds §13, the AI-assisted implementation guide. |
| **Date** | 2026-11-16 |
| **Target MCU** | STM32G031G8U6 (Cortex-M0+, 64 MHz, 64 KB flash, 8 KB RAM, UFQFPN28) |
| **Hardware source** | KiCad project in `pcb/` (schematic/PCB saved 2024-05-27, PDF export 2024-06-03). The netlist was rebuilt from the PCB pads and cross-checked against the schematic. |
| **Purpose** | Architecture, GUI drafts and software flow, detailed enough to start implementation later without re-reading the schematic. |

**Source tags used in this document**

| Tag | Meaning |
|---|---|
| **[KiCad]** | Read from the schematic / PCB files in this folder |
| **[DS]** | Read from a datasheet or manual during this review (links in Appendix E) |
| **[Assumed]** | My assumption — needs your confirmation (collected in §12) |
| **[Verify]** | From memory or a secondary source — check against the reference manual (RM0444) before relying on it |

---

## Table of contents

0. [Summary of decisions](#0-summary-of-decisions)
1. [What the board is, and assumptions](#1-what-the-board-is-and-assumptions)
2. [Hardware as seen by the firmware](#2-hardware-as-seen-by-the-firmware)
3. [Display bring-up notes (why v1 stalled, and how to avoid it)](#3-display-bring-up-notes)
4. [Software architecture](#4-software-architecture)
5. [Measurement, control and safety](#5-measurement-control-and-safety)
6. [USB-C PD power management](#6-usb-c-pd-power-management)
7. [GUI draft](#7-gui-draft)
8. [Software flow](#8-software-flow)
9. [Persistent data](#9-persistent-data)
10. [Test and bring-up plan](#10-test-and-bring-up-plan)
11. [Implementation roadmap and risks](#11-implementation-roadmap-and-risks)
12. [Open questions](#12-open-questions)
13. [AI-assisted implementation guide](#13-ai-assisted-implementation-guide)
- [Appendix A — Full MCU pin table](#appendix-a--full-mcu-pin-table)
- [Appendix B — SSD1306 command subset](#appendix-b--ssd1306-command-subset)
- [Appendix C — CH224K quick reference](#appendix-c--ch224k-quick-reference)
- [Appendix D — Hardware changes worth considering](#appendix-d--hardware-changes-worth-considering)
- [Appendix E — References](#appendix-e--references)
- [Appendix F — Project-instruction template for the AI agent](#appendix-f--project-instruction-template-for-the-ai-agent)

---

## 0. Summary of decisions

1. **Language / stack (decided — you left the choice to me):** bare-metal C11 on CMSIS + ST's LL drivers (header-only), no RTOS, CMake + `arm-none-eabi-gcc`. It is the best fit for AI-assisted development, 8 KB of RAM and precise ISR timing. A timer-driven control ISR does everything that is time-critical; a cooperative main loop does the rest. (§4.2, §13)
2. **Heater control:** fixed 50 ms frame on TIM3 CH1 / PA6. The heater is **off** at the end of every frame; the thermocouple is measured in that off-window (16× oversampled ADC burst), then the PID computes the next duty. (§5)
3. **Safety is independent of the UI and the display.** The heater pin defaults to off in hardware (R25 pulldown), the firmware keeps a single `heater_force_off()` path, and an IWDG resets the MCU if the control loop stalls. (§5.6)
4. **USB-C PD:** boot at 5 V (hardware default), then request **9 V by default**. **12 V is selectable and is the firmware ceiling for now**, 15 V needs a constant, **20 V is locked out in code.** Reason: a Weller RT heater of a few ohms draws about 2.5–4.6 A while it is on at 9–12 V, and PWM lowers the average, not the peak current (§6.6). Heating is gated by the PG pin. (§6)
5. **GUI:** the 96×16 OLED is treated as a **16×2 character grid** (6×8 px cells) plus a 2× "big digit" font for the temperature. Three buttons: OK / UP / DOWN. Mock-ups for every screen are in §7.
6. **Display driver is built to survive glitches.** The OLED reset pin (RES#) is only pulled up on this board, so the driver must be able to re-initialise the panel by commands alone, recover a stuck I2C bus, and never block the control loop. (§3)
7. **Persistent data:** AT24CS02 EEPROM, two alternating settings slots with CRC-16 plus a separate calibration block. (§9)
8. **Tip:** Weller RT series (you confirmed — "should work but may not"). The sensor type and the heater resistance are not publicly documented, so the firmware uses a calibrated tip profile (2–4 measured points) and a configurable power limit instead of assuming a thermocouple type. The amplifier's full scale is only **≈ 8.2 mV at the input**, which suits a ~15–20 µV/K sensor but not type K. (§2.5, §5.3)
9. **Delivery model:** the firmware will be written with AI assistance. §13 turns this document into task cards with host-side acceptance tests, a feedback protocol for the hardware steps, a safety-review gate for the heater code, and a ready-to-use project-instruction file (Appendix F).

**Your answers so far (2026-11-16) and what they changed**

| Topic | Your answer | Effect in this draft |
|---|---|---|
| Tip | Weller RT series; "should work but may not", not important for this revision | WELLER RT (preliminary) profile plus 2–4 measured calibration points; heater resistance and power limit configured, not assumed; range risk accepted (R2) |
| PD chargers | will test some later | default 9 V, ceiling 12 V, charger test matrix (§6.6, §10.6) |
| Stack | my preference; firmware written with AI | C11 + ST LL + CMake (§4.2); AI guide (§13) |
| OLED RES# | firmware only first, fix hardware if issues arise | no hardware change planned (§3.7); Appendix D1 on the shelf |
| OLED part | generic AliExpress part, no part number | parameterised driver, address probe (§3.1a) |
| PD limit (earlier) | 12 V is fine for now | `PD_MAX_MV = 12000` |
| BOOT0 option (earlier) | current option-byte state unknown | boot-time check and the options table (§2.9) |
| Buck enable (earlier) | fixed on the board, not yet in the schematic | noted as H10 |
| Not answered yet | auto-heat, orientation, respin, units, CH224 variant, product name | proposed defaults kept (§12) |

---

## 1. What the board is, and assumptions

### 1.1 Understanding of the product

A **USB-C PD powered, single-channel soldering-iron controller**:

- USB-C input → CH224K PD sink controller negotiates 9–20 V → heater is switched from VBUS by a high-side P-FET.
- A 3.5 mm jack (`J3`) carries the heater (tip contact), a thermocouple (ring contact) and ground (sleeve). Community projects report the same wiring for **Weller RT** tips (the tip family you confirmed); Weller documentation itself was not available for this review.
- A gain-≈403 op-amp turns the thermocouple EMF into an ADC signal; the MCU does closed-loop PID on tip temperature.
- UI: a 0.69" 96×16 monochrome OLED and three push buttons. UART debug header and a Tag-Connect SWD pad.
- The `_CH1` net names hint that a second channel was once planned. Only channel 1 exists on this board.

### 1.2 Assumptions

| # | Assumption | Impact if wrong |
|---|---|---|
| A1 | The Weller RT sensor's EMF stays within the amplifier range (≈ 8.2 mV) up to the working temperature. Public information on the RT sensor type is thin and contradictory (tungsten-rhenium type C/D versus type K); a gain of ≈ 403 only fits a ~15–20 µV/K sensor. **You said it should work but may not, and that it is not critical for this revision.** | If the sensitivity is type-K-like (41 µV/K) the reading saturates about 200 K above ambient: E04 appears at the first tip characterisation (§10.7). |
| A2 | Heater is a plain resistive element of unknown resistance. From the 12 V / 40–55 W ratings quoted for RT systems it is ≈ 2.6–3.6 Ω; one community measurement of a working tip reads ≈ 1.7 Ω. **Measure the tips you use.** | Power limit and peak current (§6.6): the power cap is a configured duty/wattage limit until the resistance is entered. |
| A3 | The OLED is a **generic AliExpress 0.69" 96×16 panel** (no part number, no datasheet). The schematic's pin list matches the DM-OLED069-642 datasheet, which is used as the closest documented reference; the controller is assumed to be SSD1306-compatible. | Address (0x3C or 0x3D), segment/COM mapping and column offset may differ; the driver is parameterised and probes (§3.1a). |
| A4 | The CH224K variant (not CH224A/Q) is fitted. The schematic symbol shows the CH224K pinout. | CFG-level table differs between K and A/Q (see Appendix C). |
| A5 | Three buttons: BTN1 = OK/Menu, BTN3 = Up, BTN2 = Down (see §7.2). | Only a mapping constant changes. |
| A6 | Operation from a ≤ 12 V PD contract for now (your decision). | None — 9/12/15 V are all supported by the design. |
| A7 | Default PD target is 9 V until your chargers have been tested; 12 V is selectable. | Heater power is lower at 9 V; see §6.6. |

### 1.3 Requirements

**Functional**

| ID | Requirement |
|---|---|
| FR-1 | Regulate tip temperature to a user setpoint (default range 150–450 °C, clamped by the tip profile). |
| FR-2 | Negotiate a PD voltage (default 9 V, 12 V selectable) and refuse to heat until power-good. |
| FR-3 | Show current temperature, setpoint and heater state on the OLED; allow setpoint change with two buttons. |
| FR-4 | Standby (reduced temperature) and auto-off after configurable idle times. |
| FR-5 | Menu for settings; settings persist in the external EEPROM. |
| FR-6 | Calibration (zero offset, gain/2-point) persisted separately from settings. |
| FR-7 | Fault detection with clear on-screen codes (over-temperature, sensor/tip, power lost, …). |
| FR-8 | UART diagnostic console for bring-up and service. |

**Non-functional**

| ID | Requirement |
|---|---|
| NFR-1 | Heater off within **one control frame (≤ 50 ms)** of any fault; off within **≤ 1 ms** for PG loss (EXTI path). |
| NFR-2 | A dead, slow or glitching display or EEPROM must never stall the control loop. |
| NFR-3 | Fail-safe: any reset, watchdog expiry or firmware crash results in the heater being off. |
| NFR-4 | No dynamic memory allocation; fixed-size buffers only. RAM use ≤ 4 KB of 8 KB, flash ≤ 32 KB of 64 KB. |
| NFR-5 | Deterministic timing: control ISR worst case ≤ 150 µs at 64 MHz. |
| NFR-6 | Pure-logic modules (UI, PID, thermocouple math, settings, state machines) must compile and run on the host for automated tests. |

---

## 2. Hardware as seen by the firmware

### 2.1 Block diagram [KiCad]

```
                        ┌───────────────────────────────────────────────────────────┐
  USB-C (J1) ──CC1/CC2──┤ CH224K (U1)                                               │
   VBUS ─────┬──────────┤  VBUS(10k) VDD(1k)  CFG1 ◄── PC15 (R19 4k7 pull-up to VDD)│
             │          │  PG (open-drain) ──► PB1       CFG2 ◄── PC14              │
             │          │                                CFG3 ◄── PB8               │
             │          └───────────────────────────────────────────────────────────┘
             │
             ├────► TPS560430Y buck (U3) ──► +3V3 ──┬──► STM32G031 (U2)
             │                                      ├──► OLED (J5), EEPROM (U4), pull-ups
             │                                      └──► L4 ferrite ──► +3V3A ──► OPA376 (U5)
             │
             └────► Q2 (SiS443DN, P-FET, high side) ───────────────► J3 tip (OUT_CH1)
                         ▲ gate ◄── Q1A (N-FET) ◄── R14 33R ◄── PA6 (TIM3_CH1)   [R25 10k pulldown]

  J3 ring (IN_CH1) ── R10 3k3 ──► OPA376 (+)   gain = 1 + R16/R17 = 1 + 33k/82 ≈ 403 ──► PA3 (ADC_IN3)
  J3 sleeve = GND (heater return and thermocouple reference)

  PA9/PA10 ── I2C1 (4k7 pull-ups) ──┬── OLED SSD1306 96×16 (0x3C)
                                    └── AT24CS02 EEPROM (0x50, serial no. 0x58)
  PB0/PA7/PB3 ── buttons (4k7 pull-up, 100 nF)      PB6/PB7 ── UART header (J4)
  PA13/PA14/NRST ── Tag-Connect TC2030-NL (J2)
```

### 2.2 MCU pin map [KiCad] + alternate functions [DS: ST pin data via the Embassy chip database]

The pin numbers in the schematic symbol match the real STM32G031G8U6 UFQFPN28 pinout (verified against ST's pin table).

| Pin | Port | Net | Direction | Function / AF | Reset state → run configuration |
|---|---|---|---|---|---|
| 1 | PC14 | USB_CFG2 | out | GPIO → CH224K CFG2 | input floating → push-pull (see §6) |
| 2 | PC15 | USB_CFG1 | out | GPIO → CH224K CFG1 | input floating → push-pull (see §6) |
| 3 | VDD/VDDA | +3V3 | — | supply and ADC reference | — |
| 4 | VSS/VSSA | GND | — | — | — |
| 5 | PF2 / NRST | nRESET | in | reset (R2 10k pull-up, C6 1 nF, J2.3) | default NRST_MODE |
| 9 | PA3 | T_CH1 | in | **ADC1_IN3** | analog |
| 12 | PA6 | FET_CH1 | out | **TIM3_CH1 = AF1** (alt: TIM16_CH1 = AF5) | GPIO output **low** until PWM starts; R25 pulls the gate low if the pin is high-Z |
| 13 | PA7 | BTN2 | in | GPIO (EXTI7 available) | input, no pull (external 4k7 to 3V3) |
| 14 | PB0 | BTN1 | in | GPIO (EXTI0 available) | input, no pull |
| 15 | PB1 | PG_USB | in | GPIO + EXTI1 | input, no pull (external 4k7 to 3V3) |
| 18 | PA9 | I2C_SCL | od | **I2C1_SCL = AF6** | AF6, open-drain, no pull (external 4k7) |
| 19 | PA10 | I2C_SDA | od | **I2C1_SDA = AF6** | AF6, open-drain, no pull (external 4k7) |
| 20 | PA13 | SWDIO | — | SWD | leave at reset default |
| 21 | PA14 | SWCLK / BOOT0 | — | SWD | leave at reset default |
| 23 | PB3 | BTN3 | in | GPIO (EXTI3 available) | input, no pull |
| 26 | PB6 | J4 pin 4 | out | **USART1_TX = AF0** | AF0 push-pull |
| 27 | PB7 | J4 pin 3 | in | **USART1_RX = AF0** | AF0, internal pull-up on |
| 28 | PB8 | USB_CFG3 | out | GPIO → CH224K CFG3 | input floating → push-pull (see §6) |
| 6, 7, 8, 10, 11, 16, 17, 22, 24, 25 | PA0 PA1 PA2 PA4 PA5 PA8 PC6 PA15 PB4 PB5 | — | — | not connected | **analog mode** (lowest leakage) |

Notes

- **I2C1 on PA9/PA10 (AF6) needs the SYSCFG pin remap** (`SYSCFG_CFGR1.PA11_RMP` and `PA12_RMP` set). *Verified on hardware 2026-11-17:* without the remap the package pads 18/19 are not bonded to PA9/PA10, the GPIO input reads 0 and every I2C transfer times out; with `i2c remap 1` the OLED works. The schematic annotations "I2C2_SCL/SDA" next to those pins, "TIM14_CH1" near PA4 and "PB1 – ADC_IN10" are stale or wrong: I2C2 would be on PA11/PA12, PB1 is ADC_IN9. Do not follow them. (The pins 18/19 package pads are named `PA9[PA11]` / `PA10[PA12]` in the KiCad symbol; that name does **not** say which pair is the default.)
- **No SWO.** J2 pin 6 is not connected, and PB3 (the SWO pin) is a button. Use the UART for logging.
- **No LED anywhere on the board.** First sign of life must be a UART message.
- **BOOT0 / PA14:** R1 (4k7 to 3V3) and R4 (4k7 to GND) both sit on SWCLK, which forms a divider at ≈ 1.65 V. See §2.9 for the consequence.

### 2.3 Peripheral allocation (proposed)

| Resource | Use | Notes |
|---|---|---|
| SYSCLK | HSI16 → PLL → **64 MHz** | PLLM /1, PLLN ×8, PLLR /2 [Verify]; flash 2 wait states |
| SysTick | 1 kHz time base | NVIC priority 3 |
| **TIM3** | CH1 = heater PWM on PA6; CH2 = internal compare that starts the ADC burst; UP = frame start | 16-bit; 1 MHz tick → max frame 65.5 ms; default 50 ms |
| **ADC1** | IN3 (PA3), IN13 VREFINT, IN12 temperature sensor | hardware oversampler 16×; DMA channel 1 (DMAMUX request 5) |
| **I2C1** | OLED + EEPROM, 400 kHz target (100 kHz for bring-up) | kernel clock from HSI16 (`I2C1SEL`); DMA TX = DMAMUX request 11, RX = request 10 |
| **USART1** | 115200 8N1 console on J4 | TX DMA = request 51 |
| **IWDG** | ≈ 500 ms timeout | stop in debug (`DBGMCU` freeze bit) |
| **EXTI1 (PB1)** | PG rising edge (power-good lost) → heater off | vector `EXTI0_1` |
| CRC | CRC-16/CRC-32 for EEPROM blocks | hardware unit available |
| DMA1 | ch1 ADC, ch2 I2C TX, ch3 I2C RX, ch4 USART TX | 4 of 5 channels |
| Spare | TIM1, TIM2, TIM14, TIM16, TIM17, LPTIM1/2, SPI1/2, USART2, LPUART1 | |

Interrupt priorities (Cortex-M0+ has four levels):

| Prio | Source | Reason |
|---|---|---|
| 0 | TIM3, EXTI0_1 (PG) | heater timing and emergency off |
| 1 | ADC1 / DMA1_Channel1 | measurement complete → control step |
| 2 | I2C1, DMA1_Channel2_3 | display/EEPROM traffic |
| 3 | SysTick, USART1, DMA1_Ch4_5 | housekeeping |

Interrupt vectors used (numbers and names from the chip database; the authoritative names are in the CMSIS startup file) [Verify]:

| IRQ | No. | IRQ | No. |
|---|---|---|---|
| EXTI0_1 | 5 | TIM3 | 16 |
| EXTI2_3 | 6 | I2C1 | 23 |
| EXTI4_15 | 7 | USART1 | 27 |
| DMA1_Channel1 | 9 | ADC1 | 12 |
| DMA1_Channel2_3 | 10 | TIM14 | 19 |
| DMA1_Ch4_5_DMAMUX1_OVR | 11 | TIM1_BRK_UP_TRG_COM / TIM1_CC | 13 / 14 |

### 2.4 Heater drive [KiCad]

```
 VBUS ───┬────────────────┐
         │                │ source
        R15 10k      Q2 SiS443DN (P-channel) ── drain ──► J3 tip (OUT_CH1) ──► heater ──► sleeve (GND)
         │                │ gate
         ├────────────────┘
         ├── C21 1 nF ── GND
         └── Q1A drain  (DMN65D8LDW, source to GND)
              Q1A gate ◄── R14 33R ◄── PA6 (FET_CH1)
              Q1A gate ── R25 10k ── GND        (default off)
```

- **Polarity:** PA6 high → Q1A on → Q2 gate pulled to ~0 V → Q2 on → heater powered. **Active-high.**
- **Fail-safe:** if PA6 is high-Z (reset, unconfigured, crashed with pin in input mode), R25 holds Q1A off and R15 holds Q2 off.
- **Switching speed:** turn-off is through R15 (10 kΩ) into C21 plus Q2's gate capacitance, i.e. tens of microseconds. Keep the PWM frequency modest (≤ ~1 kHz; this design uses 20 Hz).
- **While on,** Q1A conducts VBUS/R15 ≈ 1.2 mA at 12 V. Negligible.
- **Heater current while on** is `VBUS / R_heater`. For a Weller RT heater of a few ohms that is roughly 2.5–4.6 A at 9–12 V (§6.6); PWM lowers the average, not the peak.
- **Gate stress:** with Q2 on, Vgs = −VBUS. The SiS443DN's ±20 V rating is reached exactly at a 20 V contract. **Firmware locks out 20 V.** At 12–15 V there is margin.
- **PD voltage steps:** when VBUS jumps (5→12 V), the gate follows through R15/C21 with a delay and Q2 can briefly turn on. Heater is off during PD transitions; the firmware additionally holds the heater off for 200 ms after any PD change.

### 2.5 Thermocouple amplifier [KiCad]

```
 J3 ring ── R10 3k3 ──► U5 (+)         U5 = OPA376 (SC-70), supplied from +3V3A (via L4 470R ferrite, C10/C17)
                         U5 (−) ◄── R17 82R ── GND
                         U5 out ──► T_CH1 ──► PA3 (ADC_IN3)
                         U5 out ── R16 33k ──► U5 (−)
```

| Quantity | Value |
|---|---|
| Gain | `1 + 33 000 / 82 = 403.46` (1 % resistors → ± ~1 % gain error: per-unit gain calibration is worthwhile) |
| ADC LSB at the ADC pin | `VDDA / 4096 ≈ 3.318 V / 4096 = 0.81 mV` |
| LSB referred to the thermocouple | `0.81 mV / 403.46 ≈ 2.0 µV` |
| **Full scale referred to the thermocouple** | `≈ 8.2 mV` (minus a few mV of output headroom) |
| Offset / polarity | No offset. The output cannot go below ~0 V, so **negative thermocouple voltages cannot be measured** (polarity matters) |

**What the full scale means for the tip type [DS/Assumed].** Temperature span ≈ 8.2 mV ÷ sensitivity:

| Sensitivity | Temperature span above the cold junction |
|---|---|
| 10 µV/K | ≈ 820 K |
| 20 µV/K | ≈ 410 K |
| 41 µV/K (type K) | **≈ 200 K** — type K gives ≈ 8.1 mV at 200 °C [Verify: NIST table], so a type-K tip would saturate far below soldering temperatures |

So this amplifier suits a low-sensitivity tip sensor (≲ 20 µV/K for a 400 °C range).

**Weller RT specifics** [Community — no Weller documentation was available]: DIY projects report the RT jack as heater on the tip contact, thermocouple on the middle contact and ground on the sleeve (the same mapping as `J3` here), a 12 V supply, and 40–55 W depending on the Weller system. The sensor type is **not publicly documented**: one project assumes tungsten-rhenium (type C/D), another used a type-K converter with a linear correction. A gain of ≈ 403 fits the former and would saturate with the latter. You said it should work but may not, and that this is not critical for this revision, so the firmware does not assume a type: it uses a *calibrated tip profile* (§5.3) built from 2–4 measured points (§5.7), and E04 (over-range) makes a mismatch obvious immediately. One DIY write-up also stresses that the sensor must not be read while the heater is on, which is how this design works.

Other properties relevant to firmware:

- **Cold-junction compensation:** none on the board. Plan: internal MCU temperature sensor as an estimate with a calibratable offset (§5.2).
- **Supply reference:** the amp output is absolute (EMF × 403), the ADC is referenced to VDDA, and VDDA is 3.318 V nominal from the buck (±1–2 % tolerance). Measure VDDA with VREFINT every frame and correct for it.
- **Open input:** with no tip the op-amp's (+) input floats behind 3k3. The reading is unpredictable, so tip presence **cannot be detected reliably** with this hardware. See §5.6 for the software mitigations and Appendix D for a one-resistor hardware fix.
- **Ground path:** the sleeve is both the heater return and the thermocouple reference. While the heater conducts, IR drop on the shared ground is many times the signal. **Measure only while the heater is off.**
- **Noise (estimate):** op-amp + R10 noise is roughly 1 LSB peak-to-peak at the ADC. A 16× oversampled burst brings it well below the quantisation step.

### 2.6 USB-C PD interface — CH224K [KiCad] + [DS]

- **Pins:** VDD (shunt-regulated ≈ 3.3 V, fed from VBUS through R9 1k), VBUS sense through R11 10k, CC1/CC2 with TVS diodes D1/D2, DP/DM shorted together (BC1.2 only, not used), CFG1/2/3, PG.
- **CFG1 (PC15):** pulled up to the CH224K VDD by R19 4k7, with D4 clamping toward +3V3. **Default (MCU not driving) = CFG1 high = 5 V request.**
- **CFG2 / CFG3 (PC14 / PB8):** no pull-ups on the board, and the CH224K has **no internal pull-ups on these pins** [DS]. They must be actively driven.
- **PG (PB1):** open-drain, **active low = power good** [DS], 4k7 pull-up to 3V3 (R21).
- **Level table for the CH224K** [DS] (other CH224 variants differ — Appendix C):

| CFG1 | CFG2 | CFG3 | Requested voltage |
|---|---|---|---|
| 1 | × | × | 5 V |
| 0 | 0 | 0 | 9 V |
| 0 | 0 | 1 | **12 V** |
| 0 | 1 | 1 | 15 V |
| 0 | 1 | 0 | 20 V (locked out in firmware) |

- **No I2C and no current information** on the K variant, so the firmware cannot learn the source's current capability. A user-set power limit is needed (§5.5).
- **R9 dissipation:** `(VBUS − 3.3 V)² / 1 kΩ` ≈ 33 mW at 9 V, **76 mW at 12 V**, 137 mW at 15 V, 279 mW at 20 V. A standard 0402 resistor is rated 62.5–100 mW, so 12 V is borderline and 15 V+ needs a larger part. Another reason to stay at ≤ 12 V.

### 2.7 I2C bus [KiCad]

| Device | 7-bit address | Notes |
|---|---|---|
| OLED SSD1306 panel (J5) | **0x3C or 0x3D** — 0x3C on the reference panel (the vendor sample writes 0x78); a generic panel may differ, so the driver probes both [DS/Assumed] | write-only in practice |
| AT24CS02 (U4) | **0x50** memory; **0x58** read-only 128-bit serial number [DS] | 256 bytes, 8-byte pages, ≈ 5 ms write cycle [Verify], WP pin tied to GND (always writable) |

- Pull-ups: R3 / R5 4k7 to 3V3. With ~50 pF bus capacitance the rise time is ≈ 200 ns, inside the 300 ns limit for 400 kHz.
- Panel timing limit: SCL cycle ≥ 2.5 µs (≤ 400 kHz), rise/fall ≤ 300 ns [DS].
- The AT24CS02 SOT-23-5 has no address pins: software address bits A2:A0 must be 0 [DS].

### 2.8 Buttons [KiCad]

BTN1 → PB0, BTN2 → PA7, BTN3 → PB3. All three are active-low with a 4k7 pull-up to 3V3, a 100 nF capacitor to ground (≈ 0.5 ms RC) and a switch to ground. Software must still debounce (§7.2).

Physical placement (PCB top-view coordinates, board 50 × 12 mm, USB-C on the left, jack on the right): SW1 near the USB end at (84, 60); SW3 and SW2 stacked near the jack at (110, 56) and (110, 64). Buttons and OLED are on the bottom side.

### 2.9 Debug and boot [KiCad]

- **SWD** through the Tag-Connect TC2030-NL (J2): pin 1 VCC, 2 SWDIO, 3 nRESET, 4 SWCLK, 5 GND, 6 SWO (unconnected). Connect-under-reset is possible.
- **UART** on J4 (1.27 mm): pin 1 3V3, pin 2 GND, **pin 3 = MCU RX (PB7)**, **pin 4 = MCU TX (PB6)**. The adapter's TX goes to pin 3 and its RX to pin 4.
- **No field update path:** the G031 has no USB bootloader and BOOT0 is shared with SWCLK, so v1 firmware updates need the Tag-Connect cable.
- **Boot configuration.** Confirm the option bytes are at the factory defaults: **`nBOOT_SEL = 1`, `nBOOT0 = 1`, `nBOOT1 = 1`.** In that state the BOOT0 pin is ignored and the MCU always boots main flash, so the ≈ 1.65 V divider on PA14 is harmless. If `nBOOT_SEL` was ever cleared to 0, the boot source follows the PA14 level and is unreliable. The firmware should check this at boot and print a warning (read `FLASH_OPTR`).

Recommended option bytes for the final product [Verify names in RM0444]:

| Option | Value | Why |
|---|---|---|
| `RDP` | level 0 during development (0xAA) | debugging; set level 1 only for release |
| `nBOOT_SEL` / `nBOOT0` / `nBOOT1` | 1 / 1 / 1 | always boot main flash |
| `IWDG_SW` | 1 (software-started watchdog) during development | start it from code; consider 0 (hardware watchdog) for release |
| `BOR_EN` | enabled, ~2.7 V threshold | brown-out → reset → heater pin falls back to off |
| `NRST_MODE` | default | PF2 stays a reset pin (J2 pin 3 uses it) |

### 2.10 Hardware findings that influence the firmware

| ID | Finding | Severity | What the firmware does about it |
|---|---|---|---|
| H1 | **OLED RES# (J5 pin 9) is only pulled up by R12 (10k).** No power-on reset circuit and no MCU reset line. The vendor's power-up sequence holds RES# low until VDD is stable, and the vendor says to reset the panel if noise disturbs the display. | **High** for display reliability | Driver re-initialises by commands, periodic refresh, bus recovery (§3). Optional bodge: Appendix D. |
| H2 | **Thermocouple range is only ≈ 8.2 mV at the input;** the Weller RT sensor type is undocumented (you accept this risk for this revision). | **High** (tip dependent) | Calibrated tip profile, over-range fault E04, §5. |
| H3 | **No tip-detect and an open input floats.** | Medium | Plausibility checks + "no temperature rise" fault (§5.6). One-resistor fix in Appendix D. |
| H4 | **No cold-junction sensor.** | Medium | Internal temperature sensor + offset calibration (§5.2). |
| H5 | **No VBUS or current measurement.** | Medium | PG gating, user power limit, adaptive back-off if PG drops (§6). |
| H6 | SiS443DN gate stress reaches its ±20 V rating at a 20 V contract; R9 dissipates 279 mW at 20 V. | Medium at 20 V | 20 V locked out; 9 V default, 12 V ceiling. |
| H7 | PA14/BOOT0 sits at ≈ 1.65 V (R1/R4 divider). | Low if option bytes are default | Check `nBOOT_SEL` at boot (§2.9). |
| H8 | VDD for the OLED is 3.318 V nominal (can reach ≈ 3.37 V with tolerances) against a recommended maximum of 3.3 V; VBAT is at its 3.3 V minimum. | Low | Nothing in firmware; watch brightness. |
| H9 | OLED VCC capacitance is 2.2 µF + 100 nF where the vendor suggests 4.7 µF + 100 nF. | Low | None; note it if brightness or stability is poor. |
| H10 | The buck's enable pin is wired in the real board but **not in the schematic yet** (confirmed by you). | n/a | Update the schematic. |
| H11 | Several stale labels in the schematic: I2C2 on PA9/PA10, TIM14_CH1 near PA4, "PB1 – ADC_IN10", U2 symbol metadata pointing to an STM32F042 part. | Cosmetic | Use §2.2 instead. |
| H12 | The OLED footprint is named "0.49inch_OLED_SSD1306_64x32" while the part is the 0.69" 96×16. Pitch (0.62 mm, 14 pads) and the pin order match the 0.69" panel. | Cosmetic | — |
| H13 | R10 is 3k3 (not 10k) and the thermocouple input has no filter capacitor. | Low | Software filtering; spikes are rejected by a trimmed mean. |
| H14 | **The OLED is a generic panel without a datasheet.** Address, segment/COM mapping, column offset and controller details may differ from the reference panel. | Medium | Parameterised init table, address probe, bring-up sweeps (§3.1a). |
| H15 | **Peak heater current is V/R, a few amps** (2.5–4.6 A at 9–12 V for a 2.6–3.6 Ω RT heater) and may exceed the PD source's current limit; PWM reduces only the average. | Medium | Default 9 V, user power limit, step the PD level down on PG loss, charger tests (§6.6, §10.6). |


---

## 3. Display bring-up notes

You abandoned v1 because the display never fully worked. I cannot tell from the files what exactly failed, so this section lists the **verified panel facts**, the **differences between your circuit and the vendor reference**, a **symptom → cause table**, a **known-good init sequence**, and a **driver design that survives glitches**.

**Update:** the panel is a generic part without a datasheet. §3.1 documents the closest equivalent (the DM-OLED069-642), and §3.1a lists what may differ on your panel and how the driver copes.

### 3.1 Reference panel facts [DS: DM-OLED069-642 datasheet — closest documented equivalent]

| Item | Value |
|---|---|
| Controller | SSD1306, 96 × 16 pixels, I2C |
| FPC | 14 pins, 0.62 mm pitch |
| 7-bit I2C address | **0x3C** on the reference panel (the vendor's sample code writes 0x78, i.e. 0x3C << 1); a generic panel may answer on 0x3D |
| Supplies | VDD 1.65–3.3 V; VBAT 3.3–4.2 V (3.5–4.2 V recommended); VCC (≈ 7–7.25 V) generated by the internal charge pump |
| I2C timing | SCL cycle ≥ 2.5 µs (≤ 400 kHz), rise/fall ≤ 300 ns |
| Pin order | 1 C2P, 2 C2N, 3 C1P, 4 C1N, 5 VBAT, 6 VBREF (NC), 7 VSS, 8 VDD, 9 RES#, 10 SCL, 11 SDA, 12 IREF, 13 VCOMH, 14 VCC |
| Lifetime | 10 000 h minimum → dim or switch off in standby |

**Geometry (important):** the 96 visible columns are wired to **SEG127 … SEG32**, not SEG0 … SEG95 (panel column 1 = SEG127, column 96 = SEG32). The 16 rows are wired COM0 = row 16 … COM15 = row 1. With segment remap `A1h` and COM remap `C8h`, **column address 0–95 maps straight to x = 0–95 and GDDRAM row 0 is the top row.** No column offset is needed (unlike SH1106-style controllers). Without remap (`A0h`) the visible window would sit at column addresses 32–127.

**Power-up per the vendor:** power VDD (RES# low) → wait → release RES# (≥ 3 µs) → `AE` → initialise → **clear the screen** → VCC up → **wait 100 ms** → `AF`.

**Vendor errata:** the vendor's flow chart shows "Set Charge Pump `8D 10`" under "VCC generated by internal DC/DC", but their own code uses `8D 14`. `0x10` disables the charge pump; with this board's wiring (VCC pin only has capacitors) **`8D 14` is required.** Copying the flow chart literally gives a dark display.

### 3.1a Your panel is generic: what that changes

You confirmed the panel is an unbranded AliExpress part with no part number. The datasheet above describes the same class of panel (the pin list in your schematic matches it), but generic variants differ in exactly the ways that make a display "not fully work". The driver therefore keeps everything that can vary in one small table and finds the right values with the bring-up sweeps (§3.6):

| Parameter | Reference panel | Possible variation | How the firmware copes |
|---|---|---|---|
| I2C address | 0x3C | 0x3D | probe both at boot |
| Controller | SSD1306 | an SSD1306-compatible part (for example the SSD1312, which a vendor lists for this panel size) [Assumed] | init stays table-driven; `oled raw` allows experiments |
| Segment mapping | `A1`, columns 0–95 | `A0` with the 96 columns at column addresses 32–127 | `seg_remap` and `col_start` (0 or 32) |
| COM scan direction | `C8` | `C0` | `com_remap` (also used for the 180° flip) |
| COM pin configuration | `DA 02` | `DA 12` | `com_pins` |
| Contrast / pre-charge / VCOMH | `AF` / `22` / `40` | different optimum | settings and table |
| Multiplex ratio, charge pump | `A8 0F`, `8D 14` | — | fixed |

```c
typedef struct {
    uint8_t addr7;        /* 0x3C or 0x3D, set by the probe */
    uint8_t seg_remap;    /* 0xA0 or 0xA1 */
    uint8_t com_remap;    /* 0xC0 or 0xC8 */
    uint8_t com_pins;     /* 0x02 or 0x12 */
    uint8_t col_start;    /* 0 or 32: first column address of the visible window */
    uint8_t contrast;     /* default for MED */
    uint8_t precharge;    /* 0x22 or 0xF1 */
    uint8_t vcomh;        /* 0x40 or 0x20 */
} display_variant_t;
```

The table holds two or three candidates (A = reference panel, B = 32-column offset, C = alternative COM wiring). The compile-time default is `DISPLAY_VARIANT`; the console (`oled var <n>`) can switch at run time for experiments, and the winning variant is stored in the reserved bytes of the EEPROM header once the T4 sweep confirms it. Before trusting the pin list, check the FPC pad order against the actual panel (a printed pad-1 marker, or continuity from each FPC pad to its PCB net).

### 3.2 Your circuit versus the vendor reference

| Item | Vendor reference | This board [KiCad] | Verdict |
|---|---|---|---|
| Pin order | as above | identical (schematic note beside J5) | OK |
| Flying caps (C2P–C2N, C1P–C1N) | 1 µF / 16 V | C29, C30: 1 µF / 16 V | OK |
| VCOMH cap | 2.2 µF / 16 V | C14: 2.2 µF / 16 V | OK |
| IREF resistor | 560 kΩ | R13: 560 kΩ | OK |
| VCC capacitors | 4.7 µF + 0.1 µF / 16 V | C15 2.2 µF + C31 100 nF / 16 V | slightly small |
| VDD / VBAT decoupling | 0.1 µF + 4.7 µF | C9 100 nF + C13 1 µF (near pins 5/7) | acceptable |
| VBAT | 3.3–4.2 V | 3.318 V (buck) | at the lower limit |
| VDD | ≤ 3.3 V | 3.318 V nominal | marginally above |
| I2C pull-ups | 4.7 kΩ | R3, R5: 4.7 kΩ | OK |
| **RES#** | held low until VDD is stable, then released; vendor says to reset the display if noise corrupts it | **R12 10 kΩ to 3V3 only — never pulsed, no MCU control** | **Different (H1)** |

Part of the vendor module schematic looks like an R-C-diode network on the reset line; I could not read the drawing unambiguously [Verify, page 10 of the PDF].

### 3.3 Symptom → probable cause → test

These are the usual SSD1306 failure modes; the first four are the most common for a 96×16 panel.

| Symptom | Probable cause | Check / fix |
|---|---|---|
| Nothing visible, but the panel ACKs | Charge pump off (`8D 10` from the flow chart, or missing); `AF` never sent; contrast 0; VCC not generated | After init send `A5` (all pixels on). Measure VCC (FPC pin 14) ≈ 7 V. |
| Very dim | Multiplex ratio left at 64 (`A8 3F`), i.e. 1/64 duty on a 16-row panel; low contrast/pre-charge | `A8 0F`, `81 AF` or higher, `D9 F1` |
| Interlaced rows / squashed text / halves swapped | COM pin config left at default `DA 12` | `DA 02` |
| Mirrored or upside-down | Remap bits | `A1`+`C8` upright; `A0`+`C0` rotates 180° |
| First/last columns missing, garbage at an edge | Column window wrong | `21 00 5F` and `A1`; confirm with the T4 sweep |
| Snow at power-up | GDDRAM not cleared (undefined after power-up) | Clear 192 bytes before `AF` |
| Works, then freezes or garbles (often when the heater PWM runs) | Glitch or ESD corrupted the controller; no RES# to recover | Periodic soft refresh, full re-init on error, bus recovery (§3.5); hardware fix in Appendix D |
| Some columns/rows/pixels dead or flickering | FPC joints (0.62 mm pitch, hand soldering is hard) | Continuity of each pad; reflow; T3 patterns |
| NACK at 0x3C | Wrong address form (0x78 versus 0x3C), no VDD, SDA/SCL swapped, wrong AF | Bus scan; scope; see pitfalls below |
| Panel stays in the old state after an MCU reset | The panel is still powered and has no reset | The init sequence must work from **any** state: always start with `AE` and rewrite every register |

**STM32G0 I2C pitfalls to avoid**

- Use **I2C1 on PA9/PA10 with AF6** and **set the SYSCFG remap bits `PA11_RMP`/`PA12_RMP` first** (`gpio_i2c_remap(true)`; verified on hardware). The stale "I2C2" labels in the schematic are not used.
- 7-bit versus 8-bit address confusion: the HAL and the LL helpers expect the shifted form (`0x78`), while Arduino-style libraries and most datasheet tables use `0x3C`. Mixing the two forms is the classic reason for a NACK.
- The `TIMINGR` value must be computed for the actual kernel clock; start at 100 kHz, then move to 400 kHz once the display is stable.
- One transfer of 1 control byte + 192 data bytes = 193 bytes fits in `NBYTES` (≤ 255), so no reload logic is needed.

### 3.4 Known-good initialisation sequence

Send as a command stream (`control byte 0x00`), except the RAM clear which uses `0x40`:

```c
static const uint8_t ssd1306_init_96x16[] = {
    0xAE,             // display off
    0xD5, 0x80,       // clock divide ratio / oscillator frequency
    0xA8, 0x0F,       // multiplex ratio = 16 rows
    0xD3, 0x00,       // display offset = 0
    0x40,             // display start line = 0
    0x8D, 0x14,       // charge pump ENABLE (VCC generated internally)
    0x20, 0x00,       // horizontal addressing mode
    0xA1,             // segment remap: column address 0 = SEG127 (panel column 1)
    0xC8,             // COM scan direction remapped (row 0 = top)
    0xDA, 0x02,       // COM pins: sequential, no left/right remap
    0x81, 0xAF,       // contrast (vendor value 175)
    0xD9, 0x22,       // pre-charge (0xF1 is the usual brighter alternative)
    0xDB, 0x40,       // VCOMH deselect level (vendor value)
    0xA4,             // output follows RAM contents
    0xA6,             // normal (non-inverted) display
    0x21, 0x00, 0x5F, // column window 0..95
    0x22, 0x00, 0x01, // page window 0..1
};
```

Sequence:

1. Wait ≥ 20 ms after 3V3 is stable (the RES# pulse is not possible on this board).
2. Send `ssd1306_init_96x16` (display stays off).
3. Send 192 bytes of `0x00` to clear GDDRAM.
4. Wait **100 ms** for the charge pump / VCC to settle (vendor requirement).
5. Send `AF` (display on).

Sleep / wake:

- **Sleep:** `AE` then `8D 10` (charge pump off).
- **Wake:** `8D 14`, wait 100 ms, `AF`.

**Variant parameters.** In the listing above the bytes `A1`, `C8`, `DA 02`, `D9 22`, `DB 40`, the contrast value and the column window (`21 00 5F` = start 0, end 95; with `col_start = 32` it becomes `21 20 7F`) come from the active `display_variant_t` (§3.1a). The probe at boot tries 0x3C, then 0x3D.

### 3.5 Driver design (survive noise, never block)

```
 ui_render()  ──►  framebuffer[192]  ──►  display_flush()  ──►  i2c job queue  ──►  I2C1 + DMA
                                              │                       ▲
                                              └── ssd1306 state machine (init / run / error / recover)
```

Rules:

1. **Everything is a queued job** with a timeout (20 ms per transaction from SysTick). No busy-waiting on the bus.
2. **Frame push** = one transaction `[0x3C W][0x40][192 bytes]`; ≈ 4.4 ms at 400 kHz, ≈ 17.5 ms at 100 kHz. Before every frame send the 6-byte address window (`21 00 5F 22 00 01`) so a corrupted RAM pointer heals itself.
3. **Dirty-checking:** compare the new frame with the last one sent; skip identical frames, but force one push at least once per second.
4. **Soft refresh every 2 s** (idempotent, no visible flicker): `A8 0F`, `D3 00`, `40`, `8D 14`, `A1`, `C8`, `DA 02`, `81 xx`, `A4`, `A6` — no `AE`/`AF` toggle.
5. **Error handling:** NACK / bus error / arbitration loss / timeout aborts the transfer and bumps `fail_count`.
   - 3 consecutive failures → **bus recovery**: disable I2C1, switch SCL/SDA to GPIO open-drain, clock SCL up to 9× until SDA releases, generate STOP, re-enable I2C1, then run the **full init** sequence.
   - 10 consecutive failures → state `DISPLAY_FAILED`; retry once every 5 s; log it on the UART.
6. **Display-required policy** (`require_display`, default on): if the display has been in `DISPLAY_FAILED` for > 10 s the heater is disabled; nobody should run a soldering iron blind. The control loop keeps running either way.
7. **I2C quiet window:** do not *start* an I2C transaction that would overlap the ADC measurement window (§5.4). The frame push (4.4 ms) is scheduled in the first part of each 50 ms frame. To be validated on a scope; it may turn out to be unnecessary.
8. **Contrast** is a setting (LOW / MED / HIGH = `0x3F` / `0x8F` / `0xCF`); auto-dim after one minute in standby, display off in auto-off.
9. **Probe the address** at boot: try 0x3C, then 0x3D, and keep the one that ACKs.
10. **Variant table:** all geometry parameters come from `display_variant_t` (§3.1a), never from literals in the driver.

### 3.6 Bring-up ladder

Run these in order; do not move on until the previous step passes. Each step has a UART command (§4.10).

| Step | What | Pass criterion |
|---|---|---|
| T0 | Heater firmware disabled (`HEATER_ENABLED=0`). Scope SCL/SDA at idle. | Both high; rise time < 300 ns |
| T1 | I2C scan at 100 kHz | ACK at 0x3C, 0x50 (and 0x58) |
| T2 | Full init, then `A5` (entire display on) | Every pixel lit, uniform; VCC pin ≈ 7 V |
| T3 | `A4`, write checkerboard `AA`/`55` and its inverse | Alternating pixels everywhere; **dead pixels = FPC joint problem** |
| T4 | Walking column and walking row sweep | First and last columns and rows visible; orientation correct |
| T5 | Text and big digits from the real fonts | Matches the mock-ups in §7 |
| T6 | 10 Hz refresh at 400 kHz for one hour | `fail_count` stays 0 |
| T7 | Run heater PWM into a dummy resistor while refreshing; then inject a bus glitch (short SDA to GND for ~1 ms) | Display recovers by itself within ~2 s |
| T8 | 100 power cycles and 20 brown-out cycles | Init works every time without RES# |

### 3.7 RES# — decision: firmware only, first

You decided to try firmware-only first and to touch the hardware only if problems show up. The plan therefore assumes **no hardware change**: the command-only init, the soft refresh, the bus recovery and the display-required policy (§3.5) carry the load, and T6/T7 (§3.6) are the pass/fail test. If they fail, Appendix D1 lists the two cheap fixes (an RC on RES#, or a free GPIO wired to the R12 / J5-pin-9 node); the driver would then pulse RES# low for ≥ 3 µs before init and keep the command-only path as a fallback.


---

## 4. Software architecture

### 4.1 Principles

1. **Safety first, UI second.** The heater control path (timer → ADC → PID → timer) has no dependency on the display, buttons, EEPROM or UART.
2. **One owner per piece of data.** Every shared variable has exactly one writer (see §4.6). No locks; short critical sections only where a snapshot is needed.
3. **Nothing blocks.** I2C, UART and EEPROM work through queued, interrupt/DMA-driven jobs with timeouts. The only busy-waits are inside clock/ADC start-up (microseconds).
4. **Pure logic is hardware-free** (UI, PID, thermocouple math, settings, state machines) so it runs on the host in unit tests and in a screen simulator.
5. **Integer math only** in the run-time path (no soft-float library): temperatures in 0.01 °C (`int32`), EMF in nV (`int32`), duty in permille (`uint16`), time in ms/µs with wrap-safe comparisons. PID uses Q16.16 with 64-bit intermediates (runs at 20 Hz; the cost is irrelevant).
6. **Fail-safe defaults.** Every state that is not "actively regulating, all interlocks OK" means "heater pin low".

### 4.2 Toolchain and repository layout

| Item | Choice | Why |
|---|---|---|
| Language | C11 | fits 8 KB RAM, predictable timing |
| Register access | CMSIS device headers (`cmsis-device-g0`) + **ST LL drivers** (header-only, from STM32CubeG0) + own thin drivers on top | **decided** — see below |
| Build | CMake + Ninja, `arm-none-eabi-gcc` ≥ 12, `-Os -ffunction-sections -fdata-sections -Wl,--gc-sections -Wall -Wextra -Wconversion` | |
| Flash / debug | OpenOCD (`target/stm32g0x.cfg`) or `STM32_Programmer_CLI` through an ST-Link/J-Link on the Tag-Connect | |
| Host tests | plain C test runner (Unity or a few asserts), built with the host compiler | NFR-6 |
| Alternatives | STM32Cube HAL (faster to start, but heavy and callback-driven), libopencm3, Rust + Embassy (the `stm32-data` project has this exact chip), Zephyr (overkill for 8 KB RAM) | not chosen |

**Decision (you left the choice to me; the firmware will be written with AI assistance): C11 + ST LL + CMake.** Reasons:

1. LL calls map one-to-one onto RM0444 registers, so AI-written code can be checked against the manual line by line. There is no hidden state machine like the HAL's I2C/DMA callbacks, which matters for the non-blocking job queue and the ISR timing in §4.5.
2. ST publishes LL example projects for the same MCU family (NUCLEO-G031K8: I2C, timer PWM, ADC with DMA and oversampling) that the AI can adapt instead of inventing register sequences [Verify the exact paths in the STM32CubeG0 package].
3. All pure logic is plain C and builds on the host, so most AI-written code is verified by tests before it ever touches hardware (NFR-6, §10.1, §13).
4. Smallest footprint and fully deterministic timing; no allocator, no runtime.
5. Permissive licences (ST LL/HAL: BSD-3-Clause, CMSIS: Apache-2.0).

What I would avoid: **Rust + Embassy** is excellent technology, but its APIs change often and AI tools know them far less reliably, which means more invented calls to debug; it would also split the host-testing story. **Cube HAL** is fine for a throw-away experiment but not for the final design. **STM32CubeMX** may be used once to look up clock and alternate-function settings; its generated code is not used. If you ever want Rust, §4.3–4.6 still apply; the testable logic would move into `no_std` crates.

```
firmware/
├── CMakeLists.txt                  cmake/arm-none-eabi.cmake  (toolchain)   cmake/host.cmake
├── linker/STM32G031G8Ux_FLASH.ld   startup/startup_stm32g031xx.s
├── third_party/                    cmsis_core/  cmsis_device_g0/  stm32g0xx_ll/  (LL headers from STM32CubeG0)
├── src/
│   ├── bsp/      board.h clock.c gpio.c tim_frame.c adc_dma.c i2c_bus.c uart.c iwdg.c crc.c ob.c reset_cause.c
│   ├── drv/      heater.c tc_sensor.c buttons.c ssd1306.c display_variants.c at24cs02.c ch224k.c
│   ├── svc/      scheduler.c settings.c calib.c tc_math.c filter.c fault.c log.c
│   ├── app/      main.c supervisor.c control.c safety.c power_mgr.c cli.c
│   │   └── ui/   ui_core.c ui_screens.c ui_menu.c ui_render.c gfx.c fonts.c strings.h
│   └── lib/      pid.c fsm.h ringbuf.c fixed.h crc16.c
├── sim/          host simulator: stubs for bsp/drv, terminal "OLED" renderer, scripted button input
├── test/         unit tests + golden framebuffer files (screens in §7)
├── tools/        gen_tc_lut.py  gen_fonts.py  ob_check.sh  flash.sh
└── docs/         this document
```

### 4.3 Layers

```
┌────────────────────────────────────────────────────────────────────────────────────┐
│ APP        supervisor (FSM)   control (PID)   safety   power_mgr (PD)   ui/*   cli │
├────────────────────────────────────────────────────────────────────────────────────┤
│ SERVICES   scheduler   settings   calib   tc_math   filter   fault   log   crc      │
├────────────────────────────────────────────────────────────────────────────────────┤
│ DRIVERS    heater   tc_sensor   buttons   ssd1306   at24cs02   ch224k               │
├────────────────────────────────────────────────────────────────────────────────────┤
│ BSP        clock  gpio  tim3  adc1+dma  i2c1+dma  usart1+dma  iwdg  crc  ob  rcc    │
├────────────────────────────────────────────────────────────────────────────────────┤
│ STM32G031G8U6                                                                      │
└────────────────────────────────────────────────────────────────────────────────────┘
        dependencies point downwards only; the UI never touches drivers directly
```

### 4.4 Module catalogue

| Module | Responsibility | Public interface (draft) | Runs in |
|---|---|---|---|
| `board.h` | Single source of truth for pins, AFs, limits (`PD_MAX_MV`, frame time, buffer sizes) | constants | — |
| `clock` | 64 MHz PLL, flash latency, SysTick 1 kHz | `clock_init()`, `millis()`, `micros()` | init |
| `gpio` | Safe-state init, mode tables, unused pins to analog | `gpio_init_safe()`, `gpio_heater_force_low()` | init, any context |
| `tim_frame` | TIM3 frame/PWM/measurement compare | `frame_init(frame_us)`, `frame_set_duty_ticks()`, `frame_output_enable(bool)` | ISR |
| `adc_dma` | ADC calibration, 16× oversampled burst, VREFINT/temp-sensor channels | `adc_start_burst()`, `adc_result()` | ISR |
| `i2c_bus` | I2C1 master, job queue (≤ 8), DMA, timeouts, bus recovery | `i2c_submit(job*)`, `i2c_recover()`, stats | ISR + main |
| `uart` | USART1 TX ring (DMA), RX ring (IRQ) | `uart_write()`, `uart_read()` | ISR + main |
| `heater` | Duty → CCR mapping, interlock mask, `heater_force_off()`, on-time statistics | `heater_set_duty_pm()`, `heater_force_off()`, `heater_allowed()` | ISR (+ main for interlocks) |
| `tc_sensor` | Raw ADC → EMF: VDDA correction, gain, offset, plausibility | `tc_sensor_convert(raw, vdda) → emf_nv, flags` | ISR |
| `buttons` | 5 ms scan, 20 ms debounce, press classification | `buttons_poll()` → `btn_event_t` | main |
| `ssd1306` | Panel state machine, address probe, variant table (`display_variants.c`), command/data builders | `ssd1306_probe()`, `ssd1306_init(variant)`, `ssd1306_flush(fb)`, `ssd1306_set_contrast()`, `ssd1306_sleep()` | main + I2C IRQ |
| `at24cs02` | Byte/page read/write, ACK polling, serial number | `eeprom_read()`, `eeprom_write()`, `eeprom_serial()` | main + I2C IRQ |
| `ch224k` | CFG pin sequencing and PG sampling (pure GPIO) | `ch224k_set_level(v)`, `ch224k_release()`, `ch224k_pg_good()` | main + EXTI |
| `scheduler` | Cooperative task table, soft timers | `sched_run()`, `timer_start()`, `timer_expired()` | main |
| `settings` | Defaults, load/save, A/B slots, migration, dirty-save debounce | `settings_get()`, `settings_set()`, `settings_commit()` | main |
| `calib` | Zero/gain calibration data and procedures | `calib_apply()`, `calib_zero_start()` | main |
| `tc_math` | EMF + cold junction → temperature (tip profile LUT or linear) and inverse | `tc_emf_to_temp()`, `tc_temp_to_emf()` | ISR |
| `filter` | Trimmed mean, IIR, median-of-3 | `filt_*()` | ISR |
| `fault` | Fault registry (bitmask, latched/auto-clear), event log | `fault_raise()`, `fault_clear()`, `fault_active()` | any |
| `log` | Levelled UART log with a ring buffer | `LOGI()`, `LOGW()`, `LOGE()` | any |
| `control` | Per-frame PID and power limiting | `control_step(meas*)` | ISR |
| `safety` | Fast checks (ISR) and slow checks (main) | `safety_fast()`, `safety_slow()` | ISR / main |
| `power_mgr` | PD state machine (§6) | `power_request(mv)`, `power_status()` | main |
| `supervisor` | Application FSM (§8.2), command handling | `sup_step()`, `sup_cmd()` | main |
| `ui_*` | Screen manager, rendering, menu | `ui_event()`, `ui_render(fb*)` | main |
| `cli` | UART console (§4.10) | `cli_poll()` | main |

### 4.5 Execution model

Interrupt contexts

| Context | Priority | Work | Budget |
|---|---|---|---|
| TIM3 UP | 0 | `frame_count++`, mark frame start | < 5 µs |
| TIM3 CC2 | 0 | start ADC burst (and the VREFINT/temperature read on slow frames) | < 5 µs |
| EXTI0_1 (PG rising) | 0 | `heater_force_off()`, raise fault flag | < 2 µs |
| ADC1 / DMA1_Ch1 complete | 1 | `control_step()`: convert → filter → safety → PID → next CCR1 | ≤ 150 µs |
| I2C1 / DMA1_Ch2_3 | 2 | advance the I2C job state machine | < 10 µs per event |
| SysTick | 3 | tick, soft timers, 5 ms button sample, I2C job timeouts | < 5 µs |
| USART1 / DMA1_Ch4_5 | 3 | console | < 5 µs |

Main-loop tasks (cooperative, each task ≤ 1 ms, then `__WFI()`):

| Task | Period | Work |
|---|---|---|
| `task_buttons` | 5 ms | debounce, generate events |
| `task_supervisor` | 20 ms | application FSM, command queue |
| `task_power` | 20 ms | PD state machine |
| `task_ui` | 100 ms or on event | render; push frame if changed |
| `task_i2c` | on event | job completion callbacks (display, EEPROM) |
| `task_cli` | 10 ms | console input/output |
| `task_slow` | 1 s | statistics, settings save debounce (§9), uptime |
| `task_wdg` | 10 ms | service the IWDG **only if** both heartbeats advanced |

**Heartbeat / watchdog scheme:** the control ISR increments `hb_ctrl`; `task_supervisor` increments `hb_main`. `task_wdg` feeds the IWDG only if both counters moved since the last feed. If the control heartbeat is stale for 2 frames, the main loop also forces the heater off before the watchdog bites.

### 4.6 Shared data contracts

```c
typedef struct {              /* written ONLY by control_step() (ISR); read via meas_read() */
    uint32_t seq;             /* odd while being updated (seqlock) */
    uint32_t frame;           /* frame counter */
    int32_t  temp_cdeg;       /* tip temperature in 0.01 °C (valid only if .valid) */
    int32_t  emf_nv;          /* thermocouple EMF at the input, nV */
    int32_t  cj_cdeg;         /* cold-junction estimate, 0.01 °C */
    uint16_t vdda_mv;
    uint16_t adc_raw16;       /* oversampled raw value */
    uint16_t duty_pm;         /* applied duty, permille of the frame */
    int16_t  setpoint_c;      /* active setpoint (after standby/boost), whole °C */
    uint8_t  valid;           /* sample plausible and fresh */
    uint8_t  ctrl_state;      /* mirrors the supervisor state, for the log */
} meas_t;

typedef struct {              /* written ONLY by power_mgr */
    uint8_t  requested_v;     /* 5, 9, 12, 15 */
    uint8_t  pg_good;         /* debounced */
    uint8_t  degraded;        /* got less than requested */
    uint8_t  retries;
    uint16_t pg_age_ms;
} power_status_t;
```

| Channel | Producer → consumer | Mechanism |
|---|---|---|
| `meas_t` | control ISR → supervisor, UI, CLI | seqlock snapshot |
| `power_status_t` | power_mgr → supervisor, UI | plain struct copy (written in main only) |
| button events | buttons → supervisor/UI | ring buffer (8 entries) |
| user commands (enable, setpoint, boost, standby) | UI → supervisor | ring buffer (4 entries) — the UI never modifies control parameters directly |
| settings | settings service owns the RAM copy; others read through `settings_get()` | single writer (`settings_set()`) |
| faults | `fault_raise()` from any context | atomic bitmask (`uint32`) with latched mask |

### 4.7 Memory budget (estimates)

| RAM (8 KB available) | Bytes |
|---|---|
| Main + ISR stack | 1024 |
| Framebuffer ×2 (current and last sent) | 384 |
| I2C DMA buffer (control byte + 192 data + commands) | 224 |
| I2C job queue (8 jobs) | 128 |
| UART TX ring 256 + RX ring 64 | 320 |
| ADC DMA buffer | 64 |
| Settings, calibration, tip profile copies | 192 |
| `meas_t`, power, fault, UI state | 256 |
| Log line buffer | 128 |
| Other `.data`/`.bss` | ~500 |
| **Total** | **≈ 3.2 KB (target ≤ 4 KB)** |

Flash: code ≈ 18–24 KB (no soft-float), fonts ≈ 2 KB, thermocouple LUT ≈ 0.5 KB, strings ≈ 1 KB → comfortably below 32 KB of 64 KB.

### 4.8 Build configuration switches

| Symbol | Default | Meaning |
|---|---|---|
| `HEATER_ENABLED` | 0 during bring-up | when 0 the PWM output is never enabled; the control loop runs "dry" |
| `HEATER_DUMMY_LOAD` | 0 | relaxes the tip-presence and no-heat faults for bench tests with a resistor |
| `DISPLAY_REQUIRED` | 1 | disable the heater when the display has failed for > 10 s |
| `DISPLAY_VARIANT` | 0 (reference panel) | index into the display variant table (§3.1a); can be overridden at run time with `oled var` |
| `PD_MAX_MV` | 12000 | compile-time ceiling for the PD request (`static_assert(PD_MAX_MV <= 15000)`: 20 V is not allowed) |
| `FRAME_US` | 50000 | control frame length (20 000 – 65 000) |
| `LOG_LEVEL` | INFO | UART log verbosity |
| `HOST_SIM` | 0 | build the host simulator and tests instead of the firmware |

### 4.9 Logging

UART line format: `<ms> <LVL> <module>: <text>`, for example `12345 INF ctl: T=320.4 set=320 d=182 pg=1 v=3318`. Levels: ERR, WRN, INF, DBG. The control ISR never prints; it only fills `meas_t`, and a 1 Hz (or on-demand) task formats the log.

### 4.10 UART console (bring-up and service)

| Command | Function |
|---|---|
| `help`, `ver`, `reset` | basics; `ver` shows firmware version, build id, reset cause, option-byte check |
| `status` | state, temperature, setpoint, duty, PD, faults |
| `adc` / `tc` | raw ADC values, VDDA, EMF in µV, cold junction, temperature |
| `i2c scan` | scan the bus (expect 0x3C, 0x50, 0x58) |
| `oled init` / `oled test <n>` / `oled raw <hex…>` / `oled addr <3c\|3d>` / `oled var <n>` | display bring-up (T2–T5 in §3.6), address and variant experiments |
| `eeprom dump` / `eeprom serial` / `eeprom wipe` | EEPROM tools |
| `pd <5\|9\|12\|15>` | force a PD level (≤ `PD_MAX_MV`), prints PG changes |
| `heater on\|off` | enable/disable the normal control loop |
| `duty <permille>` | open-loop test, requires `unlock`, hard-limited to 10 % and 5 s, only with `HEATER_ENABLED=1` |
| `cfg get\|set <key> [value]` | read or change a setting |
| `cal zero\|gain <°C>\|reset` | calibration |
| `fault list\|clear` | fault inspection |
| `log <level>` | log verbosity |


---

## 5. Measurement, control and safety

### 5.1 Measurement pipeline

```
 (once per frame, heater OFF)
 ADC1 burst: 8 oversampled results of IN3 (each = 16 hardware-accumulated conversions)  + 1 × VREFINT
        │
        ▼
 trimmed mean (drop min and max of the 8)                              → raw16
        │
        ▼
 VDDA correction:  VDDA = 3.0 V × VREFINT_CAL / VREFINT_DATA            (every frame)
 pin voltage:      V_pin = raw16/65520 × VDDA                           (16× oversampling, no shift)
        │
        ▼
 EMF at the input: emf = (V_pin / G − zero_nv) × (1 + gain_ppm·1e-6)    G = 403.46 (nominal)
        │
        ▼
 + cold-junction EMF (from T_cj via the tip profile)                    → total EMF
        │
        ▼
 tip temperature = inverse(profile)(total EMF)                          → temp_cdeg (0.01 °C)
        │
        ├──► light IIR (α ≈ 1/2) → PID input
        └──► heavier IIR (α ≈ 1/8) → display value
```

Details

- **Oversampling:** the G0 ADC has a hardware oversampler (up to 256×). 16× with no right shift gives a 16-bit result. At ≈ 3.25 µs per raw conversion (16 MHz ADC clock, 39.5-cycle sampling) a burst of 8 results is ≈ 0.4 ms, and the 16×-oversampled VREFINT conversion adds ≈ 0.2 ms. [Verify the `OVSR`/`OVSS` settings in RM0444.]
- **VREFINT and the temperature sensor** need a long sampling time (≥ 5 µs): use the second sampling-time set (160.5 cycles). VREFINT every frame; the internal temperature sensor every 20th frame (1 s).
- **Factory calibration data** [DS via ST pin data / Verify]: `TS_CAL1` (30 °C) at `0x1FFF75A8`, `TS_CAL2` (130 °C) at `0x1FFF75CA`, `VREFINT_CAL` at `0x1FFF75AA`, all measured at VDDA = 3.0 V.
- **Resolution:** 1 LSB at the ADC pin ≈ 0.81 mV ≈ 2.0 µV at the thermocouple; with 8 × 16 averaging the effective step is well below that. For a 20 µV/K tip this is ≈ 0.1 K per raw LSB.
- **Self-calibration:** run `ADCAL` after enabling the ADC voltage regulator at boot and after every reset of the ADC.
- **Plausibility flags** produced here: over-range (raw16 above ≈ 97 % of full scale), under-range (raw16 below a few LSB — normal when the tip is at ambient), non-finite step (|ΔT| > 200 K between frames).

### 5.2 Cold-junction compensation

The board has no cold-junction sensor, so the plan is:

- `T_cj = T_mcu − cj_offset`, where `T_mcu` is the internal temperature sensor (factory two-point calibration, low-pass filtered with τ ≈ 5 s):

```
T_mcu = 30 + (130 − 30) × (TS_DATA × VDDA/3.0 V − TS_CAL1) / (TS_CAL2 − TS_CAL1)      [Verify]
```

- `cj_offset` is a user-calibrated constant (default 0). In practice the MCU sits about 26 mm from the jack and the board warms up near the buck and the heater FET, so a few kelvin of error are likely. That error maps 1:1 into the tip temperature (the cold-junction EMF is added back).
- A calibration at a known tip temperature (§5.7) also absorbs a constant cold-junction error.
- A proper NTC next to J3 would remove this limitation (Appendix D).

### 5.3 EMF → temperature (tip profiles)

The hardware cannot read type-K sensitivities over a soldering range (§2.5), and the tip is not identified yet, so the conversion is data-driven:

```c
typedef struct {
    char     name[8];             /* "CUSTOM", "TIP-A", … */
    uint8_t  kind;                /* 0 = built-in piecewise-linear LUT, 1 = linear (nV/K), 2 = measured points (calibration) */
    uint16_t seebeck_nv_per_k;    /* kind 1: nominal sensitivity */
    uint16_t t_max_c;             /* highest allowed setpoint for this tip */
    uint16_t heater_r_mohm;       /* 0 = unknown */
    uint8_t  lut_n;               /* kind 0: number of points, 25 °C step starting at 0 °C */
    int32_t  lut_nv[N];           /* EMF in nV at 0, 25, 50, … °C (strictly increasing) */
} tip_profile_t;
```

- Forward: `emf = lut(T)` (interpolate). Inverse: binary search + linear interpolation.
- The LUT can be generated from the NIST ITS-90 polynomials with `tools/gen_tc_lut.py` once the tip type is known. A user-defined "CUSTOM" profile (kind 1, sensitivity in µV/K) is stored in the EEPROM so a new tip can be used without a firmware change.
- **Polarity:** only positive EMFs can be measured. A reversed tip reads ≈ 0 forever; the "no temperature rise" fault (E03) catches it.
- **WELLER RT (preliminary)** is the first-run default: kind 1 with a placeholder sensitivity of **10 µV/K** [Measured once on 2026-11-17: tip in water at about 100 °C read 75 °C with the original 16 µV/K guess; refine with `cal point`], `t_max_c = 450`, heater resistance unknown (0). It must be replaced by a measured profile (kind 2, §5.7, §10.7) before the heater is enabled; the first-run wizard enforces this.
- **Measured profile (kind 2):** up to four calibration points `(temperature, EMF)` plus the implicit origin `(0 °C, 0 nV)`, interpolated piecewise-linearly (extrapolated with the last slope, never beyond `t_max_c`). It is stored in the EEPROM (§9).

### 5.4 Control frame timing

Fixed-length frame on TIM3 (1 MHz tick, 16-bit auto-reload):

| Parameter | Default | Range | Meaning |
|---|---|---|---|
| `frame_us` | 50 000 | 20 000 – 65 000 | control period (20 Hz) |
| `t_blank_us` | 2 000 | 1 000 – 5 000 | minimum time from heater off to the first sample (gate turn-off, ground bounce, amplifier settling) |
| `t_burst_us` | ≈ 600 | — | ADC burst length (8 oversampled results + VREFINT) |
| `t_guard_us` | 500 | — | margin before the next frame |
| `t_meas_us` (TIM3 CC2) | `frame_us − t_burst_us − t_guard_us` | fixed | start of the ADC burst |
| `duty_max_pm` | `1000 × (t_meas_us − t_blank_us) / frame_us` ≈ **940 ‰** | — | highest duty that still guarantees the blank time |

```
 TIM3 counter   0                                                              frame_us
                │◄──────────── heater ON (duty) ───────────►│◄─── heater OFF ─────────────────►│
 PA6            ▐████████████████████████████████████████████▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▌ next frame ▐███…
                                                              ▲ CC1 = duty                      
                                                              │◄─ t_blank ≥ 2 ms ─►│
 ADC                                                                               ┌──burst──┐
                                                                                   ▲ CC2      ▲ DMA complete
                                                                                   │          └─► control_step(): filter, safety, PID,
                                                                                   │              write CCR1 (preload) for the next frame
                                                                                   └─ fixed point, t_meas_us
 I2C traffic:   allowed ──────────────────────────────────────────────────────┤ quiet window ├── allowed
```

- PWM mode 1 on CH1 with preload: PA6 is high while `CNT < CCR1`. `CCR1 = 0` is "always off". `CCR1` is clamped to `t_meas_us − t_blank_us`, so "always on" is impossible by construction.
- **I2C quiet window:** do not start an I2C transaction that could overlap `[t_meas − 0.3 ms, t_meas + t_burst + 0.3 ms]`. A full display push takes ≈ 4.4 ms at 400 kHz, so it is started early in the frame (§3.5, rule 7).
- At tens of watts and 20 Hz the PD source sees a pulsed load; the duty slew limit (below) keeps the steps gentle.

### 5.5 Control algorithm

Positional PID, derivative on the measurement, with feed-forward. Units: duty in permille, temperature in °C.

```
e   = T_set − T
P   = Kp · e
I  += Ki · e · dt                     (clamped to ±duty_cap; frozen while the output is saturated in the same direction)
D   = −Kd · filtered( dT/dt )         (first-order filter, τ_d ≈ 0.3 s)
FF  = Kff · (T_set − T_cj)            (steady-state heat loss)
u   = P + I + D + FF
duty = clamp(u, 0, duty_cap), slew-limited to +250 ‰ per frame
```

- **Heat-up:** if `e > 40 K`, run open loop at `duty_cap` with `I = 0`; below that switch to PID with `I` pre-loaded so the output is continuous (bumpless).
- **Placeholder gains (to be tuned on the bench):** `Kp = 30 ‰/K`, `Ki = 6 ‰/(K·s)`, `Kd = 20 ‰·s/K`, `Kff = 0`.
- **Power limit:** `duty_cap = min(duty_max, power_limit_w × R_heater / V²)` with `V` the negotiated PD voltage. If `heater_r_mohm` is unknown (0), `duty_cap = duty_cap_user_pm` (default **500 ‰**). The duty cap limits the *average* power only; the *peak* current while the heater is on is `V / R_heater` and has to stay below the source's limit — see §6.6.
- **Adaptive back-off:** if PG drops while heating (the source collapsed), step the PD level down first (the voltage sets the peak current); only when the level cannot be lowered further reduce `duty_cap` by 25 % for the rest of the session, and tell the user (§6.5, §6.6).
- **State modifiers on the setpoint:**
  - *Standby:* `T_set = standby_temp`.
  - *Boost:* `T_set = setpoint + boost_delta` for `boost_s`, then fall back; limited by `T_max`.
  - *Off:* duty = 0, integral cleared.
- **Auto-tune (later feature):** relay feedback ±15 K around the setpoint from a service menu; derive PID gains with conservative Ziegler–Nichols factors.
- **Tuning procedure for first bring-up:** start with `Kd = 0`, `Ki = 0`; raise `Kp` until the response oscillates slightly, back off 30 %; add `Ki` until the offset disappears within ~10 s; add `Kd` to damp overshoot.

### 5.6 Safety supervisor

**Heater interlocks.** `heater_allowed()` is true only if **all** of the following hold:

1. Supervisor state ∈ {HEAT, REG, STBY} (not BOOT, PD_WAIT, OFF, FAULT).
2. PD: PG good for ≥ 300 ms, no PD change in the last 200 ms, voltage ≥ `min_heat_v` (default 9 V).
3. No latched fault.
4. VDDA in 3.0–3.6 V.
5. A fresh valid temperature sample (≤ 2 frames old).
6. Display OK, or `DISPLAY_REQUIRED == 0`.
7. `HEATER_ENABLED == 1` at build time.

**Fault table**

| Code | Name | Trigger | Action | Clearing |
|---|---|---|---|---|
| E01 | OVER TEMP | `T > T_cut` for > 1 s, or `T > T_cut + 30 K` at once. `T_cut = min(tip.t_max + 40 K, 500 °C)`. Armed only while the heater is allowed/active and for 10 s afterwards (with no tip the amplifier input floats; found on hardware 2026-11-17) | heater off, **latched** | below `T_set` + user acknowledges |
| E02 | SENSOR/TIP | over-range for ≥ 3 frames, or implausible step, or no valid sample for 1 s | heater off | auto when valid for 2 s; UI shows "NO TIP" |
| E03 | NO HEAT | duty ≥ 40 % for 5 s while `ΔT < 2 K` (broken heater, missing tip, reversed sensor, no power) | heater off, latched | user acknowledges |
| E04 | OVER RANGE | EMF above the usable full scale | heater off, latched | user acknowledges |
| E05 | POWER LOST | PG inactive while heating | heater off immediately (EXTI); back to PD_WAIT; latched after 3 events | auto when PG good again |
| E06 | VDDA | VDDA outside 3.0–3.6 V | heater off | auto after 1 s of valid VDDA |
| E07 | MCU HOT | internal temperature > 85 °C | heater off | auto below 75 °C |
| E08 | CONTROL | no control frame for 2 frames, ADC timeout | heater off, latched | power cycle |
| W01 | EEPROM | CRC failure → defaults loaded | warning on boot | next successful save |
| W02 | DISPLAY | display in `DISPLAY_FAILED` | warning; heater policy per `DISPLAY_REQUIRED` | auto on recovery |
| I01 | WDG RESET | reset cause was IWDG/BOR | counter, log | — |

**Tip presence cannot be detected reliably** (open input floats, H3). Mitigations, in order:

1. Over-range or implausible readings → treat as "no tip" (E02).
2. **Verification heat pulse** before the first real heat-up after boot, tip change or fault: 15 % duty for ≤ 1 s, then require `ΔT ≥ +2 K` within 1.5 s. A missing tip or a dead heater fails the check and the state stays OFF with "NO TIP". (For an RT-class tip with ≈ 0.5 J/K and ≈ 25 W available, 15 % for 1 s adds ≈ 4 J, i.e. ≈ 8 K — comfortably above the 2 K threshold [Assumed].)
3. The runtime NO HEAT fault (E03) as the final backstop.

**Reset behaviour.** After *any* unexpected reset (IWDG, BOR, software fault) the supervisor starts in OFF and requires the user to switch the heater on again. The firmware never resumes heating on its own.

**Watchdog.** IWDG ≈ 500 ms. It is fed only if both `hb_ctrl` and `hb_main` advanced (§4.5). While halted by a debugger the IWDG is frozen (`DBGMCU`).

### 5.7 Calibration

| Procedure | Steps | Stored in |
|---|---|---|
| **Zero** | UI asks to let the tip cool to ambient; average the EMF for 3 s; `zero_nv = emf_meas − emf(T_cj)`. If the reading is at the amplifier's floor (a few LSB), the offset may be negative and cannot be measured — warn and use the gain point instead. | calibration block (§9) |
| **Gain / 2-point** | Heat to a stable temperature, the user enters the reference thermometer value; compute `gain_ppm` so the profile gives the reference temperature; clamp to ±5 %. This also absorbs a constant cold-junction error. | calibration block |
| **Multi-point (needed for the RT tip)** | Take 3–4 points between ambient and the highest working temperature (for example 150, 250, 350 °C). At each point wait for a stable reading and enter the reference value; the firmware stores `(temperature, EMF)` pairs as a measured tip profile (kind 2) and interpolates between them. Reference options: an external thermometer clamped to the tip, or solder melting points (eutectic Sn63Pb37 183 °C; Sn99.3Cu0.7 227 °C; SAC305 ≈ 217–220 °C [Verify]) — touch a wire to the tip and note the setpoint at which it just melts. | tip profile block |
| **Reset** | Clear to defaults. | calibration block |

---

## 6. USB-C PD power management

### 6.1 Policy

| Constant | Default | Meaning |
|---|---|---|
| `PD_MAX_MV` | 12 000 | highest voltage the firmware may request (compile-time ceiling ≤ 15 000) |
| `pd_target_v` (setting) | **9** | user-selectable 9 / 12 (15 only if the ceiling allows); raise to 12 only after the charger tests of §10.6 |
| `min_heat_v` | 9 | below this the heater is disabled ("LOW VOLTAGE") |
| Negotiation timeout | 2.5 s per level [Assumed — measure on hardware] | then step down |
| PG debounce | 100 ms low = good | |

### 6.2 State machine

```mermaid
stateDiagram-v2
    [*] --> BOOT5V
    BOOT5V --> REQUEST: self-test done
    REQUEST --> WAIT_PG: CFG pins set
    WAIT_PG --> GOOD: PG low for 100 ms
    WAIT_PG --> STEP_DOWN: timeout
    STEP_DOWN --> REQUEST: next lower level
    STEP_DOWN --> LOW_5V: already at 9 V
    GOOD --> LOST: PG inactive
    LOST --> REQUEST: retry same level (max 2)
    LOST --> STEP_DOWN: retries used up
    LOW_5V --> REQUEST: user retry
    GOOD --> REQUEST: user changed voltage
```

### 6.3 Driving the CFG pins

- **CFG2 (PC14) and CFG3 (PB8):** push-pull outputs, 3.3 V logic (the CH224K accepts up to VDD + 0.5 V and has no internal pull-ups).
- **CFG1 (PC15):** drive **low (push-pull)** for any request ≥ 9 V. For 5 V, **release it (input, high-Z)** so R19 pulls it high. That is the same state the pin has after any MCU reset, so a reset naturally falls back to 5 V.
- **Order of operations** (CFG2 and CFG3 are on different ports — GPIOC and GPIOB — so two pins can never change atomically):
  - Going up from 5 V: set CFG2/CFG3 to the target pattern first, then drive CFG1 low.
  - Move between levels **one CFG bit at a time**: 9 V `(0,0,0)` ↔ 12 V `(0,0,1)` ↔ 15 V `(0,1,1)`. Never change two bits at once and never pass through `(0,1,0)`, which is the **20 V** code. Going from 9 V to 15 V is therefore two steps via 12 V.
- **Variant warning:** the 9 V and 12 V codes are identical on the CH224K and the CH224A/Q, but `(0,1,1)` means 15 V on the K and **20 V** on the A/Q (Appendix C). The firmware therefore never drives `(0,1,1)` unless the build is explicitly configured for a confirmed CH224K and `PD_MAX_MV >= 15000`.
- Every PD change disables the heater for the duration plus 200 ms.

### 6.4 Boot sequence

```mermaid
sequenceDiagram
    participant S as USB-C source
    participant CH as CH224K
    participant MCU as STM32
    S->>CH: VBUS = 5 V
    Note over CH: CFG1 pulled high by R19, so it requests 5 V
    CH-->>MCU: buck starts, MCU boots (heater pin low)
    MCU->>MCU: clocks, self-test, EEPROM, display splash
    MCU->>CH: CFG3 and CFG2 set to the target pattern (9 V = 0,0)
    MCU->>CH: CFG1 = 0 (push-pull low)
    CH->>S: PD request (9 V by default)
    S-->>CH: PS_RDY at the requested voltage
    CH-->>MCU: PG goes low (power good)
    MCU->>MCU: PG low for 100 ms, PD good, interlock 2 satisfied
```

### 6.5 Power-collapse handling

There is no current or voltage measurement on VBUS, so collapse is detected indirectly:

1. **PG rising edge** (EXTI1, priority 0) → `heater_force_off()` immediately, raise E05.
2. If VBUS falls below ≈ 4 V the buck drops out, the MCU browns out and resets. The heater pin falls back to off (R25) and CFG1 floats high, so the CH224K asks for 5 V — a safe state.
3. After PG returns: retry the same level twice, then step down one level and set `degraded` (the UI shows "SOURCE: 9V MAX"). Reduce `duty_cap` by 25 % per collapse only when the level cannot be lowered further (the voltage sets the peak current, not the duty — §6.6). After three collapses in one session, latch E05.
4. **Slew limiting** (§5.5) keeps the 20 Hz heater pulses from looking like a short to the source.

**What cannot be known:** the source's current capability (CH224K has no I2C). Treat the power limit as a user setting, and document the PD chargers actually used (§12).

### 6.6 Peak current and charger selection

PWM lowers the *average* current, not the *peak*. While the heater is on it draws `I_on = V / R_heater`, and a PD source applies its current limit to that instantaneous value (a 25 ms on-period at 20 Hz is, for the source, a DC load).

| PD voltage | I_on for R = 3.6 Ω (40 W at 12 V) | I_on for R = 2.6 Ω (55 W at 12 V) |
|---|---|---|
| 9 V | 2.5 A | 3.5 A |
| 12 V | 3.3 A | 4.6 A |
| 15 V | 4.2 A | 5.8 A |

The heater resistance is **not known**: the ratings above are community figures, and one measurement of a working tip reads ≈ 1.7 Ω. Measure your tips (§10.7).

Consequences:

1. **Default 9 V.** Most chargers offer 9 V / 3 A. 12 V is an *optional* PD level that many chargers do not offer at all, and where it exists it is often limited to 3 A (36 W) [Verify with a PD tester]. Read the charger's PDO list before choosing 12 V.
2. **`source_max_ma` setting** (default 3000). Once `heater_r_mohm` is known, a check at start-up: if `V / R_heater > source_max_ma` the firmware warns ("SOURCE TOO WEAK") and proposes the next lower voltage. With an unknown heater resistance it simply stays at 9 V.
3. The **adaptive back-off** (§6.5) is the safety net: a PG drop while heating means the source collapsed. The firmware lowers the voltage level first, because lowering the duty cannot reduce the peak.
4. Record every charger you test in the matrix of §10.6 (PDO list, behaviour at 9 V and 12 V, PG behaviour, peak current seen on the USB meter).
5. Community reference point (9 V / 3 A, ≈ 27 W): a DIY RT pen heats from 25 to 350 °C in ≈ 6 s — a useful target for the plant simulator (§10.1).


---

## 7. GUI draft

> **Update 2026-11-17 (hardware):** the assembled panel is a **0.49" 64x32** (variant 3: columns 32..95, 4 pages, multiplex `1F`, COM pins `12`), not the 0.69" 96x16 assumed in §3 and §7. The UI for it is specified in [gui_64x32_draft.md](gui_64x32_draft.md) and implemented; the 96x16 layout of §7 is kept for the other variants.


### 7.1 Display model

The panel is **96 × 16 pixels**, i.e. two 8-pixel pages. The UI treats it as:

- a **16 × 2 character grid** of 6 × 8 px cells (5 × 7 glyph + 1 px spacing), uppercase-only text;
- a **big font** (the same glyphs scaled 2×: 10 × 14 px, 12 px advance) for the temperature digits;
- a few **icons** (7 px wide) and bars drawn at pixel precision.

All mock-ups below are **pixel-accurate renderings** of the layouts described in the tables: one text column per pixel, two pixel rows per text line (`▀ ▄ █` = lit pixels, blank = dark). The first mock-up carries a pixel ruler.

Fonts and glyph data are generated by `tools/gen_fonts.py` from a public-domain 5 × 7 table. The character set needed: `0-9 A-Z . : - + = / % ° ( ) ! ? * _ < > ,` and a space. Lowercase is not used.

Framebuffer: 192 bytes, page-organised (byte = 8 vertically stacked pixels, bit 0 on top), matching the SSD1306 GDDRAM and the horizontal addressing mode used in §3.4.

### 7.2 Inputs

| Button | MCU pin | Role | Physical position |
|---|---|---|---|
| **BTN1** | PB0 | **OK / MENU** | alone, near the USB-C end (SW1) |
| **BTN3** | PB3 | **UP / +** | upper of the pair near the jack (SW3) |
| **BTN2** | PA7 | **DOWN / −** | lower of the pair near the jack (SW2) |

(The assignment is a constant; a "swap +/−" setting and a "rotate display 180°" setting exist because the orientation of the finished unit is not known yet. [Assumed])

Press handling (`buttons.c`):

- Sample every 5 ms, accept a level after 4 equal samples (20 ms debounce). The 100 nF + 4k7 hardware filter (≈ 0.5 ms) is not enough on its own.
- Event types per button: `PRESS`, `SHORT` (released < 600 ms), `LONG` (held ≥ 800 ms, fires once), `REPEAT` (UP/DOWN only: after 500 ms every 100 ms, step ×2 after 1.5 s, ×4 after 3 s), `RELEASE`.
- Combo: UP + DOWN held together for 1 s → INFO screen.

Gestures on the main screen

| Gesture | Action |
|---|---|
| UP / DOWN short or held | open setpoint edit, change ±5 °C (hold accelerates) |
| OK short | heater ON ⇄ OFF (refused while a fault is active) |
| OK long | open menu |
| UP long (≥ 0.8 s, optional) | BOOST |
| DOWN long (≥ 0.8 s, optional) | enter / leave STANDBY manually |
| UP + DOWN, 1 s | INFO pages |
| Any button in STANDBY | wake (and restore brightness) |

### 7.3 Layout of the main screen

| Element | x, y | Size | Font | Content |
|---|---|---|---|---|
| Temperature | 0, 1 | 36 × 14 | big | 3 digits, right-aligned; `---` when invalid |
| Unit | 37, 0 | 11 × 7 | small | `°C` / `°F` |
| Trend icon | 38, 10 | 7 × 4 | icon | `up` heating, `down` cooling, `eq` stable |
| Setpoint | 50, 0 | 42 × 7 | small | `SET nnn` (the number blinks while editing) |
| State text | 50, 8 | 42 × 7 | small | ≤ 7 chars: `HEATING` `READY` `COOLING` `STANDBY` `BOOST` `OFF` `NO TIP` |
| Power bar | 92, 0 | 4 × 16 | — | vertical bar, fill = applied duty (0–100 %) |

### 7.4 Screen catalogue

| ID | Screen | When shown |
|---|---|---|
| S01 | Splash | boot, ~1 s |
| S02 | PD negotiation | waiting for the PD contract |
| S03 | PD degraded | the source offers less than requested |
| S04 | Main — OFF | heater disabled by the user |
| S05 | Main — NO TIP | no usable temperature signal |
| S06 | Main — HEATING | below setpoint, heater active |
| S07 | Main — READY | within ±5 K of the setpoint for ≥ 2 s |
| S08 | Main — COOLING | above setpoint after lowering it |
| S09 | Main — STANDBY | reduced temperature after idle timeout |
| S10 | Main — BOOST | temporary higher setpoint |
| S11 | Setpoint edit | after UP/DOWN on the main screen |
| S12 | Menu list | long OK |
| S13 | Menu value edit | OK on a menu item |
| S14 | Calibration | menu → calibration |
| S15 | Fault screens | E01–E08 |
| S16 | Warning (non-fatal) | EEPROM / display warnings at boot |
| S17 | Info pages | UP+DOWN, or menu → info |
| S18 | First-run tip selection | first boot or after a factory reset |

### 7.5 Mock-ups

**S01 Splash** — big "WRT", hardware and firmware version (pixel ruler shown):

```text
 0    ·    1    ·    2    ·    3    ·    4    ·    5    ·    6    ·    7    ·    8    ·    9    ·
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│    ▄▄      ▄▄  ▄▄▄▄▄▄▄▄    ▄▄▄▄▄▄▄▄▄▄            █   █ █   █       █   █  ▄█         ▄▀▀▀▄     │
│    ██      ██  ██▀▀▀▀▀▀▄▄  ▀▀▀▀██▀▀▀▀            █▄▄▄█ █ ▄ █       █   █   █         █ ▄▀█     │
│    ██      ██  ██      ██      ██                █   █ █▄▀▄█       ▀▄ ▄▀   █    ▄▄   █▀  █     │
│    ██  ▄▄  ██  ██▄▄▄▄▄▄▀▀      ██                ▀   ▀ ▀   ▀         ▀    ▀▀▀   ▀▀    ▀▀▀      │
│    ██  ██  ██  ██▀▀██▀▀        ██                █▀▀▀▀ █   █       ▄▀▀▀▄        ▄█         ▄▀▀▀│
│    ██▄▄▀▀▄▄██  ██  ▀▀▄▄        ██                █▄▄▄  █ ▄ █       █ ▄▀█         █         █ ▄▀│
│    ██▀▀  ▀▀██  ██    ▀▀▄▄      ██                █     █▄▀▄█       █▀  █  ▄▄     █    ▄▄   █▀  │
│    ▀▀      ▀▀  ▀▀      ▀▀      ▀▀                ▀     ▀   ▀        ▀▀▀   ▀▀    ▀▀▀   ▀▀    ▀▀▀│
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S02 PD negotiation** — a spinner (`| / - \`) animates at 5 Hz in the last column; the requested voltage comes from the setting:

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│  ▄█▀   █▀▀▀▄ █▀▀▀▄       █▀▀▀▄ █▀▀▀▀ ▄▀▀▀▄ █   █ █▀▀▀▀ ▄▀▀▀▀ ▀▀█▀▀       ▄▀▀▀▄ █   █           │
│▄███    █▄▄▄▀ █   █       █▄▄▄▀ █▄▄▄  █   █ █   █ █▄▄▄  ▀▄▄▄    █         ▀▄▄▄█ █   █           │
│ ▄█▀    █     █   █       █ ▀▄  █     █ ▀▄▀ █   █ █         █   █            ▄▀ ▀▄ ▄▀           │
│ ▀      ▀     ▀▀▀▀        ▀   ▀ ▀▀▀▀▀  ▀▀ ▀  ▀▀▀  ▀▀▀▀▀ ▀▀▀▀    ▀          ▀▀     ▀             │
│█   █ ▄▀▀▀▄  ▀█▀  ▀▀█▀▀  ▀█▀  █▄  █ ▄▀▀▀▄       █▀▀▀▀ ▄▀▀▀▄ █▀▀▀▄       ▄▀▀▀▀ █▀▀▀▄ ▄▀▀▀▄     ▄ │
│█ ▄ █ █▄▄▄█   █     █     █   █ ▀▄█ █ ▄▄▄       █▄▄▄  █   █ █▄▄▄▀       ▀▄▄▄  █▄▄▄▀ █       ▄▀  │
│█▄▀▄█ █   █   █     █     █   █   █ █   █       █     █   █ █ ▀▄            █ █ ▀▄  █   ▄ ▄▀    │
│▀   ▀ ▀   ▀  ▀▀▀    ▀    ▀▀▀  ▀   ▀  ▀▀▀        ▀      ▀▀▀  ▀   ▀       ▀▀▀▀  ▀   ▀  ▀▀▀        │
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S03 PD degraded** — shown for 3 s after the source offered less than requested, then the main screen:

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│  ▄▀▄     ▄▀▀▀▀ ▄▀▀▀▄ █   █ █▀▀▀▄ ▄▀▀▀▄ █▀▀▀▀  ▄▄         ▄▀▀▀▄ █   █       █▄ ▄█ ▄▀▀▀▄ █   █   │
│ ▄▀ ▀▄    ▀▄▄▄  █   █ █   █ █▄▄▄▀ █     █▄▄▄   ▀▀         ▀▄▄▄█ █   █       █ █ █ █▄▄▄█  ▀▄▀    │
│▄▀ █ ▀▄       █ █   █ █   █ █ ▀▄  █   ▄ █      ██            ▄▀ ▀▄ ▄▀       █   █ █   █ ▄▀ ▀▄   │
│▀▀▀▀▀▀▀   ▀▀▀▀   ▀▀▀   ▀▀▀  ▀   ▀  ▀▀▀  ▀▀▀▀▀              ▀▀     ▀         ▀   ▀ ▀   ▀ ▀   ▀   │
│█▀▀▀▄ █▀▀▀▀ █▀▀▀▄ █   █ ▄▀▀▀▄ █▀▀▀▀ █▀▀▀▄       █▀▀▀▄ ▄▀▀▀▄ █   █ █▀▀▀▀ █▀▀▀▄                   │
│█▄▄▄▀ █▄▄▄  █   █ █   █ █     █▄▄▄  █   █       █▄▄▄▀ █   █ █ ▄ █ █▄▄▄  █▄▄▄▀                   │
│█ ▀▄  █     █   █ █   █ █   ▄ █     █   █       █     █   █ █▄▀▄█ █     █ ▀▄                    │
│▀   ▀ ▀▀▀▀▀ ▀▀▀▀   ▀▀▀   ▀▀▀  ▀▀▀▀▀ ▀▀▀▀        ▀      ▀▀▀  ▀   ▀ ▀▀▀▀▀ ▀   ▀                   │
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S04 Main — OFF** (heater disabled):

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│              ▄▄▄▄▄▄          ▄▄     ▄▀▀▄  ▄▀▀▀▄  ▄▀▀▀▀ █▀▀▀▀ ▀▀█▀▀       ▄▀▀▀▄ ▄▀▀▀▄ ▄▀▀▀▄ █▀▀█│
│            ▄▄▀▀▀▀▀▀▄▄      ▄▄██     ▀▄▄▀  █      ▀▄▄▄  █▄▄▄    █           ▄▄▀    ▄▀ █ ▄▀█ █  █│
│            ▀▀      ██    ▄▄▀▀██           █   ▄      █ █       █         ▄   █  ▄▀   █▀  █ █  █│
│                  ▄▄▀▀  ▄▄▀▀  ██            ▀▀▀   ▀▀▀▀  ▀▀▀▀▀   ▀          ▀▀▀  ▀▀▀▀▀  ▀▀▀  █  █│
│                ▄▄▀▀    ██▄▄▄▄██▄▄                ▄▀▀▀▄ █▀▀▀▀ █▀▀▀▀                         █  █│
│              ▄▄▀▀      ▀▀▀▀▀▀██▀▀                █   █ █▄▄▄  █▄▄▄                          █  █│
│            ▄▄██▄▄▄▄▄▄        ██                  █   █ █     █                             █  █│
│            ▀▀▀▀▀▀▀▀▀▀        ▀▀                   ▀▀▀  ▀     ▀                             █▄▄█│
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S05 Main — NO TIP**:

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│                                     ▄▀▀▄  ▄▀▀▀▄  ▄▀▀▀▀ █▀▀▀▀ ▀▀█▀▀       ▄▀▀▀▄ ▄▀▀▀▄ ▄▀▀▀▄ █▀▀█│
│                                     ▀▄▄▀  █      ▀▄▄▄  █▄▄▄    █           ▄▄▀    ▄▀ █ ▄▀█ █  █│
│                                           █   ▄      █ █       █         ▄   █  ▄▀   █▀  █ █  █│
│▄▄▄▄▄▄▄▄▄▄  ▄▄▄▄▄▄▄▄▄▄  ▄▄▄▄▄▄▄▄▄▄          ▀▀▀   ▀▀▀▀  ▀▀▀▀▀   ▀          ▀▀▀  ▀▀▀▀▀  ▀▀▀  █  █│
│▀▀▀▀▀▀▀▀▀▀  ▀▀▀▀▀▀▀▀▀▀  ▀▀▀▀▀▀▀▀▀▀                █▄  █ ▄▀▀▀▄       ▀▀█▀▀  ▀█▀  █▀▀▀▄       █  █│
│                                                  █ ▀▄█ █   █         █     █   █▄▄▄▀       █  █│
│                                                  █   █ █   █         █     █   █           █  █│
│                                                  ▀   ▀  ▀▀▀          ▀    ▀▀▀  ▀           █▄▄█│
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S06 Main — HEATING** (trend arrow up, power bar ≈ 85 %):

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│    ▄▄        ▄▄▄▄▄▄    ▄▄▄▄▄▄▄▄▄▄   ▄▀▀▄  ▄▀▀▀▄  ▄▀▀▀▀ █▀▀▀▀ ▀▀█▀▀       ▄▀▀▀▄ ▄▀▀▀▄ ▄▀▀▀▄ █▀▀█│
│  ▄▄██      ▄▄▀▀▀▀▀▀▄▄  ▀▀▀▀▀▀▀▀██   ▀▄▄▀  █      ▀▄▄▄  █▄▄▄    █           ▄▄▀    ▄▀ █ ▄▀█ █▄▄█│
│  ▀▀██      ██      ██        ▄▄▀▀         █   ▄      █ █       █         ▄   █  ▄▀   █▀  █ ████│
│    ██      ▀▀▄▄▄▄▄▄▀▀      ▄▄▀▀            ▀▀▀   ▀▀▀▀  ▀▀▀▀▀   ▀          ▀▀▀  ▀▀▀▀▀  ▀▀▀  ████│
│    ██      ▄▄▀▀▀▀▀▀▄▄    ▄▄▀▀                    █   █ █▀▀▀▀ ▄▀▀▀▄ ▀▀█▀▀  ▀█▀  █▄  █ ▄▀▀▀▄ ████│
│    ██      ██      ██    ██            ▄█▄       █▄▄▄█ █▄▄▄  █▄▄▄█   █     █   █ ▀▄█ █ ▄▄▄ ████│
│  ▄▄██▄▄    ▀▀▄▄▄▄▄▄▀▀    ██          ▄█████▄     █   █ █     █   █   █     █   █   █ █   █ ████│
│  ▀▀▀▀▀▀      ▀▀▀▀▀▀      ▀▀                      ▀   ▀ ▀▀▀▀▀ ▀   ▀   ▀    ▀▀▀  ▀   ▀  ▀▀▀  ████│
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S07 Main — READY**:

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│  ▄▄▄▄▄▄      ▄▄▄▄▄▄      ▄▄▄▄▄▄     ▄▀▀▄  ▄▀▀▀▄  ▄▀▀▀▀ █▀▀▀▀ ▀▀█▀▀       ▄▀▀▀▄ ▄▀▀▀▄ ▄▀▀▀▄ █▀▀█│
│▄▄▀▀▀▀▀▀▄▄  ▄▄▀▀▀▀▀▀▄▄  ▄▄▀▀▀▀▀▀▄▄   ▀▄▄▀  █      ▀▄▄▄  █▄▄▄    █           ▄▄▀    ▄▀ █ ▄▀█ █  █│
│▀▀      ██  ▀▀      ██  ██    ▄▄██         █   ▄      █ █       █         ▄   █  ▄▀   █▀  █ █  █│
│    ▄▄▄▄▀▀        ▄▄▀▀  ██  ▄▄▀▀██          ▀▀▀   ▀▀▀▀  ▀▀▀▀▀   ▀          ▀▀▀  ▀▀▀▀▀  ▀▀▀  █  █│
│    ▀▀▀▀▄▄      ▄▄▀▀    ██▄▄▀▀  ██                █▀▀▀▄ █▀▀▀▀ ▄▀▀▀▄ █▀▀▀▄ █   █             █  █│
│▄▄      ██    ▄▄▀▀      ██▀▀    ██    ▀▀▀▀▀▀▀     █▄▄▄▀ █▄▄▄  █▄▄▄█ █   █  ▀▄▀              █  █│
│▀▀▄▄▄▄▄▄▀▀  ▄▄██▄▄▄▄▄▄  ▀▀▄▄▄▄▄▄▀▀    ▀▀▀▀▀▀▀     █ ▀▄  █     █   █ █   █   █               ████│
│  ▀▀▀▀▀▀    ▀▀▀▀▀▀▀▀▀▀    ▀▀▀▀▀▀                  ▀   ▀ ▀▀▀▀▀ ▀   ▀ ▀▀▀▀    ▀               ████│
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S08 Main — COOLING**:

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│  ▄▄▄▄▄▄          ▄▄        ▄▄       ▄▀▀▄  ▄▀▀▀▄  ▄▀▀▀▀ █▀▀▀▀ ▀▀█▀▀       ▄▀▀▀▄ ▄▀▀▀▄ ▄▀▀▀▄ █▀▀█│
│▄▄▀▀▀▀▀▀▄▄      ▄▄██      ▄▄██       ▀▄▄▀  █      ▀▄▄▄  █▄▄▄    █           ▄▄▀    ▄▀ █ ▄▀█ █  █│
│▀▀      ██    ▄▄▀▀██      ▀▀██             █   ▄      █ █       █         ▄   █  ▄▀   █▀  █ █  █│
│    ▄▄▄▄▀▀  ▄▄▀▀  ██        ██              ▀▀▀   ▀▀▀▀  ▀▀▀▀▀   ▀          ▀▀▀  ▀▀▀▀▀  ▀▀▀  █  █│
│    ▀▀▀▀▄▄  ██▄▄▄▄██▄▄      ██                    ▄▀▀▀▄ ▄▀▀▀▄ ▄▀▀▀▄ █      ▀█▀  █▄  █ ▄▀▀▀▄ █  █│
│▄▄      ██  ▀▀▀▀▀▀██▀▀      ██        ▀█████▀     █     █   █ █   █ █       █   █ ▀▄█ █ ▄▄▄ █  █│
│▀▀▄▄▄▄▄▄▀▀        ██      ▄▄██▄▄        ▀█▀       █   ▄ █   █ █   █ █       █   █   █ █   █ █  █│
│  ▀▀▀▀▀▀          ▀▀      ▀▀▀▀▀▀                   ▀▀▀   ▀▀▀   ▀▀▀  ▀▀▀▀▀  ▀▀▀  ▀   ▀  ▀▀▀  █▄▄█│
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S09 Main — STANDBY** (setpoint shows the standby temperature; display contrast is reduced after a minute):

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│    ▄▄      ▄▄▄▄▄▄▄▄▄▄    ▄▄▄▄▄▄     ▄▀▀▄  ▄▀▀▀▄  ▄▀▀▀▀ █▀▀▀▀ ▀▀█▀▀        ▄█   █▀▀▀▀ ▄▀▀▀▄ █▀▀█│
│  ▄▄██      ██▀▀▀▀▀▀▀▀  ▄▄▀▀▀▀▀▀▄▄   ▀▄▄▀  █      ▀▄▄▄  █▄▄▄    █           █   ▀▀▀▀▄ █ ▄▀█ █  █│
│  ▀▀██      ██▄▄▄▄▄▄    ██    ▄▄██         █   ▄      █ █       █           █   ▄   █ █▀  █ █  █│
│    ██      ▀▀▀▀▀▀▀▀▄▄  ██  ▄▄▀▀██          ▀▀▀   ▀▀▀▀  ▀▀▀▀▀   ▀          ▀▀▀   ▀▀▀   ▀▀▀  █  █│
│    ██              ██  ██▄▄▀▀  ██                ▄▀▀▀▀ ▀▀█▀▀ ▄▀▀▀▄ █▄  █ █▀▀▀▄ █▀▀▀▄ █   █ █  █│
│    ██      ▄▄      ██  ██▀▀    ██    ▀▀▀▀▀▀▀     ▀▄▄▄    █   █▄▄▄█ █ ▀▄█ █   █ █▄▄▄▀  ▀▄▀  █  █│
│  ▄▄██▄▄    ▀▀▄▄▄▄▄▄▀▀  ▀▀▄▄▄▄▄▄▀▀    ▀▀▀▀▀▀▀         █   █   █   █ █   █ █   █ █   █   █   █  █│
│  ▀▀▀▀▀▀      ▀▀▀▀▀▀      ▀▀▀▀▀▀                  ▀▀▀▀    ▀   ▀   ▀ ▀   ▀ ▀▀▀▀  ▀▀▀▀    ▀   ████│
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S10 Main — BOOST**:

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│  ▄▄▄▄▄▄    ▄▄▄▄▄▄▄▄▄▄    ▄▄▄▄▄▄     ▄▀▀▄  ▄▀▀▀▄  ▄▀▀▀▀ █▀▀▀▀ ▀▀█▀▀       ▄▀▀▀▄ ▀▀▀▀█ ▄▀▀▀▄ ████│
│▄▄▀▀▀▀▀▀▄▄  ██▀▀▀▀▀▀▀▀  ▄▄▀▀▀▀▀▀▄▄   ▀▄▄▀  █      ▀▄▄▄  █▄▄▄    █           ▄▄▀   ▄▀  █ ▄▀█ ████│
│▀▀      ██  ██▄▄▄▄▄▄    ▀▀      ██         █   ▄      █ █       █         ▄   █  █    █▀  █ ████│
│    ▄▄▄▄▀▀  ▀▀▀▀▀▀▀▀▄▄        ▄▄▀▀          ▀▀▀   ▀▀▀▀  ▀▀▀▀▀   ▀          ▀▀▀   ▀     ▀▀▀  ████│
│    ▀▀▀▀▄▄          ██      ▄▄▀▀                  █▀▀▀▄ ▄▀▀▀▄ ▄▀▀▀▄ ▄▀▀▀▀ ▀▀█▀▀             ████│
│▄▄      ██  ▄▄      ██    ▄▄▀▀          ▄█▄       █▄▄▄▀ █   █ █   █ ▀▄▄▄    █               ████│
│▀▀▄▄▄▄▄▄▀▀  ▀▀▄▄▄▄▄▄▀▀  ▄▄██▄▄▄▄▄▄    ▄█████▄     █   █ █   █ █   █     █   █               ████│
│  ▀▀▀▀▀▀      ▀▀▀▀▀▀    ▀▀▀▀▀▀▀▀▀▀                ▀▀▀▀   ▀▀▀   ▀▀▀  ▀▀▀▀    ▀               ████│
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**Main — Fahrenheit** (setting `UNIT = °F`; values are converted only for display, all internal values stay in °C):

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│    ▄▄▄▄      ▄▄▄▄▄▄      ▄▄▄▄▄▄     ▄▀▀▄  █▀▀▀▀  ▄▀▀▀▀ █▀▀▀▀ ▀▀█▀▀        ▄▀▀  ▄▀▀▀▄ ▄▀▀▀▄ █▀▀█│
│  ▄▄▀▀▀▀    ▄▄▀▀▀▀▀▀▄▄  ▄▄▀▀▀▀▀▀▄▄   ▀▄▄▀  █▄▄▄   ▀▄▄▄  █▄▄▄    █         █▄▄▄  █ ▄▀█ ▀▄▄▄▀ █  █│
│▄▄▀▀        ██    ▄▄██  ██      ██         █          █ █       █         █   █ █▀  █ █   █ █  █│
│██▄▄▄▄▄▄    ██  ▄▄▀▀██  ▀▀▄▄▄▄▄▄▀▀         ▀      ▀▀▀▀  ▀▀▀▀▀   ▀          ▀▀▀   ▀▀▀   ▀▀▀  █  █│
│██▀▀▀▀▀▀▄▄  ██▄▄▀▀  ██  ▄▄▀▀▀▀▀▀▄▄                █▀▀▀▄ █▀▀▀▀ ▄▀▀▀▄ █▀▀▀▄ █   █             █  █│
│██      ██  ██▀▀    ██  ██      ██    ▀▀▀▀▀▀▀     █▄▄▄▀ █▄▄▄  █▄▄▄█ █   █  ▀▄▀              █  █│
│▀▀▄▄▄▄▄▄▀▀  ▀▀▄▄▄▄▄▄▀▀  ▀▀▄▄▄▄▄▄▀▀    ▀▀▀▀▀▀▀     █ ▀▄  █     █   █ █   █   █               ████│
│  ▀▀▀▀▀▀      ▀▀▀▀▀▀      ▀▀▀▀▀▀                  ▀   ▀ ▀▀▀▀▀ ▀   ▀ ▀▀▀▀    ▀               ████│
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S11 Setpoint edit** — underline = editing cursor; UP/DOWN change the value; OK or a 2 s timeout confirms and returns to the main screen. The new value is written to the EEPROM 3 s after the last change (§9):

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│                          ██████      ██████      ██████                           ▄            │
│                        ██      ██  ██      ██  ██      ██                       ▄███▄          │
│▄▀▀▀▀ █▀▀▀▀ ▀▀█▀▀               ██          ██  ██    ████    ▄▀▀▄  ▄▀▀▀▄       ▀▀▀▀▀▀▀         │
│▀▄▄▄  █▄▄▄    █             ████          ██    ██  ██  ██    ▀▄▄▀  █                           │
│    █ █       █                 ██      ██      ████    ██          █   ▄                       │
│▀▀▀▀  ▀▀▀▀▀   ▀         ██      ██    ██        ██      ██           ▀▀▀        ▄▄▄▄▄▄▄         │
│                          ██████    ██████████    ██████                         ▀███▀          │
│                        ▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄                       ▀            │
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S12 Menu list** — cursor on the left, names only, scroll bar on the right. Two visible rows:

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│█▄      ▄▀▀▀▀ ▀▀█▀▀ ▄▀▀▀▄ █▄  █ █▀▀▀▄ █▀▀▀▄ █   █       █▀▀▀▄ █▀▀▀▀ █     ▄▀▀▀▄ █   █         ▄█│
│███▄    ▀▄▄▄    █   █▄▄▄█ █ ▀▄█ █   █ █▄▄▄▀  ▀▄▀        █   █ █▄▄▄  █     █▄▄▄█  ▀▄▀          ▀█│
│██▀         █   █   █   █ █   █ █   █ █   █   █         █   █ █     █     █   █   █            █│
│▀       ▀▀▀▀    ▀   ▀   ▀ ▀   ▀ ▀▀▀▀  ▀▀▀▀    ▀         ▀▀▀▀  ▀▀▀▀▀ ▀▀▀▀▀ ▀   ▀   ▀            █│
│        ▄▀▀▀▀ ▀▀█▀▀ ▄▀▀▀▄ █▄  █ █▀▀▀▄ █▀▀▀▄ █   █       ▀▀█▀▀ █▀▀▀▀ █▄ ▄█ █▀▀▀▄                █│
│        ▀▄▄▄    █   █▄▄▄█ █ ▀▄█ █   █ █▄▄▄▀  ▀▄▀          █   █▄▄▄  █ █ █ █▄▄▄▀                █│
│            █   █   █   █ █   █ █   █ █   █   █           █   █     █   █ █                    █│
│        ▀▀▀▀    ▀   ▀   ▀ ▀   ▀ ▀▀▀▀  ▀▀▀▀    ▀           ▀   ▀▀▀▀▀ ▀   ▀ ▀                    █│
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│        █▄ ▄█ ▄▀▀▀▄ █   █       ▀▀█▀▀ █▀▀▀▀ █▄ ▄█ █▀▀▀▄                                        █│
│        █ █ █ █▄▄▄█  ▀▄▀          █   █▄▄▄  █ █ █ █▄▄▄▀                                        █│
│        █   █ █   █ ▄▀ ▀▄         █   █     █   █ █                                           ██│
│        ▀   ▀ ▀   ▀ ▀   ▀         ▀   ▀▀▀▀▀ ▀   ▀ ▀                                            █│
│█▄      █   █ █▄  █  ▀█▀  ▀▀█▀▀                                                                █│
│███▄    █   █ █ ▀▄█   █     █                                                                  █│
│██▀     █   █ █   █   █     █                                                                  █│
│▀        ▀▀▀  ▀   ▀  ▀▀▀    ▀                                                                  █│
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S13 Menu value edit** — arrows indicate UP/DOWN; OK stores, long OK or a 30 s timeout cancels. Wrapping is disabled at the ends of a range:

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│▄▀▀▀▀ ▀▀█▀▀ ▄▀▀▀▄ █▄  █ █▀▀▀▄ █▀▀▀▄ █   █       █▀▀▀▄ █▀▀▀▀ █     ▄▀▀▀▄ █   █                   │
│▀▄▄▄    █   █▄▄▄█ █ ▀▄█ █   █ █▄▄▄▀  ▀▄▀        █   █ █▄▄▄  █     █▄▄▄█  ▀▄▀                    │
│    █   █   █   █ █   █ █   █ █   █   █         █   █ █     █     █   █   █                     │
│▀▀▀▀    ▀   ▀   ▀ ▀   ▀ ▀▀▀▀  ▀▀▀▀    ▀         ▀▀▀▀  ▀▀▀▀▀ ▀▀▀▀▀ ▀   ▀   ▀                     │
│    ▄                            █▀▀▀▀       █▄ ▄█  ▀█▀  █▄  █                             ▄    │
│  ▄██                            ▀▀▀▀▄       █ █ █   █   █ ▀▄█                             ██▄  │
│ ▀███                            ▄   █       █   █   █   █   █                             ███▀ │
│   ▀█                             ▀▀▀        ▀   ▀  ▀▀▀  ▀   ▀                             █▀   │
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S14 Calibration** — zero calibration, step 1 (instructions) and step 2 (measuring, progress bar):

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│▄▀▀▀▄ ▄▀▀▀▄ █      ▄▄         ▀▀▀▀█ █▀▀▀▀ █▀▀▀▄ ▄▀▀▀▄                                           │
│█     █▄▄▄█ █      ▀▀           ▄▀  █▄▄▄  █▄▄▄▀ █   █                                           │
│█   ▄ █   █ █      ██         ▄▀    █     █ ▀▄  █   █                                           │
│ ▀▀▀  ▀   ▀ ▀▀▀▀▀             ▀▀▀▀▀ ▀▀▀▀▀ ▀   ▀  ▀▀▀                                            │
│▀▀█▀▀  ▀█▀  █▀▀▀▄       ▄▀▀▀▄ ▀▀█▀▀       ▄▀▀▀▄ █▄ ▄█ █▀▀▀▄  ▀█▀  █▀▀▀▀ █▄  █ ▀▀█▀▀ ▄▀▀▀▄       │
│  █     █   █▄▄▄▀       █▄▄▄█   █         █▄▄▄█ █ █ █ █▄▄▄▀   █   █▄▄▄  █ ▀▄█   █      ▄▀       │
│  █     █   █           █   █   █         █   █ █   █ █   █   █   █     █   █   █     ▀         │
│  ▀    ▀▀▀  ▀           ▀   ▀   ▀         ▀   ▀ ▀   ▀ ▀▀▀▀   ▀▀▀  ▀▀▀▀▀ ▀   ▀   ▀     ▀         │
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│▄▀▀▀▄ ▄▀▀▀▄ █      ▄▄         ▀▀▀▀█ █▀▀▀▀ █▀▀▀▄ ▄▀▀▀▄                                           │
│█     █▄▄▄█ █      ▀▀           ▄▀  █▄▄▄  █▄▄▄▀ █   █                                           │
│█   ▄ █   █ █      ██         ▄▀    █     █ ▀▄  █   █                                           │
│ ▀▀▀  ▀   ▀ ▀▀▀▀▀             ▀▀▀▀▀ ▀▀▀▀▀ ▀   ▀  ▀▀▀                                            │
│▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄     ▄▀▀  ▄▀▀▀▄ ██  █     │
│█ ▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄                           █    █▄▄▄  █ ▄▀█   ▄▀      │
│█ ████████████████████████████████████████                           █    █   █ █▀  █ ▄▀ ▄▄     │
│█▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄█     ▀▀▀   ▀▀▀  ▀  ▀▀     │
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S15 Fault screens** — the title row (icon + code + name) blinks at 2 Hz; the second row alternates every 1.5 s between the detail and the action. The heater is already off when the screen appears:

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│  ▄▀▄     █▀▀▀▀ ▄▀▀▀▄  ▄█         ▄▀▀▀▄ █   █ █▀▀▀▀ █▀▀▀▄       ▀▀█▀▀ █▀▀▀▀ █▄ ▄█ █▀▀▀▄         │
│ ▄▀ ▀▄    █▄▄▄  █ ▄▀█   █         █   █ █   █ █▄▄▄  █▄▄▄▀         █   █▄▄▄  █ █ █ █▄▄▄▀         │
│▄▀ █ ▀▄   █     █▀  █   █         █   █ ▀▄ ▄▀ █     █ ▀▄          █   █     █   █ █             │
│▀▀▀▀▀▀▀   ▀▀▀▀▀  ▀▀▀   ▀▀▀         ▀▀▀    ▀   ▀▀▀▀▀ ▀   ▀         ▀   ▀▀▀▀▀ ▀   ▀ ▀             │
│█   █ █▀▀▀▀ ▄▀▀▀▄ ▀▀█▀▀ █▀▀▀▀ █▀▀▀▄       ▄▀▀▀▄ █▀▀▀▀ █▀▀▀▀                                     │
│█▄▄▄█ █▄▄▄  █▄▄▄█   █   █▄▄▄  █▄▄▄▀       █   █ █▄▄▄  █▄▄▄                                      │
│█   █ █     █   █   █   █     █ ▀▄        █   █ █     █                                         │
│▀   ▀ ▀▀▀▀▀ ▀   ▀   ▀   ▀▀▀▀▀ ▀   ▀        ▀▀▀  ▀     ▀                                         │
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│  ▄▀▄     █▀▀▀▀ ▄▀▀▀▄  ▄█         ▄▀▀▀▄ █   █ █▀▀▀▀ █▀▀▀▄       ▀▀█▀▀ █▀▀▀▀ █▄ ▄█ █▀▀▀▄         │
│ ▄▀ ▀▄    █▄▄▄  █ ▄▀█   █         █   █ █   █ █▄▄▄  █▄▄▄▀         █   █▄▄▄  █ █ █ █▄▄▄▀         │
│▄▀ █ ▀▄   █     █▀  █   █         █   █ ▀▄ ▄▀ █     █ ▀▄          █   █     █   █ █             │
│▀▀▀▀▀▀▀   ▀▀▀▀▀  ▀▀▀   ▀▀▀         ▀▀▀    ▀   ▀▀▀▀▀ ▀   ▀         ▀   ▀▀▀▀▀ ▀   ▀ ▀             │
│▄▀▀▀▄ █  ▄▀                   ▄▀▀▀▄ █     █▀▀▀▀ ▄▀▀▀▄ █▀▀▀▄                                     │
│█   █ █▄▀         ▀▀▀▀▀       █     █     █▄▄▄  █▄▄▄█ █▄▄▄▀                                     │
│█   █ █ ▀▄        ▀▀▀▀▀       █   ▄ █     █     █   █ █ ▀▄                                      │
│ ▀▀▀  ▀   ▀                    ▀▀▀  ▀▀▀▀▀ ▀▀▀▀▀ ▀   ▀ ▀   ▀                                     │
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│  ▄▀▄     █▀▀▀▀ ▄▀▀▀▄ ▄▀▀▀▄       ▄▀▀▀▀ █▀▀▀▀ █▄  █ ▄▀▀▀▀ ▄▀▀▀▄ █▀▀▀▄     ▄ ▀▀█▀▀  ▀█▀  █▀▀▀▄   │
│ ▄▀ ▀▄    █▄▄▄  █ ▄▀█    ▄▀       ▀▄▄▄  █▄▄▄  █ ▀▄█ ▀▄▄▄  █   █ █▄▄▄▀   ▄▀    █     █   █▄▄▄▀   │
│▄▀ █ ▀▄   █     █▀  █  ▄▀             █ █     █   █     █ █   █ █ ▀▄  ▄▀      █     █   █       │
│▀▀▀▀▀▀▀   ▀▀▀▀▀  ▀▀▀  ▀▀▀▀▀       ▀▀▀▀  ▀▀▀▀▀ ▀   ▀ ▀▀▀▀   ▀▀▀  ▀   ▀         ▀    ▀▀▀  ▀       │
│▄▀▀▀▄ █   █ █▀▀▀▀ ▄▀▀▀▄ █  ▄▀       ▀▀█▀▀  ▀█▀  █▀▀▀▄                                           │
│█     █▄▄▄█ █▄▄▄  █     █▄▀           █     █   █▄▄▄▀                                           │
│█   ▄ █   █ █     █   ▄ █ ▀▄          █     █   █                                               │
│ ▀▀▀  ▀   ▀ ▀▀▀▀▀  ▀▀▀  ▀   ▀         ▀    ▀▀▀  ▀                                               │
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│  ▄▀▄     █▀▀▀▀ ▄▀▀▀▄ █▀▀▀▀       █▀▀▀▄ ▄▀▀▀▄ █   █ █▀▀▀▀ █▀▀▀▄       █     ▄▀▀▀▄ ▄▀▀▀▀ ▀▀█▀▀   │
│ ▄▀ ▀▄    █▄▄▄  █ ▄▀█ ▀▀▀▀▄       █▄▄▄▀ █   █ █ ▄ █ █▄▄▄  █▄▄▄▀       █     █   █ ▀▄▄▄    █     │
│▄▀ █ ▀▄   █     █▀  █ ▄   █       █     █   █ █▄▀▄█ █     █ ▀▄        █     █   █     █   █     │
│▀▀▀▀▀▀▀   ▀▀▀▀▀  ▀▀▀   ▀▀▀        ▀      ▀▀▀  ▀   ▀ ▀▀▀▀▀ ▀   ▀       ▀▀▀▀▀  ▀▀▀  ▀▀▀▀    ▀     │
│▄▀▀▀▄ █   █ █▀▀▀▀ ▄▀▀▀▄ █  ▄▀       █   █ ▄▀▀▀▀ █▀▀▀▄       ▄▀▀▀▄       █▀▀▀▄ █▀▀▀▄             │
│█     █▄▄▄█ █▄▄▄  █     █▄▀         █   █ ▀▄▄▄  █▄▄▄▀ ▄▄▄▄▄ █           █▄▄▄▀ █   █             │
│█   ▄ █   █ █     █   ▄ █ ▀▄        █   █     █ █   █       █   ▄       █     █   █             │
│ ▀▀▀  ▀   ▀ ▀▀▀▀▀  ▀▀▀  ▀   ▀        ▀▀▀  ▀▀▀▀  ▀▀▀▀         ▀▀▀        ▀     ▀▀▀▀              │
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S16 Warning at boot** (shown for 3 s, boot continues):

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│  ▄▀▄     █▀▀▀▀ █▀▀▀▀ █▀▀▀▄ █▀▀▀▄ ▄▀▀▀▄ █▄ ▄█       █▀▀▀▀ █▀▀▀▄ █▀▀▀▄ ▄▀▀▀▄ █▀▀▀▄               │
│ ▄▀ ▀▄    █▄▄▄  █▄▄▄  █▄▄▄▀ █▄▄▄▀ █   █ █ █ █       █▄▄▄  █▄▄▄▀ █▄▄▄▀ █   █ █▄▄▄▀               │
│▄▀ █ ▀▄   █     █     █     █ ▀▄  █   █ █   █       █     █ ▀▄  █ ▀▄  █   █ █ ▀▄                │
│▀▀▀▀▀▀▀   ▀▀▀▀▀ ▀▀▀▀▀ ▀     ▀   ▀  ▀▀▀  ▀   ▀       ▀▀▀▀▀ ▀   ▀ ▀   ▀  ▀▀▀  ▀   ▀               │
│█   █ ▄▀▀▀▀  ▀█▀  █▄  █ ▄▀▀▀▄       █▀▀▀▄ █▀▀▀▀ █▀▀▀▀ ▄▀▀▀▄ █   █ █     ▀▀█▀▀ ▄▀▀▀▀             │
│█   █ ▀▄▄▄    █   █ ▀▄█ █ ▄▄▄       █   █ █▄▄▄  █▄▄▄  █▄▄▄█ █   █ █       █   ▀▄▄▄              │
│█   █     █   █   █   █ █   █       █   █ █     █     █   █ █   █ █       █       █             │
│ ▀▀▀  ▀▀▀▀   ▀▀▀  ▀   ▀  ▀▀▀        ▀▀▀▀  ▀▀▀▀▀ ▀     ▀   ▀  ▀▀▀  ▀▀▀▀▀   ▀   ▀▀▀▀              │
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S17 Info pages** — UP/DOWN to page, long OK to leave. Planned pages: (1) PD and duty, (2) ADC raw, EMF in µV and VDDA, (3) MCU temperature, cold junction, tip profile, (4) firmware version, build id, serial number from the AT24CS02, reset cause and counters, (5) fault history:

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│█▀▀▀▄ █▀▀▀▄       ▄▀▀▀▄ █   █             █▀▀▀▄ ▄▀▀▀▄  ▄▄   ▄▀▀▀▄ █  ▄▀                         │
│█▄▄▄▀ █   █       ▀▄▄▄█ █   █             █▄▄▄▀ █ ▄▄▄  ▀▀   █   █ █▄▀                           │
│█     █   █          ▄▀ ▀▄ ▄▀             █     █   █  ██   █   █ █ ▀▄                          │
│▀     ▀▀▀▀         ▀▀     ▀               ▀      ▀▀▀         ▀▀▀  ▀   ▀                         │
│█▀▀▀▄ █   █ ▀▀█▀▀ █   █         ▄█  █▀▀▀▀ ██  █             ▄▀▀▀▄  ▄█   ▄▀▀▄  ▄▀▀▀▄             │
│█   █ █   █   █    ▀▄▀        ▄▀ █  ▀▀▀▀▄   ▄▀                ▄▄▀   █   ▀▄▄▀  █                 │
│█   █ █   █   █     █         ▀▀▀█▀ ▄   █ ▄▀ ▄▄             ▄   █   █         █   ▄             │
│▀▀▀▀   ▀▀▀    ▀     ▀            ▀   ▀▀▀  ▀  ▀▀              ▀▀▀   ▀▀▀         ▀▀▀              │
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**S18 First-run tip selection** — shown once (and after a factory reset); the heater stays disabled until a profile is chosen and the calibration has been done (zero point plus at least one more point, §5.7):

```text
┌────────────────────────────────────────────────────────────────────────────────────────────────┐
│▀▀█▀▀  ▀█▀  █▀▀▀▄       ▀▀█▀▀ █   █ █▀▀▀▄ █▀▀▀▀                                                 │
│  █     █   █▄▄▄▀         █    ▀▄▀  █▄▄▄▀ █▄▄▄                                                  │
│  █     █   █             █     █   █     █                                                     │
│  ▀    ▀▀▀  ▀             ▀     ▀   ▀     ▀▀▀▀▀                                                 │
│    ▄                █   █ █▀▀▀▀ █     █     █▀▀▀▀ █▀▀▀▄       █▀▀▀▄ ▀▀█▀▀                 ▄    │
│  ▄██                █ ▄ █ █▄▄▄  █     █     █▄▄▄  █▄▄▄▀       █▄▄▄▀   █                   ██▄  │
│ ▀███                █▄▀▄█ █     █     █     █     █ ▀▄        █ ▀▄    █                   ███▀ │
│   ▀█                ▀   ▀ ▀▀▀▀▀ ▀▀▀▀▀ ▀▀▀▀▀ ▀▀▀▀▀ ▀   ▀       ▀   ▀   ▀                   █▀   │
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

### 7.6 Menu tree

| # | Item (≤ 13 chars) | Values | Default | Step | Notes |
|---|---|---|---|---|---|
| 1 | SETPOINT | 150–450 °C, clamped to the tip maximum | 300 | 5 | also editable from the main screen |
| 2 | STANDBY DELAY | OFF, 1, 2, 3, 5, 10, 15, 20, 30 min | 5 | list | idle time without button activity |
| 3 | STANDBY TEMP | 100–250 °C | 150 | 10 | |
| 4 | AUTO OFF | OFF, 10, 20, 30, 60 min (counted in standby) | 30 | list | heater off, display off |
| 5 | BOOST | OFF, +20 … +100 °C and 10–120 s | OFF | 10 | optional feature |
| 6 | MAX TEMP | 200–450 °C | 400 | 10 | never above the tip's `t_max_c` |
| 7 | UNIT | °C / °F | °C | — | |
| 8 | TIP | WELLER RT (preliminary), CUSTOM (measured points), heater resistance in Ω | WELLER RT, calibration required | — | changes the temperature conversion; entering the heater resistance enables the wattage-based limit |
| 9 | POWER LIMIT | 5–60 W (or duty cap % if the heater resistance is unknown); SOURCE MAX in mA | 50 % duty; 3000 mA | 1 W | the source limit feeds the peak-current check of §6.6 |
| 10 | PD VOLTAGE | 9 V, 12 V (15 V only if the build ceiling allows) | **9 V** | — | applied immediately; raise to 12 V only after the charger tests (§6.6) |
| 11 | AUTO HEAT | ON / OFF | OFF | — | start heating after boot without pressing OK |
| 12 | CALIBRATION | ZERO, GAIN, CJC OFFSET, RESET | — | — | §5.7 |
| 13 | DISPLAY | BRIGHTNESS LOW/MED/HIGH, FLIP 180°, AUTO DIM | MED, off, on | — | |
| 14 | BUTTONS | SWAP +/− | off | — | |
| 15 | INFO | pages | — | — | |
| 16 | FACTORY RESET | confirm with long OK | — | — | clears settings and calibration |
| 17 | EXIT | | | | |

### 7.7 Navigation

```mermaid
stateDiagram-v2
    [*] --> Splash
    Splash --> PdWait
    PdWait --> Main: PD good
    PdWait --> PdDegraded: fallback level
    PdDegraded --> Main: after 3 s
    Main --> SetpointEdit: UP or DOWN
    SetpointEdit --> Main: OK or 2 s idle
    Main --> Menu: OK long
    Menu --> MenuEdit: OK
    MenuEdit --> Menu: OK stores, long OK cancels
    Menu --> Calibration: CALIBRATION
    Calibration --> Menu: done or cancel
    Menu --> Main: EXIT, long OK or 30 s idle
    Main --> Info: UP and DOWN together
    Info --> Main: long OK
    Main --> Fault: any fault raised
    Menu --> Fault: any fault raised
    Fault --> Main: acknowledged
```

Rules

- **The heater keeps regulating in every UI state** (menu, info, calibration), except while a calibration step explicitly turns it off. Faults pre-empt every screen.
- The UI never changes control parameters directly: it sends commands (`CMD_HEATER_TOGGLE`, `CMD_SET_SETPOINT`, `CMD_BOOST`, `CMD_STANDBY`) to the supervisor, which validates them.
- **Redraw policy:** the UI task wakes every 100 ms (or on an event), renders into the framebuffer, and the display driver pushes it only if it changed (or once per second regardless, §3.5). Blinking uses a 2 Hz phase counter.
- **Burn-in and lifetime** (panel rating 10 000 h): contrast drops after one minute in standby, the display is switched off in auto-off, and the static text blinks or changes in fault states. The panel is full-width, so pixel shifting is not possible.
- **Contrast levels:** LOW = `0x3F`, MED = `0x8F`, HIGH = `0xCF`.

### 7.8 String table (all ≤ 15 characters, uppercase)

`HEATING READY COOLING STANDBY BOOST OFF NO TIP LOW VOLTAGE SOURCE: 9V MAX REDUCED POWER PD REQUEST 9V WAITING FOR SRC E01 OVER TEMP E02 SENSOR/TIP E03 NO HEAT E04 OVER RANGE E05 POWER LOST E06 VDDA E07 MCU HOT E08 CONTROL EEPROM ERROR USING DEFAULTS CAL: ZERO TIP AT AMBIENT? COOL TIP FIRST` — keep them in a single `strings.h` so the host simulator, the firmware and the golden-screen tests use the same text.


---

## 8. Software flow

### 8.1 Boot flow

```mermaid
flowchart TD
    A[Reset] --> B["Clock 64 MHz, GPIO safe state: PA6 low, CFG pins high-Z, unused pins analog"]
    B --> C["Read reset cause, check option bytes (nBOOT_SEL)"]
    C --> D[UART log up]
    D --> E[Start IWDG]
    E --> F["I2C1 init at 100 kHz"]
    F --> G["EEPROM: header, settings slots A and B, calibration"]
    G -->|CRC bad| G2["Load defaults, warning W01"]
    G --> H["Display: init sequence, clear, wait 100 ms, display on, splash"]
    G2 --> H
    H -->|fails| H2["Mark DISPLAY_FAILED, continue"]
    H --> I["ADC: regulator, self-calibration, VREFINT, check VDDA 3.0 to 3.6 V"]
    H2 --> I
    I -->|VDDA bad| X[FAULT E06]
    I --> J["TIM3 frame running, PWM output disabled, control loop in dry-run"]
    J --> K["Raise I2C clock to 400 kHz if the display passed"]
    K --> L["PD: request target voltage"]
    L --> M["Supervisor: PD_WAIT"]
```

Key points

- Heater output is low from the first instruction after reset; the timer output is enabled only by `heater_set_duty_pm()` after the interlocks pass.
- Everything that can fail (EEPROM, display) degrades gracefully; only a bad VDDA or a dead ADC stops the boot.
- The I2C clock stays at 100 kHz until the display initialised correctly once; then 400 kHz.

### 8.2 Supervisor state machine

```mermaid
stateDiagram-v2
    [*] --> BOOT
    BOOT --> PD_WAIT: init done
    BOOT --> FAULT: fatal init error
    PD_WAIT --> OFF: PD good
    OFF --> HEAT: heater on, interlocks ok, tip check passed
    HEAT --> REG: within 5 K for 2 s
    REG --> HEAT: error above 15 K
    HEAT --> STBY: idle timeout
    REG --> STBY: idle timeout
    STBY --> HEAT: button or manual wake
    STBY --> OFF: auto-off timeout
    HEAT --> OFF: user off
    REG --> OFF: user off
    STBY --> OFF: user off
    HEAT --> PD_WAIT: power lost
    REG --> PD_WAIT: power lost
    STBY --> PD_WAIT: power lost
    HEAT --> FAULT: fault latched
    REG --> FAULT: fault latched
    STBY --> FAULT: fault latched
    OFF --> FAULT: fault latched
    FAULT --> OFF: acknowledged, cause cleared
```

| From | Event / guard | To | Actions |
|---|---|---|---|
| BOOT | init finished | PD_WAIT | `power_request(target)` |
| BOOT | fatal init error | FAULT | show error, heater stays off |
| PD_WAIT | PD good at ≥ `min_heat_v` | OFF | end splash; if `AUTO HEAT` post `CMD_HEATER_TOGGLE` |
| PD_WAIT | degraded or only 5 V | OFF | show S03; heating stays refused below `min_heat_v` ("LOW VOLTAGE") |
| OFF | `CMD_HEATER_TOGGLE` and all interlocks | HEAT | reset PID, run the verification pulse (§5.6) |
| HEAT | `abs(e) ≤ 5 K` for 2 s | REG | UI label READY |
| REG | `e > 15 K` for 0.5 s, or setpoint raised | HEAT | UI label HEATING |
| HEAT / REG | idle ≥ `standby_min`, or `CMD_STANDBY` | STBY | setpoint ← standby temperature, dim display |
| STBY | any button, or `CMD_STANDBY` | HEAT | restore setpoint and brightness |
| STBY | time in STBY ≥ `auto_off_min` | OFF | duty 0, display off |
| HEAT / REG / STBY | `CMD_HEATER_TOGGLE` | OFF | duty 0, integral cleared |
| HEAT / REG / STBY | PG lost (E05) | PD_WAIT | heater already forced off by the EXTI handler |
| any | latched fault | FAULT | heater off, fault screen |
| FAULT | OK pressed **and** cause cleared | OFF | clear latch |

"Idle" means: no button activity **and** the setpoint has not changed. (There is no motion or tilt sensor on the board.)

### 8.3 Control frame sequence

```mermaid
sequenceDiagram
    participant T as TIM3
    participant H as PA6 heater drive
    participant A as ADC1 + DMA
    participant C as control_step (ISR, prio 1)
    participant S as Supervisor (main loop)
    T->>H: frame start, PA6 high for CCR1 ticks
    T->>H: CC1 match, PA6 low (OFF window)
    T->>A: CC2 (t_meas), start burst
    A->>C: DMA complete interrupt
    C->>C: convert, filter, safety_fast, PID
    C->>T: write CCR1 (preload) for the next frame
    C-->>S: meas_t snapshot (seqlock) and heartbeat
    S->>S: state machine, UI commands, fault handling
```

### 8.4 Fault path (example: over-temperature)

```mermaid
sequenceDiagram
    participant C as control_step
    participant HT as heater
    participant F as fault
    participant S as Supervisor
    participant U as UI
    C->>C: T above T_cut for 1 s
    C->>HT: heater_force_off()
    C->>F: fault_raise(E01)
    S->>F: poll fault mask (20 ms)
    S->>S: state = FAULT
    S->>U: show fault screen E01
    U->>S: OK pressed
    S->>F: cause cleared? then clear latch
    S->>S: state = OFF
```

### 8.5 Setpoint change and persistence

```mermaid
sequenceDiagram
    participant B as Buttons
    participant U as UI
    participant S as Supervisor
    participant ST as Settings
    participant E as EEPROM job
    B->>U: UP held (repeat events)
    U->>S: CMD_SET_SETPOINT(n)
    S->>S: clamp to tip max and MAX TEMP, update setpoint
    S->>ST: settings_set(setpoint) marks dirty
    Note over ST: wait 3 s after the last change, at most one save every 10 s
    ST->>E: write older slot, payload pages first, CRC page last
    E-->>ST: done (about 40 ms, non-blocking)
```

### 8.6 Display driver recovery

```mermaid
flowchart TD
    A[I2C job completed] -->|ok| B["fail_count = 0"]
    A -->|NACK, bus error or timeout| C["fail_count++"]
    C --> D{"fail_count >= 3"}
    D -->|no| E[Retry the job once]
    D -->|yes| F["Bus recovery: 9 SCL pulses, STOP, re-enable I2C1"]
    F --> G[Full display init]
    G --> H{Init ok}
    H -->|yes| B
    H -->|no| I{"fail_count >= 10"}
    I -->|no| F
    I -->|yes| J["DISPLAY_FAILED: retry every 5 s, warning W02"]
```

### 8.7 Pseudo-code

```c
int main(void)
{
    board_init();                       /* clocks, GPIO safe state (PA6 low), SysTick */
    log_init();   reset_cause_log();   ob_check();
    iwdg_start();
    i2c_init(100000);
    settings_load();                    /* defaults + warning W01 on CRC failure */
    display_init();                     /* non-blocking; failure tolerated */
    adc_init();                         /* regulator, ADCAL, VREFINT check */
    frame_init(FRAME_US);               /* TIM3 running, PWM output still disabled */
    power_init();  sup_init();  ui_init();  cli_init();
    for (;;) {
        sched_run();                    /* runs the tasks of §4.5 when due */
        task_wdg();                     /* feeds IWDG only if both heartbeats advanced */
        __WFI();
    }
}

void ADC_DMA_complete_isr(void)         /* priority 1, once per frame */
{
    adc_burst_t b  = adc_take();
    int32_t     cj = cj_estimate();
    int32_t     t  = tc_emf_to_temp(tip, tc_sensor_convert(&b, &cal) + tc_temp_to_emf(tip, cj));
    flags_t     f  = plausibility(t, &b);
    safety_fast(t, f);                  /* may call heater_force_off() and fault_raise() */
    uint16_t duty = 0;
    if (heater_allowed())
        duty = pid_step(&pid, setpoint_active(), t, cj, duty_cap());
    else
        pid_reset(&pid);
    heater_set_duty_pm(duty);           /* CCR1 preload for the next frame */
    meas_publish(t, cj, b, duty, f);    /* seqlock */
    hb_ctrl++;
}

void PG_EXTI_isr(void)                  /* priority 0, PB1 rising: power good lost */
{
    heater_force_off();                 /* PA6 -> GPIO low, TIM3 output disabled */
    fault_raise(E05);
}

void sup_step(void)                     /* every 20 ms */
{
    cmd_t c;
    while (cmd_pop(&c)) handle_cmd(&c); /* validates every UI command */
    fault_mask_t m = fault_snapshot();
    if (m.latched) { state = FAULT; return; }
    switch (state) { /* transitions per §8.2 */ }
    hb_main++;
}
```

### 8.8 A typical session

| Time | Event |
|---|---|
| 0 s | USB-C plugged in; VBUS 5 V; CH224K asks for 5 V (CFG1 pulled high) |
| ~0.2 s | Buck up, MCU boots; heater pin already low |
| ~0.3–1.3 s | EEPROM load, display init, splash S01 |
| ~1.3 s | CFG pins set for the target voltage (9 V by default); screen S02 |
| ~1.5–2.5 s | PG low for 100 ms → PD good; screen S04 (OFF) |
| user presses OK | verification pulse (≤ 1.5 s), then HEAT; S06 |
| ~tens of seconds | within 5 K for 2 s → REG; S07 |
| 5 min idle | STBY; S09; dim after 1 min |
| 30 min in STBY | OFF; display off |
| unplug | VBUS collapses; MCU browns out; heater pin falls to off by hardware |

---

## 9. Persistent data

### 9.1 EEPROM map (AT24CS02, 256 bytes, 8-byte pages)

| Offset | Size | Content |
|---|---|---|
| 0x00 | 16 | Header: magic `"WRT1"` (4), layout version (1), flags (1), reserved (8), CRC-16 (2) |
| 0x10 | 64 | **Settings slot A**: sequence number `u32`, payload (58), CRC-16 |
| 0x50 | 64 | **Settings slot B** (same format) |
| 0x90 | 48 | **Calibration block** + CRC-16 |
| 0xC0 | 48 | **Measured tip profile** (kind 2: name, `t_max_c`, heater resistance, up to 4 calibration points of temperature and EMF) + CRC-16 |
| 0xF0 | 16 | **Counters**: boot count, heater minutes, last fault, last reset cause + CRC-16 (written rarely) |

The read-only 128-bit serial number lives in a separate area of the chip (device address 0x58, word address 0x80) and is shown as an 8-digit hex value derived from its CRC-32.

### 9.2 Data structures (draft)

```c
typedef struct __attribute__((packed)) {   /* settings payload, version 1 (58 bytes incl. reserved) */
    int16_t  setpoint_c;        /* 150..450 */
    int16_t  standby_temp_c;    /* 100..250 */
    int16_t  max_temp_c;        /* 200..450 */
    int16_t  boost_delta_c;     /* 0 = off */
    uint16_t boost_s;           /* 10..120 */
    uint16_t duty_cap_pm;       /* used if the heater resistance is unknown */
    uint8_t  power_limit_w;     /* 0 = use duty cap */
    uint8_t  standby_min;       /* 0 = off */
    uint8_t  auto_off_min;      /* 0 = off */
    uint8_t  pd_target_v;       /* 9, 12, 15 */
    uint8_t  tip_index;         /* 0xFF = none selected yet */
    uint8_t  contrast;          /* 0 LOW, 1 MED, 2 HIGH */
    uint8_t  flags;             /* b0 unit F, b1 flip display, b2 swap +/-, b3 auto dim, b4 auto heat */
    uint16_t source_max_ma;     /* PD source current limit, default 3000 (§6.6) */
    uint8_t  reserved[37];
} settings_v1_t;

typedef struct __attribute__((packed)) {   /* calibration block */
    int32_t  zero_nv;           /* input-referred offset */
    int32_t  gain_ppm;          /* limited to ±50 000 */
    int16_t  cj_offset_cdeg;    /* 0.01 °C */
    uint16_t flags;             /* b0 zero valid, b1 gain valid */
    uint32_t cal_count;
    uint8_t  reserved[28];
    uint16_t crc16;
} cal_v1_t;

typedef struct __attribute__((packed)) {   /* measured tip profile (kind 2), 40 bytes in a 48-byte block */
    char     name[8];
    uint16_t t_max_c;
    uint16_t heater_r_mohm;     /* 0 = unknown */
    uint8_t  n_points;          /* 1..4; the origin (0 °C, 0 nV) is implicit */
    uint8_t  reserved;
    struct { uint16_t temp_c10; int32_t emf_nv; } pt[4];   /* temperature in 0.1 °C, EMF in nV, strictly increasing */
    uint16_t crc16;
} tip_custom_v1_t;
```

### 9.3 Slot protocol

- **Load:** read both settings slots; a slot is valid if its CRC matches; use the valid slot with the higher sequence number (wrap-safe compare). Neither valid → load defaults and raise W01.
- **Save:** write the *older* slot with `seq + 1`. Write the payload pages first and the page holding the CRC **last**, so a power loss during the ~40 ms write leaves an invalid slot and the previous slot is still intact.
- **Policy:** mark dirty on change; save 3 s after the last change; at most one save per 10 s; never start a save inside the I2C quiet window; ACK polling (about 5 ms per page) is done by the job state machine, not by blocking.
- **CRC:** CRC-16/CCITT-FALSE (polynomial 0x1021, initial value 0xFFFF).
- **Wear:** each byte is rated for a million cycles [Verify]; two alternating slots and debounced saves make wear a non-issue.
- **Migration:** a newer firmware reads older layout versions and upgrades them in RAM; an unknown newer version is treated as invalid (defaults) and is never overwritten until the user saves.
- **Factory reset:** erase header and both slots, reset calibration to defaults; the next boot goes through S18 (tip selection).


---

## 10. Test and bring-up plan

### 10.1 Host tests (no hardware)

| Suite | What it proves |
|---|---|
| `tc_math` | LUT inverse is monotonic; forward/inverse round-trip error < 0.1 K; clamping at both ends; cold-junction addition |
| `filter` | trimmed mean rejects outliers; IIR step response |
| `pid` | on a simulated first-order thermal plant with delay, ADC quantisation and noise: overshoot and settling targets, anti-windup, saturation, slew limit, bumpless transfer |
| `supervisor` | every transition of §8.2 and every *illegal* transition (table-driven) |
| `fault` | latching, auto-clear, priority of faults |
| `settings` | A/B slot logic with **power-loss injection at every byte** of a save: one valid slot always survives |
| `crc16` | known vectors |
| `buttons` | debounce, long press, repeat acceleration with a fake clock |
| `ch224k` | the CFG bit sequences change one bit at a time and `(0,1,0)` is never produced |
| `power_mgr` | PG scenarios: timeout step-down, collapse during heating, retry limits |
| `ui_golden` | renders S01–S18 for a set of states and compares the framebuffer with golden files (the half-block text format used in §7.5) |

A **plant simulator** (first-order thermal model with a dead time, tip heat capacity, ambient loss and the heater power `V² / R`) lets you tune the PID gains before touching the iron. Starting point from one community report (an RT pen at 9 V / 3 A ≈ 27 W reaches 350 °C from 25 °C in ≈ 6 s): effective heat capacity ≈ 0.5 J/K, dead time ≈ 100 ms [Assumed — replace with measured values from §10.7].

### 10.2 Equipment

- USB-C PD chargers whose PDO lists are known (a PD tester, or the charger label); an inline USB-C power meter.
- Logic analyser with I2C decoding; oscilloscope (PA6 / `OUT_CH1`, PG, SCL/SDA, `T_CH1`).
- A **dummy load** (power resistor ≥ 25 W) in place of the heater for the first PWM tests.
- A **thermocouple simulator**: a mV source or a precision divider feeding `IN_CH1` (J3 ring) to inject 0–8 mV.
- A reference thermometer for calibration; the real tip last.
- Tag-Connect cable + ST-Link/J-Link; USB-UART adapter (remember the TX/RX crossing on J4).

### 10.3 First-heat checklist (all must pass before connecting a real tip)

1. PA6 is low immediately after reset and with the MCU unpowered; `OUT_CH1` is off.
2. With the dummy load: scope PA6 and `OUT_CH1` — frame length, ON/OFF window, `t_blank`, duty clamp (`duty_max_pm`).
3. The ADC burst starts exactly at `t_meas`, outside any I2C traffic, and `control_step()` finishes in ≤ 150 µs (GPIO toggle measurement).
4. Pulling PG high (or removing the source) switches the heater off in < 1 ms and shows E05.
5. An IWDG reset leaves the heater off and the unit in OFF afterwards.
6. mV-source injection: temperature reading tracks, over-range → E04, over-temperature → E01.
7. Open `IN_CH1` and a reversed polarity both end in "NO TIP" / E03 and never in a heating loop.

### 10.4 Fault injection matrix

| Fault | How to inject |
|---|---|
| E01 OVER TEMP | raise the injected EMF above `T_cut` |
| E02 SENSOR/TIP | disconnect the ring contact; over-range EMF |
| E03 NO HEAT | tip or load with an open heater; reversed polarity |
| E04 OVER RANGE | inject an EMF above full scale |
| E05 POWER LOST | unplug the source while heating; pull PG high |
| E06 VDDA | debug override of the VREFINT result |
| E07 MCU HOT | debug override of the temperature sensor |
| E08 CONTROL | debug build that masks the TIM3 CC2 interrupt |
| W01 EEPROM | corrupt a slot with `eeprom wipe` or by writing garbage |
| W02 DISPLAY | hold SDA low; disconnect the OLED |

### 10.5 Acceptance criteria

| Requirement | Test | Criterion |
|---|---|---|
| FR-1 | Steady-state regulation with a real tip at several setpoints | within ±3 K of an external reference (after calibration) |
| FR-2 | 20 plug cycles with each charger | PD good every time; heater refused until PG |
| FR-3 | Golden screens, setpoint edit | matches the mock-ups; edit latency < 200 ms |
| FR-4 | Standby/auto-off timers | within ±2 s |
| FR-5 | Power loss during a save (host and on hardware) | one valid slot always remains |
| FR-6 | Zero and gain calibration repeated 5× | repeatability ±2 K |
| FR-7 | Fault matrix (§10.4) | every fault reaches the right screen with the heater off |
| FR-8 | Console commands | each command in §4.10 works |
| NFR-1 | Scope timing | heater off ≤ 50 ms after a fault, < 1 ms after PG loss |
| NFR-2 | Disconnect the OLED / hold SDA low during regulation | frame jitter unchanged, regulation unaffected |
| NFR-3 | Forced resets (IWDG, BOR, SW) | heater off; stays OFF after boot |
| NFR-4 | Build size report | ≤ 32 KB flash, ≤ 4 KB RAM |
| NFR-5 | GPIO toggles around `control_step()` | ≤ 150 µs |

### 10.6 Charger test matrix

Fill one row per charger before relying on 12 V (a PD tester or a USB-C meter with PDO read-out is ideal):

| Charger (model, rated power) | PDO list (V / A) | 9 V granted | 12 V granted | PG behaviour | Peak current on the meter while heating | Collapse or OCP | Notes |
|---|---|---|---|---|---|---|---|
| | | | | | | | |

Procedure per charger: plug in, watch PG and the meter during the 5 V → target transition, then heat at the power limit while logging PG and the voltage; repeat 20 plug cycles.

### 10.7 Tip characterisation (before M7)

For each Weller RT tip you want to support:

1. Measure the heater resistance with the tip cold (low-ohm range; include the cable and jack resistance by measuring at the jack) and record it as `heater_r_mohm`.
2. With the tip at ambient, read the EMF through the console (`tc`): it should be close to zero after the zero calibration; note the noise.
3. Take 3–4 reference points between ambient and the highest working temperature with an external thermometer clamped to the tip, or with solder melting points (§5.7), and store them as the measured tip profile.
4. Check the highest point against the over-range limit: if the EMF at your maximum temperature is above ≈ 8 mV the amplifier saturates (E04). This is the "may not work" case you described, and it shows up in the first measurement.
5. Record the heat-up time to 350 °C at a known power to replace the plant-simulator defaults of §10.1.

---

## 11. Implementation roadmap and risks

### 11.1 Milestones

| # | Milestone | Content | Exit criterion |
|---|---|---|---|
| M0 | Tooling and skeleton | CMake, linker script, startup, 64 MHz clock, SysTick, UART, IWDG, reset-cause print, option-byte check; host build with a first unit test | "hello" on the UART; flash/debug works through the Tag-Connect; CI builds both targets |
| M1 | Safe pins | GPIO safe-state table, `heater_force_off()`, unused pins analog, console skeleton | scope proof of checklist item 1 of §10.3; `HEATER_ENABLED=0` |
| M2 | I2C and EEPROM | `i2c_bus` (IRQ + DMA, timeouts, recovery), `at24cs02`, CRC, settings A/B slots with the power-loss test | scan shows 0x3C/0x50/0x58; settings survive 1000 save cycles and injected power loss |
| **M3** | **Display bring-up** | ladder T0–T8 of §3.6; fonts, framebuffer, flush, soft refresh, recovery | **T6 and T7 pass.** This is the milestone that stalled the first attempt — do it before anything else on the user-visible side |
| M4 | PD control | `ch224k`, `power_mgr`, PG interrupt, 9/12 V requests | 20 plug cycles with at least two chargers; E05 behaviour verified |
| M5 | Analog chain | ADC + DMA + oversampling, VREFINT, `tc_sensor`, `tc_math`, filters, calibration, first tip characterisation (§10.7) | mV-source test: reading tracks within the expected tolerance; noise figure recorded |
| M6 | Heater drive | TIM3 frame, interlocks, quiet window, duty clamp — **dummy load only** | §10.3 items 1–5 |
| M7 | Control and safety | PID, power limit, faults, verification pulse, watchdog, supervisor FSM | fault matrix passes; regulation works on the real tip at low power first |
| M8 | UI | all screens, menu, settings, calibration UI, golden-screen tests | every screen matches §7.5 |
| M9 | Integration and tuning | PID tuning (and optional auto-tune), soak test (8 h), charger matrix, noise review, release option bytes | acceptance table of §10.5 complete |

Suggested order of attack: M0 → M1 → M2 → **M3** → M4 → M5 → M6 → M7 → M8 → M9. The display (M3) comes before the heater so that every later step has a working console *and* a screen to report on.

### 11.2 Risk register

| ID | Risk | L | I | Mitigation | Milestone |
|---|---|---|---|---|---|
| R1 | Display unreliable again (config mistakes, FPC joints, no RES#) | M | H | §3: verified init, test ladder, recovery, spare panel; Appendix D fix | M3 |
| R2 | The Weller RT sensor's range exceeds the amplifier (≈ 8.2 mV) or its polarity is wrong (accepted for this revision) | M | H | tip characterisation at M5 (§10.7); calibrated tip profile; E04 makes it visible immediately; a gain change would need a hardware edit | M5 |
| R3 | PD source collapses under the heater's peak current (V/R, §6.6) | M | M | default 9 V, power limit, step the PD level down before the duty cap, charger matrix (§10.6) | M4, M7 |
| R4 | Measurement noise from PWM, I2C traffic and ground bounce | M | M | blank time, quiet window, trimmed mean, scope review | M5, M6 |
| R5 | Tip presence undetectable | M | M | verification pulse, E03; Appendix D pull-up | M7 |
| R6 | Cold-junction error (no sensor) | M | L | internal sensor + calibration; NTC in Appendix D | M5 |
| R7 | Q2 / R9 over-stress above 12 V | L | M | 20 V locked out; 15 V requires a hardware review | M4 |
| R8 | Settings corruption | L | M | A/B slots, CRC, power-loss tests | M2 |
| R9 | Option-byte misconfiguration (BOOT0 divider) | L | M | boot-time check with a warning | M0 |
| R10 | Scope creep (boost, auto-tune, extra screens) | M | L | marked optional; frozen after M8 | — |
| R11 | AI-generated code contains invented register values, wrong pin facts or an unsafe heater path | M | H | fact sheets (§2, Appendix F), host tests first, LL examples as references, the safety-review gate (§13.8) | all |

(L = likelihood, I = impact: L/M/H.)

---

## 12. Open questions

**Answered (2026-11-16)**

| # | Question | Your answer | Effect |
|---|---|---|---|
| Q1 | Which tip or iron is this for? | Weller RT series — "should work but may not", not important for this revision | WELLER RT (preliminary) profile plus measured calibration points; heater resistance and power limit are configured, not assumed (§5.3, §10.7); risk R2 accepted |
| Q2 | Which PD chargers will be used? | Will test some later | default 9 V, ceiling 12 V, charger matrix (§6.6, §10.6) |
| Q5 | Which firmware stack? | My preference; the firmware will be written with AI | C11 + ST LL + CMake (§4.2); AI guide (§13) |
| Q6 | Exact OLED part number? | Not known: generic AliExpress part | parameterised driver, address probe (§3.1a) |
| Q7 | Fix RES# in hardware first? | Firmware only first; fix the hardware if issues arise | §3.7; Appendix D1 stays on the shelf |

**Still open — the draft proceeds with the stated default**

| # | Question | Default used in this draft |
|---|---|---|
| Q3 | Start heating automatically at power-up? | No (`AUTO HEAT` off) |
| Q4 | Which way up is the display and which button is where in the finished unit? | BTN1 = OK, BTN3 = UP, BTN2 = DOWN; flip and swap are settings |
| Q8 | Is a respin planned? | No; Appendix D is optional |
| Q9 | Default unit and range | °C, 150–450 °C, default setpoint 300 °C |
| Q10 | Is the fitted CH224 a K variant? | Assumed K; the firmware never drives codes above 12 V unless configured (§6.3) |
| Q11 | Product name for the splash screen | "WRT" |
| Q12 | Heater resistance and sensor sensitivity of your RT tips | placeholders until measured (§10.7) |
| Q13 | Which PD levels do your chargers actually offer (PDO lists)? | 9 V |


---

## 13. AI-assisted implementation guide

You will create the firmware with AI. This section makes the document usable as a specification for that: how to cut the work into pieces an AI can finish *and prove*, what it must never guess, and how you feed hardware results back.

### 13.1 Working principles

1. **Spec first, small slices.** One task card (§13.4) per session or branch. A card names the spec sections, the deliverables, the host-side acceptance tests and the hardware gate.
2. **Tests before code for everything that is pure logic** (§10.1). Hardware steps start only after the host tests are green, so most mistakes are caught without touching the board.
3. **Facts, not recall.** Pin numbers, alternate functions, DMA request IDs and IRQ names come from §2 and from the CMSIS headers and RM0444 — never from the model's memory. Every register write in a driver carries a comment naming the RM0444 register and bit.
4. **The document stays the source of truth.** If the implementation has to deviate, the AI proposes a minimal diff to this document in the same change.
5. **You own hardware truth.** The AI cannot see the board. You run the hardware gates and paste the evidence back (§13.7).
6. **The heater path is special** and has its own review gate (§13.8).

### 13.2 What to give the AI at the start of a session

- The project-instruction file (Appendix F) in the repository root (`CLAUDE.md`, or `AGENTS.md` for other tools).
- This document, or the sections named on the task card.
- For peripheral work: the matching RM0444 chapter and the LL example from the STM32CubeG0 package (NUCLEO-G031K8) as *reference code to adapt*, not to copy blindly.
- The current bring-up log: what already works and what you measured.

### 13.3 The loop for each task

1. The AI restates the task and lists its assumptions and every ambiguity it sees in the spec; you answer.
2. The AI writes the host tests (or golden files) first.
3. The AI implements, builds with `-Wall -Wextra -Wconversion`, runs the host tests and static analysis, and reports the size budget (§4.7).
4. You flash, run the hardware gate and paste the evidence (§13.7).
5. The AI diagnoses from the evidence (ranked causes plus the smallest experiment that tells them apart), or the task is closed and committed with its ID.

### 13.4 Task cards

| ID | M | Task | Spec | Host-side acceptance | Hardware gate (you) |
|---|---|---|---|---|---|
| T01 | M0 | Repository skeleton: CMake presets `host` and `fw`, arm-none-eabi toolchain file, linker script, startup file, `tools/check.sh` (format, cppcheck, size budget) | §4.2 | the `host` preset builds and runs one dummy test; the `fw` preset links | — |
| T02 | M0 | Clock 64 MHz, SysTick (`millis`, `micros`), GPIO safe-state table, UART TX (DMA) and log, reset-cause print, option-byte check, IWDG | §2.2, §2.3, §2.9, §4.4, §4.9 | ring-buffer and log-formatter tests | boot banner on the UART; PA6 reads low |
| T03 | M0 | Host simulator skeleton: stubs, fake clock, terminal renderer in the half-block format of §7.5 | §4.2, §7.1 | the simulator prints an empty 96 × 16 frame | — |
| T04 | M1 | `heater_force_off()`, safe-state table, console skeleton (`help`, `ver`, `status`) | §2.4, §5.6 | force-off is idempotent; default-state test | scope: PA6 low after reset and with the MCU unpowered |
| T05 | M2 | `i2c_bus`: master, job queue, DMA, timeouts, bus recovery | §2.7, §3.5, §4.4 | queue logic against a fake bus with NACK and timeout injection | `i2c scan` shows 0x3C or 0x3D, 0x50 and 0x58 |
| T06 | M2 | `at24cs02`: page read/write, ACK polling, serial number | §9.1 | fake EEPROM model including page wrap | `eeprom serial`; write and read back a pattern |
| T07 | M2 | CRC-16, settings A/B slots, defaults, migration, calibration and tip blocks | §9 | power-loss injection at every byte; CRC vectors | settings survive a reboot; `cfg get` / `cfg set` |
| T08 | M3 | `ssd1306` driver, `display_variants`, probe, init, flush, sleep, soft refresh, recovery | §3, Appendix B, §8.6 | byte streams equal §3.4; recovery transitions under injected errors | ladder T1–T4 (§3.6) |
| T09 | M3 | `gfx` and fonts (`tools/gen_fonts.py`), framebuffer primitives, big digits, icons | §7.1, §7.3 | golden frames equal the mock-ups of §7.5 | ladder T5 |
| T10 | M3 | Display soak and fault-injection hooks (`oled test`, counters) | §3.5, §3.6 | — | ladder T6–T8 |
| T11 | M4 | `ch224k`, `power_mgr`, PG interrupt | §6 | one-bit CFG sequences, `(0,1,0)` never produced, PG scenarios | 9 V (and 12 V) with at least two chargers; fill the matrix of §10.6 |
| T12 | M5 | `adc_dma`: calibration, oversampling, VREFINT, temperature sensor, burst | §5.1 | fake ADC feed | `adc` console values plausible; noise with the input shorted |
| T13 | M5 | `tc_sensor`, `tc_math`, `filter`, calibration math, measured tip profile | §5.1–5.3, §5.7 | LUT and linear round trip under 0.1 K, trimmed mean, multi-point interpolation | mV-source injection; first tip characterisation (§10.7) |
| T14 | M6 | `tim_frame` and `heater` driver: frame, CC1/CC2, duty clamp, interlock, force-off, I2C quiet window | §5.4, §2.4 | duty-to-CCR arithmetic, clamp, interlock truth table | scope: §10.3 items 1–3 with the dummy load |
| T15 | M7 | `pid`, plant simulator, `control_step` | §5.5, §10.1 | step-response targets, anti-windup, slew limit, bumpless transfer | dummy load, then a real tip at low power |
| T16 | M7 | `fault`, `safety`, watchdog heartbeat | §5.6, §4.5 | latching, auto-clear, priority, heartbeat stall | §10.3 items 4–7 and the matrix of §10.4 |
| T17 | M7 | `supervisor` state machine and command queue | §8.2 | table-driven transitions, including the illegal ones | session timeline of §8.8 |
| T18 | M8 | `buttons`: debounce, long press, repeat | §7.2 | fake-clock tests | the console shows the events |
| T19 | M8 | UI core and all screens | §7.3–7.8, §8 | golden frames for S01–S18 | visual check on the panel |
| T20 | M8 | Menu, settings editing, calibration UI | §7.6, §5.7 | scripted menu navigation | calibration run with a real tip |
| T21 | M9 | Soak test, PID tuning, charger matrix, logging polish, release option bytes | §10, §2.9 | — | acceptance table of §10.5 |
| T22 | M9 (optional) | Auto-tune and boost | §5.5 | simulator | — |

### 13.5 Watch-outs for the riskiest tasks

**T05 — I2C bus**

- I2C1 on PA9 (SCL) / PA10 (SDA), AF6, open-drain, internal pull-ups off (external 4k7), no SYSCFG remap.
- `TIMINGR` must be computed for the kernel clock actually selected in `I2C1SEL`. Put the arithmetic (PRESC, SCLDEL, SDADEL, SCLH, SCLL) in a comment and confirm the resulting SCL frequency and rise time on the analyser. 100 kHz first, 400 kHz later.
- DMA through DMAMUX1: I2C1_TX = request 11, I2C1_RX = request 10 (§2.3). One transfer ≤ 255 bytes, so no reload logic.
- Handle NACKF, BERR, ARLO, OVR and timeout in the ISR; every error path ends in a callback with an error code, never in a hang. Timeouts come from SysTick.
- Bus recovery: disable the peripheral, drive SCL/SDA as open-drain GPIO, clock SCL up to 9 times until SDA is high, send STOP, re-enable.
- Pick one address convention (7-bit) and document it in the header; the vendor's 0x78 is the 8-bit form of 0x3C.

**T08 — SSD1306**

- Never block. Init is a queue of jobs with the delays of §3.4 (≥ 20 ms before, 100 ms before `AF`).
- The charge pump command is `8D 14`; never `8D 10` in run mode (§3.1 errata). Clear GDDRAM before `AF`.
- Every geometry parameter comes from `display_variant_t`; no literals in the driver.
- Framebuffer is page-major: one byte = 8 vertical pixels, bit 0 on top, 96 × 2 bytes.
- Unit test: the byte streams for init, flush and sleep equal the golden listing of §3.4 (hex dump inside the test).

**T11 — PD**

- CFG2/CFG3 are push-pull outputs (no external pull-ups); CFG1 is released (input, high-Z) for 5 V and driven low otherwise.
- One CFG bit at a time; never `(0,1,0)`; CFG2 and CFG3 sit on different ports, so a "simultaneous" change does not exist (§6.3).
- PG is active low; debounce 100 ms. The EXTI handler only forces the heater off and raises a flag.
- Unit-test the sequencer with a fake GPIO that records every pin change in order.

**T12 — ADC**

- Enable the ADC voltage regulator, wait the start-up time, run the self-calibration (`ADCAL`), then enable the ADC.
- Channels: IN3 (PA3), IN12 temperature sensor, IN13 VREFINT. The internal channels need their enable bits in the ADC common register [Verify in RM0444] and a sampling time ≥ 5 µs.
- DMA request 5 (DMAMUX1). Oversampling 16× with no shift gives 16-bit results (§5.1).
- VDDA from VREFINT: `3.0 V × VREFINT_CAL / data`; calibration values at the addresses in §5.1.
- No HAL, no floating point.

**T14 — TIM3 frame and heater driver**

- PA6 = TIM3_CH1, AF1. At reset and until the interlocks pass, PA6 is a GPIO output driven low; only `heater_set_duty_pm()` hands the pin to the timer.
- PWM mode 1, CCR1 preload on, CC2 interrupt at `t_meas`, update interrupt at frame start (§5.4).
- CCR1 is clamped to `t_meas − t_blank`: "always on" must be impossible by construction, with a host test for the clamp.
- `heater_force_off()`: ISR-safe, idempotent, switches PA6 back to GPIO low and masks the timer output.
- Unit tests: duty-to-CCR mapping at the limits, the clamp, the interlock truth table.

### 13.6 Chip-specific pitfalls (checklist for the AI and for review)

1. Use names that exist in `stm32g031xx.h` and in the startup file. A name that does not compile is an invented one.
2. Alternate functions: PA6 AF1 (TIM3_CH1), PA9/PA10 AF6 (I2C1), PB6/PB7 AF0 (USART1) — §2.2. Set the AFR bits before switching MODER to alternate-function mode.
3. Every peripheral needs its RCC enable bit (GPIOA/B/C, DMA1, DMAMUX1, TIM3, ADC, I2C1, USART1, CRC, SYSCFG); every DMA channel needs the DMAMUX request ID from §2.3.
4. Set the flash latency before raising the clock (2 wait states at 64 MHz).
5. Do not reconfigure PA13/PA14 (SWD). Keep them at their reset defaults, otherwise the chip becomes hard to reach (connect-under-reset through J2 still works).
6. **The Cortex-M0+ has no hardware divide, no 64-bit multiply and no exclusive-access instructions.** Avoid divisions in ISRs; C11 `atomic_*` read-modify-write is not lock-free here, so use short `__disable_irq()` critical sections or single-writer designs; use aligned accesses only — never cast an EEPROM buffer to a packed-struct pointer, parse it with `memcpy`.
7. Shared ISR data: `volatile`, one writer, a seqlock for multi-word snapshots (§4.6).
8. No `malloc`, no `printf("%f")`; use newlib-nano (`--specs=nano.specs`) or a tiny own formatter.
9. Freeze the IWDG while debugging (`DBGMCU` freeze bit) so that halting does not cause reset loops.
10. Never copy I2C `TIMINGR`, PLL or ADC clock values from an example written for another clock tree; recompute them (§13.5).
11. Option bytes: `nBOOT_SEL` must stay 1 (§2.9). The application never writes option bytes except through an explicit, guarded console command.
12. Anything about the CH224K behaviour, the OLED variant or the Weller tip that is not in this document is *unknown*: the AI must ask or make it a parameter, not guess.

### 13.7 Feedback protocol — what you paste back

| Gate | Paste back |
|---|---|
| T02 | the first 30 lines of the UART boot log; whether PA6 reads low |
| T05 | `i2c scan` output; an analyser or scope capture of one transaction (clock frequency, rise time) |
| T08 | for each ladder step: pass or fail and a photo of the panel; on failure the matching symptom row of §3.3 and the results of `oled raw` experiments |
| T11 | PD tester or USB-meter readings (voltage and current) and the UART lines showing PG changes |
| T12, T13 | `adc` and `tc` output with the input shorted and at two or three mV-source values |
| T14 | scope capture of PA6 and `T_CH1` triggered on the falling edge of PA6, with the ADC window marked by a debug GPIO toggle |
| T15–T17 | a log excerpt of a heat-up (temperature, setpoint, duty, PG) and the fault screens reached |

Keep these in `docs/bringup_log.md`, one dated entry per gate, so a later session can start from facts instead of memory.

### 13.8 Safety-review gate for the heater path

Files in scope: `heater.c`, `tim_frame.c`, `control.c`, `safety.c`, `power_mgr.c`, `supervisor.c`, `gpio.c` (safe-state table), `fault.c`.

Before the first heating with a real tip, a human reviews:

1. PA6 is low from the first instruction after reset, and the only code that sets PA6 or enables TIM3 CH1 is in `heater.c`.
2. The AI lists every code path that could leave PA6 high after a fault or reset; each one is closed.
3. `heater_allowed()` implements all seven interlocks of §5.6 and has a truth-table test.
4. `heater_force_off()` is callable from every ISR and is covered by tests.
5. The control ISR cannot be starved: priorities as in §2.3, no blocking calls in ISRs, stack budget checked.
6. The IWDG is fed only when both heartbeats advance; each is tested by stalling it.
7. After any reset the supervisor starts in OFF.
8. `HEATER_ENABLED=0` really prevents the timer output from being enabled (host test and scope).
9. The dummy-load session of §10.3 has passed.

Rule: changes to those files need the full host test suite and a note in the commit message saying which checklist items were re-verified.

### 13.9 Prompt patterns

1. **Implement a card:** "Implement task T08 from `docs/firmware_draft.md` (§3, Appendix B, §8.6). Before writing code, list your assumptions and any ambiguity in the spec. Then write the host tests first, then the implementation. Do not touch files outside the task's deliverables. Cite the RM0444 register and bit for every register write."
2. **Register-level work:** "For each register write in `i2c_bus.c`, add a comment with the RM0444 register and bit and the reason for the value. Show the `TIMINGR` calculation for 100 kHz and 400 kHz with the numbers."
3. **Heater review:** "Review `heater.c`, `tim_frame.c`, `control.c`, `safety.c` against §5.6 and the checklist of §13.8. List every path that can drive PA6 high. Report anything that can leave it high after a fault, a reset or a watchdog expiry."
4. **Debug from evidence:** "Here is the UART log and the scope description for gate T08 step T3. Give the three most likely causes ranked by likelihood and the smallest experiment that separates them."
5. **Keep the document honest:** "The implementation deviates from §X because Y. Propose a minimal diff to `docs/firmware_draft.md`."
6. **Refactor safely:** "Do not change behaviour. All host tests must stay green. Report the size change."

---

## Appendix A — Full MCU pin table

| Pin | Name | Net | Use |
|---|---|---|---|
| 1 | PC14 | USB_CFG2 | CH224K CFG2 (output) |
| 2 | PC15 | USB_CFG1 | CH224K CFG1 (output; released = 5 V) |
| 3 | VDD / VDDA | +3V3 | supply, ADC reference |
| 4 | VSS / VSSA | GND | |
| 5 | NRST (PF2) | nRESET | reset; J2 pin 3 |
| 6 | PA0 | — | not connected (analog) |
| 7 | PA1 | — | not connected (analog) |
| 8 | PA2 | — | not connected (analog) |
| 9 | PA3 | T_CH1 | ADC1_IN3, thermocouple amplifier output |
| 10 | PA4 | — | not connected (analog) |
| 11 | PA5 | — | not connected (analog) |
| 12 | PA6 | FET_CH1 | TIM3_CH1 (AF1), heater drive, active high |
| 13 | PA7 | BTN2 | button DOWN (active low) |
| 14 | PB0 | BTN1 | button OK (active low) |
| 15 | PB1 | PG_USB | CH224K power-good (active low), EXTI1 |
| 16 | PA8 | — | not connected (analog) |
| 17 | PC6 | — | not connected (analog) |
| 18 | PA9 | I2C_SCL | I2C1_SCL (AF6) |
| 19 | PA10 | I2C_SDA | I2C1_SDA (AF6) |
| 20 | PA13 | SWDIO | SWD |
| 21 | PA14 | SWCLK | SWD; BOOT0 pin (R1/R4 divider) |
| 22 | PA15 | — | not connected (analog) |
| 23 | PB3 | BTN3 | button UP (active low) |
| 24 | PB4 | — | not connected (analog) |
| 25 | PB5 | — | not connected (analog) |
| 26 | PB6 | J4 pin 4 | USART1_TX (AF0) |
| 27 | PB7 | J4 pin 3 | USART1_RX (AF0) |
| 28 | PB8 | USB_CFG3 | CH224K CFG3 (output) |

Other nets: `VBUS` (J1, Q2 source, U3 VIN, R9, R11, R15), `+3V3`, `+3.3VA` (U5 supply via L4), `OUT_CH1` (J3 tip, Q2 drain), `IN_CH1` (J3 ring).

---

## Appendix B — SSD1306 command subset

| Command | Parameters | Meaning |
|---|---|---|
| `AE` / `AF` | — | display off / on |
| `81` | contrast 0–255 | contrast |
| `A4` / `A5` | — | follow RAM / entire display on (test) |
| `A6` / `A7` | — | normal / inverse |
| `20` | `00` horizontal, `01` vertical, `02` page | addressing mode |
| `21` | start, end | column window (horizontal/vertical mode) |
| `22` | start, end | page window (horizontal/vertical mode) |
| `40`–`7F` | — | display start line |
| `A0` / `A1` | — | segment remap |
| `A8` | multiplex − 1 (`0F` = 16 rows) | multiplex ratio |
| `C0` / `C8` | — | COM scan direction |
| `D3` | offset | display offset |
| `D5` | divider / frequency | clock |
| `D9` | pre-charge | pre-charge period |
| `DA` | `02` sequential | COM pins configuration |
| `DB` | `40` | VCOMH deselect level |
| `8D` | `14` enable / `10` disable | charge pump |

Control bytes: `0x00` = following bytes are commands, `0x40` = following bytes are display data. These command semantics are standard SSD1306 behaviour [Verify against the Solomon Systech datasheet].

---

## Appendix C — CH224K quick reference

From the WCH CH224 manual v2.1 [DS]:

| Item | CH224K |
|---|---|
| VDD | internal shunt regulator 3.24–3.36 V, up to 30 mA, fed from VBUS through a series resistor (1 kΩ in the reference design = R9) |
| VBUS pin | sense input, **needs a series resistor** to the real VBUS (10 kΩ = R11); absolute maximum on the pin 13.5 V |
| CFG1 | tolerates up to 8 V; no internal pull-up |
| CFG2 / CFG3 | ≤ VDD + 0.5 V; **no internal pull-ups** (the A/Q variants do have them) |
| PG | open-drain, active low = power good |
| I2C | none (only CH224A/Q have it) |

Level tables (CFG1 = 0 unless noted):

| CFG1 | CFG2 | CFG3 | CH224K | CH224A / CH224Q |
|---|---|---|---|---|
| 1 | × | × | 5 V | 5 V |
| 0 | 0 | 0 | 9 V | 9 V |
| 0 | 0 | 1 | 12 V | 12 V |
| 0 | 1 | 1 | **15 V** | **20 V** |
| 0 | 1 | 0 | **20 V** | **28 V** |

The 9 V and 12 V codes are identical across the variants; the codes above 12 V are not. That is why the firmware ceiling and the confirmation of the fitted variant (Q10) matter.

---

## Appendix D — Hardware changes worth considering

Only needed if you respin the board or accept a bodge; none of them blocks starting the firmware. You chose firmware-only first, so these stay on the shelf unless the bring-up tests (§3.6, §10) point at the hardware.

| # | Change | Why | How |
|---|---|---|---|
| D1 | **OLED RES# power-on reset** | removes risk H1 | Add ~100 nF from the J5 pin-9 / R12 node to GND (10 kΩ × 100 nF ≈ 1 ms rise after VDD). Better: wire a free GPIO (PA8, PB4, PB5 or PA15) to that node and drive it open-drain; the firmware then pulses RES# low for ≥ 3 µs before init. |
| D2 | **Open-thermocouple detection** | makes "no tip" reliable (H3) | ~10 MΩ from `IN_CH1` (jack side of R10) to +3V3A. An open input is pulled above the op-amp's input range and should then read full scale (E02) [Verify the OPA376 overdrive behaviour]. The pull-up current (0.3 µA) through the sensor's few ohms is a few µV and is removed by the zero calibration. |
| D3 | **Cold-junction NTC** next to J3 on a free ADC pin (PA0, PA1 or PA2) | removes the cold-junction estimate error (H4) | NTC + divider to +3V3A. |
| D4 | **VBUS divider** to a free ADC pin (PA4 or PA5) | actual PD voltage readout (H5) | e.g. 56 kΩ / 10 kΩ → 20 V reads 3.0 V; add 100 nF. |
| D5 | Larger **R9** (≥ 0.25 W) | needed above 12 V (H6) | 1 kΩ in 0805/1206. |
| D6 | Gate clamp on Q2 (~15 V Zener, gate to source) | needed if 20 V is ever wanted | with the ±20 V Vgs rating. |
| D7 | LED, SWO routing, test pads (I2C, UART, PA6) | bring-up convenience | there is currently no LED at all. |
| D8 | **Schematic clean-up** (see also [board_spin_v2.md](board_spin_v2.md)) | the schematic does not match the board | show the buck enable fix, correct the stale labels (I2C2, TIM14, ADC_IN10), the U2 symbol metadata, the OLED footprint name, R10 = 3k3, and re-export the PDF. |

---

## Appendix E — References

- DM-OLED069-642 datasheet (0.69" 96 × 16 SSD1306 OLED module, panel pin table, power sequence, vendor init code): <https://cdn.shopify.com/s/files/1/0264/7629/files/DM-OLED069-642.pdf>
- WCH CH224 manual v2.1 (CH224K/A/Q pin definitions, level tables, reference schematics, electrical limits): <https://atta.szlcsc.com/upload/public/pdf/source/20250227/6D68A1393FFD6E9F0B2393231A5DDBA5.pdf>
- STM32G031G8 chip data (UFQFPN28 pin positions, alternate functions, DMA request IDs, interrupt vectors): <https://github.com/embassy-rs/stm32-data-generated/blob/main/data/chips/STM32G031G8.json>
- ST STM32G0x1 reference manual RM0444 (DM00371828): <http://www.st.com/resource/en/reference_manual/DM00371828.pdf>
- ST STM32G031x4/x6/x8 datasheet (DM00613879): <http://www.st.com/resource/en/datasheet/DM00613879.pdf>
- ST STM32G031 errata (DM00625293): <http://www.st.com/resource/en/errata_sheet/DM00625293.pdf>
- ST AN2606, boot modes (CD00167594): <http://www.st.com/resource/en/application_note/CD00167594.pdf>
- Microchip AT24CS01/02 pin descriptions: <https://onlinedocs.microchip.com/oxy/GUID-8D353C20-8C34-4CB7-8072-859C3A19FB0D-en-US-2/GUID-9CF9ADE2-C0E7-4B95-BB38-7602CF73E232.html>
- Microchip AT24CS01/02 serial number read: <https://onlinedocs.microchip.com/oxy/GUID-8D353C20-8C34-4CB7-8072-859C3A19FB0D-en-US-2/GUID-EEC09974-6252-49B0-BA16-88002FA5151A.html>
- Vishay SiS443DN product page (VDS/VGS ratings): <https://www.vishay.com/en/product/63253/>
- Community Weller RT projects — jack wiring, 12 V operation, "do not read the thermocouple while the heater is on", sensor-type uncertainty, heat-up figures [Community, not Weller documentation]: <https://hackaday.io/project/163827-usb-c-pd-soldering-pen-for-weller-rt-tips>, <https://hackaday.io/project/167310-solder-ninja-pen>, <https://www.elektormagazine.com/labs/180348-diy-soldering-station>
- ST STM32CubeG0 (LL drivers and the NUCLEO-G031K8 LL examples): <https://github.com/STMicroelectronics/STM32CubeG0>; CMSIS device headers: <https://github.com/STMicroelectronics/cmsis-device-g0>; CMSIS core: <https://github.com/ARM-software/CMSIS_5> [Verify the paths]

**Not checked against the primary document** (marked [Verify] in the text): the SSD1306 command semantics (Solomon Systech datasheet), the ADC oversampler and PLL register settings (RM0444), the factory-calibration addresses, the OPA376 noise and offset figures behind the estimates in §2.5, the AT24CS02 write-cycle time, and every Weller RT electrical detail (community sources only: sensor type, heater resistance, power rating).


---

## Appendix F — Project-instruction template for the AI agent

Copy this into `CLAUDE.md` (or `AGENTS.md`) in the root of the firmware repository and adjust it as facts change. It deliberately repeats the verified facts so that an agent starting a session cold does not rely on memory.

```markdown
# WRT firmware — instructions for the AI agent

## Project
Firmware for the WRT v1.0 board: a USB-C PD (CH224K) powered soldering-iron controller for Weller RT tips.
MCU: STM32G031G8U6 (Cortex-M0+, 64 MHz, 64 KB flash, 8 KB RAM). The heater is switched by TIM3_CH1 on PA6.
The specification is docs/firmware_draft.md (pin map §2.2, peripherals §2.3, control §5, PD §6, UI §7, flows §8).
If code and document disagree, stop and ask; propose a minimal diff to the document.

## Hard facts (verified; do not "correct" them from memory)
- PA6 = TIM3_CH1 (AF1), heater drive, active HIGH. High-Z or low = heater off (hardware pull-down R25).
- PA9 = I2C1_SCL, PA10 = I2C1_SDA (AF6, open-drain, external 4k7). Requires SYSCFG_CFGR1 PA11_RMP and PA12_RMP set (verified on hardware).
  OLED at 0x3C or 0x3D (probe both). EEPROM AT24CS02 at 0x50 (memory) and 0x58 (serial number).
- PA3 = ADC1_IN3 (thermocouple amplifier, gain 403.46, about 8.2 mV full scale). VREFINT = IN13, temperature sensor = IN12.
- PB6 = USART1_TX, PB7 = USART1_RX (AF0), 115200 8N1. There is no LED and no SWO.
- CH224K: PC15 = CFG1 (released = 5 V), PC14 = CFG2, PB8 = CFG3 (no pull-ups), PB1 = PG (active low, EXTI1).
  Level codes (CFG1,CFG2,CFG3): 9 V = 0,0,0; 12 V = 0,0,1. Change one bit at a time. Never drive 0,1,x.
  PD ceiling = 12 V (PD_MAX_MV). 20 V is forbidden.
- Buttons: PB0 = OK, PB3 = UP, PA7 = DOWN, all active low with external pull-ups.
- DMAMUX request IDs: ADC1 = 5, I2C1_RX = 10, I2C1_TX = 11, USART1_TX = 51. IRQ numbers: document §2.3.
- Display: 96 x 16, SSD1306-compatible, parameterised by display_variant_t. Charge pump command is 8D 14.

## Commands
    cmake --preset host && cmake --build --preset host && ctest --preset host --output-on-failure
    cmake --preset fw && cmake --build --preset fw
    tools/check.sh

## Rules
- C11, no malloc, no float in ISRs, no HAL (ST LL headers + CMSIS only), no RTOS.
- Cortex-M0+: no hardware divide, no exclusive access; aligned access only; use critical sections
  instead of atomic_* read-modify-write; parse EEPROM blobs with memcpy.
- Every register write has a comment naming the RM0444 register and bit. Do not invent names:
  they must exist in stm32g031xx.h.
- Non-blocking I/O only: I2C, UART and EEPROM go through the job queue with timeouts.
- Pure logic lives in src/lib, src/svc and src/app and must build and test on the host (HOST_SIM=1).
- Write the test first. A task is done only when host tests, static analysis and the size budget pass.
- Do not touch files outside the task's deliverables. Do not reformat unrelated code.
- Anything about the Weller tip, the OLED variant or the PD chargers that is not in the document is unknown:
  ask, or make it a parameter.

## Heater safety rules (non-negotiable)
- PA6 must be low from the first instruction after reset. Only heater.c may drive PA6 or enable TIM3 CH1.
- heater_allowed() implements all interlocks of §5.6. heater_force_off() is ISR-safe and idempotent.
- After any unexpected reset the supervisor starts in OFF.
- Changes to heater.c, tim_frame.c, control.c, safety.c, power_mgr.c, supervisor.c, gpio.c or fault.c need the
  full host suite and a commit-message note saying which §13.8 checklist items were re-verified.
- HEATER_ENABLED stays 0 until the dummy-load checklist (§10.3) has passed.

## Workflow
1. Read the task card (§13.4) and the spec sections it names. List assumptions and ambiguities before coding.
2. Tests first, then implementation. One task ID per commit, for example "T08: ssd1306 init stream and recovery".
3. After a hardware gate, wait for the user's evidence (§13.7) before changing anything else.

## Definition of done
Host tests green; tools/check.sh clean; size within the §4.7 budget; document updated if behaviour or facts
changed; hardware-gate evidence recorded in docs/bringup_log.md.
```

*End of draft 0.2.*
