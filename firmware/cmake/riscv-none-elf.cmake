# Toolchain file for the CH32X035 (QingKe V4C, RV32IMAC). Point RISCV_TOOLCHAIN_DIR at the toolchain's bin directory if
# riscv-none-elf-gcc is not on the PATH, e.g.  cmake --preset fw -DRISCV_TOOLCHAIN_DIR=$HOME/opt/xpack-riscv-none-elf-gcc-14.2.0-3/bin
# (xPack GNU RISC-V Embedded GCC; any riscv*-elf GCC with an rv32imac/ilp32 newlib works, set RISCV_PREFIX for another name).
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv32)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

if(DEFINED ENV{RISCV_TOOLCHAIN_DIR} AND NOT RISCV_TOOLCHAIN_DIR)
    set(RISCV_TOOLCHAIN_DIR $ENV{RISCV_TOOLCHAIN_DIR})
endif()
if(NOT RISCV_PREFIX)
    set(RISCV_PREFIX riscv-none-elf-)
endif()
if(RISCV_TOOLCHAIN_DIR)
    set(_tp "${RISCV_TOOLCHAIN_DIR}/${RISCV_PREFIX}")
else()
    set(_tp "${RISCV_PREFIX}")
endif()

set(CMAKE_C_COMPILER   ${_tp}gcc)
set(CMAKE_ASM_COMPILER ${_tp}gcc)
set(CMAKE_OBJCOPY      ${_tp}objcopy CACHE INTERNAL "")
set(CMAKE_SIZE         ${_tp}size CACHE INTERNAL "")

set(_cpu "-march=rv32imac_zicsr_zifencei -mabi=ilp32 -msmall-data-limit=8 -msave-restore")
set(CMAKE_C_FLAGS_INIT   "${_cpu} -ffunction-sections -fdata-sections -fno-common -fno-strict-aliasing")
set(CMAKE_ASM_FLAGS_INIT "${_cpu} -x assembler-with-cpp")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_cpu} -nostartfiles --specs=nano.specs --specs=nosys.specs -Wl,--gc-sections")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
