# WRT v2 firmware - instructions for the AI agent

## Project
CH32X035G8U6 (RISC-V, built-in USB PD) firmware for the WRT v2 soldering-iron controller for Weller RT tips. Ported from the v1
firmware (STM32G031 + CH224K, not in this repository), which stays as it is. Hardware: `../docs/board_spin_v2.md` (rev 2) and the routed
board `../pcb/WRT_v2.kicad_pcb`. v1 spec: `../docs/firmware_spec_v1.md`. Status, pin map, deviations: `README.md`.
If code and hardware docs disagree, stop and ask.

## Hard facts (checked against the routed board 2026-11-22, do not "correct" them from memory)
- PB9 = TIM1_CH1 (default mapping), heater drive via Q1 -> Q2, active HIGH, 10 kHz carrier with a 2 ms soft ramp around the hole. R25 pulls the gate low.
  20 kHz (`CARRIER_HZ=20000`, preset `fw-heater-20k`) only with R15 = 470 ohm, the BOM value since 2026-12-17. All 5 boards of
  the first order were reworked from 1k to 470 ohm. The default stays 10 kHz, which is safe for both: with 1k Q2 turns off slowly and overheats at 20 kHz.
- PB0 = Q3_EN (Q4 -> Q3 series switch, active high, R27 pull-down). PA6 = LED (active high). PB12 = OLED RES#.
- PB3 = SDA, PB4 = SCL: software I2C (no open-drain mode on this part: output-low / input). OLED 0x3C or 0x3D. No EEPROM.
- ADC (reference = VDD): PA0 ch0 T_CH1 (gain 392.7), PA2 ch2 OUT_SENSE, PA4 ch4 VH_SENSE (120k/15k), PA5 ch5 NTC (10k B3435 low side,
  10k to 3V3), VREFINT = ch15 (broken on some lots, like ch3/7/11). PA3/PA7: never analog.
- PC14/PC15 = CC1/CC2 (external 5.1k Rd), PC16/PC17 = USB D-/D+ (PC17 high at power-up = ROM bootloader; JP1 BOOT pads),
  PC18/PC19 = SWDIO/SWCLK, no NRST pin.
- Buttons PB6 = DOWN (BTN1), PB7 = OK (BTN2, middle), PB8 = UP (BTN3), active low; SWAP +/- is ON by default, so SW1 = +, SW3 = -. USART1 PB10 TX / PB11 RX (J4), 115200 8N1.
- Pin 16 = PB1 and PB5 bonded together (T1BK via JP2 from CMP_OUT/PA1): never configure either as an output.
- GPIO CFGHR cannot be read back on some silicon revisions: configuration changes go through gpio_cfg_pin() (shadow registers).
- PD ceiling 12 V (`PD_MAX_MV`); the sink never sends a Hard Reset; 20 V is locked out.

## Commands
    tools/check.sh                       # host tests, ASan/UBSan, golden files, firmware build + size
    cmake --preset host && cmake --build --preset host && ctest --preset host --output-on-failure
    cmake --preset fw && cmake --build --preset fw        # RISCV_TOOLCHAIN_DIR=<xpack bin dir> if needed
    python3 tools/ui_reference.py        # regenerate the golden screens after an intentional UI change
    tools/flash_usb.sh                   # USB update through the ROM bootloader (wchisp)

## Rules
- C11, no malloc, no float in ISRs, no HAL above the BSP, no RTOS. RV32IMAC: 64-bit division is a library call; use irq_lock()
  sections for shared data.
- Register writes live in `src/bsp` only (names from `ch32x035.h`; WCH's library only for init-time configuration); everything else
  must build and test on the host.
- Non-blocking I/O only. Flash erase/program stalls the CPU with interrupts blocked: only through flash_store_task() with may_stall.
- Write the test first. A change is done when `tools/check.sh` passes and the firmware stays below ~56 KB (58 KB region).
- Anything about the Weller tip, the panel, the chargers or CH32X035 details that is not in the docs is unknown: ask or add a
  parameter, and mark it [verify].

## Heater safety rules (non-negotiable)
- PB9 low and Q3 off from gpio_init_safe() (first call in main); only `src/drv/heater.c` enables the timer output (frame_output) and
  switches Q3; the frame interrupt then gives PB9 to TIM1 at each frame start and takes it back for the measurement hole.
- `heater_allowed()` needs all seven runtime interlocks (IL_ALL incl. IL_VH), Q3 on and `HEATER_ENABLED`; `heater_force_off()`
  is ISR-safe and idempotent. The measurement hole is forced by the TIM3 CC1 interrupt every frame.
- After any unexpected reset the supervisor starts in OFF and never resumes heating by itself. The update mode is refused while heating.
- Changes to heater.c, tim_frame.c, control.c, safety.c, power_mgr.c, pd_sink.c, supervisor.c, gpio.c, fault.c need the full suite
  and a note saying which spec §13.8 checklist items were re-checked. `HEATER_ENABLED` stays 0 until the §10.3 checklist has passed
  on v2 hardware.

## Definition of done
Host tests + sanitizers green, firmware builds warning-free, size within budget, README updated if behaviour changed,
hardware-gate evidence in `docs/bringup_log.md`.
