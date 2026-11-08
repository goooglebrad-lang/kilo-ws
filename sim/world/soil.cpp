/**
 * @file soil.cpp
 * @brief Implementation of the bounded soil-moisture model (see soil.h).
 * @req SIM-T-006
 */

#include "sim/world/soil.h"

namespace irr {

/**
 * @brief Configure the profile and reset moisture to zero.
 */
void Soil::init(double capacity_l, double drain_coeff_1ps, double evap_lps)
{
    capacity_ = capacity_l > 0.0 ? capacity_l : 0.0;
    drain_coeff_ = drain_coeff_1ps > 0.0 ? drain_coeff_1ps : 0.0;
    evap_ = evap_lps > 0.0 ? evap_lps : 0.0;
    moisture_ = 0.0;
}

/**
 * @brief Advance moisture by one explicit Euler step.
 */
void Soil::step(double dt, double inflow_lps)
{
    if (dt <= 0.0) {
        return;
    }
    double net = (inflow_lps - evap_ - drain_coeff_ * moisture_) * dt;
    double next = moisture_ + net;
    if (next > capacity_) {
        next = capacity_; /* runoff lost */
    } else if (next < 0.0) {
        next = 0.0;
    }
    moisture_ = next;
}

/**
 * @brief Current stored moisture.
 */
double Soil::moisture() const
{
    return moisture_;
}

/**
 * @brief Configured capacity.
 */
double Soil::capacity() const
{
    return capacity_;
}

/**
 * @brief Test whether the profile is saturated.
 */
bool Soil::saturated() const
{
    return moisture_ >= capacity_;
}

/**
 * @brief Test whether the profile is dry.
 */
bool Soil::dry() const
{
    return moisture_ <= 0.0;
}

} /* namespace irr */
