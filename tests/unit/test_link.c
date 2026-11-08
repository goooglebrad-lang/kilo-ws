// Requirements: COM-T-005, COM-T-007
#include "unity.h"

#include <string.h>

#include "shared/comm/link.h"

void setUp(void) {}
void tearDown(void) {}

static irr_link_frame_t make_ping_frame(uint8_t dst, uint8_t src, uint16_t session,
                                        uint16_t seq)
{
    irr_msg_t msg;
    msg.type = IRR_MSG_PING;
    msg.u.ping.seq = 0x11223344u;

    irr_link_frame_t f;
    f.dst = dst;
    f.src = src;
    f.session = session;
    f.seq = seq;
    size_t plen = 0;
    irr_msg_pack(&msg, f.payload, sizeof(f.payload), &plen);
    f.payload_len = (uint8_t)plen;
    return f;
}

static void test_frame_roundtrip(void)
{
    irr_link_frame_t f = make_ping_frame(3, 0, 42, 7);
    uint8_t buf[IRR_LINK_FRAME_MAX];
    size_t len = 0;

    TEST_ASSERT_EQUAL(IRR_LINK_OK, irr_link_frame_pack(&f, buf, sizeof(buf), &len));
    TEST_ASSERT_EQUAL_UINT(IRR_LINK_HEADER_SIZE + f.payload_len + IRR_LINK_CRC_SIZE, len);

    irr_link_frame_t out;
    TEST_ASSERT_EQUAL(IRR_LINK_OK, irr_link_frame_unpack(buf, len, &out));
    TEST_ASSERT_EQUAL_UINT8(3, out.dst);
    TEST_ASSERT_EQUAL_UINT8(0, out.src);
    TEST_ASSERT_EQUAL_UINT16(42, out.session);
    TEST_ASSERT_EQUAL_UINT16(7, out.seq);
    TEST_ASSERT_EQUAL_UINT8(f.payload_len, out.payload_len);

    irr_msg_t msg;
    TEST_ASSERT_EQUAL(IRR_CODEC_OK, irr_msg_unpack(out.payload, out.payload_len, &msg));
    TEST_ASSERT_EQUAL_UINT32(0x11223344u, msg.u.ping.seq);
}

static void test_frame_crc_detected(void)
{
    irr_link_frame_t f = make_ping_frame(1, 0, 1, 1);
    uint8_t buf[IRR_LINK_FRAME_MAX];
    size_t len = 0;
    irr_link_frame_pack(&f, buf, sizeof(buf), &len);

    buf[2] ^= 0x01u; /* corrupt the session byte */
    irr_link_frame_t out;
    TEST_ASSERT_EQUAL(IRR_LINK_ERR_CRC, irr_link_frame_unpack(buf, len, &out));
}

static void test_frame_short(void)
{
    uint8_t buf[4] = {1, 2, 3, 4};
    irr_link_frame_t out;
    TEST_ASSERT_EQUAL(IRR_LINK_ERR_SHORT, irr_link_frame_unpack(buf, 4, &out));
}

static void test_frame_overflow(void)
{
    irr_link_frame_t f = make_ping_frame(1, 0, 1, 1);
    uint8_t small[4];
    size_t len = 0;
    TEST_ASSERT_EQUAL(IRR_LINK_ERR_OVERFLOW, irr_link_frame_pack(&f, small, sizeof(small), &len));
}

static void test_supervisor_one_outstanding(void)
{
    irr_link_t l;
    irr_link_init(&l, 2, 5);
    TEST_ASSERT_TRUE(irr_link_request(&l, true));
    TEST_ASSERT_FALSE(irr_link_request(&l, false));
    TEST_ASSERT_FALSE(irr_link_request(&l, true));
}

static void test_supervisor_retries(void)
{
    irr_link_t l;
    irr_link_init(&l, 2, 5);
    TEST_ASSERT_TRUE(irr_link_request(&l, false));

    for (uint32_t i = 1; i < 5; i++) {
        TEST_ASSERT_FALSE(irr_link_tick(&l)); /* not yet timed out */
    }
    TEST_ASSERT_TRUE(irr_link_tick(&l)); /* first retransmit */
    TEST_ASSERT_EQUAL_UINT32(1, l.stats_retransmit);
    TEST_ASSERT_EQUAL_UINT32(1, l.retries_left);
}

static void test_supervisor_stale_session(void)
{
    irr_link_t l;
    irr_link_init(&l, 2, 5);
    TEST_ASSERT_TRUE(irr_link_request(&l, false));
    TEST_ASSERT_EQUAL(IRR_LINK_RX_STALE, irr_link_accept(&l, (uint16_t)(l.session + 1), 1));
    TEST_ASSERT_EQUAL_UINT32(1, l.stats_stale);
}

static void test_supervisor_duplicate(void)
{
    irr_link_t l;
    irr_link_init(&l, 2, 5);
    TEST_ASSERT_TRUE(irr_link_request(&l, false));
    TEST_ASSERT_EQUAL(IRR_LINK_RX_ACCEPTED, irr_link_accept(&l, l.session, l.tx_seq));
    TEST_ASSERT_EQUAL(IRR_LINK_RX_DUPLICATE, irr_link_accept(&l, l.session, l.tx_seq));
    TEST_ASSERT_EQUAL_UINT32(1, l.stats_duplicate);
}

static void test_supervisor_cache_eviction(void)
{
    irr_link_t l;
    irr_link_init(&l, 2, 5);
    for (uint16_t i = 0; i < IRR_LINK_CACHE_DEPTH + 1; i++) {
        TEST_ASSERT_EQUAL(IRR_LINK_RX_ACCEPTED, irr_link_accept(&l, l.session, (uint16_t)(i + 1)));
    }
    TEST_ASSERT_EQUAL_UINT32(1, l.stats_evict);
    TEST_ASSERT_EQUAL_UINT8(IRR_LINK_CACHE_DEPTH, l.cache_count);
}

static void test_supervisor_terminal_fence(void)
{
    irr_link_t l;
    irr_link_init(&l, 2, 5);
    TEST_ASSERT_TRUE(irr_link_request(&l, true));
    TEST_ASSERT_EQUAL(IRR_LINK_FENCED, l.state);
    TEST_ASSERT_FALSE(irr_link_request(&l, false));
    TEST_ASSERT_EQUAL(IRR_LINK_RX_ACCEPTED, irr_link_accept(&l, l.session, l.tx_seq));
    TEST_ASSERT_EQUAL(IRR_LINK_IDLE, l.state);
    TEST_ASSERT_TRUE(irr_link_request(&l, false));
}

static void test_lease_idempotent(void)
{
    irr_lease_t lease;
    irr_lease_init(&lease);
    TEST_ASSERT_TRUE(irr_lease_renew(&lease, 7));
    TEST_ASSERT_FALSE(irr_lease_renew(&lease, 7));
    TEST_ASSERT_EQUAL_UINT32(1, lease.renew_count);
    TEST_ASSERT_EQUAL_UINT32(1, lease.duplicate_renew);
    TEST_ASSERT_TRUE(irr_lease_renew(&lease, 8));
    TEST_ASSERT_EQUAL_UINT32(2, lease.renew_count);
}

static void test_session_rollover(void)
{
    irr_link_t l;
    irr_link_init(&l, 2, 5);
    l.session = 0xFFFFu;
    irr_link_new_session(&l);
    TEST_ASSERT_EQUAL_UINT16(0, l.session);

    l.tx_seq = 0xFFFFu;
    TEST_ASSERT_TRUE(irr_link_request(&l, false));
    TEST_ASSERT_EQUAL_UINT16(0, l.tx_seq);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_frame_roundtrip);
    RUN_TEST(test_frame_crc_detected);
    RUN_TEST(test_frame_short);
    RUN_TEST(test_frame_overflow);
    RUN_TEST(test_supervisor_one_outstanding);
    RUN_TEST(test_supervisor_retries);
    RUN_TEST(test_supervisor_stale_session);
    RUN_TEST(test_supervisor_duplicate);
    RUN_TEST(test_supervisor_cache_eviction);
    RUN_TEST(test_supervisor_terminal_fence);
    RUN_TEST(test_lease_idempotent);
    RUN_TEST(test_session_rollover);
    return UNITY_END();
}
