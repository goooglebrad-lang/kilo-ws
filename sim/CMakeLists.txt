# Host-only simulator harness (C++17): deterministic event runner, world model,
# bus and fault injection, and the YAML configuration/scenario harness. This
# code never links into a target image.

include(FetchContent)

set(IRR_YAMLCPP_VERSION "0.8.0" CACHE STRING "Pinned yaml-cpp version")

set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_INSTALL OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    yaml_cpp
    GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
    GIT_TAG        ${IRR_YAMLCPP_VERSION}
    GIT_SHALLOW    TRUE
    PATCH_COMMAND  sed -i "s/cmake_minimum_required(VERSION 3.4)/cmake_minimum_required(VERSION 3.10)/" CMakeLists.txt
)
FetchContent_MakeAvailable(yaml_cpp)

add_library(irr_host STATIC
    core/engine.c
)

target_include_directories(irr_host PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(irr_host PUBLIC irr_shared_c irr_hal_host)

irr_set_project_warnings(irr_host)
irr_set_strict_warnings(irr_host)
irr_maybe_warnings_as_errors(irr_host)

# C++ scenario/config harness.
add_library(irr_sim STATIC
    scenario/config.cpp
    scenario/catalog.cpp
    scenario/scenario.cpp
    scenario/runner.cpp
    scenario/runtime.cpp
    scenario/yaml_util.cpp
    world/tank.cpp
    world/pipe.cpp
    world/pump.cpp
    world/valve.cpp
    world/flow_meter.cpp
    world/soil.cpp
    world/sensors.cpp
    world/fault.cpp
    world/recorder.cpp
    world/system.cpp
    world/topology.cpp
    world/environment.cpp
    world/topology_io.cpp
    world/wc_projection.cpp
    world/rs485_network.cpp
)

target_include_directories(irr_sim PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(irr_sim PUBLIC irr_host yaml-cpp irr_pc irr_vc irr_wc_ccu irr_wc_psu)

irr_set_project_warnings(irr_sim)
irr_maybe_warnings_as_errors(irr_sim)

add_executable(irrigation-sim scenario/main.cpp)
target_link_libraries(irrigation-sim PRIVATE irr_sim)
irr_set_project_warnings(irrigation-sim)

# Host-only simulator API (S18): HTTP routes over the world model, fault
# injection, execution control and scenario runs. Never linked into a target.
add_library(irr_sim_api STATIC
    api/sim_api.cpp
)
target_include_directories(irr_sim_api PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(irr_sim_api PUBLIC irr_sim irr_hal_host_io irr_wc_api)
irr_set_project_warnings(irr_sim_api)
irr_maybe_warnings_as_errors(irr_sim_api)
