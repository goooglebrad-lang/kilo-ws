#ifndef IRR_CONTROLLERS_WC_API_WC_API_H
#define IRR_CONTROLLERS_WC_API_WC_API_H

/*
 * WC `/api/v1` HTTP route handlers (S17), shared C11.
 *
 * The product Web UI drives the real S12-S16 primitives through these routes:
 * status/devices (dashboard), check-runs (System Checks via the C++ coordinator
 * C bridge), history/telemetry (bounded aggregation over the durable history),
 * updates (staged transfer state machine) and a run-scoped SSE resnapshot.
 *
 * A single WC instance (host/single-tenant) is modeled as file-scope state.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "shared/net/http.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_WC_API_HISTORY_SLOTS 64u
#define IRR_WC_API_STAGE_SIZE 256u
#define IRR_WC_API_BACKING_SIZE                                                \
    (2u * IRR_CONFIG_SLOT_SIZE + IRR_WC_API_STAGE_SIZE +                       \
     IRR_WC_API_HISTORY_SLOTS * IRR_HISTORY_ENTRY_SIZE)
#define IRR_WC_MAX_VALVES 4u
#define IRR_WC_MAX_LINES 4u
#define IRR_WC_MAX_PCS 4u
#define IRR_WC_MAX_VCS_PER_LINE 30u
/* System bound (system.md:10): at most 32 VCs across all PCs on one RS-485 bus. */
#define IRR_WC_MAX_VCS 32u

/* Projected physical/observed WC state. The host-only simulator bridge fills
 * this struct and the WC host model copies it in place of the seeded stubs for
 * exactly these fields (capacity, pump, valves, degraded). battery/flow/uptime
 * are not projected and keep their WC-local stub values. */
typedef struct {
    int32_t capacity_pct;
    bool capacity_valid;
    int64_t capacity_ml;
    int64_t water_ml;
    bool pump_running;
    bool pump_available;
    uint8_t valve_open[IRR_WC_MAX_VALVES];
    uint8_t valve_available[IRR_WC_MAX_VALVES];
    bool degraded;
} irr_wc_world_t;

/* Projected network/VC tree (read-only): one WC's four irrigation lines
 * (networks), each with its connected VCs (id, serial, online). Host-only. */
typedef struct {
    uint8_t id;
    char serial[16];
    bool online;
    bool open;
    uint8_t address;
    int64_t light_lux;
    int64_t temp_mc;
    int64_t moisture_pct;
    int64_t pressure_pa;
    bool light_valid;
    bool temp_valid;
    bool moisture_valid;
    bool pressure_valid;
} irr_wc_vc_t;

/* Discoverable PC bus node (role=PC): id, serial, online, RS-485 address. */
typedef struct {
    uint8_t id;
    char serial[16];
    bool online;
    uint8_t address;
} irr_wc_pc_t;

/* Flat VC entry for the aggregate /network view (all PCs' lines). */
typedef struct {
    uint8_t id;         /* VC id within its line (1..30) */
    uint8_t pc_id;      /* owning PC (1..IRR_WC_MAX_PCS) */
    uint8_t line_id;    /* owning line (1..IRR_WC_MAX_LINES) */
    char serial[16];
    bool online;
    bool open;
    uint8_t address;
    int64_t light_lux;
    int64_t temp_mc;
    int64_t moisture_pct;
    int64_t pressure_pa;
    bool light_valid;
    bool temp_valid;
    bool moisture_valid;
    bool pressure_valid;
} irr_wc_net_vc_t;

typedef struct {
    bool configured;
    bool wc_fault_rs485;
    uint8_t pc_count;
    irr_wc_pc_t pcs[IRR_WC_MAX_PCS];
    uint8_t line_count;
    struct {
        uint8_t id;
        uint8_t vc_count;
        irr_wc_vc_t vcs[IRR_WC_MAX_VCS_PER_LINE];
    } lines[IRR_WC_MAX_LINES];
    uint8_t net_vc_count;
    irr_wc_net_vc_t net_vcs[IRR_WC_MAX_VCS];
} irr_wc_topology_t;

/* Watering-loop run state surfaced to the product UI (host-only). */
typedef struct {
    bool active;
    uint64_t accounted_ul;
    uint32_t entries;
    uint32_t schedules_claimed;
    uint32_t doses_released;
} irr_wc_watering_status_t;

/* WC-local watering configuration used to feed the host-only WateringLoop. */
typedef struct {
    uint8_t period;       /* IRR_WC_PERIOD_* */
    char start_time[6];   /* "HH:MM" */
    int32_t freq_times;
    int32_t freq_per_days;
    int32_t portion_ml;
    bool moisture_enabled;      /* enable the moisture campaign per line */
    int32_t humidity_target_pct; /* wet target, 0..100 */
} irr_wc_watering_cfg_t;

/* Optional host-only "world source" seam. When registered, the WC host model's
 * physical/observed fields are projected from an external model (the simulator)
 * and pump/valve mutations are forwarded to it. Every callback is optional; with
 * no source registered the WC stubs are byte-for-byte unchanged. */
typedef struct {
    void (*read)(irr_wc_world_t *out);
    bool (*set_pump)(bool run);
    bool (*set_valve)(uint8_t valve_id, bool open);
    void (*read_topology)(irr_wc_topology_t *out);
    void (*read_watering_status)(irr_wc_watering_status_t *out);
} irr_wc_world_source_t;

/* Register (or clear, with NULL) the world source. Host-only; never called on a
 * target image. */
void irr_wc_api_set_world_source(const irr_wc_world_source_t *source);

/* Host-only accessor: copy the WC-local watering configuration for the sim's
 * WateringLoop. Never called on a target image. */
void irr_wc_api_get_watering_cfg(irr_wc_watering_cfg_t *out);

/* Initialize the WC API singleton (role WC_CCU). */
void irr_wc_api_init(void);

/* Append a telemetry sample (host test/demo seeding). */
void irr_wc_api_append_telemetry(int64_t ts_epoch, int32_t value, uint8_t flags);

/* Append a watering-operation record (measured volume in ml) to the watering
 * history channel (host test/demo seeding and delivery completion). */
void irr_wc_api_append_watering(int64_t ts_epoch, int32_t value_ml, uint8_t flags);

/* Host-only persistence (S32): load/save the durable backing (config slots +
 * history + update stage) to/from a file. Returns 0 on success, 1 when no file
 * exists (load only), -1 on I/O/size error. Never called on a target image. */
int irr_wc_api_persist_load(const char *path);
int irr_wc_api_persist_save(const char *path);

/* The fixed route table for the WC HTTP service. */
const irr_http_route_t *irr_wc_api_routes(size_t *count);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_WC_API_WC_API_H */
