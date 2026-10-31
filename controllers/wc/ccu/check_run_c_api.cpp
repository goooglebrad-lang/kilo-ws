#include "controllers/wc/ccu/check_run_c_api.h"

#include "controllers/wc/ccu/check_coordinator.h"

using irr::wc::CheckRunCoordinator;
using irr::wc::evaluateCommLoad;
using irr::wc::RunStatus;

namespace {

CheckRunCoordinator g_run;

} /* namespace */

extern "C" {

bool irr_ccu_checkrun_start(const uint32_t *check_ids, uint32_t check_count)
{
    return g_run.start(check_ids, static_cast<size_t>(check_count));
}

bool irr_ccu_checkrun_record(uint32_t check_id, bool pass, bool skipped, bool supported)
{
    return g_run.record(check_id, pass, skipped, supported);
}

bool irr_ccu_checkrun_run_comm_load(uint32_t baud, uint8_t vc_count)
{
    const auto r = evaluateCommLoad(baud, vc_count);
    return g_run.recordCommLoad(r) && r.pass;
}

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

bool irr_ccu_checkrun_cancel(void)
{
    return g_run.cancel();
}

void irr_ccu_checkrun_mark_incomplete(void)
{
    g_run.markIncomplete();
}

int irr_ccu_checkrun_status(void)
{
    return static_cast<int>(g_run.status());
}

uint32_t irr_ccu_checkrun_run_id(void)
{
    return g_run.runId();
}

uint32_t irr_ccu_checkrun_planned_count(void)
{
    return static_cast<uint32_t>(g_run.plannedCount());
}

uint32_t irr_ccu_checkrun_planned(uint32_t i)
{
    return g_run.planned(i);
}

uint32_t irr_ccu_checkrun_result_count(void)
{
    return static_cast<uint32_t>(g_run.resultCount());
}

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
