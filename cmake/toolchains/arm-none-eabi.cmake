# Arm GNU cross toolchain for STM32G0 (Cortex-M0+) and RP2350 (Cortex-M33).
#
# The toolchain is the Debian gcc-arm-none-eabi 14.2.rel1 build. It may be
# installed system-wide (apt install gcc-arm-none-eabi) or extracted to a
# user-local prefix (no sudo). The local prefix path is searched first.

find_program(ARM_GCC arm-none-eabi-gcc
    HINTS
        "/home/dmitry/.local/arm-none-eabi-toolchain/usr/bin"
        "/usr/bin"
)
if(NOT ARM_GCC)
    message(FATAL_ERROR "arm-none-eabi-gcc not found. Install gcc-arm-none-eabi via apt or set the local prefix.")
endif()

get_filename_component(ARM_BIN_DIR "${ARM_GCC}" DIRECTORY)

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_C_COMPILER   "${ARM_BIN_DIR}/arm-none-eabi-gcc")
set(CMAKE_CXX_COMPILER "${ARM_BIN_DIR}/arm-none-eabi-g++")
set(CMAKE_ASM_COMPILER "${ARM_BIN_DIR}/arm-none-eabi-gcc")
set(CMAKE_OBJCOPY      "${ARM_BIN_DIR}/arm-none-eabi-objcopy")
set(CMAKE_OBJDUMP      "${ARM_BIN_DIR}/arm-none-eabi-objdump")
set(CMAKE_SIZE         "${ARM_BIN_DIR}/arm-none-eabi-size")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# The Debian cross-gcc is not fully relocatable: its newlib standard headers
# live at an absolute /usr/include/newlib path. Expose the relocated directory
# so -nostdlib builds can still compile against <stdlib.h>/<string.h>.
set(IRR_NEWLIB_INCLUDE "${ARM_BIN_DIR}/../include/newlib")

# C++ standard headers are likewise relocated under newlib/c++/<ver>; expose
# the general, target-triplet and Cortex-M0+ architecture include directories
# so <cstdint> and friends resolve without a full libstdc++ link.
set(IRR_CXX_INCLUDE "${IRR_NEWLIB_INCLUDE}/c++/14.2.1")

# The Debian cross-gcc keeps the newlib libraries and specs files under
# .../arm-none-eabi/newlib (not .../arm-none-eabi/lib). The Pico SDK links with
# `-specs=nosys.specs`; a repo-local copy of that specs file is exposed via -B
# (pointing -B at the newlib dir would also add the armv4t default libc to the
# library search path, which conflicts with the Cortex-M33 multilib). Library
# paths are set per-target to the correct multilib subdir.
set(IRR_NEWLIB_LIB_DIR "${ARM_BIN_DIR}/../lib/arm-none-eabi/newlib")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-B${CMAKE_CURRENT_LIST_DIR}/specs/ -L${IRR_NEWLIB_LIB_DIR}/thumb/v8-m.main/nofp/")

# Common bare-metal flags. The `-ffreestanding -fno-builtin` pair is applied
# per-target by the STM32G0 firmware (which links -nostdlib); the Pico SDK CCU
# links full newlib and must NOT inherit it, so it stays out of the global set.
set(IRR_TARGET_C_FLAGS   "-fdata-sections -ffunction-sections")
set(IRR_TARGET_CXX_FLAGS "-fno-exceptions -fno-rtti -fdata-sections -ffunction-sections")

set(CMAKE_C_FLAGS_INIT   "${IRR_TARGET_C_FLAGS}")
set(CMAKE_CXX_FLAGS_INIT "${IRR_TARGET_CXX_FLAGS}")
