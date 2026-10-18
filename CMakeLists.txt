cmake_minimum_required(VERSION 3.20)

project(irrigation
    VERSION 0.1.0
    DESCRIPTION "Irrigation system: portable controller core, host simulator and MCU targets"
    LANGUAGES C CXX
)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Output all build artifacts under a per-generator build directory so host,
# sanitizer and (later) cross-compiled target builds never share outputs.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

option(IRR_BUILD_TESTS "Build and register unit/integration tests" ON)
option(IRR_WARNINGS_AS_ERRORS "Treat project-code warnings as errors" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# Cross-compiled firmware builds are a separate build directory configured with
# -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/arm-none-eabi.cmake. The host build
# below is skipped in that case.
if(CMAKE_CROSSCOMPILING)
    add_subdirectory(firmware)
    return()
endif()

include(cmake/warnings.cmake)

# Shared C11 library used by every controller and the simulator.
add_subdirectory(shared)

# Controller application code. Sources arrive in later steps; the separation
# into PC/VC (C11) and WC CCU/PSU (C++17) is established here as explicit targets.
add_subdirectory(controllers)

# Hardware abstraction: host adapters and per-MCU adapters.
add_subdirectory(hal)

# Host-only simulator harness (C++17).
add_subdirectory(sim)

# Host-only executables (WC HTTP server).
add_subdirectory(apps)

if(IRR_BUILD_TESTS)
    enable_testing()
    include(cmake/unity.cmake)
    add_subdirectory(tests)
endif()
