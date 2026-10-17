#include "fault.h"
#include "bus.h"

#include <string.h>

static uint8_t g_fault[FAULT_COUNT];
static rs485_bus_t *g_bus;

void fault_init(void)
{
    memset(g_fault, 0, sizeof(g_fault));
}

void fault_attach_bus(rs485_bus_t *b)
{
    g_bus = b;
}

static void apply_bus_faults(void)
{
    if (!g_bus)
        return;
    g_bus->drop_permille = g_fault[FAULT_BUS_DROP] ? 1000 : 0;
    g_bus->corrupt_permille = g_fault[FAULT_BUS_CORRUPT] ? 1000 : 0;
}

void fault_set(fault_id_t id)
{
    if (id > FAULT_NONE && id < FAULT_COUNT)
        g_fault[id] = 1;
    apply_bus_faults();
}

void fault_clear(fault_id_t id)
{
    if (id > FAULT_NONE && id < FAULT_COUNT)
        g_fault[id] = 0;
    apply_bus_faults();
}

void fault_clear_all(void)
{
    memset(g_fault, 0, sizeof(g_fault));
}

int fault_active(fault_id_t id)
{
    if (id > FAULT_NONE && id < FAULT_COUNT)
        return g_fault[id];
    return 0;
}

int16_t fault_adc_bias(void)
{
    return fault_active(FAULT_ADC_REF_DRIFT) ? 150 : 0;
}

int16_t fault_sensor_open_value(void)
{
    return 32000;
}

int16_t fault_sensor_short_value(void)
{
    return -32000;
}
