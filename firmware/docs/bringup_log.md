# Bring-up log (WRT v2, CH32X035G8U6)

One dated entry per hardware gate, so a later session can start from facts instead of memory. Template:

```
## YYYY-MM-DD  G0x  <gate name>
Build: <date>, preset, options, flash size
What I did:
Result: PASS / FAIL
Evidence: UART transcript (first lines), scope notes, photo of the display
Notes / next step:
```

## Checklist (README.md, "Not verified")
- [ ] 1. SDI flash with WCH-LinkE, banner (`ver`), 48 MHz / SysTick timing, IWDG period
- [ ] 2. `i2c scan` (software I2C on PB3/PB4), OLED 64x32 init, reset pulse (`oled init`), soak
- [ ] 3. `adc`: NTC at room temperature, VREFINT/VDD (lot number!), T_CH1 shorted and with a mV source, VH/OUT = 0 with Q3 off
- [ ] 4. PD with every charger (both cable orientations, 9 V / 12 V, PD 2.0 / 3.0), `pd` output; no charger enters the bootloader (PC17)
- [ ] 5. USB update: menu FW UPDATE, `update`, UP+DOWN at power-up, `tools/flash_usb.sh`, JP1; settings kept after an update?
- [ ] 6. Dummy load: carrier + 3.1 ms hole on the scope (PB9, Q2 gate, OUT), Q3 ramp on VH, `duty`, VBUS ripple, E09, VH collapse
- [ ] 7. First heating (200 C indicated limit), calibration, regulation, faults (§10.4)

## 2026-12-17  G01  SDI flash and first boot (partial)
Build: 2026-12-17, preset `fw` (`HEATER_ENABLED=0`), xPack GCC 14.2.0-3, 52 608 bytes, sha256 d4cd1a5f...
What I did: flashed with WCH-LinkE (reported as v3.2, v38) + wlink 0.1.3, USB-C connected; read RAM, registers and flash back over SDI
(J4 not used, no scope). Chip: CH32X035G8U6, ChipID 0x03560671, flash was blank.
Result: boots and runs after two fixes. Item 1 stays open: SysTick/48 MHz against a stopwatch and the IWDG period are not measured.
- Fix 1, startup_ch32x035.S: mstatus 0x88 -> 0x1888. `main` ran in user mode, `irq_lock()` trapped (mcause 2), endless reset.
- Fix 2, main.c: no `sys_wfi()` in the main loop. With it the ADC/DMA burst stopped with 13 of 16 samples left, E08, IWDG reset.
  10 s after a probe reset: 0 of 5 OK with sleep, 5 of 5 without (and 5 of 5 again with the final build).
Evidence: flash read-back identical; 70 s uptime, 1409 control frames, no E01..E09. Boot log from the UART buffer in RAM:
OLED found at 0x3c (variant 3), source attached on CC1, no source capabilities -> 5 V only, PD_WAIT -> OFF. NTC about 29 C.
Notes / next step:
- Not tested: power-up from cold, the picture on the OLED, buttons, PD contract, J4 console, heater path.
- "stored settings damaged" (W01) at boot is a false alarm: `settings_load()` reports it when only the boot counter was saved and no
  settings slot exists yet. Not fixed.
- `build/fw-heater` was still the November build without these fixes at this point; rebuilt later the same day (next entry).

## 2026-12-17  Heater-enabled build flashed (no gate passed)
Build: 2026-12-17, preset `fw-heater` (`HEATER_ENABLED=1`), xPack GCC 14.2.0-3, 54 068 bytes, sha256 9518597a...
Includes both boot fixes and the new UI defaults (display flipped, SW1 = +, SW2 = OK, SW3 = -).
What I did: flashed over SDI at the owner's explicit request, BEFORE the dummy-load checklist (item 6, spec 10.3) and the PD check
(item 4). Those items stay open; the default build keeps `HEATER_ENABLED=0`. `tools/check.sh` passed before flashing.
Result: boots, heater off. The heater has not been switched on yet.
Evidence: flash read-back identical; 23 s uptime, 472 control frames, no faults. Boot log: "heater ENABLED", settings record 34,
OLED 0x3c, source on CC2, no source capabilities -> 5 V only, heating disabled, PD_WAIT -> OFF.
Saved settings kept: FLIP and SWAP on, AUTO HEAT off, tip WELLER, zero calibration done (224 uV), no gain calibration
(so the indicated limit is 200 C), PD 12 V, duty cap 50 %.
Notes / next step:
- PD has not delivered a contract on this board yet. Both boot logs so far follow a probe reset without replugging, so repeat the
  test with a fresh plug-in to a PD charger (>= 9 V).

## 2026-12-17  First heat (owner's report) and acoustic noise: soft ramp
Owner's report: the heater-enabled build heats and holds temperature; high-frequency ticking while heating up, nearly silent when
stable. No measurements taken (no scope, no Q2 temperature); items 4, 6 and 7 of the checklist stay open.
Likely cause (from the design and a simulation, not measured): the hard stop and start of the carrier at the measurement hole steps
VH, and the ceramic bank C50-C53 makes it audible. The duty ramp asked for in board_spin_v2.md 3.6 was missing.
Change: `lib/carrier.c`, TIM1 update interrupt in `tim_frame.c`: 2 ms smoothstep ramp after and before the hole. Largest average duty
938 -> 898 permille. Option `CARRIER_SPREAD` (off) for a random carrier period. Simulated ticking band (0.2-7 kHz): about -16 dB.
Build: preset `fw-heater`, 54 376 bytes, sha256 92e217ee...; comparison build `fw-heater-spread`, 54 444 bytes, sha256 5d93ce6a...
Evidence: `tools/check.sh` passed. Diagnostic build on the board without a tip, PB9 held low and Q3 off: compare values recorded over a
frame rise 0 -> 2400 in 2 ms and fall to 0 at 46.9 ms; spread version 4288..5310 ticks, mean about 4780-4790; 365 frames, no
faults. Then `fw-heater` flashed: read-back identical, 25 s uptime, no faults, settings and calibration kept. Not yet heated or heard.
Spec 13.8 items re-checked: 1 (PB9 is handed to the timer in one place, `carrier_begin`, only with the output enabled), 2 (a late or
lost carrier interrupt cannot move the hole: TIM3 takes the pin), 3 and 4 (host tests), 5 (same interrupt group as TIM3, about 5 us per
100 us while heating), 7 and 8 (host tests). Not re-checked: 6 (IWDG stall test); 9 (dummy load) is still open.
Next: if it is still too loud, R15 1k -> 470 ohm (1206) and then a 20 kHz carrier. Measure the temperature of Q2 in any case.
Result by ear, same day (owner's report): much quieter with the ramp, kept like this. `fw-heater-spread` was not tried, R15 is unchanged.
