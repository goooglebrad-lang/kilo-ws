# Host executables (built only in the host build; never linked into a target).

add_executable(wc_server
    wc_server.c
)
target_link_libraries(wc_server PRIVATE irr_wc_api irr_host_net)
set_target_properties(wc_server PROPERTIES LINKER_LANGUAGE CXX)
irr_set_project_warnings(wc_server)

add_executable(sim_server
    sim_server.cpp
)
target_link_libraries(sim_server PRIVATE irr_sim_api irr_host_net)
irr_set_project_warnings(sim_server)
