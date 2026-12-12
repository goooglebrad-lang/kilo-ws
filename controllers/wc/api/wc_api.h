#ifndef IRR_CONTROLLERS_WC_API_WC_API_H
#define IRR_CONTROLLERS_WC_API_WC_API_H

/**
 * @file wc_api.h
 * @brief WC `/api/v1` HTTP route handlers and host-model accessors (S17).
 * @req WC-T-011
 * @req WC-T-012
 * @req WC-F-001
 * @req WC-F-002
 * @req WC-F-003
 * @req WC-F-004
 * @req WC-F-005
 * @req WC-F-006
 * @req UI-F-001
 * @req UI-F-002
 * @req UI-F-004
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
#include "shared/control/clock_authority.h"
#include "shared/data/operation_store.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Number of samples in the hot FRAM history ring.
 */
#define IRR_WC_API_HISTORY_SLOTS 64u
/**
 * @brief Number of samples in the long-term SD history ring.
 *
 * Long-term SD ring: 100 days at one recording sample/minute = 144,000
 * samples (24 B each ≈ 3.4 MiB). The FRAM ring above stays the hot store.
 */
#define IRR_WC_API_SD_HISTORY_SLOTS 144000u
/**
 * @brief Size in bytes of the staged update-transfer region.
 */
#define IRR_WC_API_STAGE_SIZE 256u
/**
 * @brief Byte offset of the durable controller-settings config store.
 *
 * Durable settings region: a second two-slot config store appended after the
 * update stage + history ring, so the diagnostic-mode toggle + controller
 * settings persist without sharing the update-owned config store.
 */
#define IRR_WC_API_SETTINGS_OFF                                                \
    (2u * IRR_CONFIG_SLOT_SIZE + IRR_WC_API_STAGE_SIZE +                       \
     IRR_WC_API_HISTORY_SLOTS * IRR_HISTORY_ENTRY_SIZE)
/**
 * @brief Packed size in bytes of one durable zone record.
 *
 * Zone region (S39): two fixed slots, each a commit counter + count + a packed
 * record per zone + CRC24. Two slots give torn-write safety like config_store.
 */
#define IRR_WC_API_ZONE_RECORD_SIZE 44u
/**
 * @brief Size in bytes of one zone-region slot.
 */
#define IRR_WC_API_ZONE_SLOT_SIZE                                              \
    (4u + 2u + IRR_WC_MAX_ZONES * IRR_WC_API_ZONE_RECORD_SIZE + 3u)
/**
 * @brief Byte offset of the durable zone region.
 */
#define IRR_WC_API_ZONES_OFF                                                   \
    (IRR_WC_API_SETTINGS_OFF + 2u * IRR_CONFIG_SLOT_SIZE)
/**
 * @brief Byte offset of the durable network-provisioning region.
 *
 * Network provisioning region (S39): a two-slot commit holding presence byte +
 * SSID (32) + passphrase (64) + CRC24.
 */
#define IRR_WC_API_NET_OFF                                                     \
    (IRR_WC_API_ZONES_OFF + 2u * IRR_WC_API_ZONE_SLOT_SIZE)
/**
 * @brief Size in bytes of one network-provisioning slot.
 */
#define IRR_WC_API_NET_SLOT_SIZE (4u + 1u + 32u + 64u + 3u)
/**
 * @brief Total size in bytes of the WC durable backing store.
 */
#define IRR_WC_API_BACKING_SIZE                                                \
    (2u * IRR_CONFIG_SLOT_SIZE + IRR_WC_API_STAGE_SIZE +                       \
     IRR_WC_API_HISTORY_SLOTS * IRR_HISTORY_ENTRY_SIZE +                       \
     2u * IRR_CONFIG_SLOT_SIZE + 2u * IRR_WC_API_ZONE_SLOT_SIZE +          \
     2u * IRR_WC_API_NET_SLOT_SIZE)
/**
 * @brief Maximum number of WC valves.
 */
#define IRR_WC_MAX_VALVES 4u
/**
 * @brief Maximum number of irrigation lines per WC.
 */
#define IRR_WC_MAX_LINES 4u
/**
 * @brief Maximum number of PCs per WC.
 */
#define IRR_WC_MAX_PCS 4u
/**
 * @brief Maximum number of VCs per line.
 */
#define IRR_WC_MAX_VCS_PER_LINE 30u
/**
 * @brief System-wide VC bound.
 *
 * System bound (system.md:10): at most 32 VCs across all PCs on one RS-485 bus.
 */
#define IRR_WC_MAX_VCS 32u
/**
 * @brief Maximum number of zones.
 *
 * One zone per VC plus one per VC-less physical line (32 + 4).
 */
#define IRR_WC_MAX_ZONES 36u

/**
 * @brief Projected physical/observed WC state.
 *
 * The host-only simulator bridge fills this struct and the WC host model copies
 * it in place of the seeded stubs for exactly these fields (capacity, pump,
 * valves, degraded). battery/flow/uptime are not projected and keep their
 * WC-local stub values.
 */
typedef struct {
    int32_t capacity_pct;         /**< tank capacity percentage */
    bool capacity_valid;          /**< true when capacity_pct is valid */
    int64_t capacity_ml;          /**< tank capacity in millilitres */
    int64_t water_ml;             /**< current water volume in millilitres */
    bool pump_running;            /**< true while the pump is running */
    bool pump_available;          /**< true when the pump is available */
    uint8_t valve_open[IRR_WC_MAX_VALVES];      /**< per-valve open flags */
    uint8_t valve_available[IRR_WC_MAX_VALVES]; /**< per-valve availability flags */
    bool degraded;                /**< aggregated degraded flag */
    /* Pressure (PC PRESS1/PRESS2) as seen by the WC. */
    int32_t pressure_pa;          /**< pressure in pascals */
    bool pressure_valid;          /**< true when pressure_pa is valid */
    /* Active pump selection (0 auto, 1 main, 2 reserve). */
    uint8_t active_pump;          /**< active pump selection */
    uint32_t pump_cycles;         /**< pump activation count */
    uint32_t pump_runtime_s;      /**< cumulative pump runtime, seconds */
    /* PC LEVEL telemetry state: true only when the reading arrived over RS-485
     * this projection; false means the tank figures are the WC fallback. */
    bool level_valid;             /**< true when the level reading arrived over RS-485 */
} irr_wc_world_t;

/**
 * @brief Projected network/VC entry (read-only).
 *
 * One WC's four irrigation lines (networks), each with its connected VCs
 * (id, serial, online). Host-only.
 */
typedef struct {
    uint8_t id;          /**< VC id within its line */
    char serial[16];     /**< VC serial number */
    bool online;         /**< true when the VC is online */
    bool open;           /**< true when the VC valve is open */
    uint8_t address;     /**< RS-485 address */
    int64_t light_lux;   /**< light reading, lux */
    int64_t temp_mc;     /**< temperature reading, millidegrees Celsius */
    int64_t moisture_pct;/**< moisture reading, percent */
    int64_t pressure_pa; /**< pressure reading, pascals */
    bool light_valid;    /**< true when light_lux is valid */
    bool temp_valid;     /**< true when temp_mc is valid */
    bool moisture_valid; /**< true when moisture_pct is valid */
    bool pressure_valid; /**< true when pressure_pa is valid */
    /* Fault flags (vc.md): valve / pressure / temp / light / moisture. */
    bool fault_valve;             /**< valve fault */
    bool fault_pressure_sensor;   /**< pressure-sensor fault */
    bool fault_temp_sensor;       /**< temperature-sensor fault */
    bool fault_light_sensor;      /**< light-sensor fault */
    bool fault_moisture_sensor;   /**< moisture-sensor fault */
    bool fault_moisture_timeout;  /**< D11: moisture dose exceeded max_duration */
} irr_wc_vc_t;

/* Network type vocabulary shared with the simulator (system.md §4). */
/**
 * @brief Network type: direct line topology.
 */
#define IRR_WC_NET_LINE 0u
/**
 * @brief Network type: trunk topology.
 */
#define IRR_WC_NET_TRUNK 1u
/**
 * @brief Network type: pyramid topology.
 */
#define IRR_WC_NET_PYRAMID 2u

/**
 * @brief Discoverable PC bus node (role=PC).
 *
 * Carries id, serial, online state and RS-485 address plus PC faults and
 * flow/pressure/pump resource state.
 */
typedef struct {
    uint8_t id;              /**< PC id */
    char serial[16];         /**< PC serial number */
    bool online;             /**< true when the PC is online */
    uint8_t address;         /**< RS-485 address */
    /* PC faults (pc.md §2.7 + §3): leak / config / pump / valve / meter / RS-485. */
    bool fault_leak;            /**< leak fault */
    bool fault_config_storage;  /**< configuration-storage fault */
    bool fault_pump;            /**< pump fault */
    bool fault_valve;           /**< valve fault */
    bool fault_water_meter;     /**< water-meter fault */
    bool fault_rs485;           /**< RS-485 fault */
    bool fault_flow;          /**< D11/D24: no-flow hydraulic fault */
    bool fault_pressure_diff; /**< D11: PRESS1/PRESS2 mutual difference > 5% span */
    /* Flow + pressure + pump resource state (D10/D24/D25/D26). */
    int32_t flow_ml_min;        /**< measured flow, millilitres per minute */
    bool flow_valid;            /**< true when flow_ml_min is valid */
    int64_t delivered_ml;       /**< cumulative delivered volume, millilitres */
    int32_t pressure_in_pa;     /**< inlet pressure, pascals */
    int32_t pressure_out_pa;    /**< outlet pressure, pascals */
    bool pressure_valid;        /**< true when pressure readings are valid */
    uint8_t active_pump;     /**< active pump selection (0 auto, 1 main, 2 reserve) */
    uint32_t pump_cycles;       /**< pump activation count */
    uint32_t pump_runtime_s;    /**< cumulative pump runtime, seconds */
} irr_wc_pc_t;

/**
 * @brief Flat VC entry for the aggregate `/network` view (all PCs' lines).
 */
typedef struct {
    uint8_t id;         /**< VC id within its line (1..30) */
    uint8_t pc_id;      /**< owning PC (1..IRR_WC_MAX_PCS) */
    uint8_t line_id;    /**< owning line (1..IRR_WC_MAX_LINES) */
    char serial[16];        /**< VC serial number */
    bool online;            /**< true when the VC is online */
    bool open;              /**< true when the VC valve is open */
    uint8_t address;        /**< RS-485 address */
    int64_t light_lux;      /**< light reading, lux */
    int64_t temp_mc;        /**< temperature reading, millidegrees Celsius */
    int64_t moisture_pct;   /**< moisture reading, percent */
    int64_t pressure_pa;    /**< pressure reading, pascals */
    bool light_valid;       /**< true when light_lux is valid */
    bool temp_valid;        /**< true when temp_mc is valid */
    bool moisture_valid;    /**< true when moisture_pct is valid */
    bool pressure_valid;    /**< true when pressure_pa is valid */
    bool fault_valve;             /**< valve fault */
    bool fault_pressure_sensor;   /**< pressure-sensor fault */
    bool fault_temp_sensor;       /**< temperature-sensor fault */
    bool fault_light_sensor;      /**< light-sensor fault */
    bool fault_moisture_sensor;   /**< moisture-sensor fault */
    bool fault_moisture_timeout;  /**< moisture dose exceeded max_duration */
} irr_wc_net_vc_t;

/**
 * @brief Projected WC topology and bus health.
 *
 * Holds WC faults, RS-485 exchange statistics, the discovered PC list and the
 * per-line/VC tree including a flat aggregate VC view.
 */
typedef struct {
    bool configured;            /**< true when the topology is configured */
    bool wc_fault_rs485;        /**< WC RS-485 fault */
    bool wc_fault_config_flash; /**< WC configuration-flash fault */
    bool wc_fault_oled;         /**< WC OLED fault */
    bool wc_fault_buzzer;       /**< WC buzzer fault */
    /* Exchange statistics (system.md §5), accumulated by the RS-485 model. */
    uint32_t crc_errors;        /**< CRC error count */
    uint32_t retries;           /**< retry count */
    int64_t last_valid_response_age_us; /**< -1 = no valid response yet */
    uint8_t pc_count;           /**< number of entries in pcs */
    irr_wc_pc_t pcs[IRR_WC_MAX_PCS]; /**< discovered PCs */
    uint8_t line_count;         /**< number of entries in lines */
    struct {
        uint8_t id;             /**< line id */
        uint8_t network_type;   /**< IRR_WC_NET_* */
        uint8_t vc_count;       /**< number of entries in vcs */
        irr_wc_vc_t vcs[IRR_WC_MAX_VCS_PER_LINE]; /**< VCs on this line */
    } lines[IRR_WC_MAX_LINES];  /**< per-line VC tree */
    uint8_t net_vc_count;       /**< number of entries in net_vcs */
    irr_wc_net_vc_t net_vcs[IRR_WC_MAX_VCS]; /**< flat aggregate VC list */
} irr_wc_topology_t;

/**
 * @brief Zone-mutation command forwarded from the product UI to the world model (D4).
 *
 * op selects the mutation; serial/kind/ids are the targets.
 */
typedef struct {
    uint8_t op;          /**< IRR_WC_ZONE_* */
    uint8_t pc_id;       /**< PC id, 1-based */
    uint8_t line_id;     /**< line id, 1-based */
    uint8_t vc_id;       /**< VC id, 1-based (remove/replace/reassign) */
    char serial[16];     /**< replace/reassign target serial */
    uint8_t kind;        /**< retype: new network type (IRR_WC_NET_*) */
} irr_wc_zone_cmd_t;

/**
 * @brief Zone command: add a zone.
 */
#define IRR_WC_ZONE_ADD 0u
/**
 * @brief Zone command: remove a zone.
 */
#define IRR_WC_ZONE_REMOVE 1u
/**
 * @brief Zone command: change a line's network type.
 */
#define IRR_WC_ZONE_RETYPE 2u
/**
 * @brief Zone command: replace a VC by serial.
 */
#define IRR_WC_ZONE_VC_REPLACE 3u
/**
 * @brief Zone command: reassign a VC.
 */
#define IRR_WC_ZONE_VC_REASSIGN 4u

/* Manual watering command forwarded to the host WateringLoop supervisor (D3). */
/**
 * @brief Manual watering command: start.
 */
#define IRR_WC_WATER_START 0u
/**
 * @brief Manual watering command: stop.
 */
#define IRR_WC_WATER_STOP 1u
/**
 * @brief Manual watering command: abort.
 */
#define IRR_WC_WATER_ABORT 2u

/* Per-device/sensor telemetry history (D7): the sim keeps a rolling ring of
 * recent per-VC sensor readings and buckets them on demand. */
/**
 * @brief Number of buckets in a per-device sensor history.
 */
#define IRR_WC_SENSOR_BUCKETS 64u

/**
 * @brief One aggregated per-device sensor history bucket.
 */
typedef struct {
    int64_t bucket_start_epoch; /**< bucket start, epoch seconds */
    uint32_t count;             /**< number of samples in the bucket */
    int64_t sum;                /**< sum of sample values */
    int32_t min;                /**< minimum sample value */
    int32_t max;                /**< maximum sample value */
    int32_t mean;               /**< mean sample value */
    bool has_data;              /**< true when the bucket contains samples */
} irr_wc_sensor_bucket_t;

/**
 * @brief Rolling per-device sensor history, bucketed on demand.
 */
typedef struct {
    uint32_t bucket_sec;    /**< bucket width, seconds */
    uint32_t count;         /**< number of populated buckets */
    irr_wc_sensor_bucket_t buckets[IRR_WC_SENSOR_BUCKETS]; /**< bucket storage */
    uint32_t retained;      /**< matching samples retained in the source ring */
    uint32_t capacity;      /**< source ring capacity; 0 means no counters */
    bool ring_exhausted;    /**< source ring wrapped/evicted samples */
    /* Optional catalog identity for the matched series (WUI-22 multi-series).
     * Empty means the source cannot classify this device/sensor pair; the
     * endpoint then reports a typed null rather than inventing a name or unit.
     * Values are copied into the response before the callback returns. */
    char parameter[32];     /**< catalog parameter name, empty when unknown */
    char unit[24];          /**< canonical unit token, empty when unknown */
} irr_wc_sensor_history_t;

/* Watering-loop run state surfaced to the product UI (host-only). */
/**
 * @brief Maximum entries in the host watering plan.
 */
#define IRR_WC_WATERING_PLAN_MAX 36u
/**
 * @brief One entry of the host watering plan.
 */
typedef struct {
    int32_t destination;    /**< destination identifier */
    uint32_t vc_serial;     /**< target VC serial */
    uint8_t recur_kind;     /**< irr_recur_kind_t */
    uint8_t day_of_month;   /**< MONTHLY only */
} irr_wc_watering_plan_entry_t;

/**
 * @brief Watering-loop run state surfaced to the product UI (host-only).
 */
typedef struct {
    bool active;                /**< true while watering is active */
    uint64_t accounted_ul;      /**< accounted volume, microlitres */
    uint32_t entries;           /**< number of plan entries */
    uint32_t schedules_claimed; /**< schedules claimed count */
    uint32_t doses_released;    /**< doses released count */
    bool plan_overflow;  /**< some watering entries were rejected (plan full) */
    uint8_t plan_count;         /**< number of entries in plan */
    irr_wc_watering_plan_entry_t plan[IRR_WC_WATERING_PLAN_MAX]; /**< plan entries */
    bool config_pending; /**< requested configuration is not the effective plan */
    bool config_unsupported; /**< requested topology cannot be represented safely */
} irr_wc_watering_status_t;

/**
 * @brief WC-local watering configuration used to feed the host-only WateringLoop.
 */
typedef struct {
    uint8_t period;       /**< IRR_WC_PERIOD_* */
    char start_time[6];   /**< "HH:MM" */
    int32_t freq_times;         /**< watering times per period */
    int32_t freq_per_days;      /**< period length in days */
    int32_t portion_ml;         /**< portion volume, millilitres */
    bool moisture_enabled;      /**< enable the moisture campaign per line */
    int32_t humidity_target_pct; /**< wet target, 0..100 */
    int32_t max_duration_s;      /**< per-zone delivery timeout (D11), default 600 */
} irr_wc_watering_cfg_t;

/* Per-zone irrigation configuration (D9/D10/D12). The WC host model stores one
 * record per VC (kind VC) or per VC-less physical line (kind LINE). Host-only:
 * the simulator reads it to bind the real WateringLoop schedules, and the
 * durable backing persists it (S39). */
/**
 * @brief Zone kind: a single VC.
 */
#define IRR_WC_ZONE_KIND_VC 0u
/**
 * @brief Zone kind: a VC-less physical line.
 */
#define IRR_WC_ZONE_KIND_LINE 1u
/**
 * @brief Zone irrigation mode: volume-based.
 */
#define IRR_WC_ZONE_VOLUME 0u
/**
 * @brief Zone irrigation mode: moisture-based.
 */
#define IRR_WC_ZONE_MOISTURE 1u

/* Per-zone schedule period superset (D12). */
/**
 * @brief Schedule period: morning.
 */
#define IRR_WC_SCHED_MORNING 0u
/**
 * @brief Schedule period: day.
 */
#define IRR_WC_SCHED_DAY 1u
/**
 * @brief Schedule period: evening.
 */
#define IRR_WC_SCHED_EVENING 2u
/**
 * @brief Schedule period: night.
 */
#define IRR_WC_SCHED_NIGHT 3u
/**
 * @brief Schedule period: all day.
 */
#define IRR_WC_SCHED_ALLDAY 4u
/**
 * @brief Schedule period: specific time.
 */
#define IRR_WC_SCHED_SPECIFIC 5u

/**
 * @brief Interval basis: week.
 */
#define IRR_WC_BASIS_WEEK 0u
/**
 * @brief Interval basis: month.
 */
#define IRR_WC_BASIS_MONTH 1u

/**
 * @brief Per-zone irrigation configuration (D9/D10/D12).
 */
typedef struct {
    uint8_t kind;            /**< IRR_WC_ZONE_KIND_* */
    char vc_serial[16];      /**< kind=VC target serial */
    uint8_t pc_id;           /**< kind=LINE owner PC */
    uint8_t line_id;         /**< kind=LINE line id */
    uint8_t irrigation_mode; /**< IRR_WC_ZONE_VOLUME / IRR_WC_ZONE_MOISTURE */
    int32_t volume_ml;              /**< volume dose, millilitres */
    int32_t target_moisture_pct;    /**< moisture target, percent */
    int32_t max_duration_s;         /**< per-zone delivery timeout, seconds */
    uint8_t period;          /**< IRR_WC_SCHED_* */
    char start_time[6];      /**< "HH:MM" */
    uint8_t weekday_mask;    /**< bit0=Mon..bit6=Sun */
    uint8_t interval_days;   /**< 1..28 (WEEK: every-N-days, MONTH: day-of-month) */
    uint8_t interval_basis;  /**< IRR_WC_BASIS_* */
    bool explicit_schedule;  /**< false = seeded from the legacy global config */
    uint8_t network_type;    /**< IRR_WC_NET_* (line zones; VC zones inherit) */
} irr_wc_zone_cfg_t;

/**
 * @brief Copy the present zone records.
 *
 * Host-only accessor. Seeds the zone store from the legacy config first when it
 * is still empty.
 *
 * @param out  Destination array, or NULL to only count the zones.
 * @param cap  Capacity of @p out in entries.
 * @return     Number of present zones (which may exceed @p cap).
 */
size_t irr_wc_api_get_zones(irr_wc_zone_cfg_t *out, size_t cap);

/**
 * @brief Optional host-only "world source" seam.
 *
 * When registered, the WC host model's physical/observed fields are projected
 * from an external model (the simulator) and pump/valve mutations are forwarded
 * to it. Every callback is optional; with no source registered the WC stubs are
 * byte-for-byte unchanged.
 */
typedef struct {
    void (*read)(irr_wc_world_t *out);                  /**< fill projected world state */
    bool (*set_pump)(bool run);                         /**< set pump run state */
    bool (*set_valve)(uint8_t valve_id, bool open);     /**< set one valve state */
    void (*read_topology)(irr_wc_topology_t *out);      /**< fill network/VC topology */
    void (*read_watering_status)(irr_wc_watering_status_t *out); /**< fill watering status */
    /* Phase 2 additions (all optional; NULL = unsupported). */
    bool (*set_power)(uint8_t line, bool on);          /**< 0 = PWR1, 1 = PWR2 */
    bool (*poweroff)(void);                            /**< ready-for-power-off */
    bool (*set_pump_select)(uint8_t select);           /**< 0 auto,1 main,2 reserve */
    bool (*reset_stats)(uint32_t scope);               /**< 0 pumps,1 valves,2 diagnostics,3 all */
    bool (*watering_cmd)(uint8_t op, uint32_t serial, uint64_t volume_ul); /**< manual watering command */
    bool (*zone_cmd)(const irr_wc_zone_cmd_t *cmd);     /**< forward a zone mutation */
    /* Per-device/sensor history (D7). Optional; NULL = no per-device history. */
    void (*read_sensor_history)(const char *device, const char *sensor,
                                int64_t start, int64_t end, uint32_t bucket_sec,
                                irr_wc_sensor_history_t *out); /**< fill per-device sensor history */
    /* Durable informational fault acknowledgements (WUI-24). Optional; NULL
     * means unsupported (endpoints return 503, observation is skipped).
     * ack returns OK only after the owner's store durably appended the record.
     * list/get are pure reads. prune is the /network observation hook: the WC
     * API calls it with the keys that must be retained, derived only from valid
     * online evidence, and ignores failures so the projection never changes. */
    irr_operation_store_status_t (*fault_ack)(uint8_t source, uint32_t serial,
        const char *code, size_t code_len); /**< durably acknowledge one fault */
    irr_operation_store_status_t (*fault_ack_list)(irr_operation_fault_ack_t *out,
        size_t cap, size_t *out_count); /**< copy the bounded ack table */
    irr_operation_store_status_t (*fault_ack_prune)(
        const irr_operation_fault_key_t *retain, size_t count); /**< clear unobserved acks */
    /* Canonical timeline events (WUI-20 first slice). Optional; NULL means no
     * event emission/listing. emit is called after a successful /network
     * projection with only known-online valid fault keys, in the same place
     * acks are pruned; failures never alter or fail the projection. list is a
     * pure bounded read for GET /api/v1/history/events. */
    irr_operation_store_status_t (*fault_events)(
        const irr_operation_fault_key_t *observed, size_t count); /**< emit transitions */
    irr_operation_store_status_t (*fault_event_list)(bool have_cursor,
        uint64_t cursor, size_t limit, irr_operation_store_event_t *out,
        size_t cap, size_t *out_count, uint64_t *out_next_cursor,
        size_t *out_retained, bool *out_truncated); /**< list retained events */
    /* Operator-entered per-sensor soil calibration (WUI-13 first slice).
     * Optional; NULL means unsupported (endpoints return 503). capture is
     * called with the owner's current monotonic instant and returns OK after a
     * durable append or DUPLICATE for an identical record; list/get are pure.
     * Capture requires soil_sensor_known to confirm the exact serial before
     * any append; otherwise it fails closed without touching the table. */
    irr_operation_store_status_t (*soil_calibration_capture)(
        uint32_t sensor_serial, uint16_t dry_permille, uint16_t wet_permille,
        uint16_t gain_permille, int32_t offset_permille,
        irr_operation_calibration_t *out, bool *unchanged); /**< durably capture */
    irr_operation_store_status_t (*soil_calibration_list)(
        irr_operation_calibration_t *out, size_t cap,
        size_t *out_count); /**< copy the bounded calibration table */
    /* Read-only own-sensor qualification. Optional; when NULL the capture
     * endpoint fails closed with 503. Returns true only for an exact nonzero
     * serial of a soil sensor known to the world source; no calibration values
     * are supplied here. */
    bool (*soil_sensor_known)(void *ctx, uint32_t serial);
    void *soil_sensor_ctx; /**< context passed to soil_sensor_known */
} irr_wc_world_source_t;

/**
 * @brief Register (or clear, with NULL) the world source.
 *
 * Host-only; never called on a target image.
 *
 * @param source  Source callbacks, or NULL to clear the registration.
 */
void irr_wc_api_set_world_source(const irr_wc_world_source_t *source);

/** Borrowed owner-thread read port. The callback snapshots the owner's clock at
 * its current monotonic instant, including persistence fences; it never syncs
 * or supplies a fallback clock. Context lifetime belongs to the caller. */
typedef struct {
    void *ctx;
    bool (*snapshot)(void *ctx, irr_clock_snapshot_t *out);
} irr_wc_clock_source_t;

/** Copy a complete port atomically; reject incomplete ports without changing
 * the previous source. NULL detaches before owner teardown. */
bool irr_wc_api_set_clock_source(const irr_wc_clock_source_t *source);
/** Read fresh owner evidence. Missing/failed sources clear out and return false;
 * an expired or unsynced snapshot is available evidence with valid=false. */
bool irr_wc_api_read_clock(irr_clock_snapshot_t *out);

/**
 * @brief Copy the WC-local watering configuration for the sim's WateringLoop.
 *
 * Host-only accessor. Never called on a target image.
 *
 * @param out  Destination configuration.
 */
void irr_wc_api_get_watering_cfg(irr_wc_watering_cfg_t *out);

/**
 * @brief Initialize the WC API singleton (role WC_CCU).
 */
void irr_wc_api_init(void);

/**
 * @brief Append a telemetry sample (host test/demo seeding).
 *
 * @param ts_epoch  Sample timestamp, epoch seconds.
 * @param value     Sample value.
 * @param flags     IRR_HISTORY_FLAG_* flags.
 */
void irr_wc_api_append_telemetry(int64_t ts_epoch, int32_t value, uint8_t flags);

/**
 * @brief Append a watering-operation record (measured volume in ml).
 *
 * Appends to the watering history channel (host test/demo seeding and delivery
 * completion).
 *
 * @param ts_epoch  Record timestamp, epoch seconds.
 * @param value_ml  Measured volume, millilitres.
 * @param flags     IRR_HISTORY_FLAG_* flags.
 */
void irr_wc_api_append_watering(int64_t ts_epoch, int32_t value_ml, uint8_t flags);

/**
 * @brief Load the long-term SD history from a backing file.
 *
 * Host-only (S39): attach a backing file and load it.
 *
 * @param path  Backing-file path.
 * @return      0 on success, 1 when the file does not exist, -1 on error.
 */
int irr_wc_api_sd_load(const char *path);
/**
 * @brief Save the long-term SD history to a backing file.
 *
 * Host-only (S39): attach a backing file and save it.
 *
 * @param path  Backing-file path.
 * @return      0 on success, -1 on I/O/size error.
 */
int irr_wc_api_sd_save(const char *path);

/**
 * @brief Load the durable backing from a file.
 *
 * Host-only persistence (S32): loads config slots + history + update stage.
 * Never called on a target image.
 *
 * @param path  Backing-file path.
 * @return      0 on success, 1 when no file exists, -1 on I/O/size error.
 */
int irr_wc_api_persist_load(const char *path);
/**
 * @brief Save the durable backing to a file.
 *
 * Host-only persistence (S32): saves config slots + history + update stage.
 * Never called on a target image.
 *
 * @param path  Backing-file path.
 * @return      0 on success, -1 on I/O/size error.
 */
int irr_wc_api_persist_save(const char *path);

/** Synchronous host snapshot barrier. Return zero only after durable publication.
 * The borrowed image includes the candidate network slot, but public credentials
 * and revision still describe the old state. Any error is treated as ambiguous.
 * Register after loading host persistence; NULL rejects writes unless ephemeral
 * is explicitly true. Registration cannot clear an uncertain-commit fence.
 * This is host snapshot durability, not target durability or boot authority. */
typedef int (*irr_wc_network_commit_fn)(void *ctx, const uint8_t *image, uint32_t size);
void irr_wc_api_set_network_persistence(irr_wc_network_commit_fn commit, void *ctx,
                                        bool ephemeral);

/**
 * @brief Get the fixed route table for the WC HTTP service.
 *
 * @param count  Receives the number of routes in the returned table.
 * @return       Pointer to the static route table.
 */
const irr_http_route_t *irr_wc_api_routes(size_t *count);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_WC_API_WC_API_H */
