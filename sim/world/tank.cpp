#include "sim/world/tank.h"

namespace irr {

void Tank::init(double capacity_l)
{
    capacity_ = capacity_l > 0.0 ? capacity_l : 0.0;
    volume_ = 0.0;
}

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

double Tank::remove(double liters)
{
    if (liters <= 0.0) {
        return 0.0;
    }
    double taken = liters < volume_ ? liters : volume_;
    volume_ -= taken;
    return taken;
}

double Tank::volume() const
{
    return volume_;
}

double Tank::capacity() const
{
    return capacity_;
}

double Tank::level_ratio() const
{
    return capacity_ > 0.0 ? volume_ / capacity_ : 0.0;
}

} /* namespace irr */
