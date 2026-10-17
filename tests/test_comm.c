#include "../shared/comm/comm.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); failures++; } \
} while (0)

static void test_crc(void)
{
    uint8_t d[] = "123456789";
    uint16_t crc = comm_crc16(d, 9);
    CHECK(crc == 0x29B1u, "CRC16/CCITT-FALSE known vector");
}

static void test_roundtrip(void)
{
    comm_packet_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.dst = 0x10; pkt.src = 0x01; pkt.type = 0x04;
    pkt.flags = COMM_FLAG_RSP; pkt.seq = 0x1234; pkt.len = 5;
    memcpy(pkt.payload, "hello", 5);

    uint8_t frame[COMM_MAX_FRAME];
    size_t flen = comm_encode(&pkt, frame, sizeof(frame));
    CHECK(flen > 0, "encode returns nonzero length");

    comm_packet_t out;
    CHECK(comm_decode(frame, flen, &out) == 1, "decode succeeds");
    CHECK(out.dst == 0x10 && out.src == 0x01 && out.type == 0x04, "address/type match");
    CHECK(out.seq == 0x1234 && out.flags == COMM_FLAG_RSP, "transport match");
    CHECK(out.len == 5 && memcmp(out.payload, "hello", 5) == 0, "payload match");
}

static void test_stuffing(void)
{
    /* payload containing the special bytes must survive stuffing */
    comm_packet_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.dst = 0xFF; pkt.src = 0x02; pkt.type = 0x05; pkt.flags = COMM_FLAG_REQ;
    pkt.len = 5;
    pkt.payload[0] = COMM_SOF;
    pkt.payload[1] = COMM_EOF;
    pkt.payload[2] = COMM_ESC;
    pkt.payload[3] = 0x00;
    pkt.payload[4] = 0xFF;

    uint8_t frame[COMM_MAX_FRAME];
    size_t flen = comm_encode(&pkt, frame, sizeof(frame));
    comm_packet_t out;
    CHECK(comm_decode(frame, flen, &out) == 1, "stuffed frame decodes");
    CHECK(out.len == 5 && out.payload[0] == COMM_SOF && out.payload[2] == COMM_ESC,
          "stuffed payload round-trips");
}

static void test_parser(void)
{
    comm_packet_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.dst = 0x11; pkt.src = 0x01; pkt.type = 0x04;
    pkt.flags = COMM_FLAG_RSP; pkt.seq = 7; pkt.len = 3;
    pkt.payload[0] = 'a'; pkt.payload[1] = COMM_SOF; pkt.payload[2] = 'b';

    uint8_t frame[COMM_MAX_FRAME];
    size_t flen = comm_encode(&pkt, frame, sizeof(frame));

    /* feed one byte at a time, with garbage before the frame */
    comm_parser_t p;
    comm_parser_init(&p);
    comm_packet_t out;
    int got = 0;
    for (size_t i = 0; i < flen; i++) {
        if (i == 0) {
            /* prepend junk */
            comm_parser_feed(&p, 0x00, &out);
            comm_parser_feed(&p, 0x55, &out);
        }
        if (comm_parser_feed(&p, frame[i], &out))
            got = 1;
    }
    CHECK(got == 1, "parser assembles frame from byte stream");
    CHECK(out.dst == 0x11 && out.len == 3 && out.payload[1] == COMM_SOF,
          "parser decoded correctly");
}

static void test_corruption(void)
{
    comm_packet_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.dst = 0x10; pkt.src = 0x01; pkt.type = 0x04; pkt.flags = COMM_FLAG_RSP;
    pkt.len = 4; memcpy(pkt.payload, "test", 4);

    uint8_t frame[COMM_MAX_FRAME];
    size_t flen = comm_encode(&pkt, frame, sizeof(frame));
    frame[flen / 2] ^= 0xFF;   /* corrupt a byte */
    comm_packet_t out;
    CHECK(comm_decode(frame, flen, &out) == 0, "corrupted frame rejected by CRC");
}

int main(void)
{
    test_crc();
    test_roundtrip();
    test_stuffing();
    test_parser();
    test_corruption();

    if (failures == 0)
        printf("test_comm: all passed\n");
    else
        printf("test_comm: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
