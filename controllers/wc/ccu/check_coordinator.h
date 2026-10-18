#ifndef IRR_CONTROLLERS_WC_CCU_CHECK_COORDINATOR_H
#define IRR_CONTROLLERS_WC_CCU_CHECK_COORDINATOR_H

/*
 * Boot integrity and check-run coordination (S14), C++17 WC classes.
 *
 * BootIntegrityCoordinator runs bounded, dependency-ordered subsystem checks
 * with per-subsystem evidence and degraded/blocked scopes; it never schedules
 * an automatic hydraulic startup test.
 *
 * CheckRunCoordinator runs manual check profiles with a unique run id, a full
 * planned check list (skipped/unsupported checks are listed, never dropped or
 * fabricated as PASS), a BUSY response, safe cancellation that verifies outputs
 * before releasing ownership, and incomplete-run semantics on reboot.
 */

#include <stddef.h>
#include <stdint.h>

#include "shared/control/time.h"

namespace irr {
namespace wc {

enum class CheckStatus : uint8_t {
    Pending = 0,
    Pass = 1,
    Fail = 2,
    Skipped = 3,
    Degraded = 4
};

struct BootCheck {
    uint32_t id = 0;
    int dependency = -1;      /* check id that must pass first, or -1 */
    bool blocking = true;     /* blocks readiness */
    CheckStatus status = CheckStatus::Pending;
    irr_time_us deadline_us = 0;
};

class BootIntegrityCoordinator {
public:
    static constexpr size_t kMaxChecks = 16;

    void addCheck(uint32_t id, int dependency, bool blocking,
                  irr_time_us deadline_us);

    void start();
    void recordResult(uint32_t id, bool pass, irr_time_us now_us);

    /* Resolve timeouts and dependency propagation; returns readiness. */
    bool finalize(irr_time_us now_us);

    bool ready() const { return ready_; }
    size_t checkCount() const { return count_; }
    const BootCheck &check(size_t i) const { return checks_[i]; }

    /* True when a check's dependency failed or was skipped (degraded scope). */
    bool blocked(uint32_t id) const;

private:
    BootCheck checks_[kMaxChecks];
    size_t count_ = 0;
    bool ready_ = false;
};

enum class RunStatus : uint8_t {
    Idle = 0,
    Running = 1,
    Complete = 2,
    Incomplete = 3,
    Cancelled = 4
};

struct CheckResult {
    uint32_t check_id = 0;
    bool pass = false;
    bool skipped = false;
    bool supported = true;
};

class CheckRunCoordinator {
public:
    static constexpr size_t kMaxChecks = 32;

    /* Start a run for the given profile (a planned check list). Returns false
     * when a run is already active (BUSY). */
    bool start(const uint32_t *check_ids, size_t check_count);

    bool record(uint32_t check_id, bool pass, bool skipped, bool supported);

    /* Request cancellation; ownership is released only after outputs are
     * verified stopped. */
    bool cancel();
    void verifyOutputsStopped();

    /* Reboot mid-run: the unfinished run is marked incomplete, never PASS. */
    void markIncomplete();

    RunStatus status() const { return status_; }
    uint32_t runId() const { return run_id_; }
    bool running() const { return status_ == RunStatus::Running; }
    size_t resultCount() const { return result_count_; }
    const CheckResult &result(size_t i) const { return results_[i]; }
    size_t plannedCount() const { return planned_count_; }
    uint32_t planned(size_t i) const { return planned_[i]; }

private:
    uint32_t planned_[kMaxChecks];
    size_t planned_count_ = 0;
    CheckResult results_[kMaxChecks];
    size_t result_count_ = 0;
    uint32_t run_id_ = 0;
    RunStatus status_ = RunStatus::Idle;
};

} /* namespace wc */
} /* namespace irr */

#endif /* IRR_CONTROLLERS_WC_CCU_CHECK_COORDINATOR_H */
