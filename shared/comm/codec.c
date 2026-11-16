/**
 * @file codec.c
 * @brief Implementation of the versioned packed binary codec (see codec.h).
 *
 * @req COM-T-006
 */

#include "shared/comm/codec.h"

#include <string.h>

#include "shared/comm/crc24.h"

/* ---- little-endian fixed-width helpers -------------------------------- */

/** @brief Store an 8-bit value. */
static void put_u8(uint8_t *p, uint8_t v)
{
    p[0] = v;
}

/** @brief Store a little-endian 32-bit value. */
static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

/** @brief Store a little-endian signed 32-bit value. */
static void put_i32(uint8_t *p, int32_t v)
{
    put_u32(p, (uint32_t)v);
}

/** @brief Store a little-endian signed 64-bit value. */
static void put_i64(uint8_t *p, int64_t v)
{
    uint64_t u = (uint64_t)v;
    for (int i = 0; i < 8; i++) {
        p[i] = (uint8_t)((u >> (8 * i)) & 0xFF);
    }
}

/** @brief Store a little-endian 64-bit value. */
static void put_u64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; i++) {
        p[i] = (uint8_t)((v >> (8 * i)) & 0xFF);
    }
}

/** @brief Load an 8-bit value. */
static uint8_t get_u8(const uint8_t *p)
{
    return p[0];
}

/** @brief Load a little-endian 32-bit value. */
static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/** @brief Load a little-endian signed 32-bit value. */
static int32_t get_i32(const uint8_t *p)
{
    return (int32_t)get_u32(p);
}

/** @brief Load a little-endian signed 64-bit value. */
static int64_t get_i64(const uint8_t *p)
{
    uint64_t u = 0;
    for (int i = 7; i >= 0; i--) {
        u = (u << 8) | p[i];
    }
    return (int64_t)u;
}

/** @brief Load a little-endian 64-bit value. */
static uint64_t get_u64(const uint8_t *p)
{
    uint64_t u = 0;
    for (int i = 7; i >= 0; i--) {
        u = (u << 8) | p[i];
    }
    return u;
}

/* ---- byte budgets ------------------------------------------------------ */

/** @brief Per-type payload byte budget (excluding header and CRC). */
size_t irr_msg_payload_size(irr_msg_type_t type)
{
    switch (type) {
    case IRR_MSG_PING:
        return 4; /* seq */
    case IRR_MSG_TELEMETRY:
        return 4 + 4 + 4 + 8 + 1; /* device_id, value, scale, timestamp, quality */
    case IRR_MSG_HELLO:
    case IRR_MSG_STATUS:
    case IRR_MSG_STOP_ALL:
        return 0;
    case IRR_MSG_OPEN:
        return 24; /* operation_id + lease_us + max_total_us */
    case IRR_MSG_CLOSE:
        return 8;
    case IRR_MSG_VC_RENEW:
        return 16;
    case IRR_MSG_COMMAND_RESULT:
        return 10;
    case IRR_MSG_HELLO_ACK:
        return 4 + 1; /* serial + role */
    case IRR_MSG_STATUS_ACK:
        return 13; /* id + electrical state + fault + lease + open + validity */
    case IRR_MSG_PC_START:
        return 8 + 1 + 8 + 4 + 4; /* operation_id + valve + volume + timeout + permit */
    case IRR_MSG_PC_STOP:
        return 8; /* operation_id */
    case IRR_MSG_PC_STATUS:
        return 0;
    case IRR_MSG_PC_RENEW:
        return 8 + 4 + 4; /* operation_id + renewal_seq + permit duration */
    case IRR_MSG_PC_STATUS_ACK:
        return 8 + 1 + 1 + 1 + 8 + 1; /* id + state + fault + complete + dose + validity */
    case IRR_MSG_SET_ADDRESS:
    case IRR_MSG_SET_ADDRESS_ACK:
        return 1; /* address */
    default:
        return 0;
    }
}

/** @brief Total encoded frame size for a type. */
size_t irr_msg_packed_size(irr_msg_type_t type)
{
    return IRR_CODEC_HEADER_SIZE + irr_msg_payload_size(type) + IRR_CODEC_CRC_SIZE;
}

/* ---- encode ------------------------------------------------------------ */

/**
 * @brief Encode a type-specific payload.
 * @param msg  Message.
 * @param p    Destination payload buffer.
 * @return     Payload bytes written.
 */
static size_t encode_payload(const irr_msg_t *msg, uint8_t *p)
{
    switch (msg->type) {
    case IRR_MSG_PING:
        put_u32(p, msg->u.ping.seq);
        return 4;
    case IRR_MSG_TELEMETRY:
        put_u32(p + 0, msg->u.telemetry.device_id);
        put_i32(p + 4, msg->u.telemetry.value);
        put_i32(p + 8, msg->u.telemetry.scale);
        put_i64(p + 12, msg->u.telemetry.timestamp_us);
        put_u8(p + 20, msg->u.telemetry.quality);
        return 21;
    case IRR_MSG_HELLO:
    case IRR_MSG_STATUS:
    case IRR_MSG_STOP_ALL:
        return 0;
    case IRR_MSG_OPEN:
        put_u64(p, msg->u.vc_open.operation_id);
        put_u64(p + 8, msg->u.vc_open.lease_us);
        put_u64(p + 16, msg->u.vc_open.max_total_us);
        return 24;
    case IRR_MSG_CLOSE:
        put_u64(p, msg->u.vc_close.operation_id);
        return 8;
    case IRR_MSG_VC_RENEW:
        put_u64(p, msg->u.vc_renew.operation_id);
        put_u32(p + 8, msg->u.vc_renew.renewal_seq);
        put_u32(p + 12, msg->u.vc_renew.permit_ms);
        return 16;
    case IRR_MSG_COMMAND_RESULT:
        put_u8(p, msg->u.command_result.command);
        put_u64(p + 1, msg->u.command_result.operation_id);
        put_u8(p + 9, msg->u.command_result.result);
        return 10;
    case IRR_MSG_HELLO_ACK:
        put_u32(p, msg->u.hello_ack.serial);
        put_u8(p + 4, msg->u.hello_ack.role);
        return 5;
    case IRR_MSG_STATUS_ACK:
        put_u64(p, msg->u.status_ack.operation_id);
        put_u8(p + 8, msg->u.status_ack.electrical_state);
        put_u8(p + 9, msg->u.status_ack.fault);
        put_u8(p + 10, msg->u.status_ack.lease_active ? 1u : 0u);
        put_u8(p + 11, msg->u.status_ack.open ? 1u : 0u);
        put_u8(p + 12, msg->u.status_ack.position_validity);
        return 13;
    case IRR_MSG_PC_START:
        put_u64(p, msg->u.pc_start.operation_id);
        put_u8(p + 8, msg->u.pc_start.valve_index);
        put_u64(p + 9, msg->u.pc_start.volume_ul);
        put_u32(p + 17, msg->u.pc_start.timeout_ms);
        put_u32(p + 21, msg->u.pc_start.permit_ms);
        return 25;
    case IRR_MSG_PC_STOP:
        put_u64(p, msg->u.pc_stop.operation_id);
        return 8;
    case IRR_MSG_PC_STATUS:
        return 0;
    case IRR_MSG_PC_RENEW:
        put_u64(p, msg->u.pc_renew.operation_id);
        put_u32(p + 8, msg->u.pc_renew.renewal_seq);
        put_u32(p + 12, msg->u.pc_renew.permit_ms);
        return 16;
    case IRR_MSG_PC_STATUS_ACK:
        put_u64(p, msg->u.pc_status_ack.operation_id);
        put_u8(p + 8, msg->u.pc_status_ack.state);
        put_u8(p + 9, msg->u.pc_status_ack.fault);
        put_u8(p + 10, msg->u.pc_status_ack.dose_complete);
        put_u64(p + 11, msg->u.pc_status_ack.dose_ul);
        put_u8(p + 19, msg->u.pc_status_ack.dose_validity);
        return 20;
    case IRR_MSG_SET_ADDRESS:
        put_u8(p, msg->u.set_address.address);
        return 1;
    case IRR_MSG_SET_ADDRESS_ACK:
        put_u8(p, msg->u.set_address_ack.address);
        return 1;
    default:
        return 0;
    }
}

static bool valid_command_result(const irr_msg_command_result_t *result)
{
    switch (result->command) {
    case IRR_MSG_OPEN:
    case IRR_MSG_CLOSE:
    case IRR_MSG_VC_RENEW:
    case IRR_MSG_PC_START:
    case IRR_MSG_PC_STOP:
    case IRR_MSG_PC_RENEW:
    case IRR_MSG_STOP_ALL:
        return result->result <= IRR_COMMAND_RESULT_FAULT;
    default:
        return false;
    }
}

/* Wire bounds are independent of controller headers. */
static bool valid_vc_status(const irr_msg_status_ack_t *status)
{
    return status->electrical_state <= 5u && status->fault <= 3u &&
           status->position_validity <= IRR_VALIDITY_UNKNOWN;
}

/** @brief Encode a message into a buffer with header and CRC-24. */
irr_codec_status_t irr_msg_pack(const irr_msg_t *msg, uint8_t *buf,
                                size_t buf_size, size_t *out_len)
{
    if (msg->type >= IRR_MSG_COUNT) {
        return IRR_CODEC_ERR_UNKNOWN_TYPE;
    }
    if ((msg->type == IRR_MSG_COMMAND_RESULT &&
         !valid_command_result(&msg->u.command_result)) ||
        (msg->type == IRR_MSG_STATUS_ACK &&
         !valid_vc_status(&msg->u.status_ack))) {
        return IRR_CODEC_ERR_INVALID;
    }

    size_t total = irr_msg_packed_size(msg->type);
    if (buf_size < total) {
        return IRR_CODEC_ERR_OVERFLOW;
    }

    buf[0] = IRR_CODEC_VERSION;
    buf[1] = (uint8_t)msg->type;

    size_t body = IRR_CODEC_HEADER_SIZE + encode_payload(msg, buf + IRR_CODEC_HEADER_SIZE);

    uint32_t crc = irr_crc24(buf, body);
    buf[body + 0] = (uint8_t)((crc >> 16) & 0xFF);
    buf[body + 1] = (uint8_t)((crc >> 8) & 0xFF);
    buf[body + 2] = (uint8_t)(crc & 0xFF);

    if (out_len != NULL) {
        *out_len = total;
    }
    return IRR_CODEC_OK;
}

/* ---- decode ------------------------------------------------------------ */

/**
 * @brief Decode a type-specific payload.
 * @param msg  Message whose type is set.
 * @param p    Payload bytes.
 * @return     @ref IRR_CODEC_OK or an error.
 */
static irr_codec_status_t decode_payload(irr_msg_t *msg, const uint8_t *p)
{
    switch (msg->type) {
    case IRR_MSG_PING:
        msg->u.ping.seq = get_u32(p);
        return IRR_CODEC_OK;
    case IRR_MSG_TELEMETRY:
        msg->u.telemetry.device_id = get_u32(p + 0);
        msg->u.telemetry.value = get_i32(p + 4);
        msg->u.telemetry.scale = get_i32(p + 8);
        msg->u.telemetry.timestamp_us = get_i64(p + 12);
        msg->u.telemetry.quality = get_u8(p + 20);
        return IRR_CODEC_OK;
    case IRR_MSG_HELLO:
    case IRR_MSG_STATUS:
    case IRR_MSG_STOP_ALL:
        return IRR_CODEC_OK;
    case IRR_MSG_OPEN:
        msg->u.vc_open.operation_id = get_u64(p);
        msg->u.vc_open.lease_us = get_u64(p + 8);
        msg->u.vc_open.max_total_us = get_u64(p + 16);
        return IRR_CODEC_OK;
    case IRR_MSG_CLOSE:
        msg->u.vc_close.operation_id = get_u64(p);
        return IRR_CODEC_OK;
    case IRR_MSG_VC_RENEW:
        msg->u.vc_renew.operation_id = get_u64(p);
        msg->u.vc_renew.renewal_seq = get_u32(p + 8);
        msg->u.vc_renew.permit_ms = get_u32(p + 12);
        return IRR_CODEC_OK;
    case IRR_MSG_COMMAND_RESULT:
        msg->u.command_result.command = get_u8(p);
        msg->u.command_result.operation_id = get_u64(p + 1);
        msg->u.command_result.result = get_u8(p + 9);
        return valid_command_result(&msg->u.command_result) ?
            IRR_CODEC_OK : IRR_CODEC_ERR_INVALID;
    case IRR_MSG_HELLO_ACK:
        msg->u.hello_ack.serial = get_u32(p);
        msg->u.hello_ack.role = get_u8(p + 4);
        return IRR_CODEC_OK;
    case IRR_MSG_STATUS_ACK:
        if (p[10] > 1u || p[11] > 1u) {
            return IRR_CODEC_ERR_INVALID;
        }
        msg->u.status_ack.operation_id = get_u64(p);
        msg->u.status_ack.electrical_state = get_u8(p + 8);
        msg->u.status_ack.fault = get_u8(p + 9);
        msg->u.status_ack.lease_active = get_u8(p + 10) != 0u;
        msg->u.status_ack.open = get_u8(p + 11) != 0u;
        msg->u.status_ack.position_validity = get_u8(p + 12);
        return valid_vc_status(&msg->u.status_ack) ?
            IRR_CODEC_OK : IRR_CODEC_ERR_INVALID;
    case IRR_MSG_PC_START:
        msg->u.pc_start.operation_id = get_u64(p);
        msg->u.pc_start.valve_index = get_u8(p + 8);
        msg->u.pc_start.volume_ul = get_u64(p + 9);
        msg->u.pc_start.timeout_ms = get_u32(p + 17);
        msg->u.pc_start.permit_ms = get_u32(p + 21);
        return IRR_CODEC_OK;
    case IRR_MSG_PC_STOP:
        msg->u.pc_stop.operation_id = get_u64(p);
        return IRR_CODEC_OK;
    case IRR_MSG_PC_STATUS:
        return IRR_CODEC_OK;
    case IRR_MSG_PC_RENEW:
        msg->u.pc_renew.operation_id = get_u64(p);
        msg->u.pc_renew.renewal_seq = get_u32(p + 8);
        msg->u.pc_renew.permit_ms = get_u32(p + 12);
        return IRR_CODEC_OK;
    case IRR_MSG_PC_STATUS_ACK:
        msg->u.pc_status_ack.operation_id = get_u64(p);
        msg->u.pc_status_ack.state = get_u8(p + 8);
        msg->u.pc_status_ack.fault = get_u8(p + 9);
        msg->u.pc_status_ack.dose_complete = get_u8(p + 10);
        msg->u.pc_status_ack.dose_ul = get_u64(p + 11);
        msg->u.pc_status_ack.dose_validity = get_u8(p + 19);
        return IRR_CODEC_OK;
    case IRR_MSG_SET_ADDRESS:
        msg->u.set_address.address = get_u8(p);
        return IRR_CODEC_OK;
    case IRR_MSG_SET_ADDRESS_ACK:
        msg->u.set_address_ack.address = get_u8(p);
        return IRR_CODEC_OK;
    default:
        return IRR_CODEC_ERR_UNKNOWN_TYPE;
    }
}

/** @brief Decode a byte-exact frame with version, length and CRC checks. */
irr_codec_status_t irr_msg_unpack(const uint8_t *buf, size_t len, irr_msg_t *out)
{
    if (len < IRR_CODEC_HEADER_SIZE + IRR_CODEC_CRC_SIZE) {
        return IRR_CODEC_ERR_SHORT;
    }

    uint8_t version = buf[0];
    uint8_t type = buf[1];

    if (version != IRR_CODEC_VERSION) {
        return IRR_CODEC_ERR_UNKNOWN_VERSION;
    }
    if (type >= IRR_MSG_COUNT) {
        return IRR_CODEC_ERR_UNKNOWN_TYPE;
    }

    size_t expected = irr_msg_packed_size((irr_msg_type_t)type);
    if (len < expected) {
        return IRR_CODEC_ERR_SHORT;
    }
    if (len > expected) {
        return IRR_CODEC_ERR_TRAILING;
    }

    /* CRC over all bytes except the trailing 3-byte CRC. */
    uint32_t expected_crc = ((uint32_t)buf[len - 3] << 16) |
                            ((uint32_t)buf[len - 2] << 8) |
                            ((uint32_t)buf[len - 1]);
    uint32_t actual_crc = irr_crc24(buf, len - IRR_CODEC_CRC_SIZE);
    if (actual_crc != expected_crc) {
        return IRR_CODEC_ERR_CRC;
    }

    memset(out, 0, sizeof(*out));
    out->type = (irr_msg_type_t)type;
    return decode_payload(out, buf + IRR_CODEC_HEADER_SIZE);
}
