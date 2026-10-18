#ifndef IRR_SHARED_CONTROL_LOCAL_UI_H
#define IRR_SHARED_CONTROL_LOCAL_UI_H

/*
 * Local user interface state (S14), shared C11 with explicit contexts.
 *
 * Tracks the fault condition versus acknowledgement distinctly: acknowledging a
 * fault never clears the physical condition, so actuation stays inhibited until
 * the condition actually clears. LED indication follows a fixed priority.
 */

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    IRR_LED_OFF = 0,
    IRR_LED_RUNNING = 1,
    IRR_LED_FAULT = 2,
    IRR_LED_READY = 3,
    IRR_LED_PROVISIONING = 4
} irr_led_pattern_t;

typedef struct {
    bool fault_condition;   /* physical condition present */
    bool fault_acknowledged;
    bool running;
    bool ready;             /* READY_FOR_POWER_OFF */
    bool provisioning;      /* WiFi provisioning in progress */
    bool wifi_connected;
    bool url_available;     /* URL/QR shown */
} irr_local_ui_t;

void irr_local_ui_init(irr_local_ui_t *u);

/* Report whether the physical fault condition is present. */
void irr_local_ui_report_fault(irr_local_ui_t *u, bool condition);

/* Acknowledge the fault; this never clears the condition (SC69). */
void irr_local_ui_acknowledge(irr_local_ui_t *u);

/* Actuation is inhibited while the physical condition persists. */
bool irr_local_ui_inhibited(const irr_local_ui_t *u);

/* LED pattern by priority: fault > provisioning > running > ready > off. */
irr_led_pattern_t irr_local_ui_led(const irr_local_ui_t *u);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_LOCAL_UI_H */
