# Content hash of the inputs that determine the cross-compiled firmware images.
#
# The hash is computed in two places and must agree:
#   * firmware/CMakeLists.txt during the target configure, and
#   * cmake/firmware_build.cmake before deciding whether to rebuild (script mode).
# Script callers set the IRR_HASH_* variables; normal configure falls back to
# the CMAKE_* variables. The compiler version is always obtained by running the
# compiler, so both paths produce the same value.
#
# The size gate uses this hash to prove that the reports it prints were produced
# from the current sources. Make rebuild detection is mtime-based, so a source
# whose mtime is older than its object (clock skew, restored files) can be
# skipped silently; the hash comparison turns that into a clean rebuild instead
# of a stale "OK".

function(irr_firmware_input_hash out)
    if(DEFINED IRR_HASH_SOURCE_DIR)
        set(_source "${IRR_HASH_SOURCE_DIR}")
    else()
        set(_source "${CMAKE_SOURCE_DIR}")
    endif()
    if(DEFINED IRR_HASH_COMPILER)
        set(_compiler "${IRR_HASH_COMPILER}")
    else()
        set(_compiler "${CMAKE_C_COMPILER}")
    endif()
    if(DEFINED IRR_HASH_BUILD_TYPE)
        set(_build_type "${IRR_HASH_BUILD_TYPE}")
    elseif(DEFINED CMAKE_BUILD_TYPE)
        set(_build_type "${CMAKE_BUILD_TYPE}")
    else()
        set(_build_type "")
    endif()
    if(DEFINED IRR_HASH_PICO_BOARD)
        set(_pico_board "${IRR_HASH_PICO_BOARD}")
    elseif(DEFINED PICO_BOARD)
        set(_pico_board "${PICO_BOARD}")
    else()
        set(_pico_board "")
    endif()
    if(DEFINED IRR_HASH_SIZE)
        set(_size "${IRR_HASH_SIZE}")
    elseif(DEFINED CMAKE_SIZE)
        set(_size "${CMAKE_SIZE}")
    else()
        get_filename_component(_compiler_dir "${_compiler}" DIRECTORY)
        set(_size "${_compiler_dir}/arm-none-eabi-size")
    endif()
    if(DEFINED IRR_HASH_PICO_SDK)
        set(_hash_pico_sdk ${IRR_HASH_PICO_SDK})
    elseif(DEFINED IRR_GATE_HASH_PICO_SDK)
        set(_hash_pico_sdk ${IRR_GATE_HASH_PICO_SDK})
    else()
        set(_hash_pico_sdk OFF)
    endif()

    set(_roots
        "${_source}/controllers/pc"
        "${_source}/controllers/vc"
        "${_source}/controllers/wc/psu"
        "${_source}/controllers/wc/ccu"
        "${_source}/shared/comm"
        "${_source}/shared/control"
        "${_source}/shared/data"
        "${_source}/hal/mcu"
        "${_source}/hal/include"
        "${_source}/firmware"
        "${_source}/cmake/toolchains"
        "${_source}/third_party/freertos-kernel"
        "${_source}/third_party/stm32g0"
    )
    if(_hash_pico_sdk)
        list(APPEND _roots "${_source}/third_party/pico-sdk")
    endif()

    set(_files
        "${_source}/CMakeLists.txt"
        "${_source}/CMakePresets.json"
        "${_source}/shared/CMakeLists.txt"
        "${_source}/cmake/deps_target.cmake"
    )
    foreach(_root IN LISTS _roots)
        if(IS_DIRECTORY "${_root}")
            file(GLOB_RECURSE _root_files LIST_DIRECTORIES false "${_root}/*")
            list(APPEND _files ${_root_files})
        elseif(EXISTS "${_root}")
            list(APPEND _files "${_root}")
        endif()
    endforeach()

    # VCS/cache metadata is not part of the image; hashing it would produce
    # false mismatches (e.g. submodule .git files).
    list(FILTER _files EXCLUDE REGEX "/\\.git(/|$)")
    list(FILTER _files EXCLUDE REGEX "/__pycache__/")
    list(FILTER _files EXCLUDE REGEX "/\\.pytest_cache/")
    list(REMOVE_DUPLICATES _files)
    list(SORT _files)

    set(_acc "")
    foreach(_f IN LISTS _files)
        file(SHA256 "${_f}" _file_hash)
        string(APPEND _acc "${_f}:${_file_hash}\n")
    endforeach()

    # Ask the compiler itself so the normal configure and the script-mode
    # pre-check agree even if CMake's version variable differs in formatting.
    execute_process(
        COMMAND "${_compiler}" -dumpfullversion
        OUTPUT_VARIABLE _compiler_version
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE _compiler_rc)
    if(NOT _compiler_rc EQUAL 0 OR _compiler_version STREQUAL "")
        if(DEFINED IRR_HASH_COMPILER_VERSION)
            set(_compiler_version "${IRR_HASH_COMPILER_VERSION}")
        elseif(DEFINED CMAKE_C_COMPILER_VERSION)
            set(_compiler_version "${CMAKE_C_COMPILER_VERSION}")
        else()
            set(_compiler_version "unknown")
        endif()
    endif()

    # Toolchain identity and build options are image inputs too.
    string(APPEND _acc
        "compiler:${_compiler}:${_compiler_version}\n"
        "size:${_size}\n"
        "build_type:${_build_type}\n"
        "pico_board:${_pico_board}\n")

    string(SHA256 _hash "${_acc}")
    set(${out} "${_hash}" PARENT_SCOPE)
endfunction()
