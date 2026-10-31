#ifndef IRR_CONTROLLERS_WC_CCU_CHECK_RUN_C_API_H
#define IRR_CONTROLLERS_WC_CCU_CHECK_RUN_C_API_H

/*
 * C bridge over the C++ CheckRunCoordinator (S17).
 *
 * The WC HTTP API is C11; these extern "C" entry points let it drive the real
 * C++ check-run coordinator (one active run at a time, host/single-tenant).
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* RunStatus values (mirror of irr::wc::RunStatus). */
#define IRR_CCU_RUN_IDLE 0
#define IRR_CCU_RUN_RUNNING 1
#define IRR_CCU_RUN_COMPLETE 2
#define IRR_CCU_RUN_INCOMPLETE 3
#define IRR_CCU_RUN_CANCELLED 4

/* Check-run catalog id for the bus-budget (communication load) check. */
#define IRR_CCU_CHECK_COMM_LOAD 6u

/* Start a run; returns false when already running (BUSY). */
bool irr_ccu_checkrun_start(const uint32_t *check_ids, uint32_t check_count);

bool irr_ccu_checkrun_record(uint32_t check_id, bool pass, bool skipped, bool supported);

/* Evaluate and record the COMM_LOAD check (worst-case bus budget at `baud` for
 * `vc_count` VCs). Returns the check verdict. */
bool irr_ccu_checkrun_run_comm_load(uint32_t baud, uint8_t vc_count);

/* Numeric evidence for result i (zero for non-COMM_LOAD results). */
void irr_ccu_checkrun_result_metrics(uint32_t i, uint32_t *poll_cycle_us,
                                     uint32_t *lease_us,
                                     uint32_t *utilization_permille);
bool irr_ccu_checkrun_cancel(void);
void irr_ccu_checkrun_mark_incomplete(void);

int irr_ccu_checkrun_status(void);
uint32_t irr_ccu_checkrun_run_id(void);
uint32_t irr_ccu_checkrun_planned_count(void);
uint32_t irr_ccu_checkrun_planned(uint32_t i);
uint32_t irr_ccu_checkrun_result_count(void);
void irr_ccu_checkrun_result(uint32_t i, uint32_t *check_id, bool *pass,
                             bool *skipped, bool *supported);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_WC_CCU_CHECK_RUN_C_API_H */
