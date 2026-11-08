/**
 * @file check_run_c_api.cpp
 * @brief Implementation of the C bridge over the C++ check-run coordinator.
 * @req WC-T-009
 */

#include "controllers/wc/ccu/check_run_c_api.h"

#include "controllers/wc/ccu/check_coordinator.h"

using irr::wc::CheckRunCoordinator;
using irr::wc::evaluateCommLoad;
using irr::wc::RunStatus;

namespace {

/* Single process-wide coordinator instance driven by the C entry points. */
CheckRunCoordinator g_run;

} /* namespace */

extern "C" {

/**
 * @brief Start a check run.
 */
bool irr_ccu_checkrun_start(const uint32_t *check_ids, uint32_t check_count)
{
    return g_run.start(check_ids, static_cast<size_t>(check_count));
}

/**
 * @brief Record one check result for the active run.
 */
bool irr_ccu_checkrun_record(uint32_t check_id, bool pass, bool skipped, bool supported)
{
    return g_run.record(check_id, pass, skipped, supported);
}

/**
 * @brief Evaluate and record the COMM_LOAD check.
 */
bool irr_ccu_checkrun_run_comm_load(uint32_t baud, uint8_t vc_count)
{
    const auto r = evaluateCommLoad(baud, vc_count);
    return g_run.recordCommLoad(r) && r.pass;
}

/**
 * @brief Read numeric evidence for result @p i.
 */
void irr_ccu_checkrun_result_metrics(uint32_t i, uint32_t *poll_cycle_us,
                                     uint32_t *lease_us,
                                     uint32_t *utilization_permille)
{
    const auto &r = g_run.result(static_cast<size_t>(i));
    if (poll_cycle_us != nullptr) {
        *poll_cycle_us = r.poll_cycle_us;
    }
    if (lease_us != nullptr) {
        *lease_us = r.lease_us;
    }
    if (utilization_permille != nullptr) {
        *utilization_permille = r.utilization_permille;
    }
}

/**
 * @brief Request cancellation of the active run.
 */
bool irr_ccu_checkrun_cancel(void)
{
    return g_run.cancel();
}

/**
 * @brief Mark a running run incomplete.
 */
void irr_ccu_checkrun_mark_incomplete(void)
{
    g_run.markIncomplete();
}

/**
 * @brief Current run status.
 */
int irr_ccu_checkrun_status(void)
{
    return static_cast<int>(g_run.status());
}

/**
 * @brief Identifier of the current/last run.
 */
uint32_t irr_ccu_checkrun_run_id(void)
{
    return g_run.runId();
}

/**
 * @brief Number of planned checks.
 */
uint32_t irr_ccu_checkrun_planned_count(void)
{
    return static_cast<uint32_t>(g_run.plannedCount());
}

/**
 * @brief Planned check id at index @p i.
 */
uint32_t irr_ccu_checkrun_planned(uint32_t i)
{
    return g_run.planned(i);
}

/**
 * @brief Number of recorded results.
 */
uint32_t irr_ccu_checkrun_result_count(void)
{
    return static_cast<uint32_t>(g_run.resultCount());
}

/**
 * @brief Read result @p i into caller-provided outputs.
 */
void irr_ccu_checkrun_result(uint32_t i, uint32_t *check_id, bool *pass,
                             bool *skipped, bool *supported)
{
    const auto &r = g_run.result(static_cast<size_t>(i));
    *check_id = r.check_id;
    *pass = r.pass;
    *skipped = r.skipped;
    *supported = r.supported;
}

} /* extern "C" */
