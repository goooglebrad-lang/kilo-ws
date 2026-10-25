#ifndef IRR_SHARED_COMM_STREAM_PARSER_H
#define IRR_SHARED_COMM_STREAM_PARSER_H

/*
 * Incremental byte-stream framer for the link layer.
 *
 * Link frames carry no length field, so the inter-frame idle gap is the only
 * reliable delimiter. The parser accumulates bytes; when the wire has been
 * idle for `idle_limit` consecutive ticks, the buffered bytes are finalized
 * into a link frame (unpack + CRC) and emitted, or reported as an error and
 * discarded (resync). A byte arriving after the idle gap starts a fresh frame.
 */

#include <stddef.h>
#include <stdint.h>

#include "shared/comm/link.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    IRR_STREAM_NONE = 0,   /* nothing complete yet */
    IRR_STREAM_FRAME = 1,  /* a complete frame was decoded into *out */
    IRR_STREAM_ERROR = 2   /* malformed/oversized frame discarded (resync) */
} irr_stream_result_t;

typedef struct {
    uint8_t buf[IRR_LINK_FRAME_MAX];
    size_t len;
    uint32_t idle;        /* consecutive ticks without a received byte */
    uint32_t idle_limit;  /* gap (in ticks) that closes a frame */
    uint32_t overflows;   /* frames discarded for exceeding the buffer */
    uint32_t errors;      /* frames discarded for CRC/length failure */
} irr_stream_parser_t;

void irr_stream_parser_init(irr_stream_parser_t *p, uint32_t idle_limit);

/* Feed one received byte. Returns a completed frame/error, or NONE. */
irr_stream_result_t irr_stream_parser_feed(irr_stream_parser_t *p, uint8_t b,
                                           irr_link_frame_t *out);

/* Advance the idle timer (call once per beat when no byte arrived). Closes any
 * partial frame once the idle gap elapses. */
irr_stream_result_t irr_stream_parser_tick(irr_stream_parser_t *p,
                                           irr_link_frame_t *out);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_STREAM_PARSER_H */
