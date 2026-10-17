#include "log.h"

#include "../os/os.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct log_ring {
    log_record_t *rec;
    uint32_t capacity;
    uint32_t count;
    uint32_t head;      /* next write slot */
    uint32_t seq;       /* total written */
    os_mutex_t lock;
};

log_ring_t *log_create(uint32_t capacity)
{
    if (capacity == 0)
        return NULL;
    log_ring_t *l = (log_ring_t *)calloc(1, sizeof(*l));
    if (!l)
        return NULL;
    l->rec = (log_record_t *)calloc(capacity, sizeof(log_record_t));
    if (!l->rec) { free(l); return NULL; }
    l->capacity = capacity;
    l->lock = os_mutex_create();
    if (!l->lock) { free(l->rec); free(l); return NULL; }
    return l;
}

int log_write(log_ring_t *l, uint8_t level, const char *tag, const char *fmt, ...)
{
    if (!l)
        return -1;

    char buf[LOG_MSG_LEN];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    os_mutex_lock(l->lock, OS_WAIT_FOREVER);
    log_record_t *r = &l->rec[l->head];
    r->tick_ms = os_tick_ms();
    r->level = level;
    size_t n = strlen(tag ? tag : "");
    if (n >= sizeof(r->tag)) n = sizeof(r->tag) - 1;
    memcpy(r->tag, tag ? tag : "", n);
    r->tag[n] = 0;
    n = strlen(buf);
    if (n >= sizeof(r->msg)) n = sizeof(r->msg) - 1;
    memcpy(r->msg, buf, n);
    r->msg[n] = 0;

    l->head = (l->head + 1u) % l->capacity;
    if (l->count < l->capacity)
        l->count++;
    l->seq++;
    os_mutex_unlock(l->lock);
    return 0;
}

uint32_t log_count(log_ring_t *l)
{
    if (!l)
        return 0;
    os_mutex_lock(l->lock, OS_WAIT_FOREVER);
    uint32_t n = l->count;
    os_mutex_unlock(l->lock);
    return n;
}

int log_read(log_ring_t *l, uint32_t i, log_record_t *out)
{
    if (!l || !out)
        return -1;
    os_mutex_lock(l->lock, OS_WAIT_FOREVER);
    if (i >= l->count) { os_mutex_unlock(l->lock); return -1; }
    /* logical oldest = (head - count) % capacity */
    uint32_t oldest = (l->head + l->capacity - l->count) % l->capacity;
    uint32_t idx = (oldest + i) % l->capacity;
    *out = l->rec[idx];
    os_mutex_unlock(l->lock);
    return 0;
}

void log_clear(log_ring_t *l)
{
    if (!l)
        return;
    os_mutex_lock(l->lock, OS_WAIT_FOREVER);
    l->count = 0;
    l->head = 0;
    os_mutex_unlock(l->lock);
}

void log_destroy(log_ring_t *l)
{
    if (!l)
        return;
    free(l->rec);
    free(l);
}
