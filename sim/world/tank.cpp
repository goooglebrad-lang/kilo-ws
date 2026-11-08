/**
 * @file tank.cpp
 * @brief Implementation of the conservatively bounded tank (see tank.h).
 * @req SIM-T-006
 */

#include "sim/world/tank.h"

namespace irr {

/**
 * @brief Configure the tank and empty it.
 */
void Tank::init(double capacity_l)
{
    capacity_ = capacity_l > 0.0 ? capacity_l : 0.0;
    volume_ = 0.0;
}

/**
 * @brief Add water, rejecting anything beyond capacity.
 */
double Tank::add(double liters)
{
    if (liters <= 0.0) {
        return 0.0;
    }
    double space = capacity_ - volume_;
    double accepted = liters < space ? liters : space;
    volume_ += accepted;
    return liters - accepted;
}

/**
 * @brief Remove water, clamped to the available volume.
 */
double Tank::remove(double liters)
{
    if (liters <= 0.0) {
        return 0.0;
    }
    double taken = liters < volume_ ? liters : volume_;
    volume_ -= taken;
    return taken;
}

/**
 * @brief Current stored volume.
 */
double Tank::volume() const
{
    return volume_;
}

/**
 * @brief Configured capacity.
 */
double Tank::capacity() const
{
    return capacity_;
}

/**
 * @brief Fraction of capacity currently filled.
 */
double Tank::level_ratio() const
{
    return capacity_ > 0.0 ? volume_ / capacity_ : 0.0;
}

} /* namespace irr */
