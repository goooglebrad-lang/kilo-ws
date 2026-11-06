#ifndef IRR_SHARED_COMM_LINK_H
#define IRR_SHARED_COMM_LINK_H

/*
 * Link layer: addressing, sessions, sequencing and a per-link supervisor.
 *
 * Wire frame layout (little-endian):
 *   [0]     dst address (u8)
 *   [1]     src address (u8)
 *   [2..3]  session (u16 LE)
 *   [4..5]  sequence (u16 LE)
 *   [6..N]  payload (a packed irr_msg_t from irr_msg_pack)
 *   [N+1..] CRC24 over bytes [0..N], big-endian, 3 bytes
 *
 * The codec's own CRC24 is retained inside the payload; the link CRC protects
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

#define IRR_LINK_ADDR_BROADCAST 0xFFu
#define IRR_LINK_ADDR_MASTER 0x00u
#define IRR_LINK_ADDR_MIN 1u
/* Downstream node addresses cover 1 PC + 32 VCs (33 nodes), excluding the
 * master (0x00) and broadcast (0xFF) sentinels (F34). */
#define IRR_LINK_ADDR_MAX 33u

#define IRR_LINK_HEADER_SIZE 6u
#define IRR_LINK_CRC_SIZE 3u
#define IRR_LINK_FRAME_MAX (IRR_LINK_HEADER_SIZE + IRR_CODEC_MAX_SIZE + IRR_LINK_CRC_SIZE)

typedef uint8_t irr_link_addr_t;

typedef enum {
    IRR_LINK_OK = 0,
    IRR_LINK_ERR_SHORT = 1,
    IRR_LINK_ERR_TRAILING = 2,
    IRR_LINK_ERR_CRC = 3,
    IRR_LINK_ERR_OVERFLOW = 4
} irr_link_status_t;

typedef struct {
    irr_link_addr_t dst;
    irr_link_addr_t src;
    uint16_t session;
    uint16_t seq;
    uint8_t payload[IRR_CODEC_MAX_SIZE];
    uint8_t payload_len;
} irr_link_frame_t;

/* Total on-wire frame size for a given payload length. */
size_t irr_link_frame_size(size_t payload_len);

irr_link_status_t irr_link_frame_pack(const irr_link_frame_t *f, uint8_t *buf,
                                      size_t buf_size, size_t *out_len);

/* Decode a byte-exact frame. The payload is returned raw; the caller decodes
 * it with irr_msg_unpack. */
irr_link_status_t irr_link_frame_unpack(const uint8_t *buf, size_t len,
                                        irr_link_frame_t *out);

/* True when a frame is addressed to this node (or is a broadcast). */
bool irr_link_frame_is_for(const irr_link_frame_t *f, irr_link_addr_t addr);

/* ---- supervisor ------------------------------------------------------- */

typedef enum {
    IRR_LINK_IDLE = 0,
    IRR_LINK_WAITING, /* one outstanding non-terminal request */
    IRR_LINK_FENCED   /* terminal command outstanding: traffic is fenced */
} irr_link_state_t;

typedef enum {
    IRR_LINK_RX_ACCEPTED = 0,
    IRR_LINK_RX_STALE,    /* old-session response */
    IRR_LINK_RX_DUPLICATE /* already seen: one effect, no re-delivery */
} irr_link_rx_result_t;

#define IRR_LINK_CACHE_DEPTH 4u

typedef struct {
    uint16_t session;
    uint16_t seq;
} irr_link_cache_entry_t;

typedef struct {
    irr_link_state_t state;
    uint16_t session;   /* current session; bumped on reboot/rekey */
    uint16_t tx_seq;    /* next outgoing sequence */
    uint16_t rx_last_session;
    uint16_t rx_last_seq;
    bool rx_valid;
    uint32_t retry_limit;
    uint32_t retries_left;
    uint32_t timeout_ticks;
    uint32_t elapsed;

    irr_link_cache_entry_t cache[IRR_LINK_CACHE_DEPTH];
    uint8_t cache_count;
    uint8_t cache_head;

    uint32_t stats_retransmit;
    uint32_t stats_duplicate;
    uint32_t stats_stale;
    uint32_t stats_evict;
} irr_link_t;

void irr_link_init(irr_link_t *l, uint32_t retry_limit, uint32_t timeout_ticks);

/* New session after reboot/rekey: bump session, reset sequence and cache. */
void irr_link_new_session(irr_link_t *l);

/* One outstanding request. Returns false when the link is busy or a terminal
 * command is fenced in. */
bool irr_link_request(irr_link_t *l, bool terminal);

/* Advance time. Returns true when a retransmit is due. */
bool irr_link_tick(irr_link_t *l);

/* Feed an incoming response; returns ACCEPTED, STALE or DUPLICATE. */
irr_link_rx_result_t irr_link_accept(irr_link_t *l, uint16_t session, uint16_t seq);

/* ---- idempotent lease renewal ----------------------------------------- */

typedef struct {
    uint16_t last_lease_id;
    bool have_lease;
    uint32_t renew_count;
    uint32_t duplicate_renew;
} irr_lease_t;

void irr_lease_init(irr_lease_t *lease);

/* Returns true only for a genuine new renewal; duplicate ids are a no-op. */
bool irr_lease_renew(irr_lease_t *lease, uint16_t lease_id);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_LINK_H */
