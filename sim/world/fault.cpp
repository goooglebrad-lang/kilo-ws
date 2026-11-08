/**
 * @file fault.cpp
 * @brief Implementation of the scoped fault-injection map (see fault.h).
 * @req FLT-T-002
 */

#include "sim/world/fault.h"

namespace irr {

/** @brief Construct an injector with every fault cleared. */
FaultInjector::FaultInjector()
{
    clear_all();
}

/**
 * @brief Activate the fault identified by @p scope and @p id.
 */
void FaultInjector::inject(FaultScope scope, int id)
{
    if (id >= 0 && id < IRR_FAULT_IDS_PER_SCOPE) {
        map_[static_cast<int>(scope)][id] = true;
    }
}

/**
 * @brief Deactivate the fault identified by @p scope and @p id.
 */
void FaultInjector::clear(FaultScope scope, int id)
{
    if (id >= 0 && id < IRR_FAULT_IDS_PER_SCOPE) {
        map_[static_cast<int>(scope)][id] = false;
    }
}

/**
 * @brief Test whether a fault is active.
 */
bool FaultInjector::active(FaultScope scope, int id) const
{
    if (id < 0 || id >= IRR_FAULT_IDS_PER_SCOPE) {
        return false;
    }
    return map_[static_cast<int>(scope)][id];
}

/** @brief Deactivate every fault in every scope. */
void FaultInjector::clear_all()
{
    for (int s = 0; s < static_cast<int>(FaultScope::Count); s++) {
        for (int i = 0; i < IRR_FAULT_IDS_PER_SCOPE; i++) {
            map_[s][i] = false;
        }
    }
}

} /* namespace irr */
