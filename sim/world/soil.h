#ifndef IRR_SIM_WORLD_SOIL_H
#define IRR_SIM_WORLD_SOIL_H

/**
 * @file soil.h
 * @brief Bounded soil-moisture evolution.
 *
 * @req SIM-T-006
 *
 * dM/dt = inflow - evap - k*M (first-order drain, k in 1/s), clamped to
 * [0, capacity]. Runoff beyond capacity is lost and moisture is never negative,
 * so the profile stays within documented bounds and Euler integration
 * converges as the step shrinks.
 */

namespace irr {

/**
 * @brief Bounded single-profile soil-moisture model.
 */
class Soil {
public:
    /**
     * @brief Configure the profile and reset moisture to zero.
     * @param capacity_l      Maximum stored volume in liters; <= 0 becomes 0.
     * @param drain_coeff_1ps First-order drain coefficient in 1/s; <= 0 becomes 0.
     * @param evap_lps        Evaporation rate in L/s; <= 0 becomes 0.
     */
    void init(double capacity_l, double drain_coeff_1ps, double evap_lps);

    /**
     * @brief Advance moisture by one explicit Euler step.
     * @param dt          Step duration in seconds; non-positive steps are ignored.
     * @param inflow_lps  Inflow rate in L/s.
     *
     * @note The result is clamped to [0, capacity]; overflow above capacity is
     *       treated as lost runoff.
     */
    void step(double dt, double inflow_lps);

    /**
     * @brief Current stored moisture.
     * @return Stored moisture in liters.
     */
    double moisture() const;
    /**
     * @brief Configured capacity.
     * @return Capacity in liters.
     */
    double capacity() const;
    /**
     * @brief Test whether the profile is saturated.
     * @return true when moisture is at or above capacity.
     */
    bool saturated() const;
    /**
     * @brief Test whether the profile is dry.
     * @return true when moisture is at or below zero.
     */
    bool dry() const;

private:
    double capacity_;
    double drain_coeff_;
    double evap_;
    double moisture_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_SOIL_H */
