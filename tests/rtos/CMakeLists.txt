# FreeRTOS POSIX integration tests (host-only, real-time).

include(FetchContent)
cmake_policy(SET CMP0169 OLD)

set(IRR_FREERTOS_VERSION "V11.1.0" CACHE STRING "Pinned FreeRTOS kernel version")

FetchContent_Declare(
    freertos_kernel_rtos
    GIT_REPOSITORY https://github.com/FreeRTOS/FreeRTOS-Kernel.git
    GIT_TAG        ${IRR_FREERTOS_VERSION}
    GIT_SHALLOW    TRUE
)
FetchContent_GetProperties(freertos_kernel_rtos)
if(NOT freertos_kernel_rtos_POPULATED)
    FetchContent_Populate(freertos_kernel_rtos)
endif()

set(FREERTOS_SRC "${freertos_kernel_rtos_SOURCE_DIR}")
set(POSIX_PORT "${FREERTOS_SRC}/portable/ThirdParty/GCC/Posix")

find_package(Threads REQUIRED)

set(FREERTOS_SOURCES
    "${FREERTOS_SRC}/tasks.c"
    "${FREERTOS_SRC}/queue.c"
    "${FREERTOS_SRC}/list.c"
    "${FREERTOS_SRC}/timers.c"
    "${FREERTOS_SRC}/event_groups.c"
    "${FREERTOS_SRC}/stream_buffer.c"
    "${FREERTOS_SRC}/portable/MemMang/heap_4.c"
    "${POSIX_PORT}/port.c"
    "${POSIX_PORT}/utils/wait_for_event.c"
)

function(irr_add_rtos_test name source)
    add_executable(${name} ${source} ${FREERTOS_SOURCES})

    target_include_directories(${name} PRIVATE
        "${FREERTOS_SRC}/include"
        "${POSIX_PORT}"
        "${POSIX_PORT}/utils"
        "${CMAKE_SOURCE_DIR}/hal/host/freertos"
        "${CMAKE_SOURCE_DIR}"
    )

    target_compile_options(${name} PRIVATE -Wall -Wextra)
    target_compile_definitions(${name} PRIVATE _GNU_SOURCE)

    # Vendor FreeRTOS sources compile without the project warning policy.
    set_source_files_properties(${FREERTOS_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")

    target_link_libraries(${name} PRIVATE irr_host Threads::Threads)

    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "rtos")
endfunction()

irr_add_rtos_test(rtos_smoke rtos_smoke.c)
irr_add_rtos_test(rtos_progress rtos_progress.c)
irr_add_rtos_test(rtos_overflow rtos_overflow.c)
irr_add_rtos_test(rtos_stall rtos_stall.c)
