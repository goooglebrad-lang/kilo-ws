# Pinned target dependencies (cross-compiled firmware builds only).
#
# FreeRTOS kernel is fetched at a pinned tag and compiled directly into each
# firmware target (the kernel's own CMakeLists carries host-oriented defaults
# for its POSIX port, so it is not used for MCU builds).

include(FetchContent)

# FetchContent_Populate is used deliberately to obtain the kernel sources
# without configuring FreeRTOS's own CMakeLists (which carries host-oriented
# defaults). Pin the policy to silence the deprecation notice.
cmake_policy(SET CMP0169 OLD)

set(IRR_FREERTOS_VERSION "V11.1.0" CACHE STRING "Pinned FreeRTOS kernel version")

FetchContent_Declare(
    freertos_kernel
    GIT_REPOSITORY https://github.com/FreeRTOS/FreeRTOS-Kernel.git
    GIT_TAG        ${IRR_FREERTOS_VERSION}
    GIT_SHALLOW    TRUE
)

FetchContent_GetProperties(freertos_kernel)
if(NOT freertos_kernel_POPULATED)
    FetchContent_Populate(freertos_kernel)
endif()

set(IRR_FREERTOS_SRC "${freertos_kernel_SOURCE_DIR}")

# Core kernel sources shared by every port.
set(IRR_FREERTOS_CORE_SOURCES
    "${IRR_FREERTOS_SRC}/tasks.c"
    "${IRR_FREERTOS_SRC}/queue.c"
    "${IRR_FREERTOS_SRC}/list.c"
    "${IRR_FREERTOS_SRC}/timers.c"
    "${IRR_FREERTOS_SRC}/event_groups.c"
    "${IRR_FREERTOS_SRC}/stream_buffer.c"
)

# Heap allocator (heap_4.c is the default for these targets).
set(IRR_FREERTOS_HEAP_SOURCE "${IRR_FREERTOS_SRC}/portable/MemMang/heap_4.c")

# Cortex-M0+ port (STM32G0).
set(IRR_FREERTOS_CM0_SOURCES
    "${IRR_FREERTOS_SRC}/portable/GCC/ARM_CM0/port.c"
    "${IRR_FREERTOS_SRC}/portable/GCC/ARM_CM0/portasm.c"
)
set(IRR_FREERTOS_CM0_INCLUDE "${IRR_FREERTOS_SRC}/portable/GCC/ARM_CM0")

# Cortex-M33 non-trustzone port (RP2350 secure-mode skeleton).
set(IRR_FREERTOS_CM33_NTZ_SOURCES
    "${IRR_FREERTOS_SRC}/portable/GCC/ARM_CM33_NTZ/non_secure/port.c"
    "${IRR_FREERTOS_SRC}/portable/GCC/ARM_CM33_NTZ/non_secure/portasm.c"
)
set(IRR_FREERTOS_CM33_NTZ_INCLUDE "${IRR_FREERTOS_SRC}/portable/GCC/ARM_CM33_NTZ/non_secure")

function(irr_attach_freertos target port use_heap)
    if(port STREQUAL "CM0")
        set(port_sources ${IRR_FREERTOS_CM0_SOURCES})
        set(port_include ${IRR_FREERTOS_CM0_INCLUDE})
    elseif(port STREQUAL "CM33_NTZ")
        set(port_sources ${IRR_FREERTOS_CM33_NTZ_SOURCES})
        set(port_include ${IRR_FREERTOS_CM33_NTZ_INCLUDE})
    else()
        message(FATAL_ERROR "Unknown FreeRTOS port: ${port}")
    endif()

    if(use_heap)
        set(all_sources ${IRR_FREERTOS_CORE_SOURCES} ${IRR_FREERTOS_HEAP_SOURCE} ${port_sources})
    else()
        set(all_sources ${IRR_FREERTOS_CORE_SOURCES} ${port_sources})
    endif()

    # Vendor kernel sources compile without the project warning policy.
    set_source_files_properties(${all_sources} PROPERTIES COMPILE_OPTIONS "-w")

    target_sources(${target} PRIVATE ${all_sources})
    target_include_directories(${target} PRIVATE "${IRR_FREERTOS_SRC}/include" ${port_include})
endfunction()
