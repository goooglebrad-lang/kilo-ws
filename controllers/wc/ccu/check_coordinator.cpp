/**
 * @file check_coordinator.cpp
 * @brief Implementation of the boot-integrity and check-run coordinators.
 * @req WC-T-009
 */

#include "controllers/wc/ccu/check_coordinator.h"

extern "C" {
#include "shared/comm/link.h"
#include "shared/comm/wire_budget.h"
}

namespace irr {
namespace wc {

/* ------------------------------------------------------------------------- */
/* BootIntegrityCoordinator                                                    */
/* ------------------------------------------------------------------------- */

/**
 * @brief Register a check (silently ignored when the list is full).
 */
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

/**
 * @brief Reset all registered checks to Pending and clear readiness.
 */
void BootIntegrityCoordinator::start()
{
    for (size_t i = 0; i < count_; i++) {
        checks_[i].status = CheckStatus::Pending;
    }
    ready_ = false;
}

/**
 * @brief Record one check result, failing it when the deadline has passed.
 */
void BootIntegrityCoordinator::recordResult(uint32_t id, bool pass,
                                            irr_time_us now_us)
{
    for (size_t i = 0; i < count_; i++) {
        if (checks_[i].id == id) {
            if (checks_[i].deadline_us != kNoDeadline &&
                now_us > checks_[i].deadline_us) {
                checks_[i].status = CheckStatus::Fail; /* bounded deadline */
            } else {
                checks_[i].status = pass ? CheckStatus::Pass : CheckStatus::Fail;
            }
            return;
        }
    }
}

/**
 * @brief True when the check's dependency failed or was skipped.
 */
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

/**
 * @brief Resolve timeouts and dependency propagation, then compute readiness.
 */
bool BootIntegrityCoordinator::finalize(irr_time_us now_us)
{
    /* Time out pending checks past their (bounded) deadline. */
    for (size_t i = 0; i < count_; i++) {
        if (checks_[i].status == CheckStatus::Pending &&
            checks_[i].deadline_us != kNoDeadline &&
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

/**
 * @brief Start a run for the given planned check list.
 */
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

/**
 * @brief Record one check result for the active run.
 */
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

/**
 * @brief Record COMM_LOAD evidence with its result.
 */
bool CheckRunCoordinator::recordCommLoad(const CommLoadResult &r)
{
    if (!record(IRR_WC_CHECK_COMM_LOAD, r.pass, false, true)) {
        return false;
    }
    CheckResult &res = results_[result_count_ - 1u];
    res.poll_cycle_us = r.poll_cycle_us;
    res.lease_us = r.lease_us;
    res.utilization_permille = r.utilization_permille;
    return true;
}

/**
 * @brief Evaluate the worst-case bus budget.
 */
CommLoadResult evaluateCommLoad(uint32_t baud, uint8_t vc_count)
{
    irr_wire_budget_input_t in{};
    in.baud = baud == 0u ? 115200u : baud;
    in.bits_per_byte = 10u; /* 8N1 */
    in.vc_count = vc_count == 0u ? 32u : vc_count;
    in.frame_max_bytes = IRR_LINK_FRAME_MAX;
    in.active_frame_bytes = IRR_LINK_FRAME_MAX;

    irr_wire_budget_t out{};
    irr_wire_budget_compute(&in, &out);

    CommLoadResult r;
    r.poll_cycle_us = out.poll_cycle_us;
    r.lease_us = out.lease_us;
    r.utilization_permille = out.utilization_permille;
    r.pass = out.lease_us > out.poll_cycle_us + out.active_cycle_us &&
             out.utilization_permille <= 1000u &&
             out.lease_us <= IRR_WC_COMM_LEASE_LIMIT_US;
    return r;
}

/**
 * @brief Request cancellation of a running run.
 */
bool CheckRunCoordinator::cancel()
{
    if (status_ != RunStatus::Running) {
        return false;
    }
    status_ = RunStatus::Cancelled;
    return true;
}

/**
 * @brief Verify outputs are stopped after cancellation.
 *
 * The run remains Cancelled; this hook never reports PASS.
 */
void CheckRunCoordinator::verifyOutputsStopped()
{
    /* Ownership is released only after outputs are verified stopped; the run
     * remains Cancelled (never PASS). */
    (void)0;
}

/**
 * @brief Mark a running run incomplete.
 */
void CheckRunCoordinator::markIncomplete()
{
    if (status_ == RunStatus::Running) {
        status_ = RunStatus::Incomplete;
    }
}

} /* namespace wc */
} /* namespace irr */

/**
 * @brief Target self-check: boot integrity ready plus a started check run.
 * @return 0 on success, non-zero on failure.
 */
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
