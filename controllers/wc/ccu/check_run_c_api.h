#ifndef IRR_CONTROLLERS_WC_CCU_CHECK_RUN_C_API_H
#define IRR_CONTROLLERS_WC_CCU_CHECK_RUN_C_API_H

/**
 * @file check_run_c_api.h
 * @brief C bridge over the C++ CheckRunCoordinator for the WC HTTP API.
 * @req WC-T-009
 *
 * The WC HTTP API is C11; these extern "C" entry points let it drive the real
 * C++ check-run coordinator (one active run at a time, host/single-tenant).
 */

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

/**
 * @brief Run status: no run has started.
 */
#define IRR_CCU_RUN_IDLE 0
/**
 * @brief Run status: a run is currently active.
 */
#define IRR_CCU_RUN_RUNNING 1
/**
 * @brief Run status: the run finished with a terminal verdict.
 */
#define IRR_CCU_RUN_COMPLETE 2
/**
 * @brief Run status: the run was interrupted (for example by a reboot).
 */
#define IRR_CCU_RUN_INCOMPLETE 3
/**
 * @brief Run status: the run was cancelled.
 */
#define IRR_CCU_RUN_CANCELLED 4

/**
 * @brief Check-run catalog id for the bus-budget (communication load) check.
 */
#define IRR_CCU_CHECK_COMM_LOAD 6u

/**
 * @brief Start a run for the given planned check list.
 *
 * @param check_ids    Planned check identifiers.
 * @param check_count  Number of entries in @p check_ids.
 * @return             true when the run started; false when a run is already
 *                     active (BUSY) or the list is too large.
 */
bool irr_ccu_checkrun_start(const uint32_t *check_ids, uint32_t check_count);

/**
 * @brief Record one check result for the active run.
 *
 * @param check_id   Check identifier.
 * @param pass       Whether the check passed.
 * @param skipped    Whether the check was skipped.
 * @param supported  Whether the check is supported on this target.
 * @return           true when the result was recorded; false when no run is
 *                   active or the result list is full.
 */
bool irr_ccu_checkrun_record(uint32_t check_id, bool pass, bool skipped, bool supported);

/**
 * @brief Evaluate and record the COMM_LOAD check.
 *
 * @param baud      Bus baud rate (0 selects the 115200 default).
 * @param vc_count  Number of VCs to evaluate (0 selects the 32-VC worst case).
 * @return          The check verdict; false when the result could not be
 *                  recorded.
 */
bool irr_ccu_checkrun_run_comm_load(uint32_t baud, uint8_t vc_count);

/**
 * @brief Read numeric evidence for result @p i.
 *
 * Values are zero for results other than COMM_LOAD. Null pointers are ignored.
 *
 * @param i                   Result index.
 * @param poll_cycle_us       Receives the poll-cycle duration, or NULL.
 * @param lease_us            Receives the lease duration, or NULL.
 * @param utilization_permille Receives the utilization in permille, or NULL.
 */
void irr_ccu_checkrun_result_metrics(uint32_t i, uint32_t *poll_cycle_us,
                                     uint32_t *lease_us,
                                     uint32_t *utilization_permille);
/**
 * @brief Request cancellation of the active run.
 *
 * @return true when a running run was cancelled; false otherwise.
 */
bool irr_ccu_checkrun_cancel(void);
/**
 * @brief Mark a running run incomplete (for example after a reboot).
 */
void irr_ccu_checkrun_mark_incomplete(void);

/**
 * @brief Current run status (one of @c IRR_CCU_RUN_*).
 * @return Status value as an int.
 */
int irr_ccu_checkrun_status(void);
/**
 * @brief Identifier of the current/last run.
 * @return Run identifier.
 */
uint32_t irr_ccu_checkrun_run_id(void);
/**
 * @brief Number of planned checks in the current/last run.
 * @return Planned check count.
 */
uint32_t irr_ccu_checkrun_planned_count(void);
/**
 * @brief Planned check id at index @p i.
 * @param i  Planned-list index.
 * @return   Check identifier, or 0 when the index is out of range.
 */
uint32_t irr_ccu_checkrun_planned(uint32_t i);
/**
 * @brief Number of recorded results in the current/last run.
 * @return Result count.
 */
uint32_t irr_ccu_checkrun_result_count(void);
/**
 * @brief Read result @p i into caller-provided outputs.
 *
 * @param i          Result index.
 * @param check_id   Receives the check identifier.
 * @param pass       Receives the pass flag.
 * @param skipped    Receives the skipped flag.
 * @param supported  Receives the supported flag.
 */
void irr_ccu_checkrun_result(uint32_t i, uint32_t *check_id, bool *pass,
                             bool *skipped, bool *supported);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_WC_CCU_CHECK_RUN_C_API_H */
