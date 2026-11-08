#ifndef IRR_SIM_WORLD_FAULT_H
#define IRR_SIM_WORLD_FAULT_H

/**
 * @file fault.h
 * @brief Scoped fault injection.
 *
 * @req FLT-T-002
 *
 * Faults are activated by scope + id and consumed by the physical models as
 * *inputs* (a forced-off pump, a valve leak, a stale sensor, a corrupted stored
 * value). Firmware diagnosis flags are never rewritten; the model observes the
 * fault through its normal inputs.
 */

namespace irr {

/**
 * @brief Fault category used to scope injected fault ids.
 */
enum class FaultScope {
    Electrical = 0,    /**< Electrical faults (e.g. forced-off pump). */
    Hydraulic = 1,     /**< Hydraulic faults (e.g. valve leak). */
    Communication = 2, /**< Communication faults (e.g. stale link). */
    Storage = 3,       /**< Storage faults (e.g. corrupted stored value). */
    Count = 4          /**< Number of scopes; not a fault scope. */
};

/** @brief Maximum number of fault ids addressable per scope. */
#define IRR_FAULT_IDS_PER_SCOPE 8

/**
 * @brief Fixed-size scoped fault map.
 *
 * Each (scope, id) pair is an independent boolean input to the simulation; the
 * injector never mutates firmware diagnosis state.
 */
class FaultInjector {
public:
    /** @brief Construct an injector with every fault cleared. */
    FaultInjector();

    /**
     * @brief Activate the fault identified by @p scope and @p id.
     * @param scope  Fault scope.
     * @param id     Fault id within the scope; out-of-range ids are ignored.
     */
    void inject(FaultScope scope, int id);

    /**
     * @brief Deactivate the fault identified by @p scope and @p id.
     * @param scope  Fault scope.
     * @param id     Fault id within the scope; out-of-range ids are ignored.
     */
    void clear(FaultScope scope, int id);

    /**
     * @brief Test whether a fault is active.
     * @param scope  Fault scope.
     * @param id     Fault id within the scope.
     * @return       true only for an in-range id whose fault is active.
     */
    bool active(FaultScope scope, int id) const;

    /** @brief Deactivate every fault in every scope. */
    void clear_all();

private:
    bool map_[static_cast<int>(FaultScope::Count)][IRR_FAULT_IDS_PER_SCOPE];
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_FAULT_H */
