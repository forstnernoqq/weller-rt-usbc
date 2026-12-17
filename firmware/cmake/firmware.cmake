# CH32X035G8U6 firmware target
target_compile_definitions(wrt_logic PUBLIC UI_LAYOUT_96X16=0)   # v2 panel: 64x32 only (saves ~3 KB)
option(WRT_LTO "link-time optimisation (smaller code)" ON)
if(WRT_LTO)
    target_compile_options(wrt_logic PRIVATE -flto)
endif()
file(GLOB BSP_SRC src/bsp/*.c)
set(WCH third_party/wch_ch32x035)
set(WCH_SRC ${WCH}/src/system_ch32x035.c ${WCH}/src/core_riscv.c
    ${WCH}/src/ch32x035_adc.c ${WCH}/src/ch32x035_dma.c ${WCH}/src/ch32x035_flash.c ${WCH}/src/ch32x035_gpio.c
    ${WCH}/src/ch32x035_iwdg.c ${WCH}/src/ch32x035_rcc.c ${WCH}/src/ch32x035_usart.c ${WCH}/src/ch32x035_opa.c
    ${WCH}/src/ch32x035_misc.c)

add_library(wch_lib STATIC ${WCH_SRC})
target_include_directories(wch_lib SYSTEM PUBLIC ${WCH}/inc)    # SYSTEM: vendor headers are exempt from our warnings
target_compile_options(wch_lib PRIVATE -w)               # vendor code: not ours to warn about

add_executable(wrt_fw src/main.c ${BSP_SRC} ${WCH}/startup/startup_ch32x035.S)
target_include_directories(wrt_fw PRIVATE src)
target_compile_definitions(wrt_fw PRIVATE ${WRT_DEFS})
target_compile_options(wrt_fw PRIVATE $<$<COMPILE_LANGUAGE:C>:${WRT_WARN}>)
target_link_libraries(wrt_fw PRIVATE wrt_logic wch_lib)
set_target_properties(wrt_fw PROPERTIES SUFFIX ".elf")
if(WRT_LTO)
    target_compile_options(wrt_fw PRIVATE -flto)
    target_compile_options(wch_lib PRIVATE -flto)
    target_link_options(wrt_fw PRIVATE -flto=auto -march=rv32imac_zicsr_zifencei -mabi=ilp32 -msave-restore)
endif()
target_link_options(wrt_fw PRIVATE -T${CMAKE_SOURCE_DIR}/linker/CH32X035G8U6.ld
    -Wl,-Map=${CMAKE_BINARY_DIR}/wrt_fw.map -Wl,--print-memory-usage -Wl,--no-warn-rwx-segments
    $<$<BOOL:${WRT_SIZE_PROBE}>:-Wl,--noinhibit-exec>)          # -DWRT_SIZE_PROBE=ON: write the ELF even if it is too big (size analysis)

add_custom_command(TARGET wrt_fw POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:wrt_fw> ${CMAKE_BINARY_DIR}/wrt_fw.bin
    COMMAND ${CMAKE_OBJCOPY} -O ihex   $<TARGET_FILE:wrt_fw> ${CMAKE_BINARY_DIR}/wrt_fw.hex
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:wrt_fw>)
