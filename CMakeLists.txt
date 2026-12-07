set(PROJECT_NAME a2picoAFP)
set(NET_HOSTNAME "a2picoafp" CACHE STRING "DHCP hostname")
cmake_minimum_required(VERSION 3.13...3.27)

include(FetchContent)
FetchContent_Declare(a2pico
        GIT_REPOSITORY https://github.com/oliverschmidt/a2pico.git
        GIT_TAG main
        )
FetchContent_MakeAvailable(a2pico)

if (NOT DEFINED PICO_BOARD OR "${PICO_BOARD}" STREQUAL "")
    set(PICO_BOARD "a2pico2" CACHE STRING "Target board (default: a2pico2 for A2Pico2 / A2Pico2 WE / A2Pico2Lite W series)" FORCE)
endif()

if (EXISTS "/Users/oshuno/pico/pico-sdk-2.2.0")
    if (NOT DEFINED PICO_SDK_PATH OR NOT EXISTS "${PICO_SDK_PATH}/src/boards/include/boards/pico2_w.h")
        if (NOT DEFINED ENV{PICO_SDK_PATH} OR NOT EXISTS "$ENV{PICO_SDK_PATH}/src/boards/include/boards/pico2_w.h")
            set(PICO_SDK_PATH "/Users/oshuno/pico/pico-sdk-2.2.0" CACHE PATH "Path to Pico SDK" FORCE)
        endif()
    endif()
endif()

include(pico_sdk_import.cmake)
project(${PROJECT_NAME} C CXX ASM)
pico_sdk_init()

add_subdirectory(afp_core)

execute_process(
        COMMAND git describe --tags
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        OUTPUT_VARIABLE GIT_TAG
        OUTPUT_STRIP_TRAILING_WHITESPACE
        )
message("GIT_TAG is ${GIT_TAG}")

# =============================================================================
# 6502 Host Expansion ROM Pipeline (6502/rom.s -> rom.bin -> rom_image.c)
# =============================================================================
find_program(CA65_BIN ca65 PATHS /Users/oshuno/bin)
find_program(LD65_BIN ld65 PATHS /Users/oshuno/bin)

set(FIRMWARE_ROM_SOURCES "")
if (CA65_BIN AND LD65_BIN)
    set(ROM_BIN ${CMAKE_BINARY_DIR}/6502/rom.bin)
    set(ROM_IMAGE_C ${CMAKE_BINARY_DIR}/rom_image.c)

    add_custom_command(
        OUTPUT ${ROM_IMAGE_C} ${ROM_BIN}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/6502
        COMMAND ${CA65_BIN} ${CMAKE_CURRENT_SOURCE_DIR}/6502/rom.s -o ${CMAKE_BINARY_DIR}/6502/ROM.o
        COMMAND ${LD65_BIN} -C ${CMAKE_CURRENT_SOURCE_DIR}/6502/rom.cfg ${CMAKE_BINARY_DIR}/6502/ROM.o -o ${ROM_BIN}
        COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/scripts/bin2c.py ${ROM_BIN} ${ROM_IMAGE_C} rom_image 4096
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/6502/rom.s ${CMAKE_CURRENT_SOURCE_DIR}/6502/rom_defs.inc ${CMAKE_CURRENT_SOURCE_DIR}/6502/apple2_hw.inc ${CMAKE_CURRENT_SOURCE_DIR}/6502/prodos8.inc ${CMAKE_CURRENT_SOURCE_DIR}/6502/rom_slot.s ${CMAKE_CURRENT_SOURCE_DIR}/6502/rom_mli_core.s ${CMAKE_CURRENT_SOURCE_DIR}/6502/rom_io.s ${CMAKE_CURRENT_SOURCE_DIR}/6502/rom_exp_pfi.s ${CMAKE_CURRENT_SOURCE_DIR}/6502/rom.cfg ${CMAKE_CURRENT_SOURCE_DIR}/scripts/bin2c.py
        COMMENT "Assembling 6502/rom.s and generating rom_image.c for firmware..."
    )
    list(APPEND FIRMWARE_ROM_SOURCES ${ROM_IMAGE_C})

    set(BOOTSTRAP_BIN ${CMAKE_BINARY_DIR}/6502/bootstrap.bin)
    set(BOOTSTRAP_BIN_H ${CMAKE_BINARY_DIR}/6502/bootstrap_bin.h)

    add_custom_command(
        OUTPUT ${BOOTSTRAP_BIN_H} ${BOOTSTRAP_BIN}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/6502
        COMMAND ${CA65_BIN} ${CMAKE_CURRENT_SOURCE_DIR}/6502/boot_runner.s -o ${CMAKE_BINARY_DIR}/6502/BOOT_RUNNER.o
        COMMAND ${LD65_BIN} -t none -S 0x9000 -D__STACKSTART__=0xA000 ${CMAKE_BINARY_DIR}/6502/BOOT_RUNNER.o -o ${BOOTSTRAP_BIN}
        COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/scripts/bin2h.py ${BOOTSTRAP_BIN} ${BOOTSTRAP_BIN_H} bootstrap_bin
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/6502/boot_runner.s ${CMAKE_CURRENT_SOURCE_DIR}/6502/apple2_hw.inc ${CMAKE_CURRENT_SOURCE_DIR}/6502/prodos8.inc ${CMAKE_CURRENT_SOURCE_DIR}/6502/boot_runner_prodos.s ${CMAKE_CURRENT_SOURCE_DIR}/6502/boot_runner_ui.s ${CMAKE_CURRENT_SOURCE_DIR}/scripts/bin2h.py
        COMMENT "Assembling 6502/boot_runner.s ($9000) and generating bootstrap_bin.h..."
    )
    list(APPEND FIRMWARE_ROM_SOURCES ${BOOTSTRAP_BIN_H})
endif()

# =============================================================================
# Production Firmware Target: a2picoAFP-Wifi-2026-12-07 (CYW43 Wi-Fi)
# =============================================================================
set(WIFI_TARGET_NAME "${PROJECT_NAME}-Wifi-2026-12-07")

add_executable(${WIFI_TARGET_NAME}
    main.c
    board.c
    infra/net/net_mgr.c
    infra/session/afp_session_mgr.c
    infra/session/tz_nv.c
    infra/wifi/wifi_mgr.c
    infra/wifi/wifi_mgr_l2.c
    infra/atalk/atalk_net.c
    infra/atalk/atalk_l2.c
    infra/atalk/aarp.c
    infra/atalk/ddp.c
    infra/atalk/nbp.c
    ${FIRMWARE_ROM_SOURCES}
)

target_compile_definitions(${WIFI_TARGET_NAME} PRIVATE
    GIT_TAG="${GIT_TAG}"
    A2PICO_NET_BACKEND_WIFI=1
    A2PICO_NET_HOSTNAME="${NET_HOSTNAME}"
)

target_include_directories(${WIFI_TARGET_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/infra/net
    ${CMAKE_CURRENT_SOURCE_DIR}/infra/session
    ${CMAKE_CURRENT_SOURCE_DIR}/infra/wifi
    ${CMAKE_CURRENT_SOURCE_DIR}/infra/atalk
    ${CMAKE_BINARY_DIR}/6502
)

target_link_libraries(${WIFI_TARGET_NAME} PRIVATE
    a2pico_afp_core
    a2pico
    pico_multicore
    pico_stdlib
    pico_cyw43_arch_lwip_threadsafe_background
    pico_lwip_mdns
    hardware_flash
    hardware_sync
)

pico_enable_stdio_usb(${WIFI_TARGET_NAME} 1)
pico_enable_stdio_uart(${WIFI_TARGET_NAME} 0)
pico_add_extra_outputs(${WIFI_TARGET_NAME})

# =============================================================================
# Production Firmware Target: a2picoAFP-Ether-2026-12-07 (W5500 Ethernet)
# =============================================================================
set(ETHER_TARGET_NAME "${PROJECT_NAME}-Ether-2026-12-07")

add_executable(${ETHER_TARGET_NAME}
    main.c
    board.c
    infra/net/net_mgr.c
    infra/session/afp_session_mgr.c
    infra/session/tz_nv.c
    infra/ether/w5500_drv.c
    infra/ether/ether_netif.c
    infra/atalk/atalk_net.c
    infra/atalk/atalk_l2.c
    infra/atalk/aarp.c
    infra/atalk/ddp.c
    infra/atalk/nbp.c
    ${FIRMWARE_ROM_SOURCES}
)

target_compile_definitions(${ETHER_TARGET_NAME} PRIVATE
    GIT_TAG="${GIT_TAG}"
    A2PICO_NET_BACKEND_ETHER=1
    A2PICO_NET_HOSTNAME="${NET_HOSTNAME}"
)

target_include_directories(${ETHER_TARGET_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/infra/net
    ${CMAKE_CURRENT_SOURCE_DIR}/infra/session
    ${CMAKE_CURRENT_SOURCE_DIR}/infra/ether
    ${CMAKE_CURRENT_SOURCE_DIR}/infra/atalk
    ${CMAKE_BINARY_DIR}/6502
)

target_link_libraries(${ETHER_TARGET_NAME} PRIVATE
    a2pico_afp_core
    a2pico
    pico_multicore
    pico_stdlib
    pico_unique_id
    pico_lwip_nosys
    pico_lwip_mdns
    hardware_spi
    hardware_flash
    hardware_sync
)

pico_enable_stdio_usb(${ETHER_TARGET_NAME} 1)
pico_enable_stdio_uart(${ETHER_TARGET_NAME} 0)
pico_add_extra_outputs(${ETHER_TARGET_NAME})

# =============================================================================
# 6502 Legacy Symbol Guard
# =============================================================================
add_custom_target(check_6502_symbols
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_legacy_symbols.py ${CMAKE_CURRENT_SOURCE_DIR}/6502
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    COMMENT "Scanning 6502 sources for banned legacy symbols..."
)
add_dependencies(${WIFI_TARGET_NAME} check_6502_symbols)
add_dependencies(${ETHER_TARGET_NAME} check_6502_symbols)
