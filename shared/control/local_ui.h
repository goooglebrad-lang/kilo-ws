#ifndef IRR_SHARED_CONTROL_LOCAL_UI_H
#define IRR_SHARED_CONTROL_LOCAL_UI_H

/**
 * @file local_ui.h
 * @brief Local user interface state (S14), shared C11 with explicit contexts.
 *
 * @req SYS-T-007
 *
 * Tracks the fault condition versus acknowledgement distinctly: acknowledging a
 * fault never clears the physical condition, so actuation stays inhibited until
 * the condition actually clears. LED indication follows a fixed priority.
 */

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief LED indication patterns. */
typedef enum {
    IRR_LED_OFF = 0,          /**< No indication. */
    IRR_LED_RUNNING = 1,      /**< Watering operation in progress. */
    IRR_LED_FAULT = 2,        /**< Fault condition present. */
    IRR_LED_READY = 3,        /**< Ready for power-off. */
    IRR_LED_PROVISIONING = 4  /**< WiFi provisioning in progress. */
} irr_led_pattern_t;

/** @brief Observable local UI state. */
typedef struct {
    bool fault_condition;   /**< Physical fault condition present. */
    bool fault_acknowledged; /**< Operator acknowledged the condition. */
    bool running;           /**< An operation is running. */
    bool ready;             /**< READY_FOR_POWER_OFF. */
    bool provisioning;      /**< WiFi provisioning is in progress. */
    bool wifi_connected;    /**< WiFi link is connected. */
    bool url_available;     /**< URL/QR code is shown. */
} irr_local_ui_t;

/**
 * @brief Initialise the local UI state to idle.
 * @param u  UI state.
 */
void irr_local_ui_init(irr_local_ui_t *u);

/**
 * @brief Report whether the physical fault condition is present.
 * @param u          UI state.
 * @param condition  true when the physical condition is present.
 */
void irr_local_ui_report_fault(irr_local_ui_t *u, bool condition);

/**
 * @brief Acknowledge the fault.
 *
 * This never clears the condition (SC69).
 *
 * @param u  UI state.
 */
void irr_local_ui_acknowledge(irr_local_ui_t *u);

/**
 * @brief Test whether actuation is inhibited.
 * @param u  UI state.
 * @return   true while the physical fault condition persists.
 */
bool irr_local_ui_inhibited(const irr_local_ui_t *u);

/**
 * @brief Select the LED pattern.
 * @param u  UI state.
 * @return   Pattern by priority: fault > provisioning > running > ready > off.
 */
irr_led_pattern_t irr_local_ui_led(const irr_local_ui_t *u);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_LOCAL_UI_H */
