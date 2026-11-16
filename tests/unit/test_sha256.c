// Requirements: SYS-T-005
#include "unity.h"
#include "shared/comm/sha256.h"
#include <string.h>

void setUp(void) {}
void tearDown(void) {}

static void equal_hex(const char *expected, const uint8_t digest[32])
{
    static const char digits[] = "0123456789abcdef";
    char text[65];
    for (unsigned i = 0; i < 32; ++i) {
        text[2u * i] = digits[digest[i] >> 4];
        text[2u * i + 1u] = digits[digest[i] & 15u];
    }
    text[64] = '\0';
    TEST_ASSERT_EQUAL_STRING(expected, text);
}

static void test_standard_vectors_and_nonmutating_final(void)
{
    static const struct { const char *input; const char *expected; } vectors[] = {
        {"", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
        {"abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
         "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"},
        {"abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu",
         "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1"}
    };
    for (unsigned i = 0; i < sizeof(vectors) / sizeof(vectors[0]); ++i) {
        size_t size = strlen(vectors[i].input);
        for (size_t split = 0; split <= size; ++split) {
            irr_sha256_ctx_t ctx;
            uint8_t out[32];
            TEST_ASSERT_TRUE(irr_sha256_init(&ctx));
            TEST_ASSERT_TRUE(irr_sha256_update(&ctx, vectors[i].input, split));
            TEST_ASSERT_TRUE(irr_sha256_update(&ctx, NULL, 0));
            TEST_ASSERT_TRUE(irr_sha256_update(&ctx, vectors[i].input + split, size - split));
            irr_sha256_ctx_t before = ctx;
            TEST_ASSERT_TRUE(irr_sha256_final(&ctx, out));
            equal_hex(vectors[i].expected, out);
            TEST_ASSERT_EQUAL_MEMORY(&before, &ctx, sizeof(ctx));
            TEST_ASSERT_TRUE(irr_sha256_final(&ctx, out));
            equal_hex(vectors[i].expected, out);
        }
    }
}

static void test_independent_padding_boundaries(void)
{
    // Python hashlib oracles for bytes(i % 251 for i in range(n)).
    static const struct { unsigned length; const char *digest; } cases[] = {
        {55, "463eb28e72f82e0a96c0a4cc53690c571281131f672aa229e0d45ae59b598b59"},
        {56, "da2ae4d6b36748f2a318f23e7ab1dfdf45acdc9d049bd80e59de82a60895f562"},
        {63, "29af2686fd53374a36b0846694cc342177e428d1647515f078784d69cdb9e488"},
        {64, "fdeab9acf3710362bd2658cdc9a29e8f9c757fcf9811603a8c447cd1d9151108"},
        {65, "4bfd2c8b6f1eec7a2afeb48b934ee4b2694182027e6d0fc075074f2fabb31781"},
        {120, "f52b23db1fbb6ded89ef42a23ce0c8922c45f25c50b568a93bf1c075420bbb7c"},
        {128, "471fb943aa23c511f6f72f8d1652d9c880cfa392ad80503120547703e56a2be5"},
        {129, "5099c6a56203f9687f7d33f4bfdf576d31dc91f6b695ecea38b2770c87631135"}
    };
    uint8_t bytes[129], out[32];
    for (unsigned i = 0; i < sizeof(bytes); ++i) bytes[i] = (uint8_t)i;
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        TEST_ASSERT_TRUE(irr_sha256(bytes, cases[i].length, out));
        equal_hex(cases[i].digest, out);
    }
}

static void test_million_byte_vector_and_failures(void)
{
    irr_sha256_ctx_t ctx;
    uint8_t block[1000], out[32], unchanged[32];
    memset(block, 'a', sizeof(block));
    TEST_ASSERT_TRUE(irr_sha256_init(&ctx));
    for (unsigned i = 0; i < 1000; ++i) TEST_ASSERT_TRUE(irr_sha256_update(&ctx, block, sizeof(block)));
    TEST_ASSERT_TRUE(irr_sha256_final(&ctx, out));
    equal_hex("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", out);
    memset(out, 0xa5, sizeof(out)); memcpy(unchanged, out, sizeof(out));
    TEST_ASSERT_FALSE(irr_sha256_init(NULL));
    TEST_ASSERT_TRUE(irr_sha256_init(&ctx));
    TEST_ASSERT_FALSE(irr_sha256_update(&ctx, NULL, 1));
    TEST_ASSERT_FALSE(irr_sha256_final(&ctx, out));
    TEST_ASSERT_EQUAL_MEMORY(unchanged, out, sizeof(out));
    TEST_ASSERT_TRUE(irr_sha256_init(&ctx));
    ctx.bytes = UINT64_MAX / 8u; ctx.used = (uint8_t)(ctx.bytes % 64u);
    TEST_ASSERT_FALSE(irr_sha256_update(&ctx, block, 1));
    TEST_ASSERT_FALSE(irr_sha256_final(&ctx, out));
    TEST_ASSERT_EQUAL_MEMORY(unchanged, out, sizeof(out));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_standard_vectors_and_nonmutating_final);
    RUN_TEST(test_independent_padding_boundaries);
    RUN_TEST(test_million_byte_vector_and_failures);
    return UNITY_END();
}
