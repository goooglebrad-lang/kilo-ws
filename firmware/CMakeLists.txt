# Cross-compiled firmware builds (invoked when CMAKE_TOOLCHAIN_FILE is set).
#
# Builds one ELF per MCU role. Safe-output skeletons link FreeRTOS plus the
# per-MCU startup and stay within the real device Flash/SRAM regions.

# The Pico SDK's RP2350 boot stage 2 is written in assembly.
enable_language(ASM)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/deps_target.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/firmware_inputs.cmake)

# Pico SDK board selection (used by wc_ccu below and by the gate input hash).
set(PICO_SDK_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/pico-sdk")
set(PICO_BOARD pico2_w CACHE STRING "Pico board (RP2350 + CYW43)")

option(IRR_GATE_HASH_PICO_SDK
    "Include third_party/pico-sdk in the size-gate input hash (slower configure)" OFF)
irr_firmware_input_hash(IRR_GATE_INPUT_HASH)
message(STATUS "firmware gate input hash: ${IRR_GATE_INPUT_HASH}")

set(IRR_STM32G0_RAM_ORIGIN "0x20000000")
set(IRR_STM32G0_RAM_LENGTH "0x2000")   # 8 KiB
set(IRR_STM32G0_APP_ORIGIN "0x08004000")  # 16 KiB bootloader reserve

# Vendored STM32G0 LL driver + CMSIS device/core headers (BSD-3 / Apache-2).
set(IRR_STM32G0_LL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/stm32g0")
set(IRR_STM32G0_LL_SOURCES
    ${IRR_STM32G0_LL_DIR}/Src/system_stm32g0xx.c
    ${IRR_STM32G0_LL_DIR}/Src/stm32g0xx_ll_usart.c
    ${IRR_STM32G0_LL_DIR}/Src/stm32g0xx_ll_gpio.c
    ${IRR_STM32G0_LL_DIR}/Src/stm32g0xx_ll_rcc.c
    ${IRR_STM32G0_LL_DIR}/Src/stm32g0xx_ll_dma.c
    ${IRR_STM32G0_LL_DIR}/Src/stm32g0xx_ll_pwr.c
    ${IRR_STM32G0_LL_DIR}/Src/stm32g0xx_ll_utils.c
)

function(irr_add_stm32g0_firmware name app_length heap_size main_src flash_len ram_len)
    set(ld_src "${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/stm32g0/stm32g0.ld.in")
    set(ld_out "${CMAKE_CURRENT_BINARY_DIR}/${name}.ld")
    set(map_out "${CMAKE_CURRENT_BINARY_DIR}/${name}.map")

    configure_file("${ld_src}" "${ld_out}" @ONLY)

    add_executable(${name}
        ${main_src}
        ${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/stm32g0/startup_stm32g0.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/mem.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/crc24.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/codec.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/link.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/stream_parser.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/node_runtime.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/freertos/static_memory.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/uart_byte_link.c
        ${IRR_STM32G0_LL_SOURCES}
    )

    target_compile_options(${name} PRIVATE -mcpu=cortex-m0plus -mthumb -ffreestanding -fno-builtin -Wall -Wextra)
    target_compile_definitions(${name} PRIVATE configTOTAL_HEAP_SIZE=${heap_size} STM32G030xx)

    target_include_directories(${name} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/freertos
        ${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/stm32g0
        ${CMAKE_CURRENT_SOURCE_DIR}/../hal/include
        ${IRR_STM32G0_LL_DIR}/Inc
        ${CMAKE_CURRENT_SOURCE_DIR}/..
        ${IRR_NEWLIB_INCLUDE}
    )

    irr_attach_freertos(${name} CM0 OFF)

    target_link_options(${name} PRIVATE
        -mcpu=cortex-m0plus -mthumb
        -nostdlib
        -Wl,--gc-sections
        -Wl,--print-memory-usage
        "-Wl,-Map,${map_out}"
        "-T${ld_out}"
    )

    # libgcc must follow the object files; link it as a library so CMake orders
    # it correctly (provides __aeabi_* / __gnu_thumb1_case_* helpers).
    target_link_libraries(${name} PRIVATE gcc)

    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${name}> --format=berkeley
        COMMAND ${CMAKE_COMMAND}
            -DSIZE=${CMAKE_SIZE}
            -DNAME=${name}
            -DELF=$<TARGET_FILE:${name}>
            -DFLASH_LEN=${flash_len}
            -DRAM_LEN=${ram_len}
            -DINPUT_HASH=${IRR_GATE_INPUT_HASH}
            -DOUT=${CMAKE_CURRENT_BINARY_DIR}/${name}.size.json
            -P ${CMAKE_SOURCE_DIR}/cmake/size_check.cmake
        COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:${name}> ${CMAKE_CURRENT_BINARY_DIR}/${name}.hex
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${name}> ${CMAKE_CURRENT_BINARY_DIR}/${name}.bin
        COMMENT "size/size-check/objcopy for ${name}"
    )
endfunction()

# PC: STM32G030K8, 64 KiB flash (46 KiB app after reserves), 8 KiB SRAM.
set(FLASH_APP_ORIGIN "${IRR_STM32G0_APP_ORIGIN}")
set(FLASH_APP_LENGTH "0xB800")
set(RAM_ORIGIN "${IRR_STM32G0_RAM_ORIGIN}")
set(RAM_LENGTH "${IRR_STM32G0_RAM_LENGTH}")
irr_add_stm32g0_firmware(pc 0xB800 0 "${CMAKE_CURRENT_SOURCE_DIR}/../controllers/pc/main.c" 47104 8192)
target_sources(pc PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../controllers/pc/pc_controller.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../controllers/pc/pc_node.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/time.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/units.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/stm32g0/uart_driver_stm32g0.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/stm32g0/flash_identity_stm32g0.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/media.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/node_identity.c
    # PC runtime duties only (S39 audit): scheduler/moisture/standalone/
    # calibration are CCU/host concerns; they were linked only for their
    # self-check calls here. maintenance + local_ui are used at runtime.
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/maintenance.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/local_ui.c
)
target_compile_definitions(pc PRIVATE IRR_RS485_PINMAP_PC)

# PSU: STM32G030K6, 32 KiB flash (14 KiB app), 8 KiB SRAM.
set(FLASH_APP_LENGTH "0x3800")
irr_add_stm32g0_firmware(wc_psu 0x3800 0 "${CMAKE_CURRENT_SOURCE_DIR}/../controllers/wc/psu/main.c" 14336 8192)
target_sources(wc_psu PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../controllers/wc/psu/psu_controller.cpp
)
target_include_directories(wc_psu PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_include_directories(wc_psu PRIVATE
    ${IRR_CXX_INCLUDE}
    ${IRR_CXX_INCLUDE}/arm-none-eabi
    ${IRR_CXX_INCLUDE}/arm-none-eabi/thumb/v6-m/nofp
)
target_compile_options(wc_psu PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions;-fno-rtti;-fno-threadsafe-statics;-fno-use-cxa-atexit>
)

# VC: STM32G030F6, 32 KiB flash (14 KiB app), 8 KiB SRAM.
irr_add_stm32g0_firmware(vc 0x3800 0 "${CMAKE_CURRENT_SOURCE_DIR}/../controllers/vc/main.c" 14336 8192)
target_sources(vc PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../controllers/vc/vc_controller.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../controllers/vc/vc_node.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/time.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/units.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/stm32g0/uart_driver_stm32g0.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/stm32g0/flash_identity_stm32g0.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/media.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/node_identity.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/record.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/config_store.c
)
target_compile_definitions(vc PRIVATE IRR_RS485_PINMAP_VC)

# CCU: RP2350 (Pico 2 W), Cortex-M33, XIP 4 MiB flash / 520 KiB SRAM.
# Full target stack for the compile + RAM/FLASH check: Pico SDK + cyw43 + lwIP
# + FreeRTOS, plus the portable WC cores.
include("${PICO_SDK_PATH}/external/pico_sdk_import.cmake")
pico_sdk_init()

add_executable(wc_ccu
    ${CMAKE_CURRENT_SOURCE_DIR}/../controllers/wc/ccu/main.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/crc24.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/codec.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/link.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/stream_parser.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/node_runtime.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/master_runtime.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/pc_status_poll.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/bus_service.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/uart_byte_link.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/rp2350/uart_driver_pico.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/hash.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/comm/sha256.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/media.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/record.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/config_store.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/operation_store.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/operation_query.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/clock_store.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/line_store.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/config_service.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/layout_manifest.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/media_region.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/history.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/query.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/persist.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/data/update.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/maintenance.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/scheduler.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/clock_authority.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/journal.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/operation.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/budget.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/zone.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/time.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/units.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/control/moisture.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../controllers/wc/ccu/wc_coordinator.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../controllers/wc/ccu/bus_adapter.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../controllers/wc/ccu/check_coordinator.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../controllers/wc/ccu/check_run_c_api.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../controllers/wc/ccu/watering_loop.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../controllers/wc/ccu/ccu_runtime.cpp
)

# The Pico SDK sources use GNU C extensions (typeof, etc.).
set_target_properties(wc_ccu PROPERTIES C_STANDARD 11 C_EXTENSIONS ON)

# FreeRTOS kernel (Cortex-M33 non-secure port) + CCU-specific FreeRTOSConfig.h.
irr_attach_freertos(wc_ccu CM33_NTZ ON)
target_include_directories(wc_ccu PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/rp2350/freertos
)

target_compile_options(wc_ccu PRIVATE -Wall -Wextra)
# The relocated newlib <stdatomic.h> assumes <stdint.h> was included first; the
# Pico SDK's pico_atomic includes <stdatomic.h> first, so force-include it for C.
target_compile_options(wc_ccu PRIVATE $<$<COMPILE_LANGUAGE:C>:-include;stdint.h>)
# RP2350 (Cortex-M33) arch flags; the Pico SDK applies these via its own
# toolchain pre-load, but our CMAKE_TOOLCHAIN_FILE supplies a generic CFLAGS_INIT
# first, so add them explicitly for the FreeRTOS/WC sources too.
target_compile_options(wc_ccu PRIVATE
    -mcpu=cortex-m33 -mthumb -march=armv8-m.main+fp+dsp -mfloat-abi=softfp
)
target_link_options(wc_ccu PRIVATE
    -mcpu=cortex-m33 -mthumb -march=armv8-m.main+fp+dsp -mfloat-abi=softfp
    -nostartfiles
)
target_compile_options(wc_ccu PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions;-fno-rtti;-fno-threadsafe-statics;-fno-use-cxa-atexit>
)
target_include_directories(wc_ccu PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../hal/mcu/rp2350
    ${CMAKE_CURRENT_SOURCE_DIR}/../hal/include
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${IRR_NEWLIB_INCLUDE}
    ${IRR_CXX_INCLUDE}
    ${IRR_CXX_INCLUDE}/arm-none-eabi
    ${IRR_CXX_INCLUDE}/arm-none-eabi/thumb/v8-m.main/nofp
)

target_link_libraries(wc_ccu
    pico_cyw43_arch_lwip_sys_freertos
    pico_stdlib
)

add_custom_command(TARGET wc_ccu POST_BUILD
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:wc_ccu> --format=berkeley
    COMMAND ${CMAKE_COMMAND}
        -DSIZE=${CMAKE_SIZE}
        -DNAME=wc_ccu
        -DELF=$<TARGET_FILE:wc_ccu>
        -DFLASH_LEN=4194304
        -DRAM_LEN=524288
        -DINPUT_HASH=${IRR_GATE_INPUT_HASH}
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/wc_ccu.size.json
        -P ${CMAKE_SOURCE_DIR}/cmake/size_check.cmake
    COMMENT "size/size-check for wc_ccu"
)

# Expected targets and input identity for cmake/size_summary.cmake. Rewritten on
# every configure of build/target (the sim build always reconfigures it), so a
# changed source set updates the hash before the summary compares reports.
set(IRR_GATE_TARGETS pc vc wc_psu wc_ccu)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/gate-manifest.cmake"
"# Generated by firmware/CMakeLists.txt; verified by cmake/size_summary.cmake.\n"
"set(IRR_GATE_INPUT_HASH \"${IRR_GATE_INPUT_HASH}\")\n"
"set(IRR_GATE_SIZE \"${CMAKE_SIZE}\")\n"
"set(IRR_GATE_TARGETS ${IRR_GATE_TARGETS})\n"
"set(IRR_GATE_ELF_DIR \"${CMAKE_BINARY_DIR}/bin\")\n"
"set(IRR_GATE_JSON_DIR \"${CMAKE_CURRENT_BINARY_DIR}\")\n")
message(STATUS "firmware gate manifest: ${CMAKE_CURRENT_BINARY_DIR}/gate-manifest.cmake")
