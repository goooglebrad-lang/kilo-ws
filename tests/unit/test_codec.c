#include "unity.h"

#include <string.h>

#include "shared/comm/codec.h"
#include "shared/comm/codec_json.h"
#include "shared/comm/crc24.h"

void setUp(void) {}
void tearDown(void) {}

static void test_ping_roundtrip(void)
{
    irr_msg_t m;
    memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_PING;
    m.u.ping.seq = 0xDEADBEEF;

    uint8_t buf[IRR_CODEC_MAX_SIZE];
    size_t len = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK, irr_msg_pack(&m, buf, sizeof(buf), &len));
    TEST_ASSERT_EQUAL_INT(9, len);

    irr_msg_t out;
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK, irr_msg_unpack(buf, len, &out));
    TEST_ASSERT_EQUAL_INT(IRR_MSG_PING, out.type);
    TEST_ASSERT_EQUAL_UINT32(0xDEADBEEF, out.u.ping.seq);
}

static void test_telemetry_roundtrip(void)
{
    irr_msg_t m;
    memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_TELEMETRY;
    m.u.telemetry.device_id = 0x01020304;
    m.u.telemetry.value = -2;
    m.u.telemetry.scale = -3;
    m.u.telemetry.timestamp_us = 0x0102030405060708LL;
    m.u.telemetry.quality = 2;

    uint8_t buf[IRR_CODEC_MAX_SIZE];
    size_t len = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK, irr_msg_pack(&m, buf, sizeof(buf), &len));
    TEST_ASSERT_EQUAL_INT(26, len);

    irr_msg_t out;
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK, irr_msg_unpack(buf, len, &out));
    TEST_ASSERT_EQUAL_INT(IRR_MSG_TELEMETRY, out.type);
    TEST_ASSERT_EQUAL_UINT32(0x01020304, out.u.telemetry.device_id);
    TEST_ASSERT_EQUAL_INT32(-2, out.u.telemetry.value);
    TEST_ASSERT_EQUAL_INT32(-3, out.u.telemetry.scale);
    TEST_ASSERT_EQUAL_INT64(0x0102030405060708LL, out.u.telemetry.timestamp_us);
    TEST_ASSERT_EQUAL_UINT8(2, out.u.telemetry.quality);
}

static void test_discovery_command_roundtrip(void)
{
    uint8_t buf[IRR_CODEC_MAX_SIZE];
    size_t len = 0;
    irr_msg_t out;

    /* HELLO has an empty payload (5 = version + type + CRC24). */
    irr_msg_t hello;
    memset(&hello, 0, sizeof(hello));
    hello.type = IRR_MSG_HELLO;
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK, irr_msg_pack(&hello, buf, sizeof(buf), &len));
    TEST_ASSERT_EQUAL_INT(5, len);
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK, irr_msg_unpack(buf, len, &out));
    TEST_ASSERT_EQUAL_INT(IRR_MSG_HELLO, out.type);

    irr_msg_t ack;
    memset(&ack, 0, sizeof(ack));
    ack.type = IRR_MSG_HELLO_ACK;
    ack.u.hello_ack.serial = 0x00000005u;
    ack.u.hello_ack.role = IRR_DEV_ROLE_PC;
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK, irr_msg_pack(&ack, buf, sizeof(buf), &len));
    TEST_ASSERT_EQUAL_INT(10, len); /* version + type + serial + role + CRC24 */
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK, irr_msg_unpack(buf, len, &out));
    TEST_ASSERT_EQUAL_INT(IRR_MSG_HELLO_ACK, out.type);
    TEST_ASSERT_EQUAL_UINT32(0x00000005u, out.u.hello_ack.serial);
    TEST_ASSERT_EQUAL_UINT8(IRR_DEV_ROLE_PC, out.u.hello_ack.role);

    irr_msg_t status;
    memset(&status, 0, sizeof(status));
    status.type = IRR_MSG_STATUS_ACK;
    status.u.status_ack.open = true;
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK, irr_msg_pack(&status, buf, sizeof(buf), &len));
    TEST_ASSERT_EQUAL_INT(6, len); /* version + type + open + CRC24 */
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK, irr_msg_unpack(buf, len, &out));
    TEST_ASSERT_EQUAL_INT(IRR_MSG_STATUS_ACK, out.type);
    TEST_ASSERT_TRUE(out.u.status_ack.open);
}

static void test_telemetry_wire_layout(void)
{
    irr_msg_t m;
    memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_TELEMETRY;
    m.u.telemetry.device_id = 0x01020304;
    m.u.telemetry.value = -2;
    m.u.telemetry.scale = -3;
    m.u.telemetry.timestamp_us = 0x0102030405060708LL;
    m.u.telemetry.quality = 2;

    uint8_t buf[IRR_CODEC_MAX_SIZE];
    size_t len = 0;
    irr_msg_pack(&m, buf, sizeof(buf), &len);

    /* header + payload (little-endian) */
    uint8_t expect[23] = {
        0x01,             /* version */
        0x01,             /* type = telemetry */
        0x04, 0x03, 0x02, 0x01, /* device_id */
        0xFE, 0xFF, 0xFF, 0xFF, /* value = -2 */
        0xFD, 0xFF, 0xFF, 0xFF, /* scale = -3 */
        0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01, /* timestamp */
        0x02              /* quality */
    };
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, buf, 23);

    /* CRC24 over header+payload */
    uint32_t crc = irr_crc24(buf, 23);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)(crc >> 16), buf[23]);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)(crc >> 8), buf[24]);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)crc, buf[25]);
}

static void test_trailing_rejected(void)
{
    irr_msg_t m;
    memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_PING;
    m.u.ping.seq = 1;

    uint8_t buf[IRR_CODEC_MAX_SIZE + 1];
    size_t len = 0;
    irr_msg_pack(&m, buf, sizeof(buf), &len);
    buf[len] = 0xAA; /* append a trailing byte */

    irr_msg_t out;
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_ERR_TRAILING, irr_msg_unpack(buf, len + 1, &out));
}

static void test_short_rejected(void)
{
    irr_msg_t m;
    memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_TELEMETRY;
    uint8_t buf[IRR_CODEC_MAX_SIZE];
    size_t len = 0;
    irr_msg_pack(&m, buf, sizeof(buf), &len);

    irr_msg_t out;
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_ERR_SHORT, irr_msg_unpack(buf, len - 1, &out));
}

static void test_crc_bit_error_rejected(void)
{
    irr_msg_t m;
    memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_TELEMETRY;
    m.u.telemetry.device_id = 42;
    uint8_t buf[IRR_CODEC_MAX_SIZE];
    size_t len = 0;
    irr_msg_pack(&m, buf, sizeof(buf), &len);

    buf[5] ^= 0x01; /* flip a payload bit */

    irr_msg_t out;
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_ERR_CRC, irr_msg_unpack(buf, len, &out));
}

static void test_unknown_version_and_type(void)
{
    irr_msg_t m;
    memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_PING;
    uint8_t buf[IRR_CODEC_MAX_SIZE];
    size_t len = 0;
    irr_msg_pack(&m, buf, sizeof(buf), &len);

    irr_msg_t out;
    buf[0] = 2; /* bad version */
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_ERR_UNKNOWN_VERSION, irr_msg_unpack(buf, len, &out));

    irr_msg_pack(&m, buf, sizeof(buf), &len);
    buf[1] = 0xFF; /* bad type */
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_ERR_UNKNOWN_TYPE, irr_msg_unpack(buf, len, &out));
}

static void test_overflow(void)
{
    irr_msg_t m;
    memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_TELEMETRY;
    uint8_t small[4];
    size_t len = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_ERR_OVERFLOW, irr_msg_pack(&m, small, sizeof(small), &len));
}

static void test_json_roundtrip(void)
{
    irr_msg_t m;
    memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_TELEMETRY;
    m.u.telemetry.device_id = 7;
    m.u.telemetry.value = -1234;
    m.u.telemetry.scale = -3;
    m.u.telemetry.timestamp_us = 123456789;
    m.u.telemetry.quality = 2;

    char jbuf[256];
    size_t jlen = 0;
    TEST_ASSERT_EQUAL_INT(IRR_JSON_OK, irr_msg_json_encode(&m, jbuf, sizeof(jbuf), &jlen));

    irr_msg_t out;
    TEST_ASSERT_EQUAL_INT(IRR_JSON_OK, irr_msg_json_decode(jbuf, jlen, &out));
    TEST_ASSERT_EQUAL_INT(IRR_MSG_TELEMETRY, out.type);
    TEST_ASSERT_EQUAL_UINT32(7, out.u.telemetry.device_id);
    TEST_ASSERT_EQUAL_INT32(-1234, out.u.telemetry.value);
    TEST_ASSERT_EQUAL_INT64(123456789, out.u.telemetry.timestamp_us);
}

static void test_json_rejects_nan(void)
{
    const char *json = "{\"type\":\"ping\",\"seq\":NaN}";
    irr_msg_t out;
    TEST_ASSERT_EQUAL_INT(IRR_JSON_ERR_NAN, irr_msg_json_decode(json, strlen(json), &out));
}

static void test_json_rejects_unknown_field(void)
{
    const char *json = "{\"type\":\"ping\",\"seq\":1,\"bogus\":2}";
    irr_msg_t out;
    TEST_ASSERT_EQUAL_INT(IRR_JSON_ERR_UNKNOWN_FIELD, irr_msg_json_decode(json, strlen(json), &out));
}

static void test_json_rejects_missing_field(void)
{
    const char *json = "{\"type\":\"telemetry\",\"device_id\":1}";
    irr_msg_t out;
    TEST_ASSERT_EQUAL_INT(IRR_JSON_ERR_MISSING_FIELD, irr_msg_json_decode(json, strlen(json), &out));
}

static void test_json_rejects_trailing(void)
{
    const char *json = "{\"type\":\"ping\",\"seq\":1} garbage";
    irr_msg_t out;
    TEST_ASSERT_EQUAL_INT(IRR_JSON_ERR_TRAILING, irr_msg_json_decode(json, strlen(json), &out));
}

static void test_fuzz_single_bit_mutations(void)
{
    irr_msg_t m;
    memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_TELEMETRY;
    m.u.telemetry.device_id = 0x12345678;
    m.u.telemetry.value = 1234;
    m.u.telemetry.scale = -3;
    m.u.telemetry.timestamp_us = 999999;
    m.u.telemetry.quality = 2;

    uint8_t buf[IRR_CODEC_MAX_SIZE];
    size_t len = 0;
    irr_msg_pack(&m, buf, sizeof(buf), &len);

    int rejected = 0;
    int total = 0;
    for (size_t i = 0; i < len; i++) {
        for (int bit = 0; bit < 8; bit++) {
            uint8_t orig = buf[i];
            buf[i] ^= (uint8_t)(1 << bit);
            irr_msg_t out;
            if (irr_msg_unpack(buf, len, &out) != IRR_CODEC_OK) {
                rejected++;
            }
            total++;
            buf[i] = orig;
        }
    }
    TEST_ASSERT_EQUAL_INT(total, rejected); /* every single-bit mutation rejected */
}

static void test_hello_ack_role_budget(void)
{
    /* HELLO_ACK payload = serial(4) + role(1) = 5; packed = 2 + 5 + 3 = 10,
     * still well within the 32-byte IRR_CODEC_MAX_SIZE budget. */
    TEST_ASSERT_EQUAL_UINT32(5, irr_msg_payload_size(IRR_MSG_HELLO_ACK));
    TEST_ASSERT_EQUAL_UINT32(10, irr_msg_packed_size(IRR_MSG_HELLO_ACK));
    TEST_ASSERT_TRUE(irr_msg_packed_size(IRR_MSG_HELLO_ACK) <= IRR_CODEC_MAX_SIZE);

    irr_msg_t m;
    memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_HELLO_ACK;
    m.u.hello_ack.serial = 0x01020304u;
    m.u.hello_ack.role = IRR_DEV_ROLE_VC;

    uint8_t buf[IRR_CODEC_MAX_SIZE];
    size_t len = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK, irr_msg_pack(&m, buf, sizeof(buf), &len));
    TEST_ASSERT_EQUAL_UINT8(IRR_DEV_ROLE_VC, buf[6]); /* role byte after serial */

    irr_msg_t out;
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK, irr_msg_unpack(buf, len, &out));
    TEST_ASSERT_EQUAL_UINT32(0x01020304u, out.u.hello_ack.serial);
    TEST_ASSERT_EQUAL_UINT8(IRR_DEV_ROLE_VC, out.u.hello_ack.role);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_ping_roundtrip);
    RUN_TEST(test_telemetry_roundtrip);
    RUN_TEST(test_discovery_command_roundtrip);
    RUN_TEST(test_hello_ack_role_budget);
    RUN_TEST(test_telemetry_wire_layout);
    RUN_TEST(test_trailing_rejected);
    RUN_TEST(test_short_rejected);
    RUN_TEST(test_crc_bit_error_rejected);
    RUN_TEST(test_unknown_version_and_type);
    RUN_TEST(test_overflow);
    RUN_TEST(test_json_roundtrip);
    RUN_TEST(test_json_rejects_nan);
    RUN_TEST(test_json_rejects_unknown_field);
    RUN_TEST(test_json_rejects_missing_field);
    RUN_TEST(test_json_rejects_trailing);
    RUN_TEST(test_fuzz_single_bit_mutations);
    return UNITY_END();
}
