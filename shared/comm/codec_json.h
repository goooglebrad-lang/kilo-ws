#ifndef IRR_SHARED_COMM_CODEC_JSON_H
#define IRR_SHARED_COMM_CODEC_JSON_H

/**
 * @file codec_json.h
 * @brief JSON codec for the shared message catalog.
 *
 * @req COM-T-006
 *
 * JSON is used for golden test vectors and host-side tooling; the MCU uses the
 * packed binary codec. The decoder is strict: unknown fields, missing fields,
 * malformed documents, trailing content and NaN/Infinity values are rejected.
 */

#include <stddef.h>

#include "shared/comm/message.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief JSON codec result codes. */
typedef enum {
    IRR_JSON_OK = 0,              /**< Success. */
    IRR_JSON_ERR_OVERFLOW = 1,    /**< Output buffer too small. */
    IRR_JSON_ERR_MALFORMED = 2,   /**< Malformed JSON document. */
    IRR_JSON_ERR_UNKNOWN_FIELD = 3, /**< Unknown field present. */
    IRR_JSON_ERR_MISSING_FIELD = 4, /**< Required field missing. */
    IRR_JSON_ERR_BAD_TYPE = 5,    /**< Field has the wrong JSON type. */
    IRR_JSON_ERR_NAN = 6,         /**< NaN/Infinity value present. */
    IRR_JSON_ERR_TRAILING = 7     /**< Trailing content after the document. */
} irr_json_status_t;

/**
 * @brief Encode a message as a JSON document.
 * @param msg       Message.
 * @param buf       Destination buffer.
 * @param buf_size  Destination capacity.
 * @param out_len   Receives the encoded length (excluding terminator).
 * @return          @ref IRR_JSON_OK or an error.
 */
irr_json_status_t irr_msg_json_encode(const irr_msg_t *msg, char *buf,
                                      size_t buf_size, size_t *out_len);

/**
 * @brief Decode a strict JSON document into a message.
 * @param json  Document bytes (need not be NUL-terminated).
 * @param len   Document length.
 * @param out   Receives the decoded message.
 * @return      @ref IRR_JSON_OK or an error.
 */
irr_json_status_t irr_msg_json_decode(const char *json, size_t len, irr_msg_t *out);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_CODEC_JSON_H */
