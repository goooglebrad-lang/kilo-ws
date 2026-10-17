#include "comm.h"

#include <string.h>

/* CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection. */
uint16_t comm_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; b++)
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
    }
    return crc;
}

static void stuff_byte(uint8_t b, uint8_t *out, size_t *pos)
{
    if (b == COMM_SOF || b == COMM_EOF || b == COMM_ESC) {
        out[(*pos)++] = COMM_ESC;
        out[(*pos)++] = (uint8_t)(b ^ COMM_ESC_XOR);
    } else {
        out[(*pos)++] = b;
    }
}

size_t comm_encode(const comm_packet_t *pkt, uint8_t *out, size_t out_cap)
{
    if (!pkt || !out || pkt->len > COMM_MAX_PAYLOAD)
        return 0;

    /* Build the raw field: DST SRC TYPE LEN SEQ(2) FLAGS PAYLOAD CRC(2) */
    uint8_t raw[1 + 4 + 3 + COMM_MAX_PAYLOAD + 2];
    size_t rl = 0;
    raw[rl++] = pkt->dst;
    raw[rl++] = pkt->src;
    raw[rl++] = pkt->type;
    raw[rl++] = (uint8_t)(3u + pkt->len);          /* LEN = transport + payload */
    raw[rl++] = (uint8_t)(pkt->seq & 0xFFu);
    raw[rl++] = (uint8_t)((pkt->seq >> 8) & 0xFFu);
    raw[rl++] = pkt->flags;
    memcpy(raw + rl, pkt->payload, pkt->len);
    rl += pkt->len;

    uint16_t crc = comm_crc16(raw, rl);
    raw[rl++] = (uint8_t)(crc & 0xFFu);
    raw[rl++] = (uint8_t)(crc >> 8);

    /* Stuff into output between SOF and EOF. */
    size_t pos = 0;
    out[pos++] = COMM_SOF;
    for (size_t i = 0; i < rl; i++)
        stuff_byte(raw[i], out, &pos);
    out[pos++] = COMM_EOF;

    if (pos > out_cap)
        return 0;
    return pos;
}

/* Parse the un-stuffed field (DST SRC TYPE LEN SEQ(2) FLAGS PAYLOAD CRC(2))
 * without the SOF/EOF delimiters. Shared by comm_decode and the stream parser. */
static int decode_field(const uint8_t *raw, size_t rl, comm_packet_t *out)
{
    if (!raw || !out || rl < 6)
        return 0;
    size_t field_len = raw[3];                     /* transport + payload */
    if (field_len < 3 || field_len > 3 + COMM_MAX_PAYLOAD)
        return 0;
    if (rl != 4u + field_len + 2u)
        return 0;

    uint16_t crc_calc = comm_crc16(raw, 4u + field_len);
    uint16_t crc_recv = (uint16_t)(raw[4 + field_len] | ((uint16_t)raw[5 + field_len] << 8));
    if (crc_calc != crc_recv)
        return 0;

    out->dst   = raw[0];
    out->src   = raw[1];
    out->type  = raw[2];
    out->seq   = (uint16_t)(raw[4] | ((uint16_t)raw[5] << 8));
    out->flags = raw[6];
    out->len   = (uint8_t)(field_len - 3u);
    memcpy(out->payload, raw + 7, out->len);
    return 1;
}

int comm_decode(const uint8_t *frame, size_t len, comm_packet_t *out)
{
    if (!frame || !out || len < 9)
        return 0;
    if (frame[0] != COMM_SOF || frame[len - 1] != COMM_EOF)
        return 0;

    /* Unstuff into raw. */
    uint8_t raw[1 + 4 + 3 + COMM_MAX_PAYLOAD + 2];
    size_t rl = 0;
    int escaped = 0;
    for (size_t i = 1; i + 1 < len; i++) {
        uint8_t b = frame[i];
        if (escaped) {
            raw[rl++] = (uint8_t)(b ^ COMM_ESC_XOR);
            escaped = 0;
        } else if (b == COMM_ESC) {
            escaped = 1;
        } else if (b == COMM_SOF || b == COMM_EOF) {
            return 0;                              /* stray delimiter */
        } else {
            raw[rl++] = b;
        }
        if (rl >= sizeof(raw))
            return 0;
    }
    if (escaped)
        return 0;

    return decode_field(raw, rl, out);
}

/* ------------------------------------------------------------------ parser */

void comm_parser_init(comm_parser_t *p)
{
    memset(p, 0, sizeof(*p));
}

int comm_parser_feed(comm_parser_t *p, uint8_t byte, comm_packet_t *out)
{
    if (!p->in_frame) {
        if (byte == COMM_SOF) {
            p->in_frame = 1;
            p->pos = 0;
            p->escaped = 0;
        }
        return 0;
    }

    if (p->escaped) {
        if (p->pos >= sizeof(p->buf)) { p->in_frame = 0; p->dropped++; return 0; }
        p->buf[p->pos++] = (uint8_t)(byte ^ COMM_ESC_XOR);
        p->escaped = 0;
        return 0;
    }

    if (byte == COMM_ESC) {
        p->escaped = 1;
        return 0;
    }
    if (byte == COMM_EOF) {                    /* SOF == EOF: end of frame */
        p->in_frame = 0;
        int ok = decode_field(p->buf, p->pos, out);
        p->pos = 0;
        p->escaped = 0;
        if (ok)
            return 1;
        p->dropped++;
        return 0;
    }
    if (p->pos >= sizeof(p->buf)) {
        p->in_frame = 0;
        p->dropped++;
        return 0;
    }
    p->buf[p->pos++] = byte;
    return 0;
}
