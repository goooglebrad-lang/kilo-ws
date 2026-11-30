# Host executables (built only in the host build; never linked into a target).

add_library(irr_host_static STATIC static_files.c)
target_link_libraries(irr_host_static PUBLIC irr_host_net)
irr_set_project_warnings(irr_host_static)

add_library(irr_host_control STATIC control_owner.cpp)
target_link_libraries(irr_host_control PUBLIC irr_wc_api irr_wc_ccu irr_hal_host_io)
target_include_directories(irr_host_control PUBLIC "${CMAKE_SOURCE_DIR}")
irr_set_project_warnings(irr_host_control)
irr_maybe_warnings_as_errors(irr_host_control)

add_library(irr_host_access STATIC http_access.cpp)
target_link_libraries(irr_host_access PUBLIC irr_host_net)
target_include_directories(irr_host_access PUBLIC "${CMAKE_SOURCE_DIR}")
irr_set_project_warnings(irr_host_access)
irr_maybe_warnings_as_errors(irr_host_access)

add_library(irr_scenario_jobs STATIC scenario_jobs.cpp)
target_link_libraries(irr_scenario_jobs PUBLIC irr_sim irr_host_net)
target_include_directories(irr_scenario_jobs PUBLIC "${CMAKE_SOURCE_DIR}")
irr_set_project_warnings(irr_scenario_jobs)
irr_maybe_warnings_as_errors(irr_scenario_jobs)

add_executable(sim_wc_server
    sim_wc_server.cpp
)
target_link_libraries(sim_wc_server PRIVATE irr_wc_api irr_sim_api irr_host_net irr_host_static irr_host_control irr_host_access irr_scenario_jobs)
add_dependencies(sim_wc_server irrigation-sim)
target_compile_definitions(sim_wc_server PRIVATE
    IRR_SCENARIO_DIR="${CMAKE_SOURCE_DIR}/scenarios"
    IRR_SCENARIO_CONFIG_DIR="${CMAKE_SOURCE_DIR}/configs")
irr_set_project_warnings(sim_wc_server)
target_compile_definitions(sim_wc_server PRIVATE
    IRR_WEBUI_DIR="${IRR_WEBUI_DIST_DIR}"
    IRR_TESTUI_DIR="${IRR_TESTUI_DIST_DIR}"
)
add_dependencies(sim_wc_server webui_dist)

# Host node-identity builder: writes a serial/role/address record into a flash
# image (see shared/comm/node_identity.h).
add_executable(node_id_builder
    node_id_builder.c
)
target_link_libraries(node_id_builder PRIVATE irr_shared_c)
irr_set_project_warnings(node_id_builder)
