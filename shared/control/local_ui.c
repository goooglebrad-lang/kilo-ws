/**
 * @file local_ui.c
 * @brief Implementation of local UI state and LED priority (see local_ui.h).
 *
 * @req SYS-T-007
 */

#include "shared/control/local_ui.h"

#include <string.h>

/** @brief Initialise the local UI state to idle. */
void irr_local_ui_init(irr_local_ui_t *u)
{
    memset(u, 0, sizeof(*u));
}

/** @brief Report the physical fault condition; clearing it also clears the ack. */
void irr_local_ui_report_fault(irr_local_ui_t *u, bool condition)
{
    u->fault_condition = condition;
    if (!condition) {
        u->fault_acknowledged = false; /* a cleared condition resets the ack */
    }
}

/** @brief Acknowledge the fault; the physical condition is never cleared here. */
void irr_local_ui_acknowledge(irr_local_ui_t *u)
{
    u->fault_acknowledged = true; /* acknowledgement only; condition persists */
}

/** @brief Actuation is inhibited exactly while the physical condition persists. */
bool irr_local_ui_inhibited(const irr_local_ui_t *u)
{
    return u->fault_condition;
}

/** @brief LED pattern by priority: fault > provisioning > running > ready > off. */
irr_led_pattern_t irr_local_ui_led(const irr_local_ui_t *u)
{
    if (u->fault_condition) {
        return IRR_LED_FAULT;
    }
    if (u->provisioning) {
        return IRR_LED_PROVISIONING;
    }
    if (u->running) {
        return IRR_LED_RUNNING;
    }
    if (u->ready) {
        return IRR_LED_READY;
    }
    return IRR_LED_OFF;
}

/* Target self-check: no fault condition -> not inhibited. */
int irr_local_ui_selfcheck(void)
{
    irr_local_ui_t u;
    irr_local_ui_init(&u);
    irr_local_ui_report_fault(&u, false);
    return irr_local_ui_inhibited(&u) ? 1 : 0;
}
