#include "sim/world/valve.h"

namespace irr {

void Valve::init(bool normally_closed)
{
    open_ = !normally_closed;
    leak_ = 0.0;
}

void Valve::set_open(bool open)
{
    open_ = open;
}

bool Valve::open() const
{
    return open_;
}

void Valve::set_leak_lps(double leak)
{
    leak_ = leak > 0.0 ? leak : 0.0;
}

double Valve::pass_lps(double inlet_lps) const
{
    if (inlet_lps <= 0.0) {
        return 0.0;
    }
    if (open_) {
        return inlet_lps;
    }
    return inlet_lps < leak_ ? inlet_lps : leak_;
}

} /* namespace irr */
