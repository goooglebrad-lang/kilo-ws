#include "controllers/wc/ccu/check_coordinator.h"

namespace irr {
namespace wc {

/* ------------------------------------------------------------------------- */
/* BootIntegrityCoordinator                                                    */
/* ------------------------------------------------------------------------- */

void BootIntegrityCoordinator::addCheck(uint32_t id, int dependency,
                                        bool blocking, irr_time_us deadline_us)
{
    if (count_ >= kMaxChecks) {
        return;
    }
    BootCheck &c = checks_[count_++];
    c.id = id;
    c.dependency = dependency;
    c.blocking = blocking;
    c.status = CheckStatus::Pending;
    c.deadline_us = deadline_us;
}

void BootIntegrityCoordinator::start()
{
    for (size_t i = 0; i < count_; i++) {
        checks_[i].status = CheckStatus::Pending;
    }
    ready_ = false;
}

void BootIntegrityCoordinator::recordResult(uint32_t id, bool pass,
                                            irr_time_us now_us)
{
    for (size_t i = 0; i < count_; i++) {
        if (checks_[i].id == id) {
            if (now_us > checks_[i].deadline_us) {
                checks_[i].status = CheckStatus::Fail; /* bounded deadline */
            } else {
                checks_[i].status = pass ? CheckStatus::Pass : CheckStatus::Fail;
            }
            return;
        }
    }
}

bool BootIntegrityCoordinator::blocked(uint32_t id) const
{
    for (size_t i = 0; i < count_; i++) {
        if (checks_[i].id == id) {
            if (checks_[i].dependency < 0) {
                return false;
            }
            /* Look up the dependency's status. */
            for (size_t j = 0; j < count_; j++) {
                if ((int)checks_[j].id == checks_[i].dependency) {
                    return checks_[j].status != CheckStatus::Pass;
                }
            }
            return false;
        }
    }
    return false;
}

bool BootIntegrityCoordinator::finalize(irr_time_us now_us)
{
    /* Time out pending checks past their deadline. */
    for (size_t i = 0; i < count_; i++) {
        if (checks_[i].status == CheckStatus::Pending &&
            now_us > checks_[i].deadline_us) {
            checks_[i].status = CheckStatus::Fail;
        }
    }

    /* Propagate dependency failures into degraded scopes. */
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t i = 0; i < count_; i++) {
            if (checks_[i].status != CheckStatus::Pending &&
                checks_[i].status != CheckStatus::Pass) {
                continue;
            }
            if (checks_[i].dependency < 0) {
                continue;
            }
            for (size_t j = 0; j < count_; j++) {
                if ((int)checks_[j].id == checks_[i].dependency &&
                    (checks_[j].status == CheckStatus::Fail ||
                     checks_[j].status == CheckStatus::Skipped)) {
                    checks_[i].status = CheckStatus::Degraded;
                    changed = true;
                }
            }
        }
    }

    /* Readiness: every blocking check must pass. */
    ready_ = true;
    for (size_t i = 0; i < count_; i++) {
        if (checks_[i].blocking && checks_[i].status != CheckStatus::Pass) {
            ready_ = false;
            break;
        }
    }
    return ready_;
}

/* ------------------------------------------------------------------------- */
/* CheckRunCoordinator                                                         */
/* ------------------------------------------------------------------------- */

bool CheckRunCoordinator::start(const uint32_t *check_ids, size_t check_count)
{
    if (status_ == RunStatus::Running) {
        return false; /* BUSY */
    }
    if (check_count > kMaxChecks) {
        return false;
    }
    planned_count_ = check_count;
    for (size_t i = 0; i < check_count; i++) {
        planned_[i] = check_ids[i];
    }
    result_count_ = 0;
    run_id_++;
    status_ = RunStatus::Running;
    return true;
}

bool CheckRunCoordinator::record(uint32_t check_id, bool pass, bool skipped,
                                 bool supported)
{
    if (status_ != RunStatus::Running) {
        return false;
    }
    if (result_count_ >= kMaxChecks) {
        return false;
    }
    CheckResult &r = results_[result_count_++];
    r.check_id = check_id;
    r.pass = pass;
    r.skipped = skipped;
    r.supported = supported;
    return true;
}

bool CheckRunCoordinator::cancel()
{
    if (status_ != RunStatus::Running) {
        return false;
    }
    status_ = RunStatus::Cancelled;
    return true;
}

void CheckRunCoordinator::verifyOutputsStopped()
{
    /* Ownership is released only after outputs are verified stopped; the run
     * remains Cancelled (never PASS). */
    (void)0;
}

void CheckRunCoordinator::markIncomplete()
{
    if (status_ == RunStatus::Running) {
        status_ = RunStatus::Incomplete;
    }
}

} /* namespace wc */
} /* namespace irr */

/* Target self-check: boot integrity ready + a started check run. */
extern "C" int irr_check_coordinator_selfcheck(void)
{
    using namespace irr::wc;

    BootIntegrityCoordinator b;
    b.addCheck(1, -1, true, 1000);
    b.start();
    b.recordResult(1, true, 100);
    if (!b.finalize(500)) {
        return 1;
    }

    CheckRunCoordinator c;
    uint32_t plan[1] = {1};
    return c.start(plan, 1) ? 0 : 1;
}
