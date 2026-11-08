// Requirements: COM-T-010
#include "unity.h"

#include <string.h>

#include "shared/comm/node_identity.h"

#define SIZE 256u
#define OFF 64u

static uint8_t backing[SIZE];
static irr_media_t media;

void setUp(void)
{
    memset(backing, 0xFF, sizeof(backing));
    irr_media_init(&media, IRR_MEDIA_NOR, backing, SIZE, 16u);
}

void tearDown(void) {}

static void test_roundtrip(void)
{
    irr_node_identity_t id;
    irr_node_identity_t out;

    irr_node_identity_make(&id, 1234u, 1u, 7u);
    TEST_ASSERT_TRUE(irr_node_identity_valid(&id));
    TEST_ASSERT_TRUE(irr_node_identity_store(&media, OFF, &id));

    TEST_ASSERT_TRUE(irr_node_identity_load(&media, OFF, &out));
    TEST_ASSERT_EQUAL_UINT32(1234u, out.serial);
    TEST_ASSERT_EQUAL_UINT8(1u, out.role);
    TEST_ASSERT_EQUAL_UINT8(7u, out.address);
}

static void test_blank_returns_false(void)
{
    irr_node_identity_t out;
    TEST_ASSERT_FALSE(irr_node_identity_load(&media, OFF, &out));
}

static void test_corrupt_returns_false(void)
{
    irr_node_identity_t id;
    irr_node_identity_t out;

    irr_node_identity_make(&id, 9u, 0u, 3u);
    TEST_ASSERT_TRUE(irr_node_identity_store(&media, OFF, &id));

    /* Corrupt a payload byte: the CRC must reject it. */
    backing[OFF + 6] ^= 0xFFu;
    TEST_ASSERT_FALSE(irr_node_identity_load(&media, OFF, &out));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_roundtrip);
    RUN_TEST(test_blank_returns_false);
    RUN_TEST(test_corrupt_returns_false);
    return UNITY_END();
}
