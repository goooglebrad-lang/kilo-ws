#ifndef IRR_SIM_WORLD_FAULT_H
#define IRR_SIM_WORLD_FAULT_H

/*
 * Scoped fault injection. Faults are activated by scope + id and consumed by
 * the physical models as *inputs* (a forced-off pump, a valve leak, a stale
 * sensor, a corrupted stored value). Firmware diagnosis flags are never
 * rewritten; the model observes the fault through its normal inputs.
 */

namespace irr {

enum class FaultScope {
    Electrical = 0,
    Hydraulic = 1,
    Communication = 2,
    Storage = 3,
    Count = 4
};

#define IRR_FAULT_IDS_PER_SCOPE 8

class FaultInjector {
public:
    FaultInjector();

    void inject(FaultScope scope, int id);
    void clear(FaultScope scope, int id);
    bool active(FaultScope scope, int id) const;
    void clear_all();

private:
    bool map_[static_cast<int>(FaultScope::Count)][IRR_FAULT_IDS_PER_SCOPE];
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_FAULT_H */
