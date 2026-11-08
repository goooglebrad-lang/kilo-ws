/**
 * @file wire_budget.c
 * @brief Implementation of the wire-budget calculation (see wire_budget.h).
 *
 * @req COM-T-011
 */

#include "shared/comm/wire_budget.h"

/** @brief Compute derived latency, discovery, poll and lease bounds. */
void irr_wire_budget_compute(const irr_wire_budget_input_t *in,
                             irr_wire_budget_t *out)
{
    uint32_t baud = in->baud == 0u ? 1u : in->baud;
    uint32_t bits = in->bits_per_byte == 0u ? 10u : in->bits_per_byte;

    /* byte_time_us = bits * 1e6 / baud. */
    out->byte_time_us = (bits * 1000000u) / baud;
    if (out->byte_time_us == 0u) {
        out->byte_time_us = 1u;
    }

    out->frame_max_us = in->frame_max_bytes * out->byte_time_us;

    /* Bit-search discovery: 2 slots per bit per device (probe + response). */
    uint32_t search_slots = 2u * 32u * (uint32_t)in->vc_count;
    out->discovery_scan_us = search_slots * out->byte_time_us;

    /* Full poll: one request + one response per VC, worst-case frame each. */
    out->poll_cycle_us = (uint32_t)in->vc_count * 2u * out->frame_max_us;

    /* Active operations reserve one command + one ack per VC. */
    out->active_cycle_us = (uint32_t)in->vc_count * 2u * in->active_frame_bytes *
                           out->byte_time_us;

    /* Lease must cover discovery + full poll + active window + margin. */
    out->lease_us = out->discovery_scan_us + out->poll_cycle_us +
                    out->active_cycle_us;

    /* Utilization of the active window against the lease, permille. */
    uint64_t lease = out->lease_us == 0u ? 1u : out->lease_us;
    out->utilization_permille =
        (uint32_t)(((uint64_t)out->active_cycle_us * 1000u) / lease);
    if (out->utilization_permille > 1000u) {
        out->utilization_permille = 1000u;
    }
}
