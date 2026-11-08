#ifndef IRR_SHARED_COMM_STREAM_PARSER_H
#define IRR_SHARED_COMM_STREAM_PARSER_H

/**
 * @file stream_parser.h
 * @brief Incremental byte-stream framer for the link layer.
 *
 * @req COM-T-007
 * @req COM-T-008
 *
 * Link frames carry no length field, so the inter-frame idle gap is the only
 * reliable delimiter. The parser accumulates bytes; when the wire has been idle
 * for @c idle_limit consecutive ticks, the buffered bytes are finalized into a
 * link frame (unpack + CRC) and emitted, or reported as an error and discarded
 * (resync). A byte arriving after the idle gap starts a fresh frame.
 */

#include <stddef.h>
#include <stdint.h>

#include "shared/comm/link.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Result of feeding/ticking the stream parser. */
typedef enum {
    IRR_STREAM_NONE = 0,  /**< Nothing complete yet. */
    IRR_STREAM_FRAME = 1, /**< A complete frame was decoded into @c out. */
    IRR_STREAM_ERROR = 2  /**< Malformed/oversized frame discarded (resync). */
} irr_stream_result_t;

/** @brief Incremental link-frame parser state. */
typedef struct {
    uint8_t buf[IRR_LINK_FRAME_MAX]; /**< Accumulated frame bytes. */
    size_t len;              /**< Bytes accumulated. */
    uint32_t idle;           /**< Consecutive ticks without a received byte. */
    uint32_t idle_limit;     /**< Gap that closes a frame, in ticks. */
    uint32_t overflows;      /**< Frames discarded for exceeding the buffer. */
    uint32_t errors;         /**< Frames discarded for CRC/length failure. */
} irr_stream_parser_t;

/**
 * @brief Initialise a stream parser.
 * @param p           Parser.
 * @param idle_limit  Idle gap in ticks that closes a frame.
 */
void irr_stream_parser_init(irr_stream_parser_t *p, uint32_t idle_limit);

/**
 * @brief Feed one received byte.
 * @param p    Parser.
 * @param b    Received byte.
 * @param out  Receives a completed frame.
 * @return     A completed frame/error, or @ref IRR_STREAM_NONE.
 */
irr_stream_result_t irr_stream_parser_feed(irr_stream_parser_t *p, uint8_t b,
                                           irr_link_frame_t *out);

/**
 * @brief Advance the idle timer (call once per beat when no byte arrived).
 *
 * Closes any partial frame once the idle gap elapses.
 *
 * @param p    Parser.
 * @param out  Receives a completed frame.
 * @return     A completed frame/error, or @ref IRR_STREAM_NONE.
 */
irr_stream_result_t irr_stream_parser_tick(irr_stream_parser_t *p,
                                           irr_link_frame_t *out);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_STREAM_PARSER_H */
