/**
 * @file pipe.cpp
 * @brief Implementation of the linear pipe model (see pipe.h).
 * @req SIM-T-006
 */

#include "sim/world/pipe.h"

namespace irr {

/**
 * @brief Configure the pipe resistance.
 */
void Pipe::init(double resistance_pa_s_per_l)
{
    resistance_ = resistance_pa_s_per_l > 0.0 ? resistance_pa_s_per_l : 1.0;
}

/**
 * @brief Compute flow for a pressure difference.
 */
double Pipe::flow_lps(double p_in_pa, double p_out_pa) const
{
    double dp = p_in_pa - p_out_pa;
    return dp > 0.0 ? dp / resistance_ : 0.0;
}

/**
 * @brief Configured resistance.
 */
double Pipe::resistance() const
{
    return resistance_;
}

} /* namespace irr */
