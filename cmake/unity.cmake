# Pinned acquisition of the Unity C test framework.
#
# Unity is a host-only test dependency; it is never linked into a target image.
# The version is pinned so configure/build results are repeatable and offline
# caching of the fetched source is stable.

include(FetchContent)

set(IRR_UNITY_VERSION "v2.6.1" CACHE STRING "Pinned Unity test framework version")

set(UNITY_EXTENSION_FIXTURE OFF CACHE BOOL "" FORCE)
set(UNITY_EXTENSION_MEMORY OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    unity
    GIT_REPOSITORY https://github.com/ThrowTheSwitch/Unity.git
    GIT_TAG        ${IRR_UNITY_VERSION}
    GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(unity)

if(NOT TARGET unity)
    message(FATAL_ERROR "Unity target was not created by the pinned version ${IRR_UNITY_VERSION}")
endif()

# Enable double-precision assertions for the physical-world model tests.
# (Unity excludes double support unless explicitly requested.)
if(TARGET unity)
    target_compile_definitions(unity PUBLIC UNITY_INCLUDE_DOUBLE)
endif()
