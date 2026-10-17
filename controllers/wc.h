#ifndef WC_H
#define WC_H

/*
 * Irrigation (watering) controller firmware - WC (master).
 *
 * Runs as a FreeRTOS task. On the host it also starts the Web UI server task
 * (HAL_HOST only). Orchestrates watering by polling PC + VC telemetry over the
 * RS-485 bus and issuing pump/valve commands, driven by a soil-moisture
 * threshold (and/or schedule).
 */

#include <stdint.h>

#include "../shared/proto/proto.h"
#include "../shared/storage/log.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WC_VC_MAX 32

typedef struct {
    uint8_t            present;
    uint8_t            kind;
    proto_telemetry_t  tele;
    uint32_t           last_rx_ms;
} wc_device_t;

typedef struct {
    uint32_t    uptime_ms;
    uint8_t     pc_mode;
    wc_device_t pc;
    wc_device_t vc[WC_VC_MAX];
    uint8_t     watering;
    uint8_t     watering_vc;
    uint32_t    watering_started_ms;
    uint32_t    total_watered_ml;
    uint32_t    boot_ms;
} wc_status_t;

void wc_start(void);

/* Thread-safe snapshot of the aggregated system status (used by Web UI). */
int wc_status_snapshot(wc_status_t *out);

/* Manual watering request (used by Web UI control endpoint). */
void wc_manual_water(uint8_t vc_index);

uint32_t wc_log_count(void);
int wc_log_read(uint32_t i, log_record_t *out);

#ifdef __cplusplus
}
#endif

#endif /* WC_H */
