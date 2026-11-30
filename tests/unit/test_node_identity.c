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

static void test_legal_roles_and_address_bounds(void)
{
    static const uint8_t addresses[] = {1u, 254u};
    irr_node_identity_t id, out;
    for (uint8_t role = 0u; role <= 1u; role++) {
        for (size_t i = 0u; i < sizeof(addresses); i++) {
            irr_node_identity_make(&id, UINT32_MAX, role, addresses[i]);
            TEST_ASSERT_TRUE(irr_node_identity_valid(&id));
            TEST_ASSERT_TRUE(irr_node_identity_store(&media, OFF, &id));
            TEST_ASSERT_TRUE(irr_node_identity_load(&media, OFF, &out));
            TEST_ASSERT_EQUAL_MEMORY(&id, &out, sizeof(id));
        }
    }
}

static void test_crc_valid_illegal_fields_rejected_without_store_mutation(void)
{
    static const uint8_t fields[][2] = {{2u, 1u}, {255u, 1u}, {0u, 0u}, {1u, 255u}};
    irr_node_identity_t id, out;
    uint8_t saved[SIZE];
    irr_node_identity_make(&id, 123u, 0u, 1u);
    TEST_ASSERT_TRUE(irr_node_identity_store(&media, OFF, &id));
    memcpy(saved, backing, sizeof(saved));
    for (size_t i = 0u; i < sizeof(fields) / sizeof(fields[0]); i++) {
        /* make computes a correct CRC even for deliberately illegal fields. */
        irr_node_identity_make(&id, 456u, fields[i][0], fields[i][1]);
        TEST_ASSERT_FALSE(irr_node_identity_valid(&id));
        TEST_ASSERT_FALSE(irr_node_identity_store(&media, OFF, &id));
        TEST_ASSERT_EQUAL_MEMORY(saved, backing, sizeof(saved));
        memcpy(backing + OFF, &id, sizeof(id));
        TEST_ASSERT_FALSE(irr_node_identity_load(&media, OFF, &out));
        memcpy(backing, saved, sizeof(saved));
    }
    irr_node_identity_make(&id, 123u, 0u, 1u);
    id.crc ^= 1u;
    TEST_ASSERT_FALSE(irr_node_identity_store(&media, OFF, &id));
    id.magic ^= 1u;
    TEST_ASSERT_FALSE(irr_node_identity_store(&media, OFF, &id));
    TEST_ASSERT_FALSE(irr_node_identity_store(&media, OFF, NULL));
    TEST_ASSERT_EQUAL_MEMORY(saved, backing, sizeof(saved));
}

static void test_role_bound_loading_rejects_other_firmware_identity(void)
{
    irr_node_identity_t id, out;
    for (uint8_t role = 0; role <= 1; ++role) {
        irr_node_identity_make(&id, 42, role, 254);
        TEST_ASSERT_TRUE(irr_node_identity_store(&media, OFF, &id));
        TEST_ASSERT_TRUE(irr_node_identity_load_role(&media, OFF, role, &out));
        TEST_ASSERT_EQUAL_UINT8(role, out.role);
        TEST_ASSERT_FALSE(irr_node_identity_load_role(&media, OFF, (uint8_t)(1 - role), &out));
        TEST_ASSERT_FALSE(irr_node_identity_load_role(&media, OFF, 2, &out));
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_role_bound_loading_rejects_other_firmware_identity);
    RUN_TEST(test_roundtrip);
    RUN_TEST(test_blank_returns_false);
    RUN_TEST(test_corrupt_returns_false);
    RUN_TEST(test_legal_roles_and_address_bounds);
    RUN_TEST(test_crc_valid_illegal_fields_rejected_without_store_mutation);
    return UNITY_END();
}
