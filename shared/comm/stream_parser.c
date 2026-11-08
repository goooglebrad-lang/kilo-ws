/**
 * @file stream_parser.c
 * @brief Implementation of the idle-gap link-frame parser (see stream_parser.h).
 *
 * @req COM-T-007
 * @req COM-T-008
 */

#include "shared/comm/stream_parser.h"

#include <string.h>

/** @brief Initialise a stream parser (an idle limit of 0 becomes 1). */
void irr_stream_parser_init(irr_stream_parser_t *p, uint32_t idle_limit)
{
    memset(p, 0, sizeof(*p));
    p->idle_limit = (idle_limit == 0u) ? 1u : idle_limit;
}

/**
 * @brief Unpack and emit the buffered frame, or report a decode error.
 * @param p    Parser.
 * @param out  Receives the frame.
 * @return     FRAME, ERROR, or NONE when the buffer is empty.
 */
static irr_stream_result_t finalize(irr_stream_parser_t *p,
                                    irr_link_frame_t *out)
{
    irr_link_frame_t frame;
    irr_link_status_t st;

    if (p->len == 0u) {
        p->idle = 0u;
        return IRR_STREAM_NONE;
    }

    st = irr_link_frame_unpack(p->buf, p->len, &frame);
    p->len = 0u;
    p->idle = 0u;

    if (st != IRR_LINK_OK) {
        p->errors++;
        return IRR_STREAM_ERROR;
    }

    if (out != NULL) {
        *out = frame;
    }
    return IRR_STREAM_FRAME;
}

/** @brief Feed one received byte into the frame buffer. */
irr_stream_result_t irr_stream_parser_feed(irr_stream_parser_t *p, uint8_t b,
                                           irr_link_frame_t *out)
{
    /* A byte after a full idle gap begins a new frame: drop any stale partial. */
    if (p->idle >= p->idle_limit) {
        p->len = 0u;
    }
    p->idle = 0u;

    if (p->len >= sizeof(p->buf)) {
        p->len = 0u;
        p->overflows++;
        return IRR_STREAM_ERROR;
    }

    p->buf[p->len] = b;
    p->len++;
    (void)out;
    return IRR_STREAM_NONE;
}

/** @brief Advance the idle timer and close a partial frame after the gap. */
irr_stream_result_t irr_stream_parser_tick(irr_stream_parser_t *p,
                                           irr_link_frame_t *out)
{
    if (p->idle < p->idle_limit) {
        p->idle++;
    }
    if (p->idle >= p->idle_limit && p->len != 0u) {
        return finalize(p, out);
    }
    return IRR_STREAM_NONE;
}
