#ifndef IRR_CONTROLLERS_PC_PC_TARGET_INPUTS_H
#define IRR_CONTROLLERS_PC_PC_TARGET_INPUTS_H

#include <string.h>
#include "controllers/pc/pc_controller.h"

/* No acquisition drivers are installed yet. Do not stamp a fresh acquisition
 * time or infer tank water, hydraulic isolation or current from output commands. */
static inline void irr_pc_target_fill_inputs(irr_pc_inputs_t *in, irr_time_us now)
{
    memset(in, 0, sizeof(*in));
    in->pressure_in_pa.quality = IRR_QUALITY_UNSUPPORTED;
    in->pressure_out_pa.quality = IRR_QUALITY_UNSUPPORTED;
    in->flow_lps.quality = IRR_QUALITY_UNSUPPORTED;
    in->tank_level.quality = IRR_QUALITY_UNSUPPORTED;
    in->main_pump_current_ma.quality = IRR_QUALITY_UNSUPPORTED;
    in->reserve_pump_current_ma.quality = IRR_QUALITY_UNSUPPORTED;
    in->now_us = now;
}

#endif
