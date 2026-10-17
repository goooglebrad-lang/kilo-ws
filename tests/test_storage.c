#include "../shared/storage/log.h"
#include "../shared/storage/data.h"
#include "../shared/os/os.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); failures++; } \
} while (0)

static void test_log(void)
{
    log_ring_t *l = log_create(4);
    CHECK(l != NULL, "log_create");

    log_write(l, LOG_LEVEL_INFO, "wc", "event %d", 1);
    log_write(l, LOG_LEVEL_INFO, "wc", "event %d", 2);
    log_write(l, LOG_LEVEL_INFO, "wc", "event %d", 3);
    log_write(l, LOG_LEVEL_INFO, "wc", "event %d", 4);
    CHECK(log_count(l) == 4, "log holds 4 records");

    log_record_t r;
    CHECK(log_read(l, 0, &r) == 0, "read oldest");
    CHECK(strstr(r.msg, "event 1") != NULL, "oldest message correct");

    /* wrap: 5th record overwrites oldest */
    log_write(l, LOG_LEVEL_INFO, "wc", "event %d", 5);
    CHECK(log_count(l) == 4, "log count capped at capacity");
    CHECK(log_read(l, 0, &r) == 0 && strstr(r.msg, "event 2") != NULL, "wrap evicts oldest");

    log_clear(l);
    CHECK(log_count(l) == 0, "log_clear empties ring");

    log_destroy(l);
}

static void test_data(void)
{
    data_series_t *s = data_create(4, "soil");
    CHECK(s != NULL, "data_create");
    CHECK(strcmp(data_label(s), "soil") == 0, "data label");

    for (int v = 10; v <= 15; v++)
        data_append(s, (int16_t)v);
    CHECK(data_count(s) == 4, "data capped at capacity");

    data_sample_t sm;
    CHECK(data_latest(s, &sm) == 0 && sm.value == 15, "latest value");
    CHECK(data_read(s, 0, &sm) == 0 && sm.value == 12, "oldest retained value");

    data_clear(s);
    CHECK(data_latest(s, &sm) == -1, "empty series has no latest");

    data_destroy(s);
}

int main(void)
{
    os_init();
    test_log();
    test_data();

    if (failures == 0)
        printf("test_storage: all passed\n");
    else
        printf("test_storage: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
