# USB-C soldering iron controller for Weller RT tips

A 56 × 18 mm controller board that runs Weller RT soldering tips from a USB-C PD charger. The tips have the heater and the
thermocouple built in, so the controller only needs a 3.5 mm jack. This repository has the KiCad board, the firmware and a 3D-printable case.

![Board, component side](docs/images/pcb_top.png)

> [!WARNING]
> **This is a working prototype, not a finished product.** It heats and holds temperature, but the heater
> stage has not been measured: no dummy-load test, no scope check, no check of the transistor temperature. There is **no hardware
> over-temperature cutoff**; only the firmware protects the tip. A fault can overheat the tip and cause burns or fire.
> Do not leave it unattended. No warranty of any kind.

## What it does

- Takes 9–12 V from a USB PD charger. A 12 V / 3 A charger is best (about 30 W of heating, calculated); on a plain 5 V port it starts but does not heat.
- Regulates the tip from 150 to 450 °C, with standby after 5 minutes and auto-off after 30 (both adjustable).
- Measures the tip temperature 20 times per second, in a 3 ms pause of the heater, and corrects it with a sensor at the jack.
- Has a 0.49" 64 × 32 OLED and three buttons (+, OK/menu, −).
- Can be updated over USB-C, using the bootloader built into the chip.

The main parts are a CH32X035G8U6 (RISC-V, with USB PD built in), an OPA376 thermocouple amplifier and two DMP3017SFG P-channel MOSFETs.

## Status

| | State (December 2026) |
|---|---|
| Board | Built and running |
| Display, buttons, saved settings | Working |
| Heating and holding temperature | Working, by observation only |
| Temperature accuracy | Not measured. The display is only meaningful after calibrating with your own tip |
| Heater stage (switching, losses, undershoot, jack temperature) | **Not measured**, see gate 6 of the [bring-up plan](pcb/BRINGUP_PLAN.md) |
| Flashing a blank board over USB-C | Working |
| Different chargers, fault handling | Tested in simulation only |
| Case | v4 printed; v5 (the files here) not printed yet |

Known weak points:
- **3.5 mm jack:** listed for 500 mA, but the heater draws around 3.5 A rms. Check how warm it gets.
- **No clamp diode on the heater output:** the MOSFET has to absorb the switching spikes.
- **R15 and the switching frequency belong together:** with R15 = 470 Ω (the current parts list) use the 20 kHz firmware, which is almost
  silent. Boards with the earlier 1 kΩ part must stay at 10 kHz, or Q2 gets too hot; the capacitors then whine a little while heating up.

## What is in here

| Folder | Content |
|---|---|
| [`pcb/`](pcb) | KiCad 10 project (4 layers) and [JLCPCB order files](pcb/production) |
| [`firmware/`](firmware) | C firmware, PC simulator and tests; [details](firmware/README.md), [bring-up log](firmware/docs/bringup_log.md) |
| [`housing/`](housing) | OpenSCAD case with ready-to-print STL files; [details](housing/HOUSING_SPEC.md) |
| [`bom/`](bom) | Parts list and cost estimate |
| [`docs/`](docs) | [Schematic (PDF)](docs/schematic.pdf), [design notes](docs/board_spin_v2.md), [firmware specification](docs/firmware_spec_v1.md) (written for v1, still the reference for the `§` numbers in the code) |

The design documents are working notes. Anything marked *(verify)* or *(est.)* in them is an estimate.

## Build one

**1. Board.** Order it with the files in [`pcb/production/`](pcb/production); the order settings are in the README there. JLCPCB places the
small parts. You solder the rest by hand: USB-C socket, jack, OLED, three buttons, the buck converter (U3) and its inductor (L2), USB
protection (U6) and the 47 µF capacitors. If you use the case, leave out the inner capacitor row (C50, C52); the keypad needs that space.

**2. Firmware.** You need CMake, a C compiler, Python 3 and the
[xPack RISC-V GCC](https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases) (tested with 14.2.0-3).

```sh
cd firmware
export RISCV_TOOLCHAIN_DIR=/path/to/xpack-riscv-none-elf-gcc-14.2.0-3/bin
tools/check.sh                                   # runs all tests, then builds with the heater DISABLED
```

Flash it with a WCH-LinkE on the Tag-Connect pads (J2) and [wlink](https://github.com/ch32-rs/wlink):

```sh
wlink --chip CH32X035 flash --address 0x08000000 build/fw/wrt_fw.bin
```

Without a programmer, you can flash over USB-C: plug the blank board into a PC and run `tools/flash_usb.sh [file.bin]`, which uses
[wchisp](https://github.com/ch32-rs/wchisp). For later updates, hold both outer buttons for 2 seconds while plugging in.

**3. Enable the heater.** The default build never switches the heater on. Work through the [bring-up plan](pcb/BRINGUP_PLAN.md) first, then:

```sh
# R15 = 470 Ω: 20 kHz, almost silent. With R15 = 1 kΩ use the preset fw-heater (10 kHz) instead!
cmake --preset fw-heater-20k && cmake --build --preset fw-heater-20k
wlink --chip CH32X035 flash --address 0x08000000 build/fw-heater-20k/wrt_fw.bin
```

Unplug the programmer before heating: it can pause the processor that controls the heater.

**4. Calibrate.** In the menu, choose the tip type, do the zero calibration with a cold tip, then calibrate at a known temperature. Until that
is done, the firmware limits the displayed temperature to 200 °C.

![Case, v5](housing/img/housing_v5.png)

## License

[MIT](LICENSE), for the board, the firmware, the case and the documents.

The exception is `firmware/third_party/wch_ch32x035/`: these are WCH's support files under WCH's own notice (for use with WCH microcontrollers
only). The linker script and the USB PD driver (`firmware/src/bsp/pd_phy.c`) are based on WCH's published examples.

Weller is a trademark of its owner. This project is not affiliated with or endorsed by Weller.
