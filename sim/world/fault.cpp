#include "sim/world/fault.h"

namespace irr {

FaultInjector::FaultInjector()
{
    clear_all();
}

void FaultInjector::inject(FaultScope scope, int id)
{
    if (id >= 0 && id < IRR_FAULT_IDS_PER_SCOPE) {
        map_[static_cast<int>(scope)][id] = true;
    }
}

void FaultInjector::clear(FaultScope scope, int id)
{
    if (id >= 0 && id < IRR_FAULT_IDS_PER_SCOPE) {
        map_[static_cast<int>(scope)][id] = false;
    }
}

bool FaultInjector::active(FaultScope scope, int id) const
{
    if (id < 0 || id >= IRR_FAULT_IDS_PER_SCOPE) {
        return false;
    }
    return map_[static_cast<int>(scope)][id];
}

void FaultInjector::clear_all()
{
    for (int s = 0; s < static_cast<int>(FaultScope::Count); s++) {
        for (int i = 0; i < IRR_FAULT_IDS_PER_SCOPE; i++) {
            map_[s][i] = false;
        }
    }
}

} /* namespace irr */
