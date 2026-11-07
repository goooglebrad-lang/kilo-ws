#ifndef IRR_SHARED_DATA_CONFIG_SERVICE_H
#define IRR_SHARED_DATA_CONFIG_SERVICE_H

#include <stdbool.h>
#include <stdint.h>
#include "shared/control/journal.h"
#include "shared/control/moisture.h"
#include "shared/control/scheduler.h"
#include "shared/control/zone.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Single-threaded owner, exclusive stable byte-erasable region. No format,
 * migration, compaction, rollover, anti-rollback, or automatic arming. */
#define IRR_CONFIG_SERVICE_MAX_ZONES 32u
#define IRR_CONFIG_SERVICE_PAYLOAD_SIZE 121u
#define IRR_CONFIG_SERVICE_RECORD_SIZE \
    (IRR_JOURNAL_HEADER_SIZE + IRR_CONFIG_SERVICE_PAYLOAD_SIZE + IRR_JOURNAL_CRC_SIZE)

/* Schema 1, explicit little endian: 0 schema, 1 update/delete, 2 policy,
 * 3 dose basis, 4 plants, 5 network, 6 outlet, 7 reserved zero;
 * 8 stable ID u64, 16 revision u64, 24/28/32 PC/VC/soil serial u32;
 * 36 unscaled dose u64; 44 recurrence (17 bytes); 61 moisture limits
 * (44 bytes, derived total dose omitted); 105 runtime i64, 113 volume ceiling
 * u64. Journal framing makes 136 bytes. Tombstones retain ID/revision and zero
 * other fields. Caller-owned regions need schema migration before reinterpretation. */

typedef enum { IRR_CONFIG_OFF = 0, IRR_CONFIG_SCHEDULE = 1, IRR_CONFIG_MOISTURE = 2 } irr_config_policy_t;
typedef enum { IRR_CONFIG_PER_ZONE = 0, IRR_CONFIG_PER_PLANT = 1 } irr_config_basis_t;

typedef struct {
    uint64_t id; /* zero requests allocation */
    uint32_t pc_serial, vc_serial, soil_serial;
    uint8_t outlet, plant_count;
    irr_network_type_t network;
    irr_config_policy_t policy;
    irr_config_basis_t basis;
    uint64_t dose_ul; /* per zone or per plant, according to basis */
    irr_recurrence_t recurrence;
    irr_moisture_config_t moisture; /* input dose_ul ignored; derived total on output */
    irr_time_us max_runtime_us;
    uint64_t volume_limit_ul; /* configured ceiling, not an actuation permit */
} irr_config_zone_t;

typedef enum {
    IRR_CONFIG_OK = 0, IRR_CONFIG_INVALID, IRR_CONFIG_NOT_READY,
    IRR_CONFIG_STALE, IRR_CONFIG_NOT_FOUND, IRR_CONFIG_CAPACITY,
    IRR_CONFIG_EXHAUSTED, IRR_CONFIG_BUSY, IRR_CONFIG_FULL, IRR_CONFIG_IO
} irr_config_status_t;

/* validate checks current commissioning/capabilities/topology, including
 * supported physical shape and caller-owned binding constraints. Recovery calls it only on final
 * live states, never historical bindings. prepare must return true only after
 * the affected old/new scope is disarmed; NULL denotes creation/deletion.
 * Duplicate VC bindings, overlapping whole-outlet/VC zones and inconsistent
 * network shapes on one outlet are also rejected by the service. Neither
 * callback may reenter the service. */
typedef bool (*irr_config_validate_fn)(void *ctx, const irr_config_zone_t *zone);
typedef bool (*irr_config_prepare_fn)(void *ctx, const irr_config_zone_t *old_zone,
                                      const irr_config_zone_t *new_zone);

typedef struct {
    uint64_t revision, highwater;
    uint32_t count;
    bool valid; /* snapshot represents a successfully recovered/committed state */
    bool ready; /* false means snapshot is not authority */
    bool armed; /* always false: arming is exclusively an owner decision */
    irr_config_zone_t zones[IRR_CONFIG_SERVICE_MAX_ZONES];
} irr_config_snapshot_t;

typedef struct {
    irr_journal_t journal;
    irr_config_snapshot_t snapshot;
    irr_config_validate_fn validate;
    irr_config_prepare_fn prepare;
    void *ctx;
} irr_config_service_t;

void irr_config_service_init(irr_config_service_t *s, irr_media_t *media,
                             uint32_t base, uint32_t size,
                             irr_config_validate_fn validate,
                             irr_config_prepare_fn prepare, void *ctx);
/* Explicit caller-owned staging avoids a large implicit recovery stack frame.
 * Staging must not alias s->snapshot and is scratch, not published authority. */
irr_config_status_t irr_config_service_recover(irr_config_service_t *s,
                                               irr_config_snapshot_t *staging);
/* Copy remains available after an ambiguous write, but ready is false. */
bool irr_config_service_snapshot(const irr_config_service_t *s, irr_config_snapshot_t *out);
/* CAS is mandatory on every mutation. Nonzero IDs update an existing zone;
 * zero allocates a fresh ID. Outputs are unchanged on failure. Selected
 * policies require recurrence, finite positive runtime within its window,
 * and a finite volume ceiling covering the scaled dose. This is not a lease or
 * PC grant. OFF ignores dose and timing.
 * MOISTURE additionally requires the moisture core's limits and a soil serial.
 * Identical effective updates do not prepare, append, or advance revision. */
irr_config_status_t irr_config_service_upsert(irr_config_service_t *s,
    const irr_config_zone_t *zone, uint64_t expected_revision,
    uint64_t *out_id, uint64_t *out_revision);
irr_config_status_t irr_config_service_delete(irr_config_service_t *s,
    uint64_t id, uint64_t expected_revision, uint64_t *out_revision);

#ifdef __cplusplus
}
#endif
#endif
