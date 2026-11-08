#ifndef IRR_HAL_MCU_CODEC_EXERCISE_H
#define IRR_HAL_MCU_CODEC_EXERCISE_H

/**
 * @file codec_exercise.h
 * @brief Codec self-check exercised by the target skeletons so the packed codec
 *        and CRC24 are actually linked and measured in the S02/S05 resource
 *        reports.
 *
 * @req COM-T-006
 */

#include <stddef.h>
#include <stdint.h>

#include "shared/comm/codec.h"

/**
 * @brief Round-trip a PING message through the packed codec.
 *
 * Packs a PING, unpacks it again and checks that the sequence number survives.
 *
 * @return 0 on success; 1 when packing fails, 2 when unpacking fails, 3 when the
 *         decoded sequence number differs.
 */
static int irr_codec_selfcheck(void)
{
    irr_msg_t msg;
    msg.type = IRR_MSG_PING;
    msg.u.ping.seq = 1;

    uint8_t buf[IRR_CODEC_MAX_SIZE];
    size_t len = 0;
    if (irr_msg_pack(&msg, buf, sizeof(buf), &len) != IRR_CODEC_OK) {
        return 1;
    }

    irr_msg_t out;
    if (irr_msg_unpack(buf, len, &out) != IRR_CODEC_OK) {
        return 2;
    }
    if (out.u.ping.seq != 1) {
        return 3;
    }
    return 0;
}

#endif /* IRR_HAL_MCU_CODEC_EXERCISE_H */
