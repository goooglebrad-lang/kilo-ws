// Requirements: FLS-T-001
#include "unity.h"

#include "shared/data/media.h"

#include <string.h>

#define REC_BUF 64u

typedef struct {
    uint8_t mem[REC_BUF];
    int read_calls;
    int write_calls;
    int erase_calls;
    int sync_calls;
    uint32_t last_off;
    uint32_t last_len;
    uint8_t last_write[REC_BUF];
    int read_result;
    int write_result;
    int erase_result;
    int sync_result;
} rec_ctx_t;

static void rec_reset(rec_ctx_t *c)
{
    memset(c, 0, sizeof(*c));
    memset(c->mem, 0xFF, sizeof(c->mem));
}

static int rec_read(void *vctx, uint32_t off, uint8_t *dst, uint32_t len)
{
    rec_ctx_t *c = (rec_ctx_t *)vctx;
    c->read_calls++;
    c->last_off = off;
    c->last_len = len;
    if (c->read_result != IRR_MEDIA_OK) {
        return c->read_result;
    }
    memcpy(dst, &c->mem[off], len);
    return IRR_MEDIA_OK;
}

static int rec_write(void *vctx, uint32_t off, const uint8_t *src, uint32_t len)
{
    rec_ctx_t *c = (rec_ctx_t *)vctx;
    c->write_calls++;
    c->last_off = off;
    c->last_len = len;
    if (len <= REC_BUF) {
        memcpy(c->last_write, src, (size_t)len);
    }
    if (c->write_result != IRR_MEDIA_OK) {
        return c->write_result;
    }
    memcpy(&c->mem[off], src, (size_t)len);
    return IRR_MEDIA_OK;
}

static int rec_erase(void *vctx, uint32_t off, uint32_t len)
{
    rec_ctx_t *c = (rec_ctx_t *)vctx;
    c->erase_calls++;
    c->last_off = off;
    c->last_len = len;
    if (c->erase_result != IRR_MEDIA_OK) {
        return c->erase_result;
    }
    memset(&c->mem[off], 0xFF, (size_t)len);
    return IRR_MEDIA_OK;
}

static int rec_sync(void *vctx)
{
    rec_ctx_t *c = (rec_ctx_t *)vctx;
    c->sync_calls++;
    return c->sync_result;
}

static const irr_media_ops_t REC_OPS = {
    rec_read, rec_write, rec_erase, rec_sync,
};

static const irr_media_ops_t NO_SYNC_OPS = {
    rec_read, rec_write, rec_erase, NULL,
};

static void init_rec(irr_media_t *m, rec_ctx_t *c, irr_media_kind_t kind,
                     uint32_t size, uint32_t erase_size)
{
    rec_reset(c);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
                          irr_media_init_backend(m, kind, &REC_OPS, c, size,
                                                 erase_size));
}

void setUp(void) {}
void tearDown(void) {}

static void test_nor_program_and_erase(void)
{
    uint8_t backing[32];
    irr_media_t m;
    irr_media_init(&m, IRR_MEDIA_NOR, backing, sizeof(backing), 16);

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_erase(&m, 0, 16));
    TEST_ASSERT_EQUAL_UINT8(0xFF, backing[0]);

    const uint8_t prog[2] = {0x00, 0x0F};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 0, prog, 2));
    TEST_ASSERT_EQUAL_UINT8(0x00, backing[0]);
    TEST_ASSERT_EQUAL_UINT8(0x0F, backing[1]);

    /* Setting a 0 back to 1 requires erase. */
    const uint8_t bad[2] = {0xFF, 0xFF};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_PROGRAM, irr_media_write(&m, 0, bad, 2));
}

static void test_fram_byte_write(void)
{
    uint8_t backing[8];
    irr_media_t m;
    irr_media_init(&m, IRR_MEDIA_FRAM, backing, sizeof(backing), 1);

    const uint8_t data[3] = {0xAA, 0x55, 0x01};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 2, data, 3));
    TEST_ASSERT_EQUAL_UINT8(0xAA, backing[2]);
    TEST_ASSERT_EQUAL_UINT8(0x01, backing[4]);

    /* FRAM is idempotent: overwrite any value. */
    const uint8_t over = 0x00;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 2, &over, 1));
    TEST_ASSERT_EQUAL_UINT8(0x00, backing[2]);
}

static void test_sd_alignment(void)
{
    uint8_t backing[512];
    irr_media_t m;
    irr_media_init(&m, IRR_MEDIA_SD, backing, sizeof(backing), 512);

    const uint8_t data[2] = {1, 2};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ALIGN, irr_media_write(&m, 1, data, 2));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ALIGN, irr_media_write(&m, 0, data, 2));

    uint8_t block[512];
    for (int i = 0; i < 512; i++) {
        block[i] = (uint8_t)i;
    }
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 0, block, 512));
}

static void test_bounds(void)
{
    uint8_t backing[4];
    irr_media_t m;
    irr_media_init(&m, IRR_MEDIA_FRAM, backing, sizeof(backing), 1);

    uint8_t buf[4];
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS, irr_media_read(&m, 2, buf, 4));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS, irr_media_write(&m, 3, buf, 2));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS, irr_media_read(&m, 0xFFFFFFFFu, buf, 0));
}

static void test_fault_injection(void)
{
    uint8_t backing[16];
    irr_media_t m;
    irr_media_init(&m, IRR_MEDIA_FRAM, backing, sizeof(backing), 1);

    m.fault.fail_write_off = 4;
    const uint8_t data[8] = {0};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_FAULT, irr_media_write(&m, 0, data, 8));
    TEST_ASSERT_EQUAL_UINT32(1, m.fault.faults);
    TEST_ASSERT_EQUAL_UINT32(IRR_FAULT_NONE, m.fault.fail_write_off);

    /* Single-shot: a second write succeeds. */
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 0, data, 8));
}

static void test_memory_sync_and_fail_sync(void)
{
    uint8_t backing[8];
    irr_media_t m;
    irr_media_init(&m, IRR_MEDIA_FRAM, backing, sizeof(backing), 1);

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_sync(&m));

    m.fault.fail_sync = true;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_FAULT, irr_media_sync(&m));
    TEST_ASSERT_EQUAL_UINT32(1, m.fault.faults);
    TEST_ASSERT_FALSE(m.fault.fail_sync);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_sync(&m));
}

static void test_backend_records_operations(void)
{
    irr_media_t m;
    rec_ctx_t c;
    init_rec(&m, &c, IRR_MEDIA_FRAM, 64, 1);

    const uint8_t data[4] = {0x11, 0x22, 0x33, 0x44};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 4, data, 4));
    TEST_ASSERT_EQUAL_INT(1, c.write_calls);
    TEST_ASSERT_EQUAL_UINT32(4, c.last_off);
    TEST_ASSERT_EQUAL_UINT32(4, c.last_len);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(data, c.last_write, 4);

    uint8_t out[4] = {0};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_read(&m, 4, out, 4));
    TEST_ASSERT_EQUAL_INT(1, c.read_calls);
    TEST_ASSERT_EQUAL_UINT32(4, c.last_off);
    TEST_ASSERT_EQUAL_UINT32(4, c.last_len);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(data, out, 4);

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_erase(&m, 0, 4));
    TEST_ASSERT_EQUAL_INT(1, c.erase_calls);
    TEST_ASSERT_EQUAL_UINT32(0, c.last_off);
    TEST_ASSERT_EQUAL_UINT32(4, c.last_len);
    TEST_ASSERT_EQUAL_UINT8(0xFF, c.mem[0]);

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_sync(&m));
    TEST_ASSERT_EQUAL_INT(1, c.sync_calls);
}

static void test_backend_zero_length_and_null(void)
{
    irr_media_t m;
    rec_ctx_t c;
    init_rec(&m, &c, IRR_MEDIA_FRAM, 16, 1);

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_read(&m, 0, NULL, 0));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 0, NULL, 0));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_erase(&m, 0, 0));
    TEST_ASSERT_EQUAL_INT(0, c.read_calls);
    TEST_ASSERT_EQUAL_INT(0, c.write_calls);
    TEST_ASSERT_EQUAL_INT(0, c.erase_calls);

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_read(&m, 0, NULL, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_write(&m, 0, NULL, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_read(NULL, 0, NULL, 0));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_write(NULL, 0, NULL, 0));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_erase(NULL, 0, 0));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_sync(NULL));
    TEST_ASSERT_EQUAL_INT(0, c.read_calls);
    TEST_ASSERT_EQUAL_INT(0, c.write_calls);
}

static void test_backend_bounds_and_alignment_skip_callbacks(void)
{
    irr_media_t m;
    rec_ctx_t c;
    init_rec(&m, &c, IRR_MEDIA_FRAM, 16, 1);

    uint8_t buf[16] = {0};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS, irr_media_read(&m, 2, buf, 15));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS, irr_media_write(&m, 2, buf, 15));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS, irr_media_erase(&m, 2, 15));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS,
                          irr_media_read(&m, 0xFFFFFFFFu, buf, 1));
    TEST_ASSERT_EQUAL_INT(0, c.read_calls);
    TEST_ASSERT_EQUAL_INT(0, c.write_calls);
    TEST_ASSERT_EQUAL_INT(0, c.erase_calls);

    init_rec(&m, &c, IRR_MEDIA_SD, 512, 512);
    const uint8_t data[2] = {1, 2};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ALIGN, irr_media_write(&m, 1, data, 2));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ALIGN, irr_media_write(&m, 0, data, 2));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ALIGN, irr_media_erase(&m, 1, 1));
    TEST_ASSERT_EQUAL_INT(0, c.write_calls);
    TEST_ASSERT_EQUAL_INT(0, c.erase_calls);
}

static void test_backend_init_validation(void)
{
    rec_ctx_t c;
    irr_media_t m;
    uint8_t backing[8];
    rec_reset(&c);

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG,
                          irr_media_init_backend(NULL, IRR_MEDIA_FRAM, &REC_OPS,
                                                 &c, 8, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG,
                          irr_media_init_backend(&m, IRR_MEDIA_FRAM, NULL, &c, 8,
                                                 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG,
                          irr_media_init_backend(&m, IRR_MEDIA_FRAM, &REC_OPS,
                                                 NULL, 8, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG,
                          irr_media_init_backend(&m, (irr_media_kind_t)99,
                                                 &REC_OPS, &c, 8, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG,
                          irr_media_init_backend(&m, IRR_MEDIA_FRAM, &REC_OPS,
                                                 &c, 0, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG,
                          irr_media_init_backend(&m, IRR_MEDIA_FRAM, &REC_OPS,
                                                 &c, 8, 0));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG,
                          irr_media_init_backend(&m, IRR_MEDIA_FRAM, &REC_OPS,
                                                 &c, 10, 4));

    irr_media_ops_t missing[3] = {REC_OPS, REC_OPS, REC_OPS};
    missing[0].read = NULL;
    missing[1].write = NULL;
    missing[2].erase = NULL;
    for (int i = 0; i < 3; i++) {
        TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG,
                              irr_media_init_backend(&m, IRR_MEDIA_FRAM,
                                                     &missing[i], &c, 8, 1));
    }

    /* A rejected re-init must not disturb the existing configuration. */
    irr_media_init(&m, IRR_MEDIA_FRAM, backing, sizeof(backing), 1);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG,
                          irr_media_init_backend(&m, IRR_MEDIA_FRAM, &REC_OPS,
                                                 &c, 9, 4));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_FRAM, m.kind);
    TEST_ASSERT_EQUAL_UINT32(8, m.size);
    TEST_ASSERT_EQUAL_PTR(backing, m.backing);
    TEST_ASSERT_NULL(m.ops);

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
                          irr_media_init_backend(&m, IRR_MEDIA_FRAM,
                                                 &NO_SYNC_OPS, &c, 8, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_UNAVAILABLE, irr_media_sync(&m));
}

static void test_backend_error_propagation(void)
{
    irr_media_t m;
    rec_ctx_t c;
    init_rec(&m, &c, IRR_MEDIA_FRAM, 64, 1);

    uint8_t buf[4] = {0};
    const uint8_t data[4] = {1, 2, 3, 4};

    c.read_result = -42;
    TEST_ASSERT_EQUAL_INT(-42, irr_media_read(&m, 0, buf, 4));
    TEST_ASSERT_EQUAL_INT(1, c.read_calls);

    c.write_result = -43;
    TEST_ASSERT_EQUAL_INT(-43, irr_media_write(&m, 0, data, 4));
    TEST_ASSERT_EQUAL_INT(1, c.write_calls);

    c.erase_result = -44;
    TEST_ASSERT_EQUAL_INT(-44, irr_media_erase(&m, 0, 4));
    TEST_ASSERT_EQUAL_INT(1, c.erase_calls);

    c.sync_result = -45;
    TEST_ASSERT_EQUAL_INT(-45, irr_media_sync(&m));
    TEST_ASSERT_EQUAL_INT(1, c.sync_calls);
}

static void test_backend_injected_failures(void)
{
    irr_media_t m;
    rec_ctx_t c;
    init_rec(&m, &c, IRR_MEDIA_FRAM, 16, 1);
    const uint8_t data[8] = {0};

    m.fault.fail_write_off = 4;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_FAULT, irr_media_write(&m, 0, data, 8));
    TEST_ASSERT_EQUAL_INT(0, c.write_calls);
    TEST_ASSERT_EQUAL_UINT32(IRR_FAULT_NONE, m.fault.fail_write_off);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 0, data, 8));
    TEST_ASSERT_EQUAL_INT(1, c.write_calls);

    m.fault.fail_read_off = 2;
    uint8_t buf[4];
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_FAULT, irr_media_read(&m, 0, buf, 4));
    TEST_ASSERT_EQUAL_INT(0, c.read_calls);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_read(&m, 0, buf, 4));
    TEST_ASSERT_EQUAL_INT(1, c.read_calls);

    m.fault.fail_erase_off = 0;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_FAULT, irr_media_erase(&m, 0, 4));
    TEST_ASSERT_EQUAL_INT(0, c.erase_calls);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_erase(&m, 0, 4));
    TEST_ASSERT_EQUAL_INT(1, c.erase_calls);

    uint32_t faults = m.fault.faults;
    m.fault.fail_sync = true;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_FAULT, irr_media_sync(&m));
    TEST_ASSERT_EQUAL_INT(0, c.sync_calls);
    TEST_ASSERT_FALSE(m.fault.fail_sync);
    TEST_ASSERT_EQUAL_UINT32(faults + 1u, m.fault.faults);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_sync(&m));
    TEST_ASSERT_EQUAL_INT(1, c.sync_calls);
}

static void test_backend_torn_write(void)
{
    irr_media_t m;
    rec_ctx_t c;
    init_rec(&m, &c, IRR_MEDIA_FRAM, 16, 1);
    const uint8_t data[4] = {1, 2, 3, 4};

    m.fault.tear_write_after = 2;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_FAULT, irr_media_write(&m, 0, data, 4));
    TEST_ASSERT_EQUAL_INT(1, c.write_calls);
    TEST_ASSERT_EQUAL_UINT32(2, c.last_len);
    TEST_ASSERT_EQUAL_UINT8(1, c.mem[0]);
    TEST_ASSERT_EQUAL_UINT8(2, c.mem[1]);
    TEST_ASSERT_EQUAL_UINT8(0xFF, c.mem[2]);
    TEST_ASSERT_EQUAL_UINT32(IRR_FAULT_NONE, m.fault.tear_write_after);
    TEST_ASSERT_EQUAL_UINT32(1, m.fault.faults);

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 0, data, 4));
    TEST_ASSERT_EQUAL_INT(2, c.write_calls);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(data, c.mem, 4);

    init_rec(&m, &c, IRR_MEDIA_FRAM, 16, 1);
    m.fault.tear_write_after = 0;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_FAULT, irr_media_write(&m, 0, data, 4));
    TEST_ASSERT_EQUAL_INT(0, c.write_calls);
    TEST_ASSERT_EQUAL_UINT8(0xFF, c.mem[0]);
}

static void test_backend_owns_programming_physics(void)
{
    irr_media_t m;
    rec_ctx_t c;
    init_rec(&m, &c, IRR_MEDIA_NOR, 64, 16);

    c.mem[0] = 0x00;
    const uint8_t one = 0xFF;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 0, &one, 1));
    TEST_ASSERT_EQUAL_INT(1, c.write_calls);
    TEST_ASSERT_EQUAL_UINT8(0xFF, c.mem[0]);
}

static void test_unconfigured_or_missing_backing_is_not_durable(void)
{
    irr_media_t m = {0};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_sync(&m));
    irr_media_init(&m, IRR_MEDIA_FRAM, NULL, 16, 1);
    uint8_t byte = 0;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_read(&m, 0, &byte, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_write(&m, 0, &byte, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_erase(&m, 0, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_sync(&m));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_nor_program_and_erase);
    RUN_TEST(test_fram_byte_write);
    RUN_TEST(test_sd_alignment);
    RUN_TEST(test_bounds);
    RUN_TEST(test_fault_injection);
    RUN_TEST(test_memory_sync_and_fail_sync);
    RUN_TEST(test_backend_records_operations);
    RUN_TEST(test_backend_zero_length_and_null);
    RUN_TEST(test_backend_bounds_and_alignment_skip_callbacks);
    RUN_TEST(test_backend_init_validation);
    RUN_TEST(test_backend_error_propagation);
    RUN_TEST(test_backend_injected_failures);
    RUN_TEST(test_backend_torn_write);
    RUN_TEST(test_backend_owns_programming_physics);
    RUN_TEST(test_unconfigured_or_missing_backing_is_not_durable);
    return UNITY_END();
}
