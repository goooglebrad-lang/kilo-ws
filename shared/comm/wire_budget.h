#ifndef IRR_SHARED_COMM_WIRE_BUDGET_H
#define IRR_SHARED_COMM_WIRE_BUDGET_H

/*
 * Wire budget: turns baud, topology and frame sizes into a documented latency
 * and lease bound, not just a baud figure.
 *
 * All times are integer microseconds. During active operations, control and
 * lease frames are prioritized over bulk telemetry; the utilization ratio is
 * expressed against the reserved active-operation window.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t baud;              /* e.g. 115200 */
    uint32_t bits_per_byte;     /* 10 for 8N1 */
    uint8_t vc_count;           /* 1..32 */
    uint32_t frame_max_bytes;   /* worst-case link frame size */
    uint32_t active_frame_bytes; /* control/lease frame size */
} irr_wire_budget_input_t;

typedef struct {
    uint32_t byte_time_us;      /* air time of one byte */
    uint32_t frame_max_us;      /* worst-case frame air time */
    uint32_t discovery_scan_us; /* full bit-search discovery of vc_count devices */
    uint32_t poll_cycle_us;     /* request+response for every VC, worst case */
    uint32_t active_cycle_us;   /* prioritized active-operation frames */
    uint32_t lease_us;          /* recommended lease bound */
    uint32_t utilization_permille; /* active window utilization, 0..1000 */
} irr_wire_budget_t;

void irr_wire_budget_compute(const irr_wire_budget_input_t *in,
                             irr_wire_budget_t *out);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_WIRE_BUDGET_H */
