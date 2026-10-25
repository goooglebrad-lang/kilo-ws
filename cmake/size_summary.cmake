# Consolidated size-gate summary. Reads the per-target *.size.json reports
# written by cmake/size_check.cmake and prints one aligned line per target
# with the limits, the real (used) sizes, and the percentages.
#
# Invoked via `cmake -P`. Optional -D inputs:
#   JSON_DIR   directory containing *.size.json (default build/target/firmware)

if(NOT DEFINED JSON_DIR)
    set(JSON_DIR "${CMAKE_CURRENT_LIST_DIR}/../build/target/firmware")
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

file(GLOB _jsons "${JSON_DIR}/*.size.json")
list(SORT _jsons)

if(NOT _jsons)
    message(WARNING "size_summary: no *.size.json reports in ${JSON_DIR}")
    return()
endif()

message(STATUS "Size gate summary (target firmware)")
message(STATUS "  target     FLASH used / limit (pct)     RAM used / limit (pct)      status")

set(_any_fail FALSE)

foreach(_j IN LISTS _jsons)
    file(READ "${_j}" _txt)

    string(REGEX MATCH "\"name\"[ \t]*:[ \t]*\"([^\"]+)\"" _m "${_txt}")
    set(_name "${CMAKE_MATCH_1}")
    string(REGEX MATCH "\"flash_used\"[ \t]*:[ \t]*([0-9]+)" _m "${_txt}")
    set(_fu "${CMAKE_MATCH_1}")
    string(REGEX MATCH "\"flash_len\"[ \t]*:[ \t]*([0-9]+)" _m "${_txt}")
    set(_fl "${CMAKE_MATCH_1}")
    string(REGEX MATCH "\"flash_pct\"[ \t]*:[ \t]*([0-9]+)" _m "${_txt}")
    set(_fp "${CMAKE_MATCH_1}")
    string(REGEX MATCH "\"ram_used\"[ \t]*:[ \t]*([0-9]+)" _m "${_txt}")
    set(_ru "${CMAKE_MATCH_1}")
    string(REGEX MATCH "\"ram_len\"[ \t]*:[ \t]*([0-9]+)" _m "${_txt}")
    set(_rl "${CMAKE_MATCH_1}")
    string(REGEX MATCH "\"ram_pct\"[ \t]*:[ \t]*([0-9]+)" _m "${_txt}")
    set(_rp "${CMAKE_MATCH_1}")
    string(REGEX MATCH "\"ok\"[ \t]*:[ \t]*(true|false)" _m "${_txt}")
    set(_ok "${CMAKE_MATCH_1}")

    if(_ok STREQUAL "false")
        set(_status "FAIL")
        set(_any_fail TRUE)
    else()
        set(_status "OK")
    endif()

    _irr_pad(_name "${_name}" 9)
    set(_flash "${_fu} / ${_fl} B (${_fp}%)")
    _irr_pad(_flash "${_flash}" 26)
    set(_ram "${_ru} / ${_rl} B (${_rp}%)")
    _irr_pad(_ram "${_ram}" 25)

    message(STATUS "  ${_name} ${_flash} ${_ram} ${_status}")
endforeach()

if(_any_fail)
    message(FATAL_ERROR "size_summary: one or more targets FAILED the size gate")
endif()
