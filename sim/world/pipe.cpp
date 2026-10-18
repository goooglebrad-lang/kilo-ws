#include "sim/world/pipe.h"

namespace irr {

void Pipe::init(double resistance_pa_s_per_l)
{
    resistance_ = resistance_pa_s_per_l > 0.0 ? resistance_pa_s_per_l : 1.0;
}

double Pipe::flow_lps(double p_in_pa, double p_out_pa) const
{
    double dp = p_in_pa - p_out_pa;
    return dp > 0.0 ? dp / resistance_ : 0.0;
}

double Pipe::resistance() const
{
    return resistance_;
}

} /* namespace irr */
