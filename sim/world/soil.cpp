#include "sim/world/soil.h"

namespace irr {

void Soil::init(double capacity_l, double drain_coeff_1ps, double evap_lps)
{
    capacity_ = capacity_l > 0.0 ? capacity_l : 0.0;
    drain_coeff_ = drain_coeff_1ps > 0.0 ? drain_coeff_1ps : 0.0;
    evap_ = evap_lps > 0.0 ? evap_lps : 0.0;
    moisture_ = 0.0;
}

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

double Soil::moisture() const
{
    return moisture_;
}

double Soil::capacity() const
{
    return capacity_;
}

bool Soil::saturated() const
{
    return moisture_ >= capacity_;
}

bool Soil::dry() const
{
    return moisture_ <= 0.0;
}

} /* namespace irr */
