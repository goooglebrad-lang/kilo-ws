# Register and label tests.

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME test_node_id_builder
    COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/test_node_id_builder.py"
        "$<TARGET_FILE:node_id_builder>")
set_tests_properties(test_node_id_builder PROPERTIES LABELS "integration" TIMEOUT 30)
add_test(NAME test_host_persist_startup
    COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/test_host_persist_startup.py"
        "$<TARGET_FILE:sim_wc_server>")
set_tests_properties(test_host_persist_startup PROPERTIES LABELS "integration" TIMEOUT 45)
add_test(NAME test_host_owner_http
    COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/test_host_owner_http.py"
        "$<TARGET_FILE:sim_wc_server>"
        "${CMAKE_SOURCE_DIR}/configs/simui_topology.json"
        "${CMAKE_SOURCE_DIR}/configs/host-control.example.json")
set_tests_properties(test_host_owner_http PROPERTIES LABELS "integration" TIMEOUT 90)
add_test(NAME test_live_queue_http
    COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/test_live_queue_http.py"
        "$<TARGET_FILE:sim_wc_server>"
        "${CMAKE_SOURCE_DIR}/configs/simui_topology.json"
        "${CMAKE_SOURCE_DIR}/configs/host-control.example.json")
set_tests_properties(test_live_queue_http PROPERTIES LABELS "integration" TIMEOUT 90)
add_test(NAME test_control_compaction
    COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/test_control_compaction.py"
        "$<TARGET_FILE:sim_wc_server>"
        "${CMAKE_SOURCE_DIR}/configs/simui_topology.json"
        "${CMAKE_SOURCE_DIR}/configs/host-control.example.json")
set_tests_properties(test_control_compaction PROPERTIES LABELS "integration" TIMEOUT 45)
add_test(NAME test_clean_control_http
    COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/test_clean_control_http.py"
        "$<TARGET_FILE:sim_wc_server>"
        "${CMAKE_SOURCE_DIR}/configs/simui_topology.json"
        "${CMAKE_SOURCE_DIR}/configs/host-control.example.json")
set_tests_properties(test_clean_control_http PROPERTIES LABELS "integration" TIMEOUT 90)
add_test(NAME test_idle_recovery_http
    COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/test_idle_recovery_http.py"
        "$<TARGET_FILE:sim_wc_server>"
        "${CMAKE_SOURCE_DIR}/configs/simui_topology.json"
        "${CMAKE_SOURCE_DIR}/configs/host-control.example.json")
set_tests_properties(test_idle_recovery_http PROPERTIES LABELS "integration" TIMEOUT 90)
add_test(NAME test_host_control_service
    COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/test_host_control_service.py"
        "$<TARGET_FILE:sim_wc_server>"
        "${CMAKE_SOURCE_DIR}/configs/simui_topology.json"
        "${IRR_WEBUI_DIST_DIR}")
set_tests_properties(test_host_control_service PROPERTIES LABELS "integration" TIMEOUT 45)
add_test(NAME test_host_access
    COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/integration/test_host_access.py"
        "$<TARGET_FILE:sim_wc_server>" "${CMAKE_SOURCE_DIR}/configs/simui_topology.json"
        "${CMAKE_SOURCE_DIR}/configs/host-control.example.json")
set_tests_properties(test_host_access PROPERTIES LABELS "integration" TIMEOUT 45)
add_test(NAME test_scenario_jobs_http
    COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/integration/test_scenario_jobs.py"
        "$<TARGET_FILE:sim_wc_server>" "${CMAKE_SOURCE_DIR}/configs/simui_topology.json"
        "${CMAKE_SOURCE_DIR}/configs/host-control.example.json")
set_tests_properties(test_scenario_jobs_http PROPERTIES LABELS "integration" TIMEOUT 45)
find_program(IRR_NODE_EXECUTABLE node)
if(IRR_NODE_EXECUTABLE)
    foreach(ui_suite IN ITEMS updates system_checks safety_controls evidence history.telemetry i18n dashboard logs assets)
        string(REPLACE "." "_" ui_test_name "${ui_suite}")
        add_test(NAME test_browser_${ui_test_name}
            COMMAND "${IRR_NODE_EXECUTABLE}" --test "${CMAKE_SOURCE_DIR}/webui/tests/${ui_suite}.node.cjs")
        set_tests_properties(test_browser_${ui_test_name} PROPERTIES LABELS "integration" TIMEOUT 30)
    endforeach()
    add_test(NAME test_browser_api
        COMMAND "${IRR_NODE_EXECUTABLE}" --test "${CMAKE_SOURCE_DIR}/webui/tests/api.node.cjs")
    set_tests_properties(test_browser_api PROPERTIES LABELS "integration" TIMEOUT 30)
    add_test(NAME test_browser_queue
        COMMAND "${IRR_NODE_EXECUTABLE}" --test "${CMAKE_SOURCE_DIR}/webui/tests/queue.node.cjs")
    set_tests_properties(test_browser_queue PROPERTIES LABELS "integration" TIMEOUT 30)
    add_test(NAME test_browser_diagnostics
        COMMAND "${IRR_NODE_EXECUTABLE}" --test "${CMAKE_SOURCE_DIR}/webui/tests/diagnostics.node.cjs")
    set_tests_properties(test_browser_diagnostics PROPERTIES LABELS "integration" TIMEOUT 30)
    add_test(NAME test_browser_live_status
        COMMAND "${IRR_NODE_EXECUTABLE}" --test "${CMAKE_SOURCE_DIR}/webui/tests/live_status.node.cjs")
    set_tests_properties(test_browser_live_status PROPERTIES LABELS "integration" TIMEOUT 30)
    add_test(NAME test_browser_watering
        COMMAND "${IRR_NODE_EXECUTABLE}" --test "${CMAKE_SOURCE_DIR}/webui/tests/watering.node.cjs")
    set_tests_properties(test_browser_watering PROPERTIES LABELS "integration" TIMEOUT 45
        ENVIRONMENT "WATERING_SERVER=$<TARGET_FILE:sim_wc_server>")
    add_test(NAME test_browser_control
        COMMAND "${IRR_NODE_EXECUTABLE}" --test "${CMAKE_SOURCE_DIR}/webui/tests/control.node.cjs")
    set_tests_properties(test_browser_control PROPERTIES LABELS "integration" TIMEOUT 60
        ENVIRONMENT "WATERING_SERVER=$<TARGET_FILE:sim_wc_server>")
    add_test(NAME test_browser_history
        COMMAND "${IRR_NODE_EXECUTABLE}" --test "${CMAKE_SOURCE_DIR}/webui/tests/history.node.cjs")
    set_tests_properties(test_browser_history PROPERTIES LABELS "integration" TIMEOUT 45)
    add_test(NAME test_browser_scenarios
        COMMAND "${IRR_NODE_EXECUTABLE}" --test "${CMAKE_SOURCE_DIR}/webui/tests/scenario_jobs.node.cjs")
    set_tests_properties(test_browser_scenarios PROPERTIES LABELS "integration" TIMEOUT 45)
    add_test(NAME test_browser_network
        COMMAND "${IRR_NODE_EXECUTABLE}" --test "${CMAKE_SOURCE_DIR}/webui/tests/network.node.cjs")
    set_tests_properties(test_browser_network PROPERTIES LABELS "integration" TIMEOUT 45)
    add_test(NAME test_simui_authority
        COMMAND "${IRR_NODE_EXECUTABLE}" --test "${CMAKE_SOURCE_DIR}/testui/tests/authority.node.cjs")
    set_tests_properties(test_simui_authority PROPERTIES LABELS "integration" TIMEOUT 30)
    add_test(NAME test_simui_mutation_lifecycle
        COMMAND "${IRR_NODE_EXECUTABLE}" --test "${CMAKE_SOURCE_DIR}/testui/tests/mutation_lifecycle.node.cjs")
    set_tests_properties(test_simui_mutation_lifecycle PROPERTIES LABELS "integration" TIMEOUT 30)
    add_test(NAME test_simui_fencing_provenance
        COMMAND "${IRR_NODE_EXECUTABLE}" --test "${CMAKE_SOURCE_DIR}/testui/tests/fencing_provenance.node.cjs")
    set_tests_properties(test_simui_fencing_provenance PROPERTIES LABELS "integration" TIMEOUT 30)
endif()
add_test(NAME test_asset_packaging
    COMMAND "${Python3_EXECUTABLE}" -B -m unittest discover -s "${CMAKE_SOURCE_DIR}/tools" -p test_minify.py)
set_tests_properties(test_asset_packaging PROPERTIES LABELS "integration" TIMEOUT 30)

# A C unit test executable links the shared C library and Unity only; it never
# pulls in C++ or host harness code.
function(irr_add_unit_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE irr_shared_c unity)
    irr_set_project_warnings(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "unit")
endfunction()

# Host-only test executable: also links the simulator harness.
function(irr_add_host_unit_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE irr_host unity)
    irr_set_project_warnings(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "unit")
endfunction()

# C++ unit test executable: links the C++ simulator harness and Unity (C).
function(irr_add_cpp_unit_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE irr_sim unity)
    irr_set_project_warnings(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "unit")
endfunction()

# C controller test executable: links a C controller library and Unity.
function(irr_add_controller_c_unit_test name source lib)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE ${lib} irr_shared_c unity)
    irr_set_project_warnings(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "unit")
endfunction()

# C++ controller test executable: links a WC controller library and Unity.
function(irr_add_controller_cpp_unit_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE irr_wc_psu unity)
    irr_set_project_warnings(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "unit")
endfunction()

# WC CCU coordinator test: links the coordinator plus the real PC/VC cores.
function(irr_add_wc_ccu_unit_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE irr_wc_ccu irr_pc irr_vc unity)
    irr_set_project_warnings(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "unit")
endfunction()

# C controller + simulator test: asserts commanded outputs and modeled water
# effect against the C++ world model (PC/VC at S10/S11).
function(irr_add_controller_sim_unit_test name source lib)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE ${lib} irr_sim unity)
    irr_set_project_warnings(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "unit")
endfunction()

irr_add_unit_test(test_units unit/test_units.c)
irr_add_unit_test(test_time unit/test_time.c)
irr_add_unit_test(test_crc24 unit/test_crc24.c)
irr_add_unit_test(test_codec unit/test_codec.c)
irr_add_unit_test(test_storage unit/test_storage.c)
irr_add_unit_test(test_link unit/test_link.c)
irr_add_unit_test(test_transport unit/test_transport.c)
irr_add_unit_test(test_discovery unit/test_discovery.c)
irr_add_unit_test(test_wire_budget unit/test_wire_budget.c)
irr_add_unit_test(test_sc06 unit/test_sc06.c)
irr_add_unit_test(test_media unit/test_media.c)
irr_add_unit_test(test_media_region unit/test_media_region.c)
irr_add_unit_test(test_layout_manifest unit/test_layout_manifest.c)
irr_add_unit_test(test_record unit/test_record.c)
irr_add_unit_test(test_config_store unit/test_config_store.c)
irr_add_unit_test(test_config_service unit/test_config_service.c)
irr_add_unit_test(test_append_log unit/test_append_log.c)
irr_add_unit_test(test_revision unit/test_revision.c)
irr_add_unit_test(test_history unit/test_history.c)
irr_add_unit_test(test_sd_history unit/test_sd_history.c)
target_link_libraries(test_sd_history PRIVATE irr_hal_host_io)
irr_add_unit_test(test_node_identity unit/test_node_identity.c)
irr_add_unit_test(test_bus_service unit/test_bus_service.c)
irr_add_unit_test(test_pc_status_poll unit/test_pc_status_poll.c)
irr_add_unit_test(test_query unit/test_query.c)
irr_add_unit_test(test_persist unit/test_persist.c)
irr_add_unit_test(test_hash unit/test_hash.c)
irr_add_unit_test(test_sha256 unit/test_sha256.c)
irr_add_unit_test(test_update unit/test_update.c)
irr_add_unit_test(test_json unit/test_json.c)
irr_add_unit_test(test_http unit/test_http.c)
irr_add_unit_test(test_wc_api_json unit/test_wc_api_json.c)
irr_add_unit_test(test_socket unit/test_socket.c)
target_link_libraries(test_socket PRIVATE irr_host_net)
target_link_libraries(test_wc_api_json PRIVATE irr_wc_api)
set_target_properties(test_wc_api_json PROPERTIES LINKER_LANGUAGE CXX)
add_executable(test_configuration_api unit/test_configuration_api.cpp)
target_link_libraries(test_configuration_api PRIVATE irr_wc_api irr_wc_ccu unity)
irr_set_project_warnings(test_configuration_api)
irr_maybe_warnings_as_errors(test_configuration_api)
add_test(NAME test_configuration_api COMMAND test_configuration_api)
set_tests_properties(test_configuration_api PROPERTIES LABELS "unit")
irr_add_unit_test(test_operation_api unit/test_operation_api.c)
target_link_libraries(test_operation_api PRIVATE irr_wc_api)
set_target_properties(test_operation_api PROPERTIES LINKER_LANGUAGE CXX)
irr_add_unit_test(test_control_run_api unit/test_control_run_api.c)
target_link_libraries(test_control_run_api PRIVATE irr_wc_api)
set_target_properties(test_control_run_api PROPERTIES LINKER_LANGUAGE CXX)
add_executable(test_host_control_owner unit/test_host_control_owner.cpp)
target_link_libraries(test_host_control_owner PRIVATE irr_host_control unity)
irr_set_project_warnings(test_host_control_owner)
irr_maybe_warnings_as_errors(test_host_control_owner)
add_test(NAME test_host_control_owner COMMAND test_host_control_owner)
set_tests_properties(test_host_control_owner PROPERTIES LABELS "unit")
add_executable(test_control_compaction_unit unit/test_control_compaction.cpp)
target_link_libraries(test_control_compaction_unit PRIVATE irr_host_control unity)
target_compile_definitions(test_control_compaction_unit PRIVATE IRR_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_options(test_control_compaction_unit PRIVATE
    "LINKER:--wrap=open" "LINKER:--wrap=pread" "LINKER:--wrap=fsync"
    "LINKER:--wrap=renameat" "LINKER:--wrap=close")
irr_set_project_warnings(test_control_compaction_unit)
irr_maybe_warnings_as_errors(test_control_compaction_unit)
add_test(NAME test_control_compaction_unit COMMAND test_control_compaction_unit)
set_tests_properties(test_control_compaction_unit PROPERTIES LABELS "unit" TIMEOUT 45)
irr_add_unit_test(test_scheduler unit/test_scheduler.c)

# Compile the scheduler alone with a tiny scan budget to guard resumable
# forward progress even when the per-call override is below the safe minimum.
add_executable(test_scheduler_budget
    unit/test_scheduler_budget.c
    "${CMAKE_SOURCE_DIR}/shared/control/scheduler.c")
target_include_directories(test_scheduler_budget PRIVATE "${CMAKE_SOURCE_DIR}")
target_compile_definitions(test_scheduler_budget
    PRIVATE IRR_SCHEDULER_SCAN_DAYS_PER_ADVANCE=1)
target_link_libraries(test_scheduler_budget PRIVATE unity)
irr_set_project_warnings(test_scheduler_budget)
add_test(NAME test_scheduler_budget COMMAND test_scheduler_budget)
set_tests_properties(test_scheduler_budget PROPERTIES LABELS "unit")
irr_add_unit_test(test_moisture unit/test_moisture.c)
irr_add_unit_test(test_elapsed_soak unit/test_elapsed_soak.c)
irr_add_unit_test(test_operation unit/test_operation.c)
irr_add_unit_test(test_budget unit/test_budget.c)
irr_add_unit_test(test_operation_compact unit/test_operation_compact.c)
irr_add_unit_test(test_clock_authority unit/test_clock_authority.c)
irr_add_unit_test(test_clock_store unit/test_clock_store.c)
irr_add_unit_test(test_line_store unit/test_line_store.c)
irr_add_unit_test(test_journal unit/test_journal.c)
irr_add_unit_test(test_operation_store unit/test_operation_store.c)
irr_add_unit_test(test_operation_query unit/test_operation_query.c)
add_executable(test_http_access unit/test_http_access.cpp)
target_link_libraries(test_http_access PRIVATE unity irr_host_access)
irr_set_project_warnings(test_http_access)
irr_maybe_warnings_as_errors(test_http_access)
add_test(NAME test_http_access COMMAND test_http_access)
set_tests_properties(test_http_access PROPERTIES LABELS "unit")
irr_add_unit_test(test_standalone unit/test_standalone.c)
irr_add_unit_test(test_maintenance unit/test_maintenance.c)
irr_add_unit_test(test_calibration unit/test_calibration.c)
irr_add_unit_test(test_local_ui unit/test_local_ui.c)
irr_add_unit_test(test_provisioning unit/test_provisioning.c)
irr_add_host_unit_test(test_engine unit/test_engine.c)
irr_add_cpp_unit_test(test_config unit/test_config.cpp)
irr_add_cpp_unit_test(test_config_apply unit/test_config_apply.cpp)
irr_add_cpp_unit_test(test_sim_bus_fence unit/test_sim_bus_fence.cpp)
target_sources(test_sim_bus_fence PRIVATE helpers/shared_owner_fixture.cpp)
target_link_libraries(test_sim_bus_fence PRIVATE irr_wc_api)
set_tests_properties(test_sim_bus_fence PROPERTIES TIMEOUT 15)
target_link_libraries(test_config_apply PRIVATE irr_sim_api)
irr_add_unit_test(test_wc_config_faults unit/test_wc_config_faults.c)
target_link_libraries(test_wc_config_faults PRIVATE irr_wc_api)
set_target_properties(test_wc_config_faults PROPERTIES LINKER_LANGUAGE CXX)
irr_add_cpp_unit_test(test_scenario unit/test_scenario.cpp)
irr_add_cpp_unit_test(test_scenario_catalog unit/test_scenario_catalog.cpp)
target_compile_definitions(test_scenario_catalog PRIVATE
    IRR_TEST_CONFIG_DIR="${CMAKE_SOURCE_DIR}/configs"
    IRR_TEST_SCENARIO_DIR="${CMAKE_SOURCE_DIR}/scenarios")
irr_maybe_warnings_as_errors(test_scenario_catalog)
irr_add_cpp_unit_test(test_scenario_jobs unit/test_scenario_jobs.cpp)
target_link_libraries(test_scenario_jobs PRIVATE irr_scenario_jobs)
add_dependencies(test_scenario_jobs irrigation-sim)
target_compile_definitions(test_scenario_jobs PRIVATE
    IRR_TEST_RUNNER="$<TARGET_FILE:irrigation-sim>"
    IRR_TEST_CONFIG_DIR="${CMAKE_SOURCE_DIR}/configs")
irr_maybe_warnings_as_errors(test_scenario_jobs)
set_tests_properties(test_scenario_jobs PROPERTIES TIMEOUT 20)
irr_add_cpp_unit_test(test_physics unit/test_physics.cpp)
irr_add_cpp_unit_test(test_telemetry unit/test_telemetry.cpp)
irr_add_cpp_unit_test(test_simui_topology unit/test_simui_topology.cpp)
irr_add_cpp_unit_test(test_simui_wc_projection unit/test_simui_wc_projection.cpp)
irr_add_cpp_unit_test(test_rs485_network unit/test_rs485_network.cpp)
irr_add_cpp_unit_test(test_rs485_driver_faults unit/test_rs485_driver_faults.cpp)
irr_add_controller_cpp_unit_test(test_psu unit/test_psu.cpp)
irr_add_controller_sim_unit_test(test_pc unit/test_pc.cpp irr_pc)
irr_add_controller_c_unit_test(test_pc_node unit/test_pc_node.c irr_pc)
irr_add_controller_c_unit_test(test_vc unit/test_vc.c irr_vc)
irr_add_controller_c_unit_test(test_node_runtime unit/test_node_runtime.c irr_vc)
irr_add_controller_c_unit_test(test_wc_bus_adapter unit/test_wc_bus_adapter.c irr_wc_ccu)
irr_add_controller_c_unit_test(test_master_safety unit/test_master_safety.c irr_wc_ccu)
set_tests_properties(test_master_safety PROPERTIES TIMEOUT 10)
target_link_libraries(test_node_runtime PRIVATE irr_pc)
irr_add_controller_c_unit_test(test_rs485_runtime unit/test_rs485_runtime.c irr_vc)
target_link_libraries(test_rs485_runtime PRIVATE irr_pc)

# UART byte-link over the driver seam (links the HAL uart lib directly).
add_executable(test_uart_byte_link unit/test_uart_byte_link.c)
target_link_libraries(test_uart_byte_link PRIVATE irr_hal_uart irr_shared_c unity)
irr_set_project_warnings(test_uart_byte_link)
add_test(NAME test_uart_byte_link COMMAND test_uart_byte_link)
set_tests_properties(test_uart_byte_link PROPERTIES LABELS "unit")

# File-backed media + host clock seam (S32).
add_executable(test_file_media unit/test_file_media.c)
target_link_libraries(test_file_media PRIVATE irr_hal_host_io irr_shared_c unity)
target_link_options(test_file_media PRIVATE
    "LINKER:--wrap=fopen" "LINKER:--wrap=fread" "LINKER:--wrap=fgetc"
    "LINKER:--wrap=fclose" "LINKER:--wrap=mkstemp" "LINKER:--wrap=fdopen"
    "LINKER:--wrap=fwrite" "LINKER:--wrap=fflush" "LINKER:--wrap=fsync"
    "LINKER:--wrap=rename" "LINKER:--wrap=open" "LINKER:--wrap=close")
irr_set_project_warnings(test_file_media)
add_test(NAME test_file_media COMMAND test_file_media)
set_tests_properties(test_file_media PROPERTIES LABELS "unit")

# Bounded-memory paged file media backend (GP-10 host).
add_executable(test_paged_file_media unit/test_paged_file_media.c)
target_link_libraries(test_paged_file_media PRIVATE irr_hal_host_io irr_shared_c unity)
irr_set_project_warnings(test_paged_file_media)
add_test(NAME test_paged_file_media COMMAND test_paged_file_media)
set_tests_properties(test_paged_file_media PROPERTIES LABELS "unit")

# WC durable backing persistence (files instead of flash), S32.
add_executable(test_wc_persist unit/test_wc_persist.c)
target_link_libraries(test_wc_persist PRIVATE irr_wc_api unity pthread)
set_target_properties(test_wc_persist PROPERTIES LINKER_LANGUAGE CXX)
irr_set_project_warnings(test_wc_persist)
add_test(NAME test_wc_persist COMMAND test_wc_persist)
set_tests_properties(test_wc_persist PROPERTIES LABELS "unit")

# Sim time scaling (x1/x2/x10) determinism.
add_executable(test_sim_speed unit/test_sim_speed.cpp)
target_link_libraries(test_sim_speed PRIVATE irr_sim_api irr_host_net unity pthread)
set_target_properties(test_sim_speed PROPERTIES LINKER_LANGUAGE CXX)
irr_set_project_warnings(test_sim_speed)
add_test(NAME test_sim_speed COMMAND test_sim_speed)
set_tests_properties(test_sim_speed PROPERTIES LABELS "unit")

# Host clock seam tracks sim time (S34).
add_executable(test_hal_clock unit/test_hal_clock.c)
target_link_libraries(test_hal_clock PRIVATE irr_sim_api irr_host_net unity pthread)
set_target_properties(test_hal_clock PROPERTIES LINKER_LANGUAGE CXX)
irr_set_project_warnings(test_hal_clock)
add_test(NAME test_hal_clock COMMAND test_hal_clock)
set_tests_properties(test_hal_clock PROPERTIES LABELS "unit")
irr_add_wc_ccu_unit_test(test_wc_coordinator unit/test_wc_coordinator.cpp)
irr_add_wc_ccu_unit_test(test_check_coordinator unit/test_check_coordinator.cpp)
irr_add_wc_ccu_unit_test(test_watering_loop unit/test_watering_loop.cpp)
irr_add_wc_ccu_unit_test(test_ccu_runtime unit/test_ccu_runtime.cpp)

# WC API integration: loopback HTTP against the real S12-S16 primitives.
function(irr_add_wc_api_integration_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE irr_wc_api irr_host_net unity pthread)
    set_target_properties(${name} PROPERTIES LINKER_LANGUAGE CXX)
    irr_set_project_warnings(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration")
endfunction()

irr_add_wc_api_integration_test(test_wc_api integration/test_wc_api.c)
# A ctest -R test_wc_api selection also matches test_wc_api_json.
add_dependencies(test_wc_api test_wc_api_json)

# WebUI asset pipeline acceptance: the minified dist tree (with .gz siblings) is
# served by the same host static-file helper as sim_wc_server.
find_package(Python3 COMPONENTS Interpreter QUIET)
add_executable(test_webui_serve integration/test_webui_serve.c)
target_link_libraries(test_webui_serve PRIVATE irr_host_static irr_host_net unity pthread)
set_target_properties(test_webui_serve PROPERTIES LINKER_LANGUAGE CXX)
irr_set_project_warnings(test_webui_serve)
target_compile_definitions(test_webui_serve PRIVATE
    IRR_TEST_WEBUI_SRC="${CMAKE_SOURCE_DIR}/webui"
    IRR_TEST_TESTUI_SRC="${CMAKE_SOURCE_DIR}/testui")
if(Python3_Interpreter_FOUND)
    set(IRR_TEST_WEBUI_DIST_DIR "${CMAKE_BINARY_DIR}/webui_test_dist")
    set(IRR_TEST_TESTUI_DIST_DIR "${CMAKE_BINARY_DIR}/testui_test_dist")
    file(GLOB_RECURSE IRR_TEST_UI_ASSETS CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/webui/*.html" "${CMAKE_SOURCE_DIR}/webui/*.css"
        "${CMAKE_SOURCE_DIR}/webui/*.js" "${CMAKE_SOURCE_DIR}/testui/*.html"
        "${CMAKE_SOURCE_DIR}/testui/*.css" "${CMAKE_SOURCE_DIR}/testui/*.js")
    add_custom_command(
        OUTPUT "${IRR_TEST_WEBUI_DIST_DIR}/index.html" "${IRR_TEST_TESTUI_DIST_DIR}/index.html"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${IRR_TEST_WEBUI_DIST_DIR}"
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/minify.py"
                --in "${CMAKE_SOURCE_DIR}/webui" --out "${IRR_TEST_WEBUI_DIST_DIR}" --gzip
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/minify.py"
                --in "${CMAKE_SOURCE_DIR}/testui" --out "${IRR_TEST_TESTUI_DIST_DIR}" --gzip
        DEPENDS "${CMAKE_SOURCE_DIR}/tools/minify.py"
                ${IRR_TEST_UI_ASSETS}
        COMMENT "Building WebUI test dist tree"
        VERBATIM)
    add_custom_target(webui_test_dist ALL
        DEPENDS "${IRR_TEST_WEBUI_DIST_DIR}/index.html" "${IRR_TEST_TESTUI_DIST_DIR}/index.html")
    add_dependencies(test_webui_serve webui_test_dist)
    target_compile_definitions(test_webui_serve PRIVATE
        IRR_TEST_WEBUI_DIST="${IRR_TEST_WEBUI_DIST_DIR}"
        IRR_TEST_TESTUI_DIST="${IRR_TEST_TESTUI_DIST_DIR}")
endif()
add_test(NAME test_webui_serve COMMAND test_webui_serve)
set_tests_properties(test_webui_serve PROPERTIES LABELS "integration")

# Simulator API integration: loopback HTTP against the host world model.
function(irr_add_sim_api_integration_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE irr_sim_api irr_host_net unity pthread)
    set_target_properties(${name} PROPERTIES LINKER_LANGUAGE CXX)
    irr_set_project_warnings(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration")
endfunction()

irr_add_sim_api_integration_test(test_sim_api integration/test_sim_api.c)
add_executable(test_sim_api_provenance unit/test_sim_api.cpp)
target_link_libraries(test_sim_api_provenance PRIVATE irr_sim_api unity)
irr_set_project_warnings(test_sim_api_provenance)
irr_maybe_warnings_as_errors(test_sim_api_provenance)
add_test(NAME test_sim_api_provenance COMMAND test_sim_api_provenance)
set_tests_properties(test_sim_api_provenance PROPERTIES LABELS "unit" TIMEOUT 30)
irr_add_sim_api_integration_test(test_simui_api integration/test_simui_api.c)
irr_add_sim_api_integration_test(test_dose_cycle integration/test_dose_cycle.c)
irr_add_sim_api_integration_test(test_moisture_dose integration/test_moisture_dose.c)

# Concurrent WC + simulator listeners (S20 acceptance).
function(irr_add_concurrent_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE irr_wc_api irr_sim_api irr_host_net unity pthread)
    set_target_properties(${name} PROPERTIES LINKER_LANGUAGE CXX)
    irr_set_project_warnings(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration")
endfunction()

irr_add_concurrent_test(test_concurrent integration/test_concurrent.c)
set_tests_properties(test_concurrent PROPERTIES TIMEOUT 15)
irr_add_concurrent_test(test_wc_sim_bridge integration/test_wc_sim_bridge.c)
foreach(target test_config_apply test_wc_sim_bridge test_moisture_dose test_dose_cycle)
    target_sources(${target} PRIVATE helpers/shared_owner_fixture.cpp)
endforeach()

add_subdirectory(rtos)

# File-driven behavioral scenarios: each scenario YAML is registered as a CTest
# case under the `scenario` label and run against the headless runtime
# (real PC/VC controller cores + hydraulic world model).
file(GLOB IRR_SCENARIOS CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/scenarios/sc*.yaml")
foreach(scenario_file ${IRR_SCENARIOS})
    get_filename_component(scenario_name ${scenario_file} NAME_WE)
    add_test(
        NAME scenario_${scenario_name}
        COMMAND $<TARGET_FILE:irrigation-sim> ${scenario_file}
                --config-dir ${CMAKE_SOURCE_DIR}/configs
                --workdir ${CMAKE_BINARY_DIR}/scenario-runs
    )
    set_tests_properties(scenario_${scenario_name} PROPERTIES LABELS "scenario")
endforeach()

# Firmware size-gate reports: verify that each expected target report matches
# the current ELF and input hash. This makes `cmake --build && ctest` a complete
# validation path, not only `./rebuild.sh`. Read-only; the ELFs/reports are
# produced by the `firmware` target in the same build.
if(IRR_BUILD_TARGET AND TARGET firmware)
    add_test(
        NAME firmware_size_reports
        COMMAND ${CMAKE_COMMAND}
            -DJSON_DIR=${CMAKE_SOURCE_DIR}/build/target/firmware
            -P ${CMAKE_SOURCE_DIR}/cmake/size_summary.cmake
    )
    set_tests_properties(firmware_size_reports PROPERTIES LABELS "gate")
endif()
