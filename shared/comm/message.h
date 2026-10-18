#ifndef IRR_SHARED_COMM_MESSAGE_H
#define IRR_SHARED_COMM_MESSAGE_H

/*
 * Shared protocol message catalog (v1).
 *
 * S05 introduces the packed codec against a minimal two-type catalog to prove
 * round-trip and byte budgeting; the full command/telemetry catalog is defined
 * at S06 on top of this codec. All fields are fixed-width.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    IRR_MSG_PING = 0,
    IRR_MSG_TELEMETRY = 1,
    IRR_MSG_COUNT
} irr_msg_type_t;

typedef struct {
    uint32_t seq;
} irr_msg_ping_t;

typedef struct {
    uint32_t device_id;
    int32_t value;       /* scaled measurement */
    int32_t scale;       /* power-of-ten exponent */
    int64_t timestamp_us; /* monotonic microseconds */
    uint8_t quality;     /* irr_quality_t value */
} irr_msg_telemetry_t;

typedef struct {
    irr_msg_type_t type;
    union {
        irr_msg_ping_t ping;
        irr_msg_telemetry_t telemetry;
    } u;
} irr_msg_t;

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_MESSAGE_H */
