#ifndef IRR_SHARED_COMM_LINK_H
#define IRR_SHARED_COMM_LINK_H

/**
 * @file link.h
 * @brief Link layer: addressing, sessions, sequencing and a per-link
 *        supervisor.
 *
 * @req COM-T-005
 *
 * Wire frame layout (little-endian):
 * - [0] dst address (u8)
 * - [1] src address (u8)
 * - [2..3] session (u16 LE)
 * - [4..5] sequence (u16 LE)
 * - [6..N] payload (a packed irr_msg_t from irr_msg_pack)
 * - [N+1..] CRC-24 over bytes [0..N], big-endian, 3 bytes
 *
 * The codec's own CRC-24 is retained inside the payload; the link CRC protects
 * the addressing/session/sequence header. The supervisor enforces one
 * outstanding request, bounded retries, terminal-command fencing, a bounded
 * response cache and idempotent lease renewal.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "shared/comm/codec.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Broadcast address. */
#define IRR_LINK_ADDR_BROADCAST 0xFFu
/** @brief Master address. */
#define IRR_LINK_ADDR_MASTER 0x00u
/** @brief Lowest downstream node address. */
#define IRR_LINK_ADDR_MIN 1u
/**
 * @brief Highest downstream node address.
 *
 * Covers 1 PC + 32 VCs (33 nodes), excluding the master (0x00) and broadcast
 * (0xFF) sentinels (F34).
 */
#define IRR_LINK_ADDR_MAX 33u

/** @brief Link header size: dst, src, session, sequence. */
#define IRR_LINK_HEADER_SIZE 6u
/** @brief Link CRC trailer size. */
#define IRR_LINK_CRC_SIZE 3u
/** @brief Maximum on-wire link frame size. */
#define IRR_LINK_FRAME_MAX (IRR_LINK_HEADER_SIZE + IRR_CODEC_MAX_SIZE + IRR_LINK_CRC_SIZE)

/** @brief Link address type. */
typedef uint8_t irr_link_addr_t;

/** @brief Link frame encode/decode result codes. */
typedef enum {
    IRR_LINK_OK = 0,             /**< Success. */
    IRR_LINK_ERR_SHORT = 1,      /**< Buffer shorter than the frame. */
    IRR_LINK_ERR_TRAILING = 2,   /**< Trailing bytes after the frame. */
    IRR_LINK_ERR_CRC = 3,        /**< CRC mismatch. */
    IRR_LINK_ERR_OVERFLOW = 4    /**< Output buffer too small. */
} irr_link_status_t;

/** @brief A decoded link frame. */
typedef struct {
    irr_link_addr_t dst;         /**< Destination address. */
    irr_link_addr_t src;         /**< Source address. */
    uint16_t session;            /**< Session identifier. */
    uint16_t seq;                /**< Sequence within the session. */
    uint8_t payload[IRR_CODEC_MAX_SIZE]; /**< Raw packed message payload. */
    uint8_t payload_len;         /**< Payload length. */
} irr_link_frame_t;

/**
 * @brief Total on-wire frame size for a payload length.
 * @param payload_len  Payload length.
 * @return             Header + payload + CRC size.
 */
size_t irr_link_frame_size(size_t payload_len);

/**
 * @brief Encode a link frame with its CRC.
 * @param f         Frame.
 * @param buf       Destination buffer.
 * @param buf_size  Destination capacity.
 * @param out_len   Receives the encoded length.
 * @return          @ref IRR_LINK_OK or an error.
 */
irr_link_status_t irr_link_frame_pack(const irr_link_frame_t *f, uint8_t *buf,
                                      size_t buf_size, size_t *out_len);

/**
 * @brief Decode a byte-exact link frame.
 *
 * The payload is returned raw; the caller decodes it with irr_msg_unpack.
 *
 * @param buf  Encoded frame.
 * @param len  Encoded length.
 * @param out  Receives the frame.
 * @return     @ref IRR_LINK_OK or an error.
 */
irr_link_status_t irr_link_frame_unpack(const uint8_t *buf, size_t len,
                                        irr_link_frame_t *out);

/**
 * @brief Test whether a frame is addressed to a node (or is a broadcast).
 * @param f     Frame.
 * @param addr  Node address.
 * @return      true when the frame is for @p addr.
 */
bool irr_link_frame_is_for(const irr_link_frame_t *f, irr_link_addr_t addr);

/* ---- supervisor ------------------------------------------------------- */

/** @brief Link supervisor state. */
typedef enum {
    IRR_LINK_IDLE = 0,  /**< No outstanding request. */
    IRR_LINK_WAITING,   /**< One outstanding non-terminal request. */
    IRR_LINK_FENCED     /**< Terminal command outstanding: traffic is fenced. */
} irr_link_state_t;

/** @brief Result of accepting a response. */
typedef enum {
    IRR_LINK_RX_ACCEPTED = 0, /**< New response accepted. */
    IRR_LINK_RX_STALE,        /**< Old-session response. */
    IRR_LINK_RX_DUPLICATE     /**< Already seen: one effect, no re-delivery. */
} irr_link_rx_result_t;

/** @brief Response cache depth. */
#define IRR_LINK_CACHE_DEPTH 4u

/** @brief One cached response token. */
typedef struct {
    uint16_t session; /**< Cached session. */
    uint16_t seq;     /**< Cached sequence. */
} irr_link_cache_entry_t;

/** @brief Per-link supervisor state. */
typedef struct {
    irr_link_state_t state; /**< Supervisor state. */
    uint16_t session;   /**< Current session; bumped on reboot/rekey. */
    uint16_t tx_seq;    /**< Next outgoing sequence. */
    uint16_t rx_last_session; /**< Last accepted response session. */
    uint16_t rx_last_seq;     /**< Last accepted response sequence. */
    bool rx_valid;      /**< A response has been accepted. */
    uint32_t retry_limit;   /**< Maximum retransmissions. */
    uint32_t retries_left;  /**< Remaining retransmissions. */
    uint32_t timeout_ticks; /**< Response timeout in ticks. */
    uint32_t elapsed;       /**< Ticks elapsed since the request. */

    irr_link_cache_entry_t cache[IRR_LINK_CACHE_DEPTH]; /**< Response cache. */
    uint8_t cache_count; /**< Cached entries. */
    uint8_t cache_head;  /**< Oldest cache entry. */

    uint32_t stats_retransmit; /**< Retransmissions sent. */
    uint32_t stats_duplicate;  /**< Duplicate responses suppressed. */
    uint32_t stats_stale;      /**< Stale responses discarded. */
    uint32_t stats_evict;      /**< Cache evictions. */
} irr_link_t;

/**
 * @brief Initialise a link supervisor.
 * @param l              Link state.
 * @param retry_limit    Maximum retransmissions.
 * @param timeout_ticks  Response timeout in ticks.
 */
void irr_link_init(irr_link_t *l, uint32_t retry_limit, uint32_t timeout_ticks);

/**
 * @brief Start a new session after reboot/rekey.
 *
 * Bumps the session and resets the sequence and response cache.
 *
 * @param l  Link state.
 */
void irr_link_new_session(irr_link_t *l);

/**
 * @brief Begin one outstanding request.
 * @param l         Link state.
 * @param terminal  true for a terminal command (fences further traffic).
 * @return          false when the link is busy or already fenced.
 */
bool irr_link_request(irr_link_t *l, bool terminal);

/**
 * @brief Advance time.
 * @param l  Link state.
 * @return   true when a retransmit is due.
 */
bool irr_link_tick(irr_link_t *l);

/**
 * @brief Feed an incoming response token.
 * @param l        Link state.
 * @param session  Response session.
 * @param seq      Response sequence.
 * @return         ACCEPTED, STALE or DUPLICATE.
 */
irr_link_rx_result_t irr_link_accept(irr_link_t *l, uint16_t session, uint16_t seq);

/* ---- idempotent lease renewal ----------------------------------------- */

/** @brief Idempotent lease-renewal state. */
typedef struct {
    uint16_t last_lease_id; /**< Last accepted lease ID. */
    bool have_lease;        /**< A lease has been accepted. */
    uint32_t renew_count;   /**< Genuine renewals accepted. */
    uint32_t duplicate_renew; /**< Duplicate renewals suppressed. */
} irr_lease_t;

/**
 * @brief Initialise lease-renewal state.
 * @param lease  Lease state.
 */
void irr_lease_init(irr_lease_t *lease);

/**
 * @brief Apply a lease renewal.
 * @param lease     Lease state.
 * @param lease_id  Renewal ID.
 * @return          true only for a genuine new renewal; duplicate IDs are a
 *                  no-op.
 */
bool irr_lease_renew(irr_lease_t *lease, uint16_t lease_id);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_LINK_H */
