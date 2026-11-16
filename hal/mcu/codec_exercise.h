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
 * @brief Round-trip identified VC commands and command results.
 * @return 0 on success; nonzero for packing, unpacking, length or field errors.
 */
static int irr_codec_selfcheck(void)
{
    const irr_msg_type_t types[] = { IRR_MSG_OPEN, IRR_MSG_CLOSE,
        IRR_MSG_VC_RENEW, IRR_MSG_COMMAND_RESULT, IRR_MSG_STOP_ALL };
    const size_t sizes[] = {24u, 8u, 16u, 10u, 0u};
    const uint64_t op = UINT64_C(0x1020304050607080);
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); ++i) {
        irr_msg_t msg = {0};
        irr_msg_t out;
        uint8_t buf[IRR_CODEC_MAX_SIZE];
        size_t len = 0;
        msg.type = types[i];
        switch (msg.type) {
        case IRR_MSG_OPEN:
            msg.u.vc_open.operation_id = op;
            msg.u.vc_open.lease_us = 2000000u;
            msg.u.vc_open.max_total_us = 9000000u;
            break;
        case IRR_MSG_CLOSE:
            msg.u.vc_close.operation_id = op;
            break;
        case IRR_MSG_VC_RENEW:
            msg.u.vc_renew.operation_id = op;
            msg.u.vc_renew.renewal_seq = 19u;
            msg.u.vc_renew.permit_ms = 2000u;
            break;
        case IRR_MSG_COMMAND_RESULT:
            msg.u.command_result.command = IRR_MSG_VC_RENEW;
            msg.u.command_result.operation_id = op;
            msg.u.command_result.result = IRR_COMMAND_RESULT_DUPLICATE;
            break;
        default:
            break;
        }
        if (irr_msg_pack(&msg, buf, sizeof(buf), &len) != IRR_CODEC_OK) {
            return 1;
        }
        if (len != sizes[i] + IRR_CODEC_HEADER_SIZE + IRR_CODEC_CRC_SIZE) {
            return 2;
        }
        if (irr_msg_unpack(buf, len, &out) != IRR_CODEC_OK || out.type != msg.type) {
            return 3;
        }
        switch (out.type) {
        case IRR_MSG_OPEN:
            if (out.u.vc_open.operation_id != op ||
                out.u.vc_open.lease_us != 2000000u ||
                out.u.vc_open.max_total_us != 9000000u) return 4;
            break;
        case IRR_MSG_CLOSE:
            if (out.u.vc_close.operation_id != op) return 5;
            break;
        case IRR_MSG_VC_RENEW:
            if (out.u.vc_renew.operation_id != op ||
                out.u.vc_renew.renewal_seq != 19u ||
                out.u.vc_renew.permit_ms != 2000u) return 6;
            break;
        case IRR_MSG_COMMAND_RESULT:
            if (out.u.command_result.operation_id != op ||
                out.u.command_result.command != IRR_MSG_VC_RENEW ||
                out.u.command_result.result != IRR_COMMAND_RESULT_DUPLICATE) return 7;
            break;
        default:
            break;
        }
    }
    return 0;
}

#endif /* IRR_HAL_MCU_CODEC_EXERCISE_H */
