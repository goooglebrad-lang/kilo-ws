#include "hal/host/hal_host.h"

static irr_time_us g_now_us;
static uint32_t g_tick_interval_us = 1000u; /* 1 ms beat */

void irr_hal_host_set_now(irr_time_us now_us)
{
    g_now_us = now_us;
}

void irr_hal_host_set_tick_interval(uint32_t interval_us)
{
    if (interval_us != 0u) {
        g_tick_interval_us = interval_us;
    }
}

irr_time_us irr_hal_now_us(void)
{
    return g_now_us;
}

uint32_t irr_hal_tick_interval_us(void)
{
    return g_tick_interval_us;
}
