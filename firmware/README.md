# WRT v2 firmware

Firmware **v0.2.0** for the WRT v2 board (CH32X035G8U6 with built-in USB PD, soldering-iron controller for Weller RT tips).
It is the v1.0 firmware (STM32G031 + CH224K, not in this repository) ported to the v2 hardware described in
`../docs/board_spin_v2.md` (rev 2) and checked against the routed board `../pcb/WRT_v2.kicad_pcb` (pin map below).
Section numbers `§` refer to the v1 spec `../docs/firmware_spec_v1.md`, `v2 §` to `board_spin_v2.md`.

**State: tested on the host; boots and runs on a real v2 board since 2026-12-17 (see `docs/bringup_log.md`). The heater-enabled build
is on that board at the owner's request, ahead of the checklist. It heats and holds temperature (owner's report); nothing about the
heater path has been measured yet.**
The heater is **disabled in the default build** (`HEATER_ENABLED=0`). Build the `fw-heater` preset only after the dummy-load
checklist (spec §10.3) has passed on v2 hardware.

## Build, test, flash

Tools: `cmake` (>= 3.21), a host C compiler, python3, and a RISC-V GCC with an rv32imac/ilp32 newlib. Tested with the
xPack GNU RISC-V Embedded GCC 14.2.0-3 (unpack it anywhere, e.g. `~/opt/`):
<https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases>.

```sh
# host tests + simulator
cmake --preset host && cmake --build --preset host && ctest --preset host

# target firmware -> build/fw/wrt_fw.elf / .bin / .hex, prints the size
export RISCV_TOOLCHAIN_DIR=~/opt/xpack-riscv-none-elf-gcc-14.2.0-3/bin     # if riscv-none-elf-gcc is not on the PATH
cmake --preset fw && cmake --build --preset fw
cmake --preset fw-heater && cmake --build --preset fw-heater                # heater ENABLED - only after the §10.3 checklist
cmake --preset fw-heater-20k && cmake --build --preset fw-heater-20k        # the same with a 20 kHz carrier: ONLY with R15 = 470 ohm

tools/check.sh            # everything above + ASan/UBSan + golden-file check
build/host/wrt_sim_app    # interactive simulator (see the header of src/sim/sim_main.c)
```

**First flash (SDI, Tag-Connect J2):** WCH-LinkE in RISC-V mode on the TC2030 adapter (J2: 1 3V3, 2 SWDIO/PC18, 4 SWCLK/PC19,
5 GND). Any of: `wlink flash build/fw/wrt_fw.bin` (<https://github.com/ch32-rs/wlink>), WCH-LinkUtility, or WCH's OpenOCD
from MounRiver Studio. The QFN28 has no NRST pin: the probe cannot connect under reset; if the firmware ever disables SDI, power-cycle
with the probe attached.

**Console:** USART1 on J4 (PB10 = TX, PB11 = RX), 115200 8N1; type `help`. (J2 pin 6 is not connected on the routed board,
so the console does not come out of the Tag-Connect cable as v2 §6 planned.)

## USB update mode (firmware download over USB-C)

The update mode hands the board to the **ROM bootloader of the CH32X035** (WCH USB ISP on PC16/PC17 = USB D-/D+ of J1). The
bootloader is in ROM, so a failed or interrupted update can always be repeated; nothing of it lives in the user flash.

1. Enter the update mode, one of:
   - menu **FW UPDATE** (between SWAP +/- and INFO), then **hold OK** on "USB UPDATE?";
   - console `update`;
   - hold **+ and - (the two outer buttons) while plugging the cable in** and keep them down for 2 s (works on a PC port without PD; `BOOT_UPDATE_HOLD=0`
     disables it);
   - a **blank board** needs nothing: it starts the bootloader by itself when plugged in;
   - fallback when a board has firmware that does not start: bridge the **BOOT pads JP1** (PC17 to 3V3) while plugging in, then
     **remove the bridge**: PC17 is also USB D+, so USB cannot work while the pads are bridged.

   The update mode is refused while the heater is on. The display shows "USB UPDATE / CONNECT TO PC", the LED is on, Q3 and the
   heater FET are off; 0.6 s later the firmware resets into the bootloader (`FLASH_STATR.BOOT_MODE`, WCH's `SystemReset_StartMode`).
2. Connect J1 to a PC (any USB port; the board runs from 5 V there) and run **`tools/flash_usb.sh`** (uses
   [wchisp](https://github.com/ch32-rs/wchisp), `cargo install wchisp`; Linux needs its udev rule). WCHISPStudio works as well.
3. The board restarts into the new firmware. Settings and calibration live in the last 4 KB of the flash. wchisp 0.3.0
   erases only the sectors it needs (55 x 1 KB on the first USB flash, 2026-12-17), so they should survive an update.

At every normal start the firmware clears the bootloader request bit again, so a later `reset` cannot end up in the bootloader.

## What is in here

```
src/lib      fixed-point helpers, CRC, ring buffer, PID                                  (unchanged from v1)
src/svc      filter, tip profiles, calibration, fault registry, log, scheduler, settings  (E09 added)
src/drv      heater (carrier + Q3), USB PD sink, thermocouple/NTC/sense math, buttons, flash store, SSD1306 (+ reset pin)
src/app      control step, safety, power manager, supervisor (+ update mode), UI, LED, console, glue
src/bsp      CH32X035 register-level drivers: GPIO, SysTick, TIM1 carrier + TIM3 frame, ADC + DMA, software I2C, USART1,
             IWDG, flash, USB PD PHY, bootloader entry
src/sim      host simulator: fake PD charger, Q3/VH bank, thermal plant, NTC, OLED, page flash
test/        7 host test programs + golden screens; tools/ fonts, golden generator, check script, USB flash script
third_party/wch_ch32x035   WCH headers, startup, peripheral library subset (see its README for provenance and the one change)
linker/      CH32X035G8U6.ld (WCH's, code limited to 58 KB)
```

Everything above `src/bsp` is plain C that is compiled and tested on the host; the BSP is the only code that touches registers.

## Pin map (from the routed board, U2 pads)

| Pin | GPIO | Net | Use |
|---|---|---|---|
| 28 / 1 | PC14 / PC15 | CC1 / CC2 | USB PD PHY (external Rd R6/R7 5.1k, TVS D1/D2) |
| 26 / 27 | PC16 / PC17 | USB D- / D+ | ROM bootloader (USB ISP); PC17 = BOOT detect, R24 pull-down, JP1 to 3V3 |
| 25 / 24 | PC18 / PC19 | SWDIO / SWCLK | SDI (Tag-Connect J2) |
| 5 | PA0 | T_CH1 | ADC ch 0: thermocouple amplifier (OPA376, gain 392.7); CMP1+ |
| 7 | PA2 | OUT_SENSE | ADC ch 2: heater output, 120k/15k |
| 9 | PA4 | VH_SENSE | ADC ch 4: heater supply after Q3, 120k/15k |
| 10 | PA5 | NTC_SENSE | ADC ch 5: cold-junction NTC (10k B3435, 10k to 3V3) |
| 4 / 6 | PC3 / PA1 | CMP_TH / CMP_OUT | CMP1- (R41/R42 = 1.65 V) / CMP1 output, JP2 to pin 16 |
| 16 | PB1 = PB5 | T1BK | TIM1 break input (only with `HW_CUTOFF=1`); never an output |
| 20 | PB9 | FET_PWM | TIM1_CH1, 10 kHz carrier -> Q1 -> Q2 (high = heater on) |
| 13 | PB0 | Q3_EN | Q4 -> Q3 series switch (high = on) |
| 11 | PA6 | LED_DRV | D5 via 470R (high = on) |
| 14 / 15 | PB3 / PB4 | SDA / SCL | software I2C, OLED 0x3C/0x3D |
| 23 | PB12 | OLED_nRES | OLED reset (R12/C37) |
| 17 / 18 / 19 | PB6 / PB7 / PB8 | BTN1 / BTN2 / BTN3 | SW1 / SW2 / SW3 = + / OK (menu) / -. In the code BTN1 = DOWN, BTN2 = OK, BTN3 = UP; the default SWAP +/- = ON turns + and - round |
| 21 / 22 | PB10 / PB11 | UART_TX / UART_RX | USART1 (J4) |
| 8, 12, 3 | PA3, PA7, PC0 | - | unused (pulled) |

## What changed from v1 (and why)

| Area | v1 (STM32G031 + CH224K) | v2 |
|---|---|---|
| USB PD | CH224K level pins + PG | own PD 2.0/3.0 sink (`drv/pd_sink.c`) on the CH32X035 PHY: fixed PDOs, highest one <= target and <= `PD_MAX_MV` (12 V), Get_Sink_Cap, Soft_Reset, Reject/Wait handled. **Never sends a Hard Reset** (the board lives on VBUS). No capabilities within 3 s: 5 V only, no heating. Negotiation starts at power-up, before the splash ends |
| "Power good" | PG pin (EXTI) | an explicit contract (PS_RDY); a supply collapse is seen as VH < 70 % of the contract in the measurement hole (E05) |
| Heater PWM | 50 ms frame, one ON pulse | **10 kHz carrier** (TIM1_CH1) inside the frame, **measurement hole** of 3.1 ms (2 ms blank, ADC, guard), forced by the TIM3 CC1 interrupt (pin to GPIO low). **Soft duty ramp** of 2 ms after and before the hole (`CARRIER_RAMP_US`, `lib/carrier.c`, TIM1 update interrupt) against audible ticking of the VH ceramics; costs 4 % of the maximum power. `CARRIER_SPREAD=1` (preset `fw-heater-spread`) also varies the carrier period (9.0 .. 11.2 kHz). **`CARRIER_HZ=20000` (preset `fw-heater-20k`): inaudible carrier, only for boards with R15 = 470 ohm** (1206); with the original 1k Q2 turns off too slowly and overheats |
| Duty cap | power limit / user cap | + **source current**: carrier duty <= I_contract x R / V (R default 2.0 ohm = low end of RT tips), so a 3 A charger is not overloaded (v2 §3.1) |
| Q3 series switch | - | on only in HEAT/REG/STBY with the PD interlock and no fault; 7th interlock `IL_VH` (Q3 on >= 60 ms and VH within 80..115 % of the contract) |
| Stuck FET | - | **E09 FET SHORT**: OUT above 50 % of VH in the hole for 2 frames -> Q3 opened, latched |
| Cold junction | MCU die temperature | NTC at the jack (ratiometric, table, < 0.15 K interpolation error); an open/shorted NTC makes every sample invalid. The NTC is also the "board hot" input of E07 |
| ADC | hardware 16x oversampling, VREFINT-corrected VDDA | 16 conversions per burst (trimmed mean) + VH, OUT, NTC, VREFINT by DMA. The reference is VDD itself: conversions use 3.31 V nominal, VREFINT (nominal 1.2 V) only checks plausibility (E06); `VREFINT_CHECK=0` for lots where channel 15 is broken |
| Amplifier | gain 403.5 | gain 392.7 (R16 47k / R17 120R) |
| I2C | I2C1 + remap | software I2C from the main loop, paused around the ADC burst |
| Settings | EEPROM, else flash log of 8-byte writes | flash only: **two-page records** (256-byte pages, commit word last), 8 slots round robin, power loss tested at every page operation; a flash stall is allowed only while it is harmless (heater idle and PD settled, or early in the frame) |
| OLED | RC reset only | RES# on PB12: pulse at boot and before every recovery re-init |
| LED | - | patterns per state (`app/led.c`) |
| UI defaults | FLIP 180 and SWAP +/- off, OK on BTN1 | both on, OK on the middle button BTN2 (2026-12-17). Saved settings keep their old values until changed in the menu or FACTORY RESET |
| UI | 96x16 and 64x32 layouts | 64x32 on the target (`UI_LAYOUT_96X16=0`; the 96x16 layout is still built and golden-tested on the host), menu item FW UPDATE, update screen |
| Update | SWD only | USB update mode (above) |

**Bug fixed that is also in v1:** on the confirm screens ("FACTORY RESET?", "RESET CAL?") the PRESS event of OK cancelled the
confirmation, and every long press starts with a PRESS, so "HOLD OK = YES" could never confirm with real buttons. The UI unit
test only injected the LONG event. Fixed here (`ui.c`, test `test_factory_reset_needs_hold`); the v1 firmware still has it.

## Verified here, not verified

Verified on the host (no hardware): 7 test programs, 8 858 checks, also clean under ASan + UBSan, including the PD sink
against a simulated charger (negotiation, target change, ceiling, re-sent capabilities, soft reset, Reject, plain 5 V source, late
capabilities), the power manager (collapse, retries, step-down, LOW_5V, retry), Q3/IL_VH sequencing, E09, VH collapse, the source-
current cap, the NTC table, the flash store with power cut during every erase/program (torn or not), the update mode (menu,
console, power-up combo, refusals), all UI screens pixel-identical to the reference renderer (both layouts) and end-to-end sessions.
The firmware builds warning-free with xPack riscv-none-elf-gcc 14.2.0-3 (-Os, LTO): **53.8 KB of 58 KB flash, 6.8 KB static RAM
+ 2 KB stack** (of 20 KB). The heater, cutoff and VREFINT variants build as well.

**Not measured on the real board yet** (it boots, heats and holds temperature, see State above). Bring-up order and the items marked *[verify]* in the code:

1. SDI flash, UART banner (`ver`), `status`; SysTick/48 MHz (log timestamps vs. a stopwatch); IWDG period (LSI assumed ~128 kHz)
2. `i2c scan` (software I2C) and the OLED, including a reset pulse (`oled init`)
3. `adc`: NTC at room temperature, VREFINT (VDD ~3.31 V; if absurd, check the lot number and build with `VREFINT_CHECK=0`), T_CH1
   with the input shorted and with a mV source; VH/OUT read 0 with Q3 off
4. PD: `pd` with every charger you own (CC1 and CC2 orientation, 9 V and 12 V, PD 2.0 and 3.0); external Rd only - if no source
   ever attaches, try `PD_INTERNAL_RD=1` (and remove R6/R7). Chargers must not drop the board into the bootloader (PC17)
5. Update mode: menu / `update` / UP+DOWN at power-up, `tools/flash_usb.sh`, the BOOT pads. Check whether calibration survives
   a USB update, and whether the board leaves the bootloader by itself after flashing
6. Dummy load: TIM1 carrier and the 3.1 ms hole on a scope (PB9, Q2 gate, OUT), Q3 ramp (VH), `duty` command, VBUS ripple with
   the real charger, E09 with OUT forced high, VH collapse with a weak source
7. First heating (200 C indicated limit), calibration, regulation, faults (§10.4)

Hardware notes found while porting (no change made to the board files):
- **CMP_TH = 1.65 V is too low for the hardware cutoff:** 1.65 V / 392.7 = 4.2 mV tip EMF, about 420 K above the cold junction
  at ~10 uV/K, i.e. inside the working range at high setpoints. Before `HW_CUTOFF=1`: change R41/R42 (e.g. 47k/150k -> 2.5 V,
  ~6.4 mV), close JP2, and check which pin TIM1_BKIN uses on this package *[verify]*.
- J2 pin 6 is unconnected (v2 §6 wanted UART TX there): the console needs J4.
- UID address (0x1FFFF7E8), erase/program times of the 256-byte flash pages, and the receiver comparator setting (CC_CMP_66
  after detection) are taken from WCH's examples, not from the reference manual *[verify]*.

## Safety design in short

PB9 is low from `gpio_init_safe()` (first call in `main`) and R25 holds Q1 off if the pin is ever high-Z; Q3 is off (R27, R8).
`heater.c` is the only place that enables the TIM1 output (the frame interrupt then hands PB9 over at each frame start) and that
switches Q3, and only while all seven runtime interlocks hold (state,
PD contract, no fault, VDD, fresh sample, display, VH) and Q3 is on. Every frame the TIM3 CC1 interrupt forces PB9 low for the
measurement hole; the control step in the ADC/DMA interrupt forces the heater off on any invalid sample (over-range = no tip, bad
NTC, bad VDD), over-temperature, a stalled control loop or a VH collapse, and opens Q3 on a shorted FET (E09). The IWDG is fed only
when both the control interrupt and the main loop advance. After any unexpected reset the supervisor starts in OFF.

## Persistent data

Last 4 KB of the flash (0x0800E800..0x0800F7FF, 16 pages of 256 bytes, 8 record slots), same 256-byte image and settings engine as
v1. Each record: page A (magic, sequence, CRC, image bytes 0..239), page B (bytes 240..255, sequence, CRC, commit pair at the end),
written last. The newest valid record wins. Writes are collected for 300 ms after the settings engine's own 3 s / 10 s timing;
heater minutes are stored every 5 minutes. Console: `store`, `wipe` (factory defaults). A full-chip erase deletes the calibration.

## License

The firmware sources are under the MIT license (`LICENSE` in the root of the repository). `third_party/wch_ch32x035/` carries WCH's headers, startup file and peripheral library; see the
README there.
