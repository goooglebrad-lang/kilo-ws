# Shared C11 library: portable codecs, storage, control primitives and
# recurrence logic used by every controller and the simulator. This library
# must never depend on an OS, a C++ runtime or a vendor SDK.

add_library(irr_shared_c STATIC
    control/units.c
    control/time.c
    control/event.c
    control/command.c
    control/zone.c
    control/operation.c
    control/budget.c
    control/clock_authority.c
    control/journal.c
    control/scheduler.c
    control/moisture.c
    control/standalone.c
    control/maintenance.c
    control/calibration.c
    control/local_ui.c
    control/provisioning.c
    comm/crc24.c
    comm/codec.c
    comm/codec_json.c
    comm/link.c
    comm/transport.c
    comm/discovery.c
    comm/stream_parser.c
    comm/node_runtime.c
    comm/master_runtime.c
    comm/bus_service.c
    comm/pc_status_poll.c
    comm/bus_byte_link.c
    comm/node_identity.c
    comm/wire_budget.c
    comm/hash.c
    comm/sha256.c
    comm/json.c
    net/http.c
    data/storage.c
    data/media.c
    data/media_region.c
    data/layout_manifest.c
    data/clock_store.c
    data/config_service.c
    data/line_store.c
    data/record.c
    data/config_store.c
    data/append_log.c
    data/revision.c
    data/operation_store.c
    data/operation_query.c
    data/operation_compact.c
    data/history.c
    data/query.c
    data/persist.c
    data/update.c
)

target_include_directories(irr_shared_c PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

irr_set_project_warnings(irr_shared_c)
irr_set_strict_warnings(irr_shared_c)
irr_maybe_warnings_as_errors(irr_shared_c)
