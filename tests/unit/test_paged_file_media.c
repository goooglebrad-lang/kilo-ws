// Requirements: FLS-T-004
#define _POSIX_C_SOURCE 200809L

#include "unity.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "hal/host/paged_file_media.h"
#include "shared/control/journal.h"
#include "shared/data/operation_store.h"
#include "shared/data/clock_store.h"
#include "shared/data/media_region.h"

#define TEST_SIZE 1024u

static char g_dir[1024];
static char g_path[1280];
static char g_other_path[1280];

void setUp(void)
{
    memset(g_dir, 0, sizeof(g_dir));
    const char *tmpdir = getenv("TMPDIR");
    int dir_len = snprintf(g_dir, sizeof(g_dir), "%s/paged_file_media_XXXXXX",
                            tmpdir != NULL && *tmpdir != '\0' ? tmpdir : "/tmp");
    TEST_ASSERT_TRUE(dir_len > 0 && (size_t)dir_len < sizeof(g_dir));
    TEST_ASSERT_NOT_NULL(mkdtemp(g_dir));
    int n = snprintf(g_path, sizeof(g_path), "%s/media.bin", g_dir);
    TEST_ASSERT_TRUE(n > 0 && (size_t)n < sizeof(g_path));
    snprintf(g_other_path, sizeof(g_other_path), "%s/other.bin", g_dir);
}

void tearDown(void)
{
    (void)unlink(g_path);
    (void)unlink(g_other_path);
    (void)rmdir(g_dir);
}

static void assert_invalid(const irr_paged_file_media_t *p)
{
    TEST_ASSERT_EQUAL_INT(-1, p->fd);
    TEST_ASSERT_EQUAL_UINT32(0u, p->size);
    TEST_ASSERT_EQUAL_UINT32(0u, p->media.size);
    TEST_ASSERT_NULL(p->media.ops);
    TEST_ASSERT_NULL(p->media.ctx);
}

static void fill_pattern(uint8_t *buf, size_t len, uint8_t seed)
{
    for (size_t i = 0u; i < len; i++) {
        buf[i] = (uint8_t)(seed + (uint8_t)(i * 37u));
    }
}

static void read_file_all(const char *path, uint8_t *dst, size_t len)
{
    int fd = open(path, O_RDONLY);
    TEST_ASSERT_TRUE(fd >= 0);

    size_t got = 0u;
    while (got < len) {
        ssize_t n = read(fd, dst + got, len - got);
        TEST_ASSERT_TRUE(n > 0);
        got += (size_t)n;
    }
    (void)close(fd);
}

static void assert_media_bytes(irr_media_t *m, uint32_t off,
                               const uint8_t *expected, uint32_t len)
{
    uint8_t got[64];

    while (len != 0u) {
        uint32_t chunk = len < sizeof(got) ? len : (uint32_t)sizeof(got);
        TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
                              irr_media_read(m, off, got, chunk));
        TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, got, chunk);
        off += chunk;
        expected += chunk;
        len -= chunk;
    }
}

static void test_init_invalid_and_create_fills_ff(void)
{
    irr_paged_file_media_t p;
    uint8_t b[1] = {0};

    irr_paged_file_media_init(&p);
    assert_invalid(&p);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_read(&p.media, 0, b, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_write(&p.media, 0, b, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_erase(&p.media, 0, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_sync(&p.media));

    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
                          irr_paged_file_media_open(&p, g_path, TEST_SIZE, true));
    TEST_ASSERT_TRUE(p.fd >= 0);
    TEST_ASSERT_EQUAL_UINT32(TEST_SIZE, p.size);
    TEST_ASSERT_EQUAL_UINT32(TEST_SIZE, p.media.size);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_FRAM, p.media.kind);
    TEST_ASSERT_EQUAL_UINT32(1u, p.media.erase_size);
    TEST_ASSERT_EQUAL_PTR(&p, p.media.ctx);
    TEST_ASSERT_NOT_NULL(p.media.ops);

    uint8_t chunk[64];
    for (uint32_t off = 0u; off < TEST_SIZE; off += (uint32_t)sizeof(chunk)) {
        TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
                              irr_media_read(&p.media, off, chunk, sizeof(chunk)));
        for (size_t i = 0u; i < sizeof(chunk); i++) {
            TEST_ASSERT_EQUAL_UINT8(0xFFu, chunk[i]);
        }
    }

    struct stat st;
    TEST_ASSERT_EQUAL_INT(0, stat(g_path, &st));
    TEST_ASSERT_EQUAL_INT((int)TEST_SIZE, (int)st.st_size);

    irr_paged_file_media_close(&p);
    assert_invalid(&p);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_read(&p.media, 0, chunk, 1));
}

static void test_create_reopen_preserves_bytes(void)
{
    irr_paged_file_media_t p;
    uint8_t pattern[300];
    uint8_t ff[64];

    fill_pattern(pattern, sizeof(pattern), 0x10);

    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
                          irr_paged_file_media_open(&p, g_path, TEST_SIZE, true));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&p.media, 100u, pattern,
                                                        sizeof(pattern)));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_sync(&p.media));
    irr_paged_file_media_close(&p);

    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
                          irr_paged_file_media_open(&p, g_path, TEST_SIZE, false));
    TEST_ASSERT_EQUAL_UINT32(TEST_SIZE, p.media.size);
    assert_media_bytes(&p.media, 100u, pattern, sizeof(pattern));

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_read(&p.media, 0u, ff, sizeof(ff)));
    for (size_t i = 0u; i < sizeof(ff); i++) {
        TEST_ASSERT_EQUAL_UINT8(0xFFu, ff[i]);
    }
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
                          irr_media_read(&p.media, 400u, ff, sizeof(ff)));
    for (size_t i = 0u; i < sizeof(ff); i++) {
        TEST_ASSERT_EQUAL_UINT8(0xFFu, ff[i]);
    }

    irr_paged_file_media_close(&p);
}

static void test_create_collision_fails_unchanged(void)
{
    irr_paged_file_media_t p;
    uint8_t pattern[16];
    uint8_t before[256];
    uint8_t after[256];

    fill_pattern(pattern, sizeof(pattern), 0x31);

    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
                          irr_paged_file_media_open(&p, g_path, sizeof(before), true));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
                          irr_media_write(&p.media, 32u, pattern, sizeof(pattern)));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_sync(&p.media));
    irr_paged_file_media_close(&p);

    read_file_all(g_path, before, sizeof(before));

    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_ERR_EXISTS,
                          irr_paged_file_media_open(&p, g_path, sizeof(before), true));
    assert_invalid(&p);

    read_file_all(g_path, after, sizeof(after));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(before, after, sizeof(before));

    struct stat st;
    TEST_ASSERT_EQUAL_INT(0, stat(g_path, &st));
    TEST_ASSERT_EQUAL_INT((int)sizeof(before), (int)st.st_size);

    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
                          irr_paged_file_media_open(&p, g_path, sizeof(before), false));
    assert_media_bytes(&p.media, 32u, pattern, sizeof(pattern));
    irr_paged_file_media_close(&p);
}

static void test_wrong_size_fails_unchanged(void)
{
    irr_paged_file_media_t p;
    uint8_t pattern[64];
    uint8_t before[256];
    uint8_t after[256];

    fill_pattern(pattern, sizeof(pattern), 0x52);

    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
                          irr_paged_file_media_open(&p, g_path, sizeof(before), true));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
                          irr_media_write(&p.media, 0u, pattern, sizeof(pattern)));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_sync(&p.media));
    irr_paged_file_media_close(&p);

    read_file_all(g_path, before, sizeof(before));

    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_ERR_SIZE,
                          irr_paged_file_media_open(&p, g_path, sizeof(before) - 1u,
                                                    false));
    assert_invalid(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_ERR_SIZE,
                          irr_paged_file_media_open(&p, g_path, sizeof(before) + 1u,
                                                    false));
    assert_invalid(&p);

    read_file_all(g_path, after, sizeof(after));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(before, after, sizeof(before));

    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
                          irr_paged_file_media_open(&p, g_path, sizeof(before), false));
    assert_media_bytes(&p.media, 0u, pattern, sizeof(pattern));
    irr_paged_file_media_close(&p);
}

static void test_missing_existing_file_fails_without_creating(void)
{
    irr_paged_file_media_t p;
    struct stat st;

    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_ERR_IO,
                          irr_paged_file_media_open(&p, g_path, TEST_SIZE, false));
    assert_invalid(&p);
    TEST_ASSERT_NOT_EQUAL(0, stat(g_path, &st));
}

static void test_bounds_and_closed_use_rejected(void)
{
    irr_paged_file_media_t p;
    uint8_t buf[5] = {0};

    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
                          irr_paged_file_media_open(&p, g_path, 64u, true));

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS,
                          irr_media_read(&p.media, 64u, buf, 1u));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS,
                          irr_media_write(&p.media, 64u, buf, 1u));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS,
                          irr_media_erase(&p.media, 64u, 1u));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS,
                          irr_media_read(&p.media, 60u, buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS,
                          irr_media_write(&p.media, UINT32_MAX, buf, 2u));

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_read(&p.media, 63u, buf, 1u));
    TEST_ASSERT_EQUAL_UINT8(0xFFu, buf[0]);

    irr_paged_file_media_close(&p);
    assert_invalid(&p);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG,
                          irr_media_read(&p.media, 0u, buf, 1u));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG,
                          irr_media_write(&p.media, 0u, buf, 1u));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG,
                          irr_media_erase(&p.media, 0u, 1u));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_sync(&p.media));
}

static void test_writes_span_chunks_and_erase(void)
{
    irr_paged_file_media_t p;
    uint8_t data[1500];
    uint8_t ff[64];

    fill_pattern(data, sizeof(data), 0x77);

    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
                          irr_paged_file_media_open(&p, g_path, 2048u, true));

    /* Spans many 512-byte back-end chunks and the notional page boundary. */
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
                          irr_media_write(&p.media, 300u, data, sizeof(data)));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_sync(&p.media));
    assert_media_bytes(&p.media, 300u, data, sizeof(data));

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_read(&p.media, 299u, ff, 1u));
    TEST_ASSERT_EQUAL_UINT8(0xFFu, ff[0]);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_read(&p.media, 1800u, ff, 1u));
    TEST_ASSERT_EQUAL_UINT8(0xFFu, ff[0]);

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_erase(&p.media, 700u, 600u));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_sync(&p.media));
    for (uint32_t off = 700u; off < 1300u;) {
        uint32_t chunk = (1300u - off) < sizeof(ff) ? (1300u - off)
                                                     : (uint32_t)sizeof(ff);
        TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
                              irr_media_read(&p.media, off, ff, chunk));
        for (uint32_t i = 0u; i < chunk; i++) {
            TEST_ASSERT_EQUAL_UINT8(0xFFu, ff[i]);
        }
        off += chunk;
    }
    assert_media_bytes(&p.media, 300u, data, 400u);
    assert_media_bytes(&p.media, 1300u, data + 1000, 500u);

    irr_paged_file_media_close(&p);

    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
                          irr_paged_file_media_open(&p, g_path, 2048u, false));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_read(&p.media, 700u, ff, 1u));
    TEST_ASSERT_EQUAL_UINT8(0xFFu, ff[0]);
    assert_media_bytes(&p.media, 1300u, data + 1000, 500u);
    irr_paged_file_media_close(&p);
}

static void test_reopen_already_open_rejected(void)
{
    irr_paged_file_media_t p;
    uint8_t value = 0x5Au;
    uint8_t got = 0u;

    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
                          irr_paged_file_media_open(&p, g_path, 128u, true));
    int fd = p.fd;

    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_ERR_STATE,
                          irr_paged_file_media_open(&p, g_path, 128u, false));
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_ERR_STATE,
                          irr_paged_file_media_open(&p, g_path, 128u, true));
    TEST_ASSERT_EQUAL_INT(fd, p.fd);
    TEST_ASSERT_EQUAL_UINT32(128u, p.media.size);
    TEST_ASSERT_EQUAL_PTR(&p, p.media.ctx);

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&p.media, 7u, &value, 1u));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_read(&p.media, 7u, &got, 1u));
    TEST_ASSERT_EQUAL_UINT8(value, got);

    irr_paged_file_media_close(&p);
}

static void test_journal_append_close_reopen_recover(void)
{
    irr_paged_file_media_t p;
    irr_journal_t j;
    const uint8_t payload[4] = {1u, 2u, 3u, 4u};

    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
                          irr_paged_file_media_open(&p, g_path, TEST_SIZE, true));

    /* A new journal cannot append before recovery. */
    irr_journal_init(&j, &p.media, 0u, TEST_SIZE);
    TEST_ASSERT_FALSE(j.ready);
    TEST_ASSERT_EQUAL_UINT64(0u,
                             irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START,
                                                payload, sizeof(payload)));
    TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_ERR_NOT_RECOVERED, j.status);

    TEST_ASSERT_EQUAL_UINT32(0u, irr_journal_recover(&j));
    TEST_ASSERT_TRUE(j.ready);
    TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_OK, j.status);

    TEST_ASSERT_EQUAL_UINT64(1u,
                             irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START,
                                                payload, sizeof(payload)));
    TEST_ASSERT_EQUAL_UINT64(2u,
                             irr_journal_append(&j, IRR_JOURNAL_KIND_OP_COMMIT,
                                                payload, sizeof(payload)));
    irr_paged_file_media_close(&p);

    /* Reopen the existing file: recovery must retain both synced records. */
    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
                          irr_paged_file_media_open(&p, g_path, TEST_SIZE, false));
    irr_journal_init(&j, &p.media, 0u, TEST_SIZE);
    TEST_ASSERT_FALSE(j.ready);
    TEST_ASSERT_EQUAL_UINT64(0u,
                             irr_journal_append(&j, IRR_JOURNAL_KIND_OP_COMMIT,
                                                payload, sizeof(payload)));
    TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_ERR_NOT_RECOVERED, j.status);

    TEST_ASSERT_EQUAL_UINT32(2u, irr_journal_recover(&j));
    TEST_ASSERT_TRUE(j.ready);
    TEST_ASSERT_EQUAL_UINT32(2u, j.count);
    TEST_ASSERT_EQUAL_UINT64(3u, j.next_seq);
    TEST_ASSERT_EQUAL_UINT64(3u,
                             irr_journal_append(&j, IRR_JOURNAL_KIND_CHECKPOINT,
                                                payload, sizeof(payload)));
    irr_paged_file_media_close(&p);

    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
                          irr_paged_file_media_open(&p, g_path, TEST_SIZE, false));
    irr_journal_init(&j, &p.media, 0u, TEST_SIZE);
    TEST_ASSERT_EQUAL_UINT32(3u, irr_journal_recover(&j));
    TEST_ASSERT_TRUE(j.ready);
    TEST_ASSERT_EQUAL_UINT32(3u, j.count);
    TEST_ASSERT_EQUAL_UINT64(4u, j.next_seq);
    irr_paged_file_media_close(&p);
}

static void test_clock_context_survives_file_reopen_without_restoring_time(void)
{
    irr_paged_file_media_t p;
    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
        irr_paged_file_media_open(&p, g_path, TEST_SIZE, true));
    irr_clock_store_t clock_store;
    irr_clock_authority_t clock;
    irr_clock_init(&clock);
    irr_clock_store_init(&clock_store, &p.media, 0, TEST_SIZE);
    bool has_checkpoint = false;
    TEST_ASSERT_TRUE(irr_clock_store_recover(&clock_store, &clock, &has_checkpoint));
    TEST_ASSERT_FALSE(has_checkpoint);
    TEST_ASSERT_TRUE(irr_clock_set_limits(&clock, 10000000, 1000000));
    TEST_ASSERT_TRUE(irr_clock_set_fixed_offset(&clock, -90));
    irr_clock_note_reset(&clock, 73, IRR_CLOCK_RST_BROWNOUT);
    irr_calendar_t utc = {.year = 2026, .month = 1, .day = 1, .hour = 6, .valid = true};
    TEST_ASSERT_TRUE(irr_clock_set_utc(&clock, IRR_CLOCK_SRC_RTC, &utc, 5000, 100, 20));
    TEST_ASSERT_TRUE(irr_clock_store_save(&clock_store, &clock));
    uint64_t generation = clock.generation;
    irr_paged_file_media_close(&p);

    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
        irr_paged_file_media_open(&p, g_path, TEST_SIZE, false));
    irr_clock_store_init(&clock_store, &p.media, 0, TEST_SIZE);
    irr_clock_init(&clock);
    TEST_ASSERT_TRUE(irr_clock_store_recover(&clock_store, &clock, &has_checkpoint));
    TEST_ASSERT_TRUE(has_checkpoint);
    TEST_ASSERT_EQUAL_UINT32(73, clock.boot_id);
    TEST_ASSERT_EQUAL_UINT32(1, clock.restart_count);
    TEST_ASSERT_EQUAL_INT16(-90, clock.fixed_offset_min);
    TEST_ASSERT_EQUAL_UINT64(generation, clock.generation);
    TEST_ASSERT_FALSE(irr_clock_valid(&clock, 5000));
    irr_clock_note_reset(&clock, 74, IRR_CLOCK_RST_UNKNOWN);
    TEST_ASSERT_TRUE(irr_clock_store_save(&clock_store, &clock));
    irr_paged_file_media_close(&p);
}

static void test_bound_operation_admission_survives_file_reopen(void)
{
    irr_paged_file_media_t p;
    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
        irr_paged_file_media_open(&p, g_path, TEST_SIZE, true));
    irr_operation_store_t store;
    irr_operation_store_init(&store, &p.media, 0u, TEST_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&store));
    irr_operation_admission_t admission = {0};
    admission.request.trigger = IRR_OP_TRIGGER_MANUAL;
    admission.request.zone_id = 42u;
    admission.request.expected_config_revision = 7u;
    admission.request.requested_volume_ul = 5000u;
    admission.request.window_start_us = IRR_TIME_NEVER;
    admission.request.window_close_us = IRR_TIME_NEVER;
    admission.request.expiry_us = 1000000;
    admission.binding.pc_serial = 100u;
    admission.binding.vc_serial = 200u;
    admission.binding.physical_outlet = 2u;
    admission.reserved_ul = 6500u; /* supplied codec evidence, not tank admission */
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &admission, 0, &id, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_OPENING, 100, NULL));
    irr_paged_file_media_close(&p);
    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
        irr_paged_file_media_open(&p, g_path, TEST_SIZE, false));
    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &p.media, 0u, TEST_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1u, irr_operation_store_recover(&recovered));
    TEST_ASSERT_TRUE(recovered.ready);
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, id, &entry));
    TEST_ASSERT_TRUE(entry.binding_known);
    TEST_ASSERT_EQUAL_UINT32(100u, entry.binding.pc_serial);
    TEST_ASSERT_EQUAL_UINT32(200u, entry.binding.vc_serial);
    TEST_ASSERT_EQUAL_UINT8(2u, entry.binding.physical_outlet);
    TEST_ASSERT_EQUAL_UINT64(6500u, entry.view.reserved_ul);
    TEST_ASSERT_EQUAL_UINT64(42u, entry.request.zone_id);
    TEST_ASSERT_EQUAL_UINT32(7u, entry.view.effective_revision);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_RECOVERY_UNCERTAIN_AFTER_DISPATCH, entry.recovery);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_admit(&recovered, &admission, 200, NULL, NULL));
    irr_operation_result_t uncertain = {0};
    uncertain.id = id;
    uncertain.outcome = IRR_OP_OUTCOME_UNCERTAIN;
    uncertain.common_meter_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    uncertain.estimated_destination_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    uncertain.uncertain_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    uncertain.finished_us = 300;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&recovered, &uncertain, NULL));
    irr_paged_file_media_close(&p);
    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
        irr_paged_file_media_open(&p, g_path, TEST_SIZE, false));
    irr_operation_store_t later;
    irr_operation_store_init(&later, &p.media, 0u, TEST_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&later));
    TEST_ASSERT_TRUE(later.ready);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_unreconciled_count(&later));
    TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&later));
    irr_paged_file_media_close(&p);
}

static void test_required_identity_survives_file_reopen_and_rejects_loss(void)
{
    /* Independent fixture authority survives loss of the replaceable file. */
    const irr_operation_store_identity_t authority =
        {{0x21, 0x35, 0x49, 0x68, 0x73, 0x81, 0x95, 0xA1,
          0xB2, 0xC7, 0xD3, 0xE5, 0xF9, 0x12, 0x24, 0x36}};
    irr_paged_file_media_t p;
    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
        irr_paged_file_media_open(&p, g_path, TEST_SIZE, true));
    irr_operation_store_t store;
    irr_operation_store_init(&store, &p.media, 0u, TEST_SIZE);
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(&store, &authority));
    (void)irr_operation_store_recover(&store);
    TEST_ASSERT_FALSE(store.ready); /* opening a new empty file does not authorize it */
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_provision_empty(&p.media, 0u, TEST_SIZE, &authority));
    irr_paged_file_media_close(&p);
    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
        irr_paged_file_media_open(&p, g_path, TEST_SIZE, false));
    irr_operation_store_init(&store, &p.media, 0u, TEST_SIZE);
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(&store, &authority));
    (void)irr_operation_store_recover(&store);
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_TRUE(store.identity_seen);
    TEST_ASSERT_EQUAL_UINT64(1u, store.next_id);
    /* Simulated external loss on an isolated temporary fixture, not recovery. */
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_erase(&p.media, 0u, TEST_SIZE));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_sync(&p.media));
    irr_paged_file_media_close(&p);
    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
        irr_paged_file_media_open(&p, g_path, TEST_SIZE, false));
    irr_operation_store_init(&store, &p.media, 0u, TEST_SIZE);
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(&store, &authority));
    (void)irr_operation_store_recover(&store);
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_IDENTITY, store.status);
    TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&store));
    irr_paged_file_media_close(&p);
}

static void test_file_close_does_not_imply_a_clean_authority_checkpoint(void)
{
    const irr_operation_store_identity_t authority =
        {{0x13, 0x28, 0x37, 0x49, 0x58, 0x69, 0x74, 0x85,
          0x96, 0xA7, 0xB8, 0xC9, 0xD1, 0xE2, 0xF3, 0x14}};
    irr_paged_file_media_t p;
    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
        irr_paged_file_media_open(&p, g_path, TEST_SIZE, true));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_provision_empty(&p.media, 0u, TEST_SIZE, &authority));
    irr_operation_store_t live;
    irr_operation_store_init(&live, &p.media, 0u, TEST_SIZE);
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(&live, &authority));
    TEST_ASSERT_TRUE(irr_operation_store_require_run_guard(&live));
    (void)irr_operation_store_recover(&live);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_open_run_guard(&live, 1000, NULL));
    TEST_ASSERT_FALSE(irr_operation_store_control_suspended(&live));
    irr_paged_file_media_close(&p); /* no complete state checkpoint/clean guard close */
    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
        irr_paged_file_media_open(&p, g_path, TEST_SIZE, false));
    irr_operation_store_t cold;
    irr_operation_store_init(&cold, &p.media, 0u, TEST_SIZE);
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(&cold, &authority));
    TEST_ASSERT_TRUE(irr_operation_store_require_run_guard(&cold));
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&cold));
    TEST_ASSERT_TRUE(cold.ready);
    TEST_ASSERT_FALSE(irr_operation_store_recovery_required(&cold));
    TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&cold));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
        irr_operation_store_open_run_guard(&cold, 2000, NULL));
    irr_paged_file_media_close(&p);
}

static bool create_manifest_journal(void)
{
    irr_paged_file_media_t p;
    irr_paged_file_media_init(&p);
    if (irr_paged_file_media_open(&p, g_path, 16384, true) != IRR_PAGED_FILE_OK)
        return false;
    irr_layout_store_t layout;
    irr_layout_workspace_t workspace;
    if (irr_layout_store_init(&layout, &p.media, 0, 512) != IRR_LAYOUT_OK ||
        irr_layout_recover(&layout, &workspace) != IRR_LAYOUT_EMPTY) return false;
    const irr_layout_region_t regions[] = {
        {10, IRR_LAYOUT_ESSENTIAL | IRR_LAYOUT_BYTE_JOURNAL, 1024, 4096, 1},
        {20, IRR_LAYOUT_BYTE_JOURNAL, 8192, 8192, 1},
    };
    if (irr_layout_provision(&layout, regions, 2, &workspace, NULL) != IRR_LAYOUT_OK)
        return false;
    irr_media_region_t view;
    irr_media_region_init(&view);
    if (irr_media_region_bind(&view, &layout, 10) != IRR_MEDIA_OK) return false;
    irr_journal_t journal;
    irr_journal_init(&journal, &view.media, 0, view.media.size);
    (void)irr_journal_recover(&journal);
    const uint8_t payload[] = {1, 2, 3, 4};
    /* Intentionally leave all descriptors open: the parent kills this process
     * after acknowledgement, so close/shutdown cannot be the durability boundary. */
    return journal.ready && irr_journal_append(&journal, IRR_JOURNAL_KIND_CHECKPOINT,
                                                payload, sizeof(payload)) == 1;
}

static void test_manifest_and_region_commit_survive_kill_after_acknowledgement(void)
{
    int channel[2];
    TEST_ASSERT_EQUAL_INT(0, pipe(channel));
    pid_t child = fork();
    TEST_ASSERT_TRUE(child >= 0);
    if (child == 0) {
        close(channel[0]);
        uint8_t acknowledged = create_manifest_journal() ? 1u : 0u;
        (void)write(channel[1], &acknowledged, 1);
        close(channel[1]);
        if (!acknowledged) _exit(1);
        for (;;) pause();
    }
    close(channel[1]);
    struct pollfd event = {.fd = channel[0], .events = POLLIN};
    int ready = poll(&event, 1, 10000);
    uint8_t acknowledged = 0;
    ssize_t received = ready > 0 ? read(channel[0], &acknowledged, 1) : -1;
    close(channel[0]);
    (void)kill(child, SIGKILL);
    int status = 0;
    pid_t reaped = waitpid(child, &status, 0);
    /* Clean up the child before any assertion can abort this test. */
    TEST_ASSERT_EQUAL_INT(child, reaped);
    TEST_ASSERT_TRUE(WIFSIGNALED(status));
    TEST_ASSERT_EQUAL_INT(SIGKILL, WTERMSIG(status));
    TEST_ASSERT_TRUE(ready > 0);
    TEST_ASSERT_EQUAL_INT(1, received);
    TEST_ASSERT_EQUAL_UINT8(1, acknowledged);

    irr_paged_file_media_t p;
    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
        irr_paged_file_media_open(&p, g_path, 16384, false));
    irr_layout_store_t layout;
    irr_layout_workspace_t workspace;
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK, irr_layout_store_init(&layout, &p.media, 0, 512));
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK, irr_layout_recover(&layout, &workspace));
    irr_media_region_t view;
    irr_media_region_init(&view);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_region_bind(&view, &layout, 10));
    irr_journal_t journal;
    irr_journal_init(&journal, &view.media, 0, view.media.size);
    TEST_ASSERT_EQUAL_UINT32(1, irr_journal_recover(&journal));
    TEST_ASSERT_TRUE(journal.ready);
    irr_layout_readiness_t readiness;
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK, irr_layout_readiness(&layout.snapshot, 1, &readiness));
    TEST_ASSERT_TRUE(readiness.essential_ready);
    TEST_ASSERT_FALSE(readiness.optional_ready); /* no optional history owner was validated */
    irr_media_region_close(&view);
    irr_paged_file_media_close(&p);
}

static void test_reopened_backend_cannot_silently_retarget_old_region_view(void)
{
    irr_paged_file_media_t p;
    irr_paged_file_media_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK, irr_paged_file_media_open(&p, g_path, 8192, true));
    irr_layout_store_t layout;
    irr_layout_workspace_t workspace;
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK, irr_layout_store_init(&layout, &p.media, 0, 512));
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_EMPTY, irr_layout_recover(&layout, &workspace));
    const irr_layout_region_t region = {10, IRR_LAYOUT_ESSENTIAL, 1024, 4096, 1};
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK, irr_layout_provision(&layout, &region, 1, &workspace, NULL));
    irr_media_region_t view;
    irr_media_region_init(&view);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_region_bind(&view, &layout, 10));
    uint64_t incarnation = p.incarnation;
    irr_paged_file_media_close(&p);
    TEST_ASSERT_FALSE(irr_media_region_valid(&view));
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK, irr_paged_file_media_open(&p, g_other_path, 8192, true));
    TEST_ASSERT_EQUAL_UINT64(incarnation + 1, p.incarnation);
    TEST_ASSERT_FALSE(irr_layout_store_ready(&layout));
    TEST_ASSERT_FALSE(irr_media_region_valid(&view));
    uint8_t value = 0;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_UNAVAILABLE, irr_media_write(&view.media, 0, &value, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_read(&p.media, 1024, &value, 1));
    TEST_ASSERT_EQUAL_HEX8(0xff, value);
    irr_media_region_close(&view);
    irr_paged_file_media_close(&p);
    p.incarnation = UINT64_MAX - 1;
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_ERR_STATE,
        irr_paged_file_media_open(&p, g_other_path, 8192, false));
    assert_invalid(&p);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_invalid_and_create_fills_ff);
    RUN_TEST(test_create_reopen_preserves_bytes);
    RUN_TEST(test_create_collision_fails_unchanged);
    RUN_TEST(test_wrong_size_fails_unchanged);
    RUN_TEST(test_missing_existing_file_fails_without_creating);
    RUN_TEST(test_bounds_and_closed_use_rejected);
    RUN_TEST(test_writes_span_chunks_and_erase);
    RUN_TEST(test_reopen_already_open_rejected);
    RUN_TEST(test_journal_append_close_reopen_recover);
    RUN_TEST(test_clock_context_survives_file_reopen_without_restoring_time);
    RUN_TEST(test_manifest_and_region_commit_survive_kill_after_acknowledgement);
    RUN_TEST(test_reopened_backend_cannot_silently_retarget_old_region_view);
    RUN_TEST(test_bound_operation_admission_survives_file_reopen);
    RUN_TEST(test_required_identity_survives_file_reopen_and_rejects_loss);
    RUN_TEST(test_file_close_does_not_imply_a_clean_authority_checkpoint);
    return UNITY_END();
}
