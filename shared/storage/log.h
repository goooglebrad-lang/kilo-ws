#ifndef LOG_H
#define LOG_H

/*
 * Portable event-log library (C).
 *
 * Thread-safe, in-memory ring buffer of formatted event records. The firmware
 * writes events here and can flush/expose them to persistent storage (on host:
 * the file-backed HAL flash; on target: SPI NOR / SD / FRAM). Storage is kept
 * outside this module so it stays target-independent.
 */

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LOG_TAG_LEN   16
#define LOG_MSG_LEN   96

typedef enum {
    LOG_LEVEL_DEBUG = 0,
    LOG_LEVEL_INFO  = 1,
    LOG_LEVEL_WARN  = 2,
    LOG_LEVEL_ERROR = 3,
} log_level_t;

typedef struct {
    uint32_t tick_ms;
    uint8_t  level;
    char     tag[LOG_TAG_LEN];
    char     msg[LOG_MSG_LEN];
} log_record_t;

typedef struct log_ring log_ring_t;

/* Create a ring holding `capacity` records. Returns NULL on error. */
log_ring_t *log_create(uint32_t capacity);

/* Append a formatted event. Returns 0 on success. */
int log_write(log_ring_t *l, uint8_t level, const char *tag, const char *fmt, ...);

/* Read record at logical index `i` (0 = oldest retained). Returns 0 on success. */
int log_read(log_ring_t *l, uint32_t i, log_record_t *out);

/* Number of records currently retained. */
uint32_t log_count(log_ring_t *l);

/* Clear all records. */
void log_clear(log_ring_t *l);

/* Destroy and free the ring. */
void log_destroy(log_ring_t *l);

#ifdef __cplusplus
}
#endif

#endif /* LOG_H */
