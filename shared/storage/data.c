#include "data.h"

#include "../os/os.h"

#include <stdlib.h>
#include <string.h>

struct data_series {
    data_sample_t *buf;
    uint32_t capacity;
    uint32_t count;
    uint32_t head;
    char label[DATA_SERIES_LABEL_LEN];
    os_mutex_t lock;
};

data_series_t *data_create(uint32_t capacity, const char *label)
{
    if (capacity == 0)
        return NULL;
    data_series_t *s = (data_series_t *)calloc(1, sizeof(*s));
    if (!s)
        return NULL;
    s->buf = (data_sample_t *)calloc(capacity, sizeof(data_sample_t));
    if (!s->buf) { free(s); return NULL; }
    s->capacity = capacity;
    strncpy(s->label, label ? label : "", sizeof(s->label) - 1);
    s->lock = os_mutex_create();
    if (!s->lock) { free(s->buf); free(s); return NULL; }
    return s;
}

int data_append(data_series_t *s, int16_t value)
{
    if (!s)
        return -1;
    os_mutex_lock(s->lock, OS_WAIT_FOREVER);
    data_sample_t *sm = &s->buf[s->head];
    sm->tick_ms = os_tick_ms();
    sm->value = value;
    s->head = (s->head + 1u) % s->capacity;
    if (s->count < s->capacity)
        s->count++;
    os_mutex_unlock(s->lock);
    return 0;
}

uint32_t data_count(data_series_t *s)
{
    if (!s)
        return 0;
    os_mutex_lock(s->lock, OS_WAIT_FOREVER);
    uint32_t n = s->count;
    os_mutex_unlock(s->lock);
    return n;
}

int data_read(data_series_t *s, uint32_t i, data_sample_t *out)
{
    if (!s || !out)
        return -1;
    os_mutex_lock(s->lock, OS_WAIT_FOREVER);
    if (i >= s->count) { os_mutex_unlock(s->lock); return -1; }
    uint32_t oldest = (s->head + s->capacity - s->count) % s->capacity;
    *out = s->buf[(oldest + i) % s->capacity];
    os_mutex_unlock(s->lock);
    return 0;
}

int data_latest(data_series_t *s, data_sample_t *out)
{
    if (!s || !out)
        return -1;
    os_mutex_lock(s->lock, OS_WAIT_FOREVER);
    if (s->count == 0) { os_mutex_unlock(s->lock); return -1; }
    uint32_t last = (s->head + s->capacity - 1u) % s->capacity;
    *out = s->buf[last];
    os_mutex_unlock(s->lock);
    return 0;
}

const char *data_label(data_series_t *s)
{
    return s ? s->label : "";
}

void data_clear(data_series_t *s)
{
    if (!s)
        return;
    os_mutex_lock(s->lock, OS_WAIT_FOREVER);
    s->count = 0;
    s->head = 0;
    os_mutex_unlock(s->lock);
}

void data_destroy(data_series_t *s)
{
    if (!s)
        return;
    free(s->buf);
    free(s);
}
