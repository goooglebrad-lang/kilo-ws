#ifndef IRR_SIM_WORLD_SOIL_H
#define IRR_SIM_WORLD_SOIL_H

/*
 * Bounded soil-moisture evolution:
 *   dM/dt = inflow - evap - k*M   (first-order drain, k in 1/s),
 * clamped to [0, capacity]. Runoff beyond capacity is lost and moisture is
 * never negative, so the profile stays within documented bounds and Euler
 * integration converges as the step shrinks.
 */

namespace irr {

class Soil {
public:
    void init(double capacity_l, double drain_coeff_1ps, double evap_lps);

    void step(double dt, double inflow_lps);

    double moisture() const;
    double capacity() const;
    bool saturated() const;
    bool dry() const;

private:
    double capacity_;
    double drain_coeff_;
    double evap_;
    double moisture_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_SOIL_H */
