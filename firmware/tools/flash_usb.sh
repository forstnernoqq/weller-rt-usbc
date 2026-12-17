#!/bin/sh
# Flash the firmware over USB through the CH32X035 ROM bootloader (WCH ISP), with wchisp (https://github.com/ch32-rs/wchisp,
# `cargo install wchisp`). Linux needs a udev rule for the WCH ISP device (VID 4348 / 1a86, PID 55e0), see the wchisp README.
#
# Get the board into the bootloader first, one of:
#   - menu FW UPDATE (hold OK to confirm), or the console command `update` (heater off)
#   - hold + and - (the two outer buttons) while plugging the USB cable in (2 s), no PD charger needed (a PC port is fine)
#   - fallback if the firmware does not start: bridge the BOOT pads (JP1, PC17 to 3V3) while plugging in
#
# usage: tools/flash_usb.sh [file.bin]     (default: build/fw/wrt_fw.bin)
set -e
cd "$(dirname "$0")/.."
BIN="${1:-build/fw/wrt_fw.bin}"
[ -f "$BIN" ] || { echo "no $BIN: build first (cmake --preset fw && cmake --build --preset fw)"; exit 1; }
command -v wchisp >/dev/null || { echo "wchisp not found: cargo install wchisp"; exit 1; }
echo "waiting for the WCH ISP device (USB bootloader)..."
i=0
until wchisp info >/dev/null 2>&1; do
    i=$((i + 1)); [ $i -gt 30 ] && { echo "no bootloader found after 30 s"; exit 1; }
    sleep 1
done
wchisp info
# Only the program area is written: the settings store (0x0800E800..0x0800F7FF, the last 4 KB) survives unless wchisp erases the
# whole chip [verify on the first update; if calibration is lost, note it in docs/bringup_log.md].
wchisp flash "$BIN"
echo "done: the board restarts into the new firmware (power-cycle it if it stays in the bootloader)"
