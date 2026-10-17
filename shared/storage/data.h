#ifndef DATA_H
#define DATA_H

/*
 * Portable data-registration library (C).
 *
 * Ring buffer of time-series samples for sensor history (soil moisture,
 * illuminance, temperature, pressure, flow ...). Used by WC to retain > 3
 * months of registered data; oldest samples are overwritten first. Like the
 * log library it is storage-agnostic: persistence is done by the caller via
 * the HAL storage interface.
 */

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DATA_SERIES_LABEL_LEN 16

typedef struct {
    uint32_t tick_ms;
    int16_t  value;
} data_sample_t;

typedef struct data_series data_series_t;

data_series_t *data_create(uint32_t capacity, const char *label);

/* Append a sample. Returns 0 on success. */
int data_append(data_series_t *s, int16_t value);

/* Read sample at logical index `i` (0 = oldest retained). */
int data_read(data_series_t *s, uint32_t i, data_sample_t *out);

uint32_t data_count(data_series_t *s);
const char *data_label(data_series_t *s);

/* Read the most recent sample, or -1 if empty. */
int data_latest(data_series_t *s, data_sample_t *out);

void data_clear(data_series_t *s);
void data_destroy(data_series_t *s);

#ifdef __cplusplus
}
#endif

#endif /* DATA_H */
