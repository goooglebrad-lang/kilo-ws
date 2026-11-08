# Builds (or skips) the nested cross-compiled firmware tree.
#
# The input hash is computed here before touching build/target. When the hash
# matches the last successful build and every expected ELF/report is present and
# carries the same hash, this is a no-op: no configure, no build. Otherwise the
# target tree is configured once and rebuilt with --clean-first, because Make
# detects changes by mtime and a restored file or clock skew can leave a stale
# object behind. The hash is recorded only after a successful build.
#
# Required -D inputs:
#   SOURCE_DIR      repository root
#   BUILD_DIR       nested target build directory (build/target)
#   STATE           file recording the input hash of the last successful build
#   MANIFEST        gate-manifest.cmake written by the nested configure
#   TOOLCHAIN_FILE  Arm toolchain file
#   HASH_MODULE     cmake/firmware_inputs.cmake
#   COMPILER        arm-none-eabi-gcc path
# Optional:
#   BUILD_TYPE      default MinSizeRel
#   PICO_BOARD      default pico2_w
#   PICO_SDK_HASH   include third_party/pico-sdk in the hash (default OFF)

foreach(_req SOURCE_DIR BUILD_DIR STATE MANIFEST TOOLCHAIN_FILE HASH_MODULE COMPILER)
    if(NOT DEFINED ${_req})
        message(FATAL_ERROR "firmware_build: ${_req} is required")
    endif()
endforeach()
if(NOT DEFINED BUILD_TYPE)
    set(BUILD_TYPE MinSizeRel)
endif()
if(NOT DEFINED PICO_BOARD)
    set(PICO_BOARD pico2_w)
endif()
if(NOT DEFINED PICO_SDK_HASH)
    set(PICO_SDK_HASH OFF)
endif()

include("${HASH_MODULE}")
set(IRR_HASH_SOURCE_DIR "${SOURCE_DIR}")
set(IRR_HASH_COMPILER "${COMPILER}")
set(IRR_HASH_BUILD_TYPE "${BUILD_TYPE}")
set(IRR_HASH_PICO_BOARD "${PICO_BOARD}")
set(IRR_HASH_PICO_SDK "${PICO_SDK_HASH}")
irr_firmware_input_hash(_hash)

set(_state_hash "")
if(EXISTS "${STATE}")
    file(READ "${STATE}" _state_hash)
    string(STRIP "${_state_hash}" _state_hash)
endif()

# Reports for targets that no longer exist are stale leftovers; the summary
# rejects them, so prune them here.
function(_fw_prune_reports json_dir expected)
    if(NOT json_dir)
        return()
    endif()
    file(GLOB _reports "${json_dir}/*.size.json")
    foreach(_report IN LISTS _reports)
        get_filename_component(_rname "${_report}" NAME)
        string(REGEX REPLACE "\\.size\\.json$" "" _rname "${_rname}")
        list(FIND expected "${_rname}" _idx)
        if(_idx EQUAL -1)
            file(REMOVE "${_report}")
        endif()
    endforeach()
endfunction()

set(_manifest_hash "")
set(_expected "")
set(_elf_dir "")
set(_json_dir "")
if(EXISTS "${MANIFEST}")
    include("${MANIFEST}")
    set(_manifest_hash "${IRR_GATE_INPUT_HASH}")
    set(_expected ${IRR_GATE_TARGETS})
    set(_elf_dir "${IRR_GATE_ELF_DIR}")
    set(_json_dir "${IRR_GATE_JSON_DIR}")
    _fw_prune_reports("${_json_dir}" "${_expected}")
endif()

# Up to date only when the previous build was successful for the same inputs,
# the tree still exists, and every report/ELF belongs to those inputs.
set(_intact FALSE)
if(EXISTS "${BUILD_DIR}/CMakeCache.txt"
   AND _manifest_hash STREQUAL _hash
   AND _expected AND _elf_dir AND _json_dir)
    set(_intact TRUE)
    foreach(_name IN LISTS _expected)
        if(NOT EXISTS "${_elf_dir}/${_name}")
            set(_intact FALSE)
        else()
            set(_report "${_json_dir}/${_name}.size.json")
            if(NOT EXISTS "${_report}")
                set(_intact FALSE)
            else()
                file(READ "${_report}" _report_text)
                string(REGEX MATCH "\"input_hash\"[ \t]*:[ \t]*\"([^\"]*)\"" _m "${_report_text}")
                if(NOT CMAKE_MATCH_1 STREQUAL _hash)
                    set(_intact FALSE)
                endif()
            endif()
        endif()
    endforeach()
endif()

if(_intact AND _state_hash STREQUAL _hash)
    message(STATUS "firmware build: up to date (input hash ${_hash}); "
                   "skipping configure/build")
    return()
endif()

message(STATUS "firmware build: rebuilding clean (input hash ${_hash})")

execute_process(
    COMMAND ${CMAKE_COMMAND}
        -S "${SOURCE_DIR}"
        -B "${BUILD_DIR}"
        -DCMAKE_TOOLCHAIN_FILE=${TOOLCHAIN_FILE}
        -DCMAKE_BUILD_TYPE=${BUILD_TYPE}
        -DIRR_GATE_HASH_PICO_SDK=${PICO_SDK_HASH}
    RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "firmware_build: target configure failed (exit ${_rc})")
endif()

if(NOT EXISTS "${MANIFEST}")
    message(FATAL_ERROR "firmware_build: gate manifest was not written: ${MANIFEST}")
endif()
include("${MANIFEST}")
if(NOT IRR_GATE_INPUT_HASH STREQUAL _hash)
    message(FATAL_ERROR
        "firmware_build: host and target input hashes disagree\n"
        "  sim pre-check: ${_hash}\n"
        "  target build:  ${IRR_GATE_INPUT_HASH}\n"
        "Check that the compiler path/version, build type, and board match "
        "between the sim build and build/target.")
endif()
_fw_prune_reports("${IRR_GATE_JSON_DIR}" "${IRR_GATE_TARGETS}")

execute_process(
    COMMAND ${CMAKE_COMMAND} --build "${BUILD_DIR}" --clean-first --parallel
    RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "firmware_build: target build failed (exit ${_rc})")
endif()

file(WRITE "${STATE}" "${_hash}\n")
message(STATUS "firmware build: complete (input hash ${_hash})")
