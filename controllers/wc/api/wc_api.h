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
/* Long-term SD ring: 100 days at one recording sample/minute = 144,000
 * samples (24 B each ≈ 3.4 MiB). The FRAM ring above stays the hot store. */
#define IRR_WC_API_SD_HISTORY_SLOTS 144000u
#define IRR_WC_API_STAGE_SIZE 256u
/* Durable settings region: a second two-slot config store appended after the
 * update stage + history ring, so the diagnostic-mode toggle + controller
 * settings persist without sharing the update-owned config store. */
#define IRR_WC_API_SETTINGS_OFF                                                \
    (2u * IRR_CONFIG_SLOT_SIZE + IRR_WC_API_STAGE_SIZE +                       \
     IRR_WC_API_HISTORY_SLOTS * IRR_HISTORY_ENTRY_SIZE)
/* Zone region (S39): two fixed slots, each a commit counter + count + a packed
 * record per zone + CRC24. Two slots give torn-write safety like config_store. */
#define IRR_WC_API_ZONE_RECORD_SIZE 44u
#define IRR_WC_API_ZONE_SLOT_SIZE                                              \
    (4u + 2u + IRR_WC_MAX_ZONES * IRR_WC_API_ZONE_RECORD_SIZE + 3u)
#define IRR_WC_API_ZONES_OFF                                                   \
    (IRR_WC_API_SETTINGS_OFF + 2u * IRR_CONFIG_SLOT_SIZE)
/* Network provisioning region (S39): a two-slot commit holding presence byte +
 * SSID (32) + passphrase (64) + CRC24. */
#define IRR_WC_API_NET_OFF                                                     \
    (IRR_WC_API_ZONES_OFF + 2u * IRR_WC_API_ZONE_SLOT_SIZE)
#define IRR_WC_API_NET_SLOT_SIZE (4u + 1u + 32u + 64u + 3u)
#define IRR_WC_API_BACKING_SIZE                                                \
    (2u * IRR_CONFIG_SLOT_SIZE + IRR_WC_API_STAGE_SIZE +                       \
     IRR_WC_API_HISTORY_SLOTS * IRR_HISTORY_ENTRY_SIZE +                       \
     2u * IRR_CONFIG_SLOT_SIZE + 2u * IRR_WC_API_ZONE_SLOT_SIZE +          \
     2u * IRR_WC_API_NET_SLOT_SIZE)
#define IRR_WC_MAX_VALVES 4u
#define IRR_WC_MAX_LINES 4u
#define IRR_WC_MAX_PCS 4u
#define IRR_WC_MAX_VCS_PER_LINE 30u
/* System bound (system.md:10): at most 32 VCs across all PCs on one RS-485 bus. */
#define IRR_WC_MAX_VCS 32u
/* One zone per VC plus one per VC-less physical line (32 + 4). */
#define IRR_WC_MAX_ZONES 36u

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
    /* Pressure (PC PRESS1/PRESS2) as seen by the WC. */
    int32_t pressure_pa;
    bool pressure_valid;
    /* Active pump selection (0 auto, 1 main, 2 reserve). */
    uint8_t active_pump;
    uint32_t pump_cycles;
    uint32_t pump_runtime_s;
    /* PC LEVEL telemetry state: true only when the reading arrived over RS-485
     * this projection; false means the tank figures are the WC fallback. */
    bool level_valid;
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
    /* Fault flags (vc.md): valve / pressure / temp / light / moisture. */
    bool fault_valve;
    bool fault_pressure_sensor;
    bool fault_temp_sensor;
    bool fault_light_sensor;
    bool fault_moisture_sensor;
    bool fault_moisture_timeout; /* D11: moisture dose exceeded max_duration */
} irr_wc_vc_t;

/* Network type vocabulary shared with the simulator (system.md §4). */
#define IRR_WC_NET_LINE 0u
#define IRR_WC_NET_TRUNK 1u
#define IRR_WC_NET_PYRAMID 2u

/* Discoverable PC bus node (role=PC): id, serial, online, RS-485 address. */
typedef struct {
    uint8_t id;
    char serial[16];
    bool online;
    uint8_t address;
    /* PC faults (pc.md §2.7 + §3): leak / config / pump / valve / meter / RS-485. */
    bool fault_leak;
    bool fault_config_storage;
    bool fault_pump;
    bool fault_valve;
    bool fault_water_meter;
    bool fault_rs485;
    bool fault_flow;          /* D11/D24: no-flow hydraulic fault */
    bool fault_pressure_diff; /* D11: PRESS1/PRESS2 mutual difference > 5% span */
    /* Flow + pressure + pump resource state (D10/D24/D25/D26). */
    int32_t flow_ml_min;
    bool flow_valid;
    int64_t delivered_ml;
    int32_t pressure_in_pa;
    int32_t pressure_out_pa;
    bool pressure_valid;
    uint8_t active_pump;     /* 0 auto, 1 main, 2 reserve */
    uint32_t pump_cycles;
    uint32_t pump_runtime_s;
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
    bool fault_valve;
    bool fault_pressure_sensor;
    bool fault_temp_sensor;
    bool fault_light_sensor;
    bool fault_moisture_sensor;
    bool fault_moisture_timeout;
} irr_wc_net_vc_t;

typedef struct {
    bool configured;
    bool wc_fault_rs485;
    bool wc_fault_config_flash;
    bool wc_fault_oled;
    bool wc_fault_buzzer;
    /* Exchange statistics (system.md §5), accumulated by the RS-485 model. */
    uint32_t crc_errors;
    uint32_t retries;
    int64_t last_valid_response_age_us; /* -1 = no valid response yet */
    uint8_t pc_count;
    irr_wc_pc_t pcs[IRR_WC_MAX_PCS];
    uint8_t line_count;
    struct {
        uint8_t id;
        uint8_t network_type; /* IRR_WC_NET_* */
        uint8_t vc_count;
        irr_wc_vc_t vcs[IRR_WC_MAX_VCS_PER_LINE];
    } lines[IRR_WC_MAX_LINES];
    uint8_t net_vc_count;
    irr_wc_net_vc_t net_vcs[IRR_WC_MAX_VCS];
} irr_wc_topology_t;

/* Zone-mutation command forwarded from the product UI to the world model (D4).
 * op selects the mutation; serial/kind/ids are the targets. */
typedef struct {
    uint8_t op;          /* IRR_WC_ZONE_* */
    uint8_t pc_id;       /* 1-based */
    uint8_t line_id;     /* 1-based */
    uint8_t vc_id;       /* 1-based (remove/replace/reassign) */
    char serial[16];     /* replace/reassign target serial */
    uint8_t kind;        /* retype: new network type (IRR_WC_NET_*) */
} irr_wc_zone_cmd_t;

#define IRR_WC_ZONE_ADD 0u
#define IRR_WC_ZONE_REMOVE 1u
#define IRR_WC_ZONE_RETYPE 2u
#define IRR_WC_ZONE_VC_REPLACE 3u
#define IRR_WC_ZONE_VC_REASSIGN 4u

/* Manual watering command forwarded to the host WateringLoop supervisor (D3). */
#define IRR_WC_WATER_START 0u
#define IRR_WC_WATER_STOP 1u
#define IRR_WC_WATER_ABORT 2u

/* Per-device/sensor telemetry history (D7): the sim keeps a rolling ring of
 * recent per-VC sensor readings and buckets them on demand. */
#define IRR_WC_SENSOR_BUCKETS 64u

typedef struct {
    int64_t bucket_start_epoch;
    uint32_t count;
    int64_t sum;
    int32_t min;
    int32_t max;
    int32_t mean;
    bool has_data;
} irr_wc_sensor_bucket_t;

typedef struct {
    uint32_t bucket_sec;
    uint32_t count;
    irr_wc_sensor_bucket_t buckets[IRR_WC_SENSOR_BUCKETS];
} irr_wc_sensor_history_t;

/* Watering-loop run state surfaced to the product UI (host-only). */
#define IRR_WC_WATERING_PLAN_MAX 36u
typedef struct {
    int32_t destination;
    uint32_t vc_serial;
    uint8_t recur_kind;   /* irr_recur_kind_t */
    uint8_t day_of_month; /* MONTHLY only */
} irr_wc_watering_plan_entry_t;

typedef struct {
    bool active;
    uint64_t accounted_ul;
    uint32_t entries;
    uint32_t schedules_claimed;
    uint32_t doses_released;
    bool plan_overflow;  /* some watering entries were rejected (plan full) */
    uint8_t plan_count;
    irr_wc_watering_plan_entry_t plan[IRR_WC_WATERING_PLAN_MAX];
    bool config_pending; /* requested configuration is not the effective plan */
    bool config_unsupported; /* requested topology cannot be represented safely */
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
    int32_t max_duration_s;      /* per-zone delivery timeout (D11), default 600 */
} irr_wc_watering_cfg_t;

/* Per-zone irrigation configuration (D9/D10/D12). The WC host model stores one
 * record per VC (kind VC) or per VC-less physical line (kind LINE). Host-only:
 * the simulator reads it to bind the real WateringLoop schedules, and the
 * durable backing persists it (S39). */
#define IRR_WC_ZONE_KIND_VC 0u
#define IRR_WC_ZONE_KIND_LINE 1u
#define IRR_WC_ZONE_VOLUME 0u
#define IRR_WC_ZONE_MOISTURE 1u

/* Per-zone schedule period superset (D12). */
#define IRR_WC_SCHED_MORNING 0u
#define IRR_WC_SCHED_DAY 1u
#define IRR_WC_SCHED_EVENING 2u
#define IRR_WC_SCHED_NIGHT 3u
#define IRR_WC_SCHED_ALLDAY 4u
#define IRR_WC_SCHED_SPECIFIC 5u

#define IRR_WC_BASIS_WEEK 0u
#define IRR_WC_BASIS_MONTH 1u

typedef struct {
    uint8_t kind;            /* IRR_WC_ZONE_KIND_* */
    char vc_serial[16];      /* kind=VC */
    uint8_t pc_id;           /* kind=LINE owner */
    uint8_t line_id;         /* kind=LINE id */
    uint8_t irrigation_mode; /* IRR_WC_ZONE_VOLUME / IRR_WC_ZONE_MOISTURE */
    int32_t volume_ml;
    int32_t target_moisture_pct;
    int32_t max_duration_s;
    uint8_t period;          /* IRR_WC_SCHED_* */
    char start_time[6];      /* "HH:MM" */
    uint8_t weekday_mask;    /* bit0=Mon..bit6=Sun */
    uint8_t interval_days;   /* 1..28 (WEEK: every-N-days, MONTH: day-of-month) */
    uint8_t interval_basis;  /* IRR_WC_BASIS_* */
    bool explicit_schedule;  /* false = seeded from the legacy global config */
    uint8_t network_type;    /* IRR_WC_NET_* (line zones; VC zones inherit) */
} irr_wc_zone_cfg_t;

/* Host-only accessor: copy the present zone records (returns the count). Seeds
 * the zone store from the legacy config first when it is still empty. */
size_t irr_wc_api_get_zones(irr_wc_zone_cfg_t *out, size_t cap);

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
    /* Phase 2 additions (all optional; NULL = unsupported). */
    bool (*set_power)(uint8_t line, bool on);          /* 0 = PWR1, 1 = PWR2 */
    bool (*poweroff)(void);                            /* ready-for-power-off */
    bool (*set_pump_select)(uint8_t select);           /* 0 auto,1 main,2 reserve */
    bool (*reset_stats)(uint32_t scope);               /* 0 pumps,1 valves,2 diagnostics,3 all */
    bool (*watering_cmd)(uint8_t op, uint32_t serial, uint64_t volume_ul);
    bool (*zone_cmd)(const irr_wc_zone_cmd_t *cmd);
    /* Per-device/sensor history (D7). Optional; NULL = no per-device history. */
    void (*read_sensor_history)(const char *device, const char *sensor,
                                int64_t start, int64_t end, uint32_t bucket_sec,
                                irr_wc_sensor_history_t *out);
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

/* Host-only SD long-term history (S39): attach a backing file, load/save it.
 * Load returns 0 on success, 1 when the file does not exist, -1 on error. */
int irr_wc_api_sd_load(const char *path);
int irr_wc_api_sd_save(const char *path);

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
