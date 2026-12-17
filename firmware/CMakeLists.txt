cmake_minimum_required(VERSION 3.21)
project(wrt_fw C ASM)
# WRT v2 (CH32X035G8U6). The v1 firmware (STM32G031) is not in this repository.

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

option(HOST_SIM "Build the host simulator and tests instead of the firmware" OFF)
set(HEATER_ENABLED 0 CACHE STRING "1 enables the heater PWM output (only after the dummy-load checklist)")
set(HEATER_DUMMY_LOAD 0 CACHE STRING "1 relaxes tip gating for bench tests with a resistor")
set(PD_MAX_MV 12000 CACHE STRING "PD request ceiling in mV (<= 15000)")
set(DISPLAY_VARIANT 3 CACHE STRING "Display variant index (3 = 0.49 inch 64x32; 0 = 96x16)")
set(VREFINT_CHECK 1 CACHE STRING "0 skips the VDD plausibility check (VREFINT = ADC channel 15, broken on some CH32X035 lots)")
set(HW_CUTOFF 0 CACHE STRING "1 enables CMP1 + TIM1 break (needs JP2 closed and a higher CMP_TH, see README)")
set(CARRIER_HZ 10000 CACHE STRING "heater PWM carrier: 10000, or 20000 ONLY with R15 = 470 ohm")
set(CARRIER_RAMP_US 2000 CACHE STRING "soft duty ramp around the measurement hole in us (0 = hard edges)")
set(CARRIER_SPREAD 0 CACHE STRING "1 varies the heater carrier period randomly (whine -> hiss)")
set(LOG_LEVEL 2 CACHE STRING "0 ERR, 1 WRN, 2 INF, 3 DBG")

set(WRT_DEFS
    HEATER_ENABLED=${HEATER_ENABLED}
    HEATER_DUMMY_LOAD=${HEATER_DUMMY_LOAD}
    PD_MAX_MV=${PD_MAX_MV}
    DISPLAY_VARIANT=${DISPLAY_VARIANT}
    LOG_LEVEL=${LOG_LEVEL}
    VREFINT_CHECK=${VREFINT_CHECK}
    HW_CUTOFF=${HW_CUTOFF}
    CARRIER_HZ=${CARRIER_HZ}
    CARRIER_RAMP_US=${CARRIER_RAMP_US}
    CARRIER_SPREAD=${CARRIER_SPREAD})

set(WRT_WARN -Wall -Wextra -Wconversion -Wshadow -Wundef -Wstrict-prototypes -Wmissing-prototypes -Wno-unused-parameter)

file(GLOB LIB_SRC src/lib/*.c)
file(GLOB SVC_SRC src/svc/*.c)
file(GLOB DRV_SRC src/drv/*.c)
file(GLOB APP_SRC src/app/*.c src/app/ui/*.c)

# Hardware-independent logic: builds for the target and for the host.
add_library(wrt_logic STATIC ${LIB_SRC} ${SVC_SRC} ${DRV_SRC} ${APP_SRC})
target_include_directories(wrt_logic PUBLIC src)
target_compile_definitions(wrt_logic PUBLIC ${WRT_DEFS})
target_compile_options(wrt_logic PRIVATE ${WRT_WARN})

if(HOST_SIM)
    enable_testing()
    file(GLOB SIM_SRC src/sim/*.c)
    list(FILTER SIM_SRC EXCLUDE REGEX "sim_main\\.c$")
    add_library(wrt_sim STATIC ${SIM_SRC})
    target_include_directories(wrt_sim PUBLIC src)
    target_compile_definitions(wrt_sim PUBLIC ${WRT_DEFS})
    target_compile_options(wrt_sim PRIVATE ${WRT_WARN})

    file(GLOB TEST_SRC test/test_*.c)
    foreach(t ${TEST_SRC})
        get_filename_component(name ${t} NAME_WE)
        add_executable(${name} ${t})
        target_link_libraries(${name} wrt_logic wrt_sim wrt_logic m)
        target_compile_options(${name} PRIVATE -Wall -Wextra -Wno-unused-parameter)
        add_test(NAME ${name} COMMAND ${name} WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    endforeach()

    if(EXISTS ${CMAKE_SOURCE_DIR}/src/sim/sim_main.c)
        add_executable(wrt_sim_app src/sim/sim_main.c)
        target_link_libraries(wrt_sim_app wrt_logic wrt_sim wrt_logic m)
    endif()
else()
    include(cmake/firmware.cmake)
endif()
