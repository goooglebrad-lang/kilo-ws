#ifndef IRR_SHARED_COMM_MESSAGE_H
#define IRR_SHARED_COMM_MESSAGE_H

/*
 * Shared protocol message catalog (v1).
 *
 * S05 introduces the packed codec against a minimal two-type catalog to prove
 * round-trip and byte budgeting; the full command/telemetry catalog is defined
 * at S06 on top of this codec. All fields are fixed-width.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    IRR_MSG_PING = 0,
    IRR_MSG_TELEMETRY = 1,
    IRR_MSG_HELLO = 2,       /* master broadcast discovery probe (no payload) */
    IRR_MSG_HELLO_ACK = 3,   /* VC -> master: serial */
    IRR_MSG_OPEN = 4,        /* master -> VC: open valve under a lease (no payload) */
    IRR_MSG_CLOSE = 5,       /* master -> VC: close valve (no payload) */
    IRR_MSG_STATUS = 6,      /* master -> VC: report valve state (no payload) */
    IRR_MSG_STATUS_ACK = 7,  /* VC -> master: valve state */
    IRR_MSG_COUNT
} irr_msg_type_t;

/* Device role carried in a HELLO_ACK so discovery can tell a PC from a VC. */
typedef enum {
    IRR_DEV_ROLE_VC = 0,
    IRR_DEV_ROLE_PC = 1
} irr_dev_role_t;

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
    uint32_t serial;
    uint8_t role; /* irr_dev_role_t */
} irr_msg_hello_ack_t;

typedef struct {
    bool open;
} irr_msg_status_ack_t;

typedef struct {
    irr_msg_type_t type;
    union {
        irr_msg_ping_t ping;
        irr_msg_telemetry_t telemetry;
        irr_msg_hello_ack_t hello_ack;
        irr_msg_status_ack_t status_ack;
    } u;
} irr_msg_t;

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_MESSAGE_H */
