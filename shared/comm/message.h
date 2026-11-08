#ifndef IRR_SHARED_COMM_MESSAGE_H
#define IRR_SHARED_COMM_MESSAGE_H

/**
 * @file message.h
 * @brief Shared protocol message catalog.
 *
 * @req COM-T-006
 *
 * S05 introduces the packed codec against a minimal two-type catalog to prove
 * round-trip and byte budgeting; the full command/telemetry catalog is defined
 * at S06 on top of this codec. All fields are fixed-width.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/operation.h"
#include "shared/control/quality.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Message types in the shared catalog. */
typedef enum {
    IRR_MSG_PING = 0,               /**< Ping. */
    IRR_MSG_TELEMETRY = 1,          /**< Telemetry sample. */
    IRR_MSG_HELLO = 2,              /**< Master broadcast discovery probe. */
    IRR_MSG_HELLO_ACK = 3,          /**< VC to master: serial. */
    IRR_MSG_OPEN = 4,               /**< Master to VC: open valve under a lease. */
    IRR_MSG_CLOSE = 5,              /**< Master to VC: close valve. */
    IRR_MSG_STATUS = 6,             /**< Master to VC: report valve state. */
    IRR_MSG_STATUS_ACK = 7,         /**< VC to master: valve state. */
    IRR_MSG_PC_START = 8,           /**< Master to PC: start a dose. */
    IRR_MSG_PC_STOP = 9,            /**< Master to PC: terminal stop. */
    IRR_MSG_PC_RENEW = 10,          /**< Master to PC: extend the permit. */
    IRR_MSG_PC_STATUS = 11,         /**< Master to PC: report delivery state. */
    IRR_MSG_PC_STATUS_ACK = 12,     /**< PC to master: delivery state. */
    IRR_MSG_SET_ADDRESS = 13,       /**< Master to node: rebind address. */
    IRR_MSG_SET_ADDRESS_ACK = 14,   /**< Node to master: address confirmed. */
    IRR_MSG_COUNT                   /**< Number of message types. */
} irr_msg_type_t;

/** @brief Device role carried in a HELLO_ACK so discovery can tell PC from VC. */
typedef enum {
    IRR_DEV_ROLE_VC = 0, /**< Valve controller. */
    IRR_DEV_ROLE_PC = 1  /**< Pressure controller. */
} irr_dev_role_t;

/** @brief Ping payload. */
typedef struct {
    uint32_t seq; /**< Ping sequence. */
} irr_msg_ping_t;

/** @brief Telemetry sample payload. */
typedef struct {
    uint32_t device_id;   /**< Reporting device. */
    int32_t value;        /**< Scaled measurement. */
    int32_t scale;        /**< Power-of-ten exponent. */
    int64_t timestamp_us; /**< Monotonic capture instant, microseconds. */
    uint8_t quality;      /**< irr_quality_t value. */
} irr_msg_telemetry_t;

/** @brief HELLO_ACK payload. */
typedef struct {
    uint32_t serial; /**< Device serial. */
    uint8_t role;    /**< irr_dev_role_t value. */
} irr_msg_hello_ack_t;

/** @brief Valve status response payload. */
typedef struct {
    bool open; /**< Valve is open. */
} irr_msg_status_ack_t;

/**
 * @brief PC delivery order (v2).
 *
 * Starts a dose on one outlet with a durable operation identity and relative
 * timeouts (the node derives absolute deadlines from its receipt instant).
 * Mirrors the fenced irr_pc_start_op contract.
 */
typedef struct {
    uint64_t operation_id; /**< Durable operation identity (0 = legacy, no fence). */
    uint8_t valve_index;   /**< Outlet 0..3. */
    uint64_t volume_ul;    /**< Target dose, microlitres. */
    uint32_t timeout_ms;   /**< Relative completion deadline, ms. */
    uint32_t permit_ms;    /**< Relative permit duration, ms. */
} irr_msg_pc_start_t;

/**
 * @brief Operation-scoped terminal stop (v2).
 *
 * A stale or mismatched ID must never affect a newer operation; there is no
 * wildcard target in ordinary STOP.
 */
typedef struct {
    uint64_t operation_id; /**< Operation to stop (0 = legacy operation). */
} irr_msg_pc_stop_t;

/**
 * @brief Operation-scoped permit renewal (v2).
 *
 * The duration is relative to the PC's receipt instant, never a cross-device
 * absolute timestamp, and the node clamps it to the original local run
 * deadline. @c renewal_seq identifies a distinct renewal transaction: a
 * retransmission with the same sequence must not extend the permit (GP-14), and
 * an older sequence is stale.
 */
typedef struct {
    uint64_t operation_id; /**< Operation whose permit is renewed. */
    uint32_t renewal_seq;  /**< Per-operation renewal sequence. */
    uint32_t permit_ms;    /**< Requested permit duration from receipt, ms. */
} irr_msg_pc_renew_t;

/** @brief PC delivery status payload. */
typedef struct {
    uint64_t operation_id; /**< Operation this status describes (0 = unknown). */
    uint8_t state;         /**< irr_pc_state_t value. */
    uint8_t fault;         /**< irr_pc_fault_t value. */
    uint8_t dose_complete; /**< Boolean completion flag. */
    uint64_t dose_ul;      /**< Measured dose, or unknown. */
    uint8_t dose_validity; /**< irr_validity_t; only VALID makes dose_ul usable. */
} irr_msg_pc_status_ack_t;

/** @brief Address rebind request payload. */
typedef struct {
    uint8_t address; /**< New bus address. */
} irr_msg_set_address_t;

/** @brief Address rebind confirmation payload. */
typedef struct {
    uint8_t address; /**< Confirmed address. */
} irr_msg_set_address_ack_t;

/** @brief A decoded protocol message (type tag plus payload union). */
typedef struct {
    irr_msg_type_t type; /**< Message type. */
    union {
        irr_msg_ping_t ping;               /**< PING payload. */
        irr_msg_telemetry_t telemetry;     /**< TELEMETRY payload. */
        irr_msg_hello_ack_t hello_ack;     /**< HELLO_ACK payload. */
        irr_msg_status_ack_t status_ack;   /**< STATUS_ACK payload. */
        irr_msg_pc_start_t pc_start;       /**< PC_START payload. */
        irr_msg_pc_stop_t pc_stop;         /**< PC_STOP payload. */
        irr_msg_pc_renew_t pc_renew;       /**< PC_RENEW payload. */
        irr_msg_pc_status_ack_t pc_status_ack; /**< PC_STATUS_ACK payload. */
        irr_msg_set_address_t set_address; /**< SET_ADDRESS payload. */
        irr_msg_set_address_ack_t set_address_ack; /**< SET_ADDRESS_ACK payload. */
    } u; /**< Type-specific payload. */
} irr_msg_t;

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_MESSAGE_H */
