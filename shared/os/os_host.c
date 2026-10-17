/*
 * OS abstraction - host (pthread) backend.
 *
 * Used only when building the host simulation. The firmware links against this
 * instead of FreeRTOS; semantics are the same for the subset of the API used.
 */

#define _POSIX_C_SOURCE 200809L

#include "os.h"
#include "os_config.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <stdio.h>
#include <stdatomic.h>
#include <unistd.h>

/* ------------------------------------------------------------------ clock */

static uint64_t g_tick0_ms = 0;
static atomic_int g_inited = 0;

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000u);
}

void os_init(void)
{
    if (atomic_exchange(&g_inited, 1) == 0)
        g_tick0_ms = now_ms();
}

uint32_t os_tick_ms(void)
{
    return (uint32_t)(now_ms() - g_tick0_ms);
}

/* ------------------------------------------------------------------ tasks */

struct os_task {
    pthread_t th;
};

typedef struct {
    os_task_fn_t fn;
    void *param;
    char name[32];
} task_arg_t;

static void *task_tramp(void *a)
{
    task_arg_t *ta = (task_arg_t *)a;
    os_task_fn_t fn = ta->fn;
    void *param = ta->param;
    free(ta);
    fn(param);
    return NULL;
}

void os_task_create(os_task_fn_t fn, const char *name, uint32_t stack_depth,
                    void *param, uint32_t priority, os_task_t *handle)
{
    (void)priority;
    (void)stack_depth;
    task_arg_t *ta = (task_arg_t *)malloc(sizeof(*ta));
    if (!ta) { fprintf(stderr, "os_task_create: oom\n"); abort(); }
    ta->fn = fn;
    ta->param = param;
    memset(ta->name, 0, sizeof(ta->name));
    strncpy(ta->name, name ? name : "", sizeof(ta->name) - 1);

    struct os_task *t = (struct os_task *)malloc(sizeof(*t));
    if (!t) { fprintf(stderr, "os_task_create: oom\n"); abort(); }
    if (pthread_create(&t->th, NULL, task_tramp, ta) != 0) {
        fprintf(stderr, "os_task_create: pthread_create failed\n");
        abort();
    }
    pthread_detach(t->th);
    if (handle) *handle = t;
    else free(t);
}

void os_start_scheduler(void)
{
    /* Tasks are running as detached pthreads; block the main thread forever. */
    for (;;)
        pause();
}

void os_task_delay(uint32_t ms)
{
    if (ms == OS_WAIT_FOREVER) { for (;;) pause(); }
    if (ms == 0) return;
    struct timespec ts;
    ts.tv_sec = ms / 1000u;
    ts.tv_nsec = (long)(ms % 1000u) * 1000000L;
    nanosleep(&ts, NULL);
}

void os_task_delay_until(uint32_t *prev_wake_ms, uint32_t period_ms)
{
    uint32_t now = os_tick_ms();
    int32_t diff = (int32_t)(*prev_wake_ms + period_ms - now);
    if (diff > 0)
        os_task_delay((uint32_t)diff);
    *prev_wake_ms = os_tick_ms();
}

/* ------------------------------------------------------------------ sync  */

struct os_queue {
    pthread_mutex_t m;
    pthread_cond_t c;
    uint8_t *buf;
    uint32_t item_size;
    uint32_t max_items;
    uint32_t count;
    uint32_t head;
    uint32_t tail;
};

static void cond_init(pthread_cond_t *c)
{
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(c, &a);
    pthread_condattr_destroy(&a);
}

/* returns non-zero if signalled, 0 if timed out */
static int cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, uint32_t ms)
{
    if (ms == OS_WAIT_FOREVER) {
        pthread_cond_wait(c, m);
        return 1;
    }
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    ts.tv_sec += ms / 1000u;
    ts.tv_nsec += (long)(ms % 1000u) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
    return pthread_cond_timedwait(c, m, &ts) != ETIMEDOUT;
}

os_queue_t os_queue_create(uint32_t item_size, uint32_t max_items)
{
    if (item_size == 0 || max_items == 0) return NULL;
    struct os_queue *q = (struct os_queue *)calloc(1, sizeof(*q));
    if (!q) return NULL;
    pthread_mutex_init(&q->m, NULL);
    cond_init(&q->c);
    q->item_size = item_size;
    q->max_items = max_items;
    q->buf = (uint8_t *)malloc(item_size * max_items);
    if (!q->buf) { free(q); return NULL; }
    return q;
}

int os_queue_send(os_queue_t q, const void *item, uint32_t wait_ms)
{
    if (!q) return OS_ERR;
    pthread_mutex_lock(&q->m);
    while (q->count == q->max_items) {
        if (wait_ms == 0) { pthread_mutex_unlock(&q->m); return OS_ERR; }
        if (!cond_timedwait(&q->c, &q->m, wait_ms)) { pthread_mutex_unlock(&q->m); return OS_TIMEOUT; }
    }
    memcpy(q->buf + (size_t)q->tail * q->item_size, item, q->item_size);
    q->tail = (q->tail + 1u) % q->max_items;
    q->count++;
    pthread_cond_broadcast(&q->c);
    pthread_mutex_unlock(&q->m);
    return OS_OK;
}

int os_queue_recv(os_queue_t q, void *item, uint32_t wait_ms)
{
    if (!q) return OS_ERR;
    pthread_mutex_lock(&q->m);
    while (q->count == 0) {
        if (wait_ms == 0) { pthread_mutex_unlock(&q->m); return OS_ERR; }
        if (!cond_timedwait(&q->c, &q->m, wait_ms)) { pthread_mutex_unlock(&q->m); return OS_TIMEOUT; }
    }
    memcpy(item, q->buf + (size_t)q->head * q->item_size, q->item_size);
    q->head = (q->head + 1u) % q->max_items;
    q->count--;
    pthread_cond_broadcast(&q->c);
    pthread_mutex_unlock(&q->m);
    return OS_OK;
}

uint32_t os_queue_count(os_queue_t q)
{
    if (!q) return 0;
    pthread_mutex_lock(&q->m);
    uint32_t n = q->count;
    pthread_mutex_unlock(&q->m);
    return n;
}

/* ------------------------------------------------------------------ sem   */

struct os_sem {
    pthread_mutex_t m;
    pthread_cond_t c;
    uint32_t count;
    uint32_t max;
};

os_sem_t os_sem_create(void)
{
    struct os_sem *s = (struct os_sem *)calloc(1, sizeof(*s));
    if (!s) return NULL;
    pthread_mutex_init(&s->m, NULL);
    cond_init(&s->c);
    s->count = 0;
    s->max = 1;
    return s;
}

int os_sem_give(os_sem_t s)
{
    if (!s) return OS_ERR;
    pthread_mutex_lock(&s->m);
    if (s->count < s->max) {
        s->count++;
        pthread_cond_broadcast(&s->c);
        pthread_mutex_unlock(&s->m);
        return OS_OK;
    }
    pthread_mutex_unlock(&s->m);
    return OS_ERR;
}

int os_sem_take(os_sem_t s, uint32_t wait_ms)
{
    if (!s) return OS_ERR;
    pthread_mutex_lock(&s->m);
    while (s->count == 0) {
        if (wait_ms == 0) { pthread_mutex_unlock(&s->m); return OS_ERR; }
        if (!cond_timedwait(&s->c, &s->m, wait_ms)) { pthread_mutex_unlock(&s->m); return OS_TIMEOUT; }
    }
    s->count--;
    pthread_mutex_unlock(&s->m);
    return OS_OK;
}

/* ------------------------------------------------------------------ mutex */

struct os_mutex {
    pthread_mutex_t m;
};

os_mutex_t os_mutex_create(void)
{
    struct os_mutex *m = (struct os_mutex *)malloc(sizeof(*m));
    if (!m) return NULL;
    pthread_mutex_init(&m->m, NULL);
    return m;
}

int os_mutex_lock(os_mutex_t m, uint32_t wait_ms)
{
    if (!m) return OS_ERR;
    (void)wait_ms;
    return pthread_mutex_lock(&m->m) == 0 ? OS_OK : OS_ERR;
}

int os_mutex_unlock(os_mutex_t m)
{
    if (!m) return OS_ERR;
    return pthread_mutex_unlock(&m->m) == 0 ? OS_OK : OS_ERR;
}
