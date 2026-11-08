#ifndef IRR_HAL_MCU_LINK_EXERCISE_H
#define IRR_HAL_MCU_LINK_EXERCISE_H

/**
 * @file link_exercise.h
 * @brief Link-layer self-check exercised by the target skeletons so the link
 *        frame codec and supervisor are actually linked and measured in the
 *        resource reports.
 *
 * @req COM-T-005
 */

#include <stddef.h>
#include <stdint.h>

#include "shared/comm/link.h"

/**
 * @brief Exercise the message codec, the link frame codec, the link supervisor
 *        and the lease counter.
 *
 * @return 0 on success; a non-zero value identifies the failing step (1 pack
 *         message, 2 pack frame, 3 unpack frame, 4 compare sequence, 5 link
 *         request, 6 link accept, 7 lease renew).
 */
static int irr_link_selfcheck(void)
{
    irr_msg_t msg;
    msg.type = IRR_MSG_PING;
    msg.u.ping.seq = 1;

    uint8_t payload[IRR_CODEC_MAX_SIZE];
    size_t plen = 0;
    if (irr_msg_pack(&msg, payload, sizeof(payload), &plen) != IRR_CODEC_OK) {
        return 1;
    }

    irr_link_frame_t f;
    f.dst = 1;
    f.src = 0;
    f.session = 1;
    f.seq = 1;
    f.payload_len = (uint8_t)plen;
    for (size_t i = 0; i < plen; i++) {
        f.payload[i] = payload[i];
    }

    uint8_t buf[IRR_LINK_FRAME_MAX];
    size_t len = 0;
    if (irr_link_frame_pack(&f, buf, sizeof(buf), &len) != IRR_LINK_OK) {
        return 2;
    }

    irr_link_frame_t out;
    if (irr_link_frame_unpack(buf, len, &out) != IRR_LINK_OK) {
        return 3;
    }
    if (out.seq != 1) {
        return 4;
    }

    irr_link_t link;
    irr_link_init(&link, 2, 4);
    if (!irr_link_request(&link, false)) {
        return 5;
    }
    if (irr_link_accept(&link, link.session, link.tx_seq) != IRR_LINK_RX_ACCEPTED) {
        return 6;
    }

    irr_lease_t lease;
    irr_lease_init(&lease);
    if (!irr_lease_renew(&lease, 1)) {
        return 7;
    }
    return 0;
}

#endif /* IRR_HAL_MCU_LINK_EXERCISE_H */
