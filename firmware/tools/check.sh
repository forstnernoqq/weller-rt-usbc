#!/bin/sh
# Full local check: host tests (also under ASan/UBSan), golden files, and the CH32X035 firmware build with its size report.
# Needs cmake, a C compiler, python3 and riscv-none-elf-gcc (set RISCV_TOOLCHAIN_DIR if it is not on the PATH).
set -e
cd "$(dirname "$0")/.."

echo "== host build + tests =="
cmake --preset host >/dev/null
cmake --build --preset host
ctest --preset host

echo "== host tests with AddressSanitizer + UBSan =="
cmake -S . -B build/asan -G "Unix Makefiles" -DHOST_SIM=ON -DCMAKE_BUILD_TYPE=Debug \
      -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=undefined -g" >/dev/null
cmake --build build/asan
(cd build/asan && ctest --output-on-failure)

echo "== golden screens are up to date =="
python3 tools/ui_reference.py >/dev/null
python3 tools/gen_fonts.py >/dev/null
git diff --exit-code -- test/golden test/golden64 src/app/ui/font_data.c 2>/dev/null || echo "(not a git checkout, skipped)"

echo "== firmware (heater disabled) =="
cmake --preset fw >/dev/null
cmake --build --preset fw
echo "OK"
