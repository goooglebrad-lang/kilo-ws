# Controller application targets.
#
# The language split is fixed by requirement: PC and VC application logic is
# C11; WC CCU and WC PSU application logic is C++17 classes. PC/VC reserve the
# ownership boundary now and gain sources at S10/S11; the WC PSU controller
# landed at S09 and the WC CCU coordinator lands at S12.

add_library(irr_pc STATIC
    pc/pc_controller.c
    pc/pc_node.c
)
add_library(irr_vc STATIC
    vc/vc_controller.c
    vc/vc_node.c
)
add_library(irr_wc_ccu STATIC
    wc/ccu/bus_adapter.c
    wc/ccu/wc_coordinator.cpp
    wc/ccu/check_coordinator.cpp
    wc/ccu/check_run_c_api.cpp
    wc/ccu/watering_loop.cpp
    wc/ccu/ccu_runtime.cpp
)

add_library(irr_wc_psu STATIC
    wc/psu/psu_controller.cpp
)

add_library(irr_wc_api STATIC
    wc/api/wc_api.c
    wc/api/configuration_api.c
    wc/api/operation_api.c
    wc/api/control_run_api.c
)

target_include_directories(irr_pc PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
irr_set_project_warnings(irr_pc)
irr_maybe_warnings_as_errors(irr_pc)

target_include_directories(irr_vc PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
irr_set_project_warnings(irr_vc)
irr_maybe_warnings_as_errors(irr_vc)

target_include_directories(irr_wc_ccu PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
irr_set_project_warnings(irr_wc_ccu)
irr_maybe_warnings_as_errors(irr_wc_ccu)

target_include_directories(irr_wc_psu PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
irr_set_project_warnings(irr_wc_psu)
irr_maybe_warnings_as_errors(irr_wc_psu)

target_include_directories(irr_wc_api PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
irr_set_project_warnings(irr_wc_api)
irr_maybe_warnings_as_errors(irr_wc_api)

# PC/VC use only the shared C library; they must not acquire a C++ runtime.
target_link_libraries(irr_pc PUBLIC irr_shared_c)
target_link_libraries(irr_vc PUBLIC irr_shared_c)

# WC classes consume the shared C primitives across the C/C++ boundary.
target_link_libraries(irr_wc_ccu PUBLIC irr_shared_c)
target_link_libraries(irr_wc_psu PUBLIC irr_shared_c)

# The WC API (C) drives the C++ coordinator through the extern "C" bridge.
# irr_hal_host_io provides the host-only file-backed persistence (S32).
target_link_libraries(irr_wc_api PUBLIC irr_shared_c irr_wc_ccu irr_hal_host_io)
