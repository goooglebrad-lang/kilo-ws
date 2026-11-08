/**
 * @file valve.cpp
 * @brief Implementation of the valve gate (see valve.h).
 * @req SIM-T-006
 */

#include "sim/world/valve.h"

namespace irr {

/**
 * @brief Configure the valve's initial position and clear the leak.
 */
void Valve::init(bool normally_closed)
{
    open_ = !normally_closed;
    leak_ = 0.0;
}

/**
 * @brief Set the valve position.
 */
void Valve::set_open(bool open)
{
    open_ = open;
}

/**
 * @brief Test whether the valve is open.
 */
bool Valve::open() const
{
    return open_;
}

/**
 * @brief Set the leak that passes while the valve is closed.
 */
void Valve::set_leak_lps(double leak)
{
    leak_ = leak > 0.0 ? leak : 0.0;
}

/**
 * @brief Flow that passes the valve given an available inlet flow.
 *                   flow and the leak, in L/s.
 */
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
