#ifndef IRR_SHARED_COMM_WIRE_BUDGET_H
#define IRR_SHARED_COMM_WIRE_BUDGET_H

/**
 * @file wire_budget.h
 * @brief Wire budget: turns baud, topology and frame sizes into a documented
 *        latency and lease bound, not just a baud figure.
 *
 * @req COM-T-011
 *
 * All times are integer microseconds. During active operations, control and
 * lease frames are prioritized over bulk telemetry; the utilization ratio is
 * expressed against the reserved active-operation window.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Inputs for a wire-budget computation. */
typedef struct {
    uint32_t baud;               /**< Line rate, e.g. 115200. */
    uint32_t bits_per_byte;      /**< Bits per byte, 10 for 8N1. */
    uint8_t vc_count;            /**< Valve controllers on the bus, 1..32. */
    uint32_t frame_max_bytes;    /**< Worst-case link frame size. */
    uint32_t active_frame_bytes; /**< Control/lease frame size. */
} irr_wire_budget_input_t;

/** @brief Derived wire-budget bounds. */
typedef struct {
    uint32_t byte_time_us;         /**< Air time of one byte. */
    uint32_t frame_max_us;         /**< Worst-case frame air time. */
    uint32_t discovery_scan_us;    /**< Full bit-search discovery time. */
    uint32_t poll_cycle_us;        /**< Request+response for every VC, worst case. */
    uint32_t active_cycle_us;      /**< Prioritized active-operation frames. */
    uint32_t lease_us;             /**< Recommended lease bound. */
    uint32_t utilization_permille; /**< Active-window utilization, 0..1000. */
} irr_wire_budget_t;

/**
 * @brief Compute derived latency and lease bounds.
 * @param in   Inputs.
 * @param out  Receives the derived budget.
 */
void irr_wire_budget_compute(const irr_wire_budget_input_t *in,
                             irr_wire_budget_t *out);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_WIRE_BUDGET_H */
