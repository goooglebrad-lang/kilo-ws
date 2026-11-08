# Size report + fit gate for a firmware target. Invoked post-build via
# `cmake -P` from firmware/CMakeLists.txt.
#
# Required -D inputs:
#   SIZE              path to arm-none-eabi-size
#   NAME              target name (report label)
#   ELF               path to the built ELF
#   FLASH_LEN         application flash region length (bytes)
#   RAM_LEN           RAM region length (bytes)
#   OUT               output path for the machine-readable JSON report
# Optional -D inputs:
#   INPUT_HASH        hash of the image inputs (copied into the report so
#                     cmake/size_summary.cmake can reject stale reports)
#   RAM_HEADROOM_PCT  minimum RAM headroom percent (default 20)
#   FLASH_RESERVE     minimum flash headroom bytes (default 0)
#
# Fails the build (message(FATAL_ERROR)) when the binary does not fit or when
# the RAM headroom gate is violated.

if(NOT DEFINED RAM_HEADROOM_PCT)
    set(RAM_HEADROOM_PCT 20)
endif()
if(NOT DEFINED FLASH_RESERVE)
    set(FLASH_RESERVE 0)
endif()

if(NOT EXISTS "${ELF}")
    message(FATAL_ERROR "size_check: ELF not found: ${ELF}")
endif()

execute_process(
    COMMAND "${SIZE}" --format=berkeley "${ELF}"
    OUTPUT_VARIABLE SIZE_OUT
    RESULT_VARIABLE SIZE_RC
)
if(NOT SIZE_RC EQUAL 0)
    message(FATAL_ERROR "size_check: ${SIZE} failed for ${NAME}")
endif()

string(REGEX MATCH "[ \t]*([0-9]+)[ \t]+([0-9]+)[ \t]+([0-9]+)" _m "${SIZE_OUT}")
if(NOT CMAKE_MATCH_1)
    message(FATAL_ERROR "size_check: could not parse size output for ${NAME}:\n${SIZE_OUT}")
endif()

set(TEXT ${CMAKE_MATCH_1})
set(DATA ${CMAKE_MATCH_2})
set(BSS  ${CMAKE_MATCH_3})

math(EXPR FLASH_USED "${TEXT} + ${DATA}")
math(EXPR RAM_USED   "${DATA} + ${BSS}")

math(EXPR FLASH_HEADROOM "${FLASH_LEN} - ${FLASH_USED}")
math(EXPR RAM_HEADROOM   "${RAM_LEN} - ${RAM_USED}")

# Percentages (integer, using a scaled computation to avoid float math).
math(EXPR FLASH_PCT "(${FLASH_USED} * 100) / ${FLASH_LEN}")
math(EXPR RAM_PCT   "(${RAM_USED} * 100) / ${RAM_LEN}")
math(EXPR RAM_HEADROOM_PCT_CALC "(${RAM_HEADROOM} * 100) / ${RAM_LEN}")

set(_fail_reason "")

if(RAM_USED GREATER RAM_LEN)
    set(_fail_reason "RAM overflow: ${RAM_USED} > ${RAM_LEN} bytes")
elseif(FLASH_USED GREATER FLASH_LEN)
    set(_fail_reason "FLASH overflow: ${FLASH_USED} > ${FLASH_LEN} bytes")
elseif(RAM_HEADROOM_PCT_CALC LESS RAM_HEADROOM_PCT)
    set(_fail_reason
        "RAM headroom ${RAM_HEADROOM_PCT_CALC}% < required ${RAM_HEADROOM_PCT}%")
elseif(FLASH_HEADROOM LESS FLASH_RESERVE)
    set(_fail_reason
        "FLASH headroom ${FLASH_HEADROOM} B < required reserve ${FLASH_RESERVE} B")
endif()

message(STATUS "size_check[${NAME}]: flash ${FLASH_USED}/${FLASH_LEN} B (${FLASH_PCT}%), "
               "ram ${RAM_USED}/${RAM_LEN} B (${RAM_PCT}%), "
               "ram headroom ${RAM_HEADROOM_PCT_CALC}%")

if(_fail_reason)
    set(_ok "false")
else()
    set(_ok "true")
endif()

file(WRITE "${OUT}"
"{\n"
"  \"name\": \"${NAME}\",\n"
"  \"elf\": \"${ELF}\",\n"
"  \"input_hash\": \"${INPUT_HASH}\",\n"
"  \"text\": ${TEXT},\n"
"  \"data\": ${DATA},\n"
"  \"bss\": ${BSS},\n"
"  \"flash_used\": ${FLASH_USED},\n"
"  \"flash_len\": ${FLASH_LEN},\n"
"  \"flash_pct\": ${FLASH_PCT},\n"
"  \"flash_reserve\": ${FLASH_RESERVE},\n"
"  \"ram_used\": ${RAM_USED},\n"
"  \"ram_len\": ${RAM_LEN},\n"
"  \"ram_pct\": ${RAM_PCT},\n"
"  \"ram_headroom_pct\": ${RAM_HEADROOM_PCT_CALC},\n"
"  \"ram_headroom_min_pct\": ${RAM_HEADROOM_PCT},\n"
"  \"ok\": ${_ok}\n"
"}\n")

if(_fail_reason)
    message(FATAL_ERROR "size_check[${NAME}]: SIZE GATE FAILED - "
        "flash ${FLASH_USED}/${FLASH_LEN} B (${FLASH_PCT}%), "
        "ram ${RAM_USED}/${RAM_LEN} B (${RAM_PCT}%), "
        "ram headroom ${RAM_HEADROOM_PCT_CALC}% - ${_fail_reason}")
endif()
