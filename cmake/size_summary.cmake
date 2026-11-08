# Consolidated size-gate report, verified against the current ELFs.
#
# The firmware build writes one *.size.json per target plus a gate manifest
# (expected targets, input hash, size tool). This script does not trust those
# reports blindly: for every expected target it checks that the report belongs
# to the current inputs and ELF, re-runs arm-none-eabi-size, and re-applies the
# gate rules. A stale, missing, or tampered report fails the summary.
#
# Invoked via `cmake -P`. Optional -D inputs:
#   JSON_DIR   directory containing *.size.json and gate-manifest.cmake
#   MANIFEST   explicit path to gate-manifest.cmake
#
# The manifest is written by firmware/CMakeLists.txt on every configure of
# build/target (the sim build always reconfigures it). It contains:
#   IRR_GATE_INPUT_HASH  hash of the image inputs (see firmware_inputs.cmake)
#   IRR_GATE_SIZE        arm-none-eabi-size path
#   IRR_GATE_TARGETS     expected target names
#   IRR_GATE_ELF_DIR     directory containing the linked ELFs

if(NOT DEFINED JSON_DIR)
    set(JSON_DIR "${CMAKE_CURRENT_LIST_DIR}/../build/target/firmware")
endif()
if(NOT DEFINED MANIFEST)
    set(MANIFEST "${JSON_DIR}/gate-manifest.cmake")
endif()

function(_irr_pad out input width)
    string(LENGTH "${input}" _len)
    math(EXPR _need "${width} - ${_len}")
    set(_s "${input}")
    while(_need GREATER 0)
        string(APPEND _s " ")
        math(EXPR _need "${_need} - 1")
    endwhile()
    set(${out} "${_s}" PARENT_SCOPE)
endfunction()

function(_irr_json_num out text field)
    string(REGEX MATCH "\"${field}\"[ \t]*:[ \t]*([0-9]+)" _m "${text}")
    set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

function(_irr_json_str out text field)
    string(REGEX MATCH "\"${field}\"[ \t]*:[ \t]*\"([^\"]*)\"" _m "${text}")
    set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

if(NOT EXISTS "${MANIFEST}")
    message(FATAL_ERROR
        "size_summary: gate manifest not found: ${MANIFEST}\n"
        "The firmware configure step did not run. Build the `firmware` target "
        "or run ./rebuild.sh.")
endif()
include("${MANIFEST}")

foreach(_req IRR_GATE_INPUT_HASH IRR_GATE_SIZE IRR_GATE_TARGETS IRR_GATE_ELF_DIR)
    if(NOT DEFINED ${_req})
        message(FATAL_ERROR "size_summary: incomplete gate manifest (${_req} missing): ${MANIFEST}")
    endif()
endforeach()
if(IRR_GATE_INPUT_HASH STREQUAL "")
    message(FATAL_ERROR "size_summary: empty input hash in ${MANIFEST}")
endif()

message(STATUS "Size gate summary (target firmware) - reports verified against ELFs")
message(STATUS "  target     FLASH used / limit (pct)     RAM used / limit (pct)      status")

set(_any_fail FALSE)
set(_verified 0)
list(LENGTH IRR_GATE_TARGETS _expected_count)

foreach(_name IN LISTS IRR_GATE_TARGETS)
    set(_elf "${IRR_GATE_ELF_DIR}/${_name}")
    set(_json "${JSON_DIR}/${_name}.size.json")

    if(NOT EXISTS "${_elf}")
        message(STATUS "  ${_name}  FAIL (ELF missing: ${_elf})")
        set(_any_fail TRUE)
        continue()
    endif()
    if(NOT EXISTS "${_json}")
        message(STATUS "  ${_name}  FAIL (report missing: ${_json})")
        set(_any_fail TRUE)
        continue()
    endif()

    file(READ "${_json}" _txt)
    _irr_json_str(_jname "${_txt}" name)
    _irr_json_str(_jhash "${_txt}" input_hash)
    _irr_json_str(_jok "${_txt}" ok)
    _irr_json_num(_jtext "${_txt}" text)
    _irr_json_num(_jdata "${_txt}" data)
    _irr_json_num(_jbss "${_txt}" bss)
    _irr_json_num(_jflash_used "${_txt}" flash_used)
    _irr_json_num(_jflash_len "${_txt}" flash_len)
    _irr_json_num(_jflash_pct "${_txt}" flash_pct)
    _irr_json_num(_jflash_reserve "${_txt}" flash_reserve)
    _irr_json_num(_jram_used "${_txt}" ram_used)
    _irr_json_num(_jram_len "${_txt}" ram_len)
    _irr_json_num(_jram_pct "${_txt}" ram_pct)
    _irr_json_num(_jram_headroom_pct "${_txt}" ram_headroom_pct)
    _irr_json_num(_jram_min "${_txt}" ram_headroom_min_pct)

    set(_status "OK")
    set(_why "")

    # 1. The report must have been produced from the current input set.
    if(NOT _jhash STREQUAL IRR_GATE_INPUT_HASH)
        set(_status "STALE")
        set(_why "input hash ${_jhash} != ${IRR_GATE_INPUT_HASH}; rebuild the firmware (./rebuild.sh --cold if Make skipped it)")
    elseif(_jname STREQUAL "" OR NOT _jname STREQUAL _name)
        set(_status "FAIL")
        set(_why "report name is '${_jname}'")
    else()
        file(TIMESTAMP "${_elf}" _elf_ts "%s")
        file(TIMESTAMP "${_json}" _json_ts "%s")
        if(_json_ts LESS _elf_ts)
            set(_status "STALE")
            set(_why "report is older than the ELF (not regenerated)")
        elseif(_jflash_len STREQUAL "" OR _jram_len STREQUAL "")
            set(_status "FAIL")
            set(_why "report has no region limits")
        elseif(_jflash_len EQUAL 0 OR _jram_len EQUAL 0)
            set(_status "FAIL")
            set(_why "report has zero region limits")
        endif()
    endif()

    # 2. Re-measure the ELF and recompute the same values independently.
    if(_status STREQUAL "OK")
        execute_process(
            COMMAND "${IRR_GATE_SIZE}" --format=berkeley "${_elf}"
            OUTPUT_VARIABLE _size_out
            RESULT_VARIABLE _size_rc)
        string(REGEX MATCH "[ \t]*([0-9]+)[ \t]+([0-9]+)[ \t]+([0-9]+)" _m "${_size_out}")
        if(NOT _size_rc EQUAL 0 OR NOT CMAKE_MATCH_1)
            set(_status "FAIL")
            set(_why "${IRR_GATE_SIZE} could not measure ${_elf}")
        else()
            set(_rt ${CMAKE_MATCH_1})
            set(_rd ${CMAKE_MATCH_2})
            set(_rb ${CMAKE_MATCH_3})
            math(EXPR _rflash_used "${_rt} + ${_rd}")
            math(EXPR _rram_used "${_rd} + ${_rb}")
            math(EXPR _rflash_pct "(${_rflash_used} * 100) / ${_jflash_len}")
            math(EXPR _rram_pct "(${_rram_used} * 100) / ${_jram_len}")
            math(EXPR _rram_headroom "${_jram_len} - ${_rram_used}")
            math(EXPR _rram_headroom_pct "(${_rram_headroom} * 100) / ${_jram_len}")

            if(NOT _jtext STREQUAL "${_rt}" OR NOT _jdata STREQUAL "${_rd}"
               OR NOT _jbss STREQUAL "${_rb}"
               OR NOT _jflash_used STREQUAL "${_rflash_used}"
               OR NOT _jram_used STREQUAL "${_rram_used}"
               OR NOT _jflash_pct STREQUAL "${_rflash_pct}"
               OR NOT _jram_pct STREQUAL "${_rram_pct}"
               OR NOT _jram_headroom_pct STREQUAL "${_rram_headroom_pct}")
                set(_status "FAIL")
                set(_why "report does not match the ELF (report ${_jflash_used}/${_jram_used} B, ELF ${_rflash_used}/${_rram_used} B)")
            elseif(_jok STREQUAL "false")
                set(_status "FAIL")
                set(_why "report recorded a gate failure")
            elseif(_rram_used GREATER _jram_len)
                set(_status "FAIL")
                set(_why "RAM overflow: ${_rram_used} > ${_jram_len} bytes")
            elseif(_rflash_used GREATER _jflash_len)
                set(_status "FAIL")
                set(_why "FLASH overflow: ${_rflash_used} > ${_jflash_len} bytes")
            elseif(_jram_min MATCHES "^[0-9]+$" AND _rram_headroom_pct LESS _jram_min)
                set(_status "FAIL")
                set(_why "RAM headroom ${_rram_headroom_pct}% < required ${_jram_min}%")
            elseif(_jflash_reserve MATCHES "^[0-9]+$")
                math(EXPR _flash_headroom "${_jflash_len} - ${_rflash_used}")
                if(_flash_headroom LESS _jflash_reserve)
                    set(_status "FAIL")
                    set(_why "FLASH headroom ${_flash_headroom} B < required reserve ${_jflash_reserve} B")
                endif()
            endif()

            set(_fu ${_rflash_used})
            set(_fl ${_jflash_len})
            set(_fp ${_rflash_pct})
            set(_ru ${_rram_used})
            set(_rl ${_jram_len})
            set(_rp ${_rram_pct})
        endif()
    endif()

    if(_status STREQUAL "OK")
        math(EXPR _verified "${_verified} + 1")
        _irr_pad(_name "${_name}" 9)
        set(_flash "${_fu} / ${_fl} B (${_fp}%)")
        _irr_pad(_flash "${_flash}" 26)
        set(_ram "${_ru} / ${_rl} B (${_rp}%)")
        _irr_pad(_ram "${_ram}" 25)
        message(STATUS "  ${_name} ${_flash} ${_ram} OK")
    else()
        set(_any_fail TRUE)
        message(STATUS "  ${_name}  ${_status} (${_why})")
    endif()
endforeach()

# Reports for targets that are no longer expected are stale leftovers.
file(GLOB _reports "${JSON_DIR}/*.size.json")
foreach(_report IN LISTS _reports)
    get_filename_component(_rname "${_report}" NAME)
    string(REGEX REPLACE "\\.size\\.json$" "" _rname "${_rname}")
    list(FIND IRR_GATE_TARGETS "${_rname}" _idx)
    if(_idx EQUAL -1)
        message(STATUS "  ${_rname}  FAIL (report for unknown target)")
        set(_any_fail TRUE)
    endif()
endforeach()

string(SUBSTRING "${IRR_GATE_INPUT_HASH}" 0 12 _hash_prefix)

if(_any_fail)
    message(FATAL_ERROR
        "size_summary: one or more target reports FAILED verification "
        "(input hash ${_hash_prefix})")
endif()

message(STATUS "size gate: verified ${_verified}/${_expected_count} targets "
               "(input hash ${_hash_prefix})")
