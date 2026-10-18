#include "shared/control/time.h"

#include "shared/control/units.h"

irr_time_us irr_time_add_us(irr_time_us base, int64_t delta_us)
{
    return irr_sat_add_i64(base, delta_us);
}

irr_time_us irr_time_between(irr_time_us start, irr_time_us end)
{
    if (end <= start) {
        return 0;
    }
    return irr_sat_sub_i64(end, start);
}

int irr_time_compare(irr_time_us a, irr_time_us b)
{
    if (a < b) {
        return -1;
    }
    if (a > b) {
        return 1;
    }
    return 0;
}

bool irr_time_is_due(irr_time_us deadline, irr_time_us now)
{
    return deadline <= now;
}
