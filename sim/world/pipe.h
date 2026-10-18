#ifndef IRR_SIM_WORLD_PIPE_H
#define IRR_SIM_WORLD_PIPE_H

/*
 * Linear pipe pressure/flow relation: flow = max(0, (p_in - p_out) / R),
 * where R is the resistance in Pa*s/L. Models pressure dynamics with a
 * one-way (non-negative) flow constraint.
 */

namespace irr {

class Pipe {
public:
    void init(double resistance_pa_s_per_l);

    double flow_lps(double p_in_pa, double p_out_pa) const;
    double resistance() const;

private:
    double resistance_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_PIPE_H */
