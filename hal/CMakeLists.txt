# Hardware abstraction layer.
#
# irr_hal_host backs the simulator with in-memory bus and storage images.
# irr_hal_mcu is the (later, S02+) per-MCU adapter built from STM32 LL and the
# Pico SDK. Only one of them is linked into any given executable.

add_library(irr_hal_host INTERFACE)
add_library(irr_hal_mcu INTERFACE)

target_include_directories(irr_hal_host INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_include_directories(irr_hal_mcu INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")

target_link_libraries(irr_hal_host INTERFACE irr_shared_c)
target_link_libraries(irr_hal_mcu INTERFACE irr_shared_c)

# Host-only POSIX TCP socket adapter (S17). Never linked into a target image.
add_library(irr_host_net STATIC
    host/socket.c
)
target_include_directories(irr_host_net PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(irr_host_net PUBLIC irr_shared_c)
irr_set_project_warnings(irr_host_net)
