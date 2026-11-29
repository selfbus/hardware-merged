# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.2.0)
set(toolchainVersion 14_2_Rel1)
set(picotoolVersion 2.2.0-a4)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
cmake_minimum_required(VERSION 3.13)

# ---------------------------------------------------------------------------
# Selfbus IO-8x fused 35x25 FM - hardware test software (RP2354A)
# ---------------------------------------------------------------------------
set(PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/boards)
set(PICO_BOARD selfbus_io8_rp2354 CACHE STRING "Board type")

include(pico_sdk_import.cmake)

project(io8_testsoftware VERSION 1.2.1 LANGUAGES C CXX ASM)
set(CMAKE_C_STANDARD 11)

pico_sdk_init()

# Git revision for the version banner (optional)
execute_process(
    COMMAND git describe --always --dirty --abbrev=7
    WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
    OUTPUT_VARIABLE GIT_REV
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
if(NOT GIT_REV)
    set(GIT_REV "unknown")
endif()

add_executable(io8_testsoftware
    src/main.c
    src/term.c
    src/prog.c
    src/test_io.c
    src/test_i2c.c
    src/test_sensors.c
    src/test_fram.c
    src/test_uart.c
    src/test_knx.c
    src/selftest.c
)

target_compile_definitions(io8_testsoftware PRIVATE
    TESTSW_VERSION="${PROJECT_VERSION}"
    TESTSW_GIT_REV="${GIT_REV}"
)
target_compile_options(io8_testsoftware PRIVATE -Wall -Wextra -Wno-unused-parameter)

pico_set_program_name(io8_testsoftware "Selfbus IO8 test")
pico_set_program_version(io8_testsoftware "${PROJECT_VERSION}")

# Terminal on UART0 (JP7), no USB (USB pins are not connected on this board)
pico_enable_stdio_uart(io8_testsoftware 1)
pico_enable_stdio_usb(io8_testsoftware 0)

target_link_libraries(io8_testsoftware
    pico_stdlib
    pico_unique_id
    hardware_i2c
    hardware_uart
    hardware_adc
    hardware_gpio
    hardware_watchdog
    hardware_clocks
)

pico_add_extra_outputs(io8_testsoftware)
