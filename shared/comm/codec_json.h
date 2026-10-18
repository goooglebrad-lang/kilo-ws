#ifndef IRR_SHARED_COMM_CODEC_JSON_H
#define IRR_SHARED_COMM_CODEC_JSON_H

/*
 * JSON codec for the shared message catalog.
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

typedef enum {
    IRR_JSON_OK = 0,
    IRR_JSON_ERR_OVERFLOW = 1,
    IRR_JSON_ERR_MALFORMED = 2,
    IRR_JSON_ERR_UNKNOWN_FIELD = 3,
    IRR_JSON_ERR_MISSING_FIELD = 4,
    IRR_JSON_ERR_BAD_TYPE = 5,
    IRR_JSON_ERR_NAN = 6,
    IRR_JSON_ERR_TRAILING = 7
} irr_json_status_t;

irr_json_status_t irr_msg_json_encode(const irr_msg_t *msg, char *buf,
                                      size_t buf_size, size_t *out_len);

irr_json_status_t irr_msg_json_decode(const char *json, size_t len, irr_msg_t *out);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_CODEC_JSON_H */
