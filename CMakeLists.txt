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

# Third-party dependencies are vendored into third_party/ and committed to git.
# Pointing FetchContent at these local sources makes builds offline and
# reproducible (no network fetch on configure). The variable names are the
# uppercased FetchContent_Declare() names.
set(IRR_THIRD_PARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party")

set(FETCHCONTENT_SOURCE_DIR_UNITY                "${IRR_THIRD_PARTY_DIR}/unity")
set(FETCHCONTENT_SOURCE_DIR_YAML_CPP             "${IRR_THIRD_PARTY_DIR}/yaml-cpp")
set(FETCHCONTENT_SOURCE_DIR_FREERTOS_KERNEL      "${IRR_THIRD_PARTY_DIR}/freertos-kernel")
set(FETCHCONTENT_SOURCE_DIR_FREERTOS_KERNEL_RTOS "${IRR_THIRD_PARTY_DIR}/freertos-kernel")

foreach(_irr_dep IN ITEMS UNITY YAML_CPP FREERTOS_KERNEL FREERTOS_KERNEL_RTOS)
    if(NOT EXISTS "${FETCHCONTENT_SOURCE_DIR_${_irr_dep}}")
        message(FATAL_ERROR
            "Vendored dependency '${_irr_dep}' is missing at "
            "${FETCHCONTENT_SOURCE_DIR_${_irr_dep}} (run: git submodule update --init, "
            "or restore third_party/).")
    endif()
endforeach()

# Cross-compiled firmware builds are a separate build directory configured with
# -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/arm-none-eabi.cmake. The host build
# below is skipped in that case.
if(CMAKE_CROSSCOMPILING)
    add_subdirectory(firmware)
    return()
endif()

# The sim build also drives the cross-compiled firmware build. The gate runs
# whenever the firmware inputs changed (or the target tree is incomplete) and
# fails the build (showing the sizes) when a binary does not fit or RAM headroom
# drops below the threshold. Unchanged inputs skip the target build entirely.
option(IRR_BUILD_TARGET
    "Build the cross-compiled firmware + RAM/FLASH size gate as part of the sim build" ON)
option(IRR_GATE_HASH_PICO_SDK
    "Include third_party/pico-sdk in the firmware size-gate input hash" OFF)

if(IRR_BUILD_TARGET)
    find_program(IRR_ARM_GCC arm-none-eabi-gcc
        HINTS
            "/home/dmitry/.local/arm-none-eabi-toolchain/usr/bin"
            "/usr/bin")
    if(NOT IRR_ARM_GCC)
        message(FATAL_ERROR
            "IRR_BUILD_TARGET=ON but arm-none-eabi-gcc was not found. "
            "Install the Arm GNU toolchain, or configure with "
            "-DIRR_BUILD_TARGET=OFF to build the host/sim tree only.")
    endif()

    # One script invocation decides everything: it hashes the firmware inputs,
    # skips the target tree entirely when the inputs and artifacts are
    # unchanged, and otherwise configures + rebuilds clean. The target is not
    # rebuilt on every sim build, and the summary target must not trigger it.
    add_custom_target(firmware ALL
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
            -DBUILD_DIR=${CMAKE_SOURCE_DIR}/build/target
            -DMANIFEST=${CMAKE_SOURCE_DIR}/build/target/firmware/gate-manifest.cmake
            -DSTATE=${CMAKE_SOURCE_DIR}/build/target/firmware/last-build.hash
            -DTOOLCHAIN_FILE=${CMAKE_SOURCE_DIR}/cmake/toolchains/arm-none-eabi.cmake
            -DHASH_MODULE=${CMAKE_SOURCE_DIR}/cmake/firmware_inputs.cmake
            -DCOMPILER=${IRR_ARM_GCC}
            -DBUILD_TYPE=MinSizeRel
            -DPICO_BOARD=pico2_w
            -DPICO_SDK_HASH=${IRR_GATE_HASH_PICO_SDK}
            -P ${CMAKE_SOURCE_DIR}/cmake/firmware_build.cmake
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Cross-compiled firmware + RAM/FLASH size gate"
        VERBATIM)

    # Consolidated size-gate report. Not part of `all`; run explicitly after
    # the build/tests to print the summary after ctest's "Label Time Summary".
    # It verifies the reports against the manifest and the current ELFs and
    # fails on stale/missing data; it deliberately does not depend on
    # `firmware`, so asking for a summary never causes a second target build.
    add_custom_target(size-summary
        COMMAND ${CMAKE_COMMAND}
            -DJSON_DIR=${CMAKE_SOURCE_DIR}/build/target/firmware
            -P ${CMAKE_SOURCE_DIR}/cmake/size_summary.cmake
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Size gate summary"
        VERBATIM)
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

# Static Web UI asset pipeline (minify/gzip toggle).
add_subdirectory(webui)

# Host-only executables (WC HTTP server).
add_subdirectory(apps)

# Optional API documentation (Doxygen). Disabled by default; see rebuild.doc.sh.
option(IRR_BUILD_DOCS "Generate API documentation with Doxygen" OFF)
if(IRR_BUILD_DOCS)
    find_package(Doxygen QUIET)
    if(DOXYGEN_FOUND)
        add_custom_target(docs
            COMMAND "${CMAKE_COMMAND}" -E make_directory
                    "${CMAKE_CURRENT_SOURCE_DIR}/build/docs/doxygen"
            COMMAND "${DOXYGEN_EXECUTABLE}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/docs/doxygen/Doxyfile"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            COMMENT "Generating Doxygen API documentation (build/docs/doxygen/html)"
            VERBATIM)
        add_custom_target(doc_clean
            COMMAND "${CMAKE_COMMAND}" -E rm -rf
                    "${CMAKE_CURRENT_SOURCE_DIR}/build/docs/doxygen"
            COMMENT "Removing generated Doxygen documentation"
            VERBATIM)
    else()
        message(WARNING
            "IRR_BUILD_DOCS=ON but Doxygen was not found; install doxygen and "
            "graphviz (e.g. sudo apt-get install -y doxygen graphviz)")
    endif()
endif()

if(IRR_BUILD_TESTS)
    enable_testing()
    include(cmake/unity.cmake)
    add_subdirectory(tests)
endif()
