# Web UI asset pipeline (host-only).
#
# Two profiles, selected by IRR_WEBUI_MINIFY:
#   ON  (default for non-Debug) - minify HTML/CSS/JS and gzip each asset into a
#        per-build dist tree; the host servers serve the dist tree.
#   OFF (default for Debug)     - serve the plain source files verbatim.
#
# The dist tree is produced by tools/minify.py (no Node required) and mirrors
# the source layout so index.html's relative <script>/<link> URLs keep working.

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(IRR_WEBUI_MINIFY_DEFAULT OFF)
else()
    set(IRR_WEBUI_MINIFY_DEFAULT ON)
endif()

option(IRR_WEBUI_MINIFY "Minify + gzip the Web UI assets" ${IRR_WEBUI_MINIFY_DEFAULT})

set(IRR_WEBUI_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(IRR_TESTUI_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../testui")

if(IRR_WEBUI_MINIFY)
    find_package(Python3 COMPONENTS Interpreter)
    if(NOT Python3_Interpreter_FOUND)
        message(WARNING "IRR_WEBUI_MINIFY=ON but Python3 was not found; "
                        "falling back to plain (unminified) Web UI assets")
        set(IRR_WEBUI_MINIFY_ENABLED OFF)
    else()
        set(IRR_WEBUI_MINIFY_ENABLED ON)
    endif()
else()
    set(IRR_WEBUI_MINIFY_ENABLED OFF)
endif()

if(IRR_WEBUI_MINIFY_ENABLED)
    set(IRR_WEBUI_OUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/webui_dist")
    set(IRR_TESTUI_OUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/testui_dist")

    add_custom_target(webui_dist ALL
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/minify.py"
                --in "${IRR_WEBUI_SRC_DIR}" --out "${IRR_WEBUI_OUT_DIR}" --gzip
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/minify.py"
                --in "${IRR_TESTUI_SRC_DIR}" --out "${IRR_TESTUI_OUT_DIR}" --gzip
        COMMENT "Minifying + compressing Web UI assets"
        VERBATIM)
else()
    set(IRR_WEBUI_OUT_DIR "${IRR_WEBUI_SRC_DIR}")
    set(IRR_TESTUI_OUT_DIR "${IRR_TESTUI_SRC_DIR}")
    add_custom_target(webui_dist)
endif()

# Exported to the host server targets (apps/).
set(IRR_WEBUI_DIST_DIR "${IRR_WEBUI_OUT_DIR}" PARENT_SCOPE)
set(IRR_TESTUI_DIST_DIR "${IRR_TESTUI_OUT_DIR}" PARENT_SCOPE)
