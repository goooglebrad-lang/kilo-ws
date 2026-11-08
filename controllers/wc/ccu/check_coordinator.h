#ifndef IRR_CONTROLLERS_WC_CCU_CHECK_COORDINATOR_H
#define IRR_CONTROLLERS_WC_CCU_CHECK_COORDINATOR_H

/**
 * @file check_coordinator.h
 * @brief Boot integrity and manual check-run coordination for the WC CCU.
 * @req WC-T-009
 *
 * BootIntegrityCoordinator runs bounded, dependency-ordered subsystem checks.
 * CheckRunCoordinator runs manual check profiles with explicit incomplete-run
 * semantics.
 */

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

/**
 * @brief Outcome of a single boot-integrity check.
 */
enum class CheckStatus : uint8_t {
    Pending = 0,   /**< result not recorded yet */
    Pass = 1,      /**< check passed */
    Fail = 2,      /**< check failed or timed out */
    Skipped = 3,   /**< check was skipped */
    Degraded = 4   /**< dependency failed or was skipped */
};

/**
 * @brief Description and current state of one boot-integrity check.
 */
struct BootCheck {
    uint32_t id = 0;          /**< check identifier */
    int dependency = -1;      /**< check id that must pass first, or -1 */
    bool blocking = true;     /**< blocks readiness when not passed */
    CheckStatus status = CheckStatus::Pending; /**< current outcome */
    irr_time_us deadline_us = 0; /**< absolute timeout instant */
};

/**
 * @brief Runs bounded, dependency-ordered boot-integrity checks.
 *
 * Holds per-subsystem evidence and derives degraded scopes and readiness; it
 * never schedules an automatic hydraulic startup test.
 */
class BootIntegrityCoordinator {
public:
    /** @brief Maximum number of registered checks. */
    static constexpr size_t kMaxChecks = 16;
    /* Sentinel deadline: the check never times out (startup-relative checks
     * whose results legitimately arrive after boot/discovery, F09). */
    /** @brief Sentinel deadline meaning the check never times out. */
    static constexpr irr_time_us kNoDeadline = (irr_time_us)INT64_MAX;

    /**
     * @brief Register a check.
     * @param id           Check identifier.
     * @param dependency   Check id that must pass first, or -1 for none.
     * @param blocking     Whether a non-pass blocks readiness.
     * @param deadline_us  Absolute timeout instant, or @ref kNoDeadline.
     */
    void addCheck(uint32_t id, int dependency, bool blocking,
                  irr_time_us deadline_us);

    /**
     * @brief Reset all registered checks to Pending and clear readiness.
     */
    void start();
    /**
     * @brief Record the result of one check.
     *
     * A result arriving after a bounded deadline is recorded as Fail.
     *
     * @param id      Check identifier.
     * @param pass    Whether the check passed.
     * @param now_us  Current monotonic instant.
     */
    void recordResult(uint32_t id, bool pass, irr_time_us now_us);

    /**
     * @brief Resolve timeouts and dependency propagation.
     * @param now_us  Current monotonic instant.
     * @return        Readiness: true when every blocking check passed.
     */
    bool finalize(irr_time_us now_us);

    /**
     * @brief True when every blocking check has passed.
     * @return Readiness flag.
     */
    bool ready() const { return ready_; }
    /**
     * @brief Number of registered checks.
     * @return Registered check count.
     */
    size_t checkCount() const { return count_; }
    /**
     * @brief Access a registered check by index.
     * @param i  Check index.
     * @return   Reference to the check entry.
     */
    const BootCheck &check(size_t i) const { return checks_[i]; }

    /**
     * @brief True when a check's dependency failed or was skipped.
     * @param id  Check identifier.
     * @return    true when the check belongs to a degraded scope.
     */
    bool blocked(uint32_t id) const;

private:
    BootCheck checks_[kMaxChecks]; /**< registered checks */
    size_t count_ = 0;             /**< number of registered checks */
    bool ready_ = false;           /**< cached readiness result */
};

/**
 * @brief Lifecycle state of a manual check run.
 */
enum class RunStatus : uint8_t {
    Idle = 0,        /**< no run has started */
    Running = 1,     /**< run is active */
    Complete = 2,    /**< run finished */
    Incomplete = 3,  /**< run was interrupted */
    Cancelled = 4    /**< run was cancelled */
};

/**
 * @brief One recorded check-run result.
 */
struct CheckResult {
    uint32_t check_id = 0;      /**< check identifier */
    bool pass = false;          /**< pass verdict */
    bool skipped = false;       /**< check was skipped */
    bool supported = true;      /**< check is supported on this target */
    /* COMM_LOAD evidence (zero for other checks). */
    uint32_t poll_cycle_us = 0; /**< measured poll-cycle duration */
    uint32_t lease_us = 0;      /**< evaluated lease duration */
    uint32_t utilization_permille = 0; /**< bus utilization in permille */
};

/* Check-run catalog: COMM_LOAD (id 6, "communication") is evaluated by the
 * coordinator itself from the real wire-budget model. */
/** @brief Check-run catalog id for the COMM_LOAD check. */
#define IRR_WC_CHECK_COMM_LOAD 6u
/* The worst case (32 VCs) must complete one discovery + poll + active cycle
 * inside this lease window. 10 s is the documented bus budget. */
/** @brief Maximum acceptable lease window for the worst-case bus budget. */
#define IRR_WC_COMM_LEASE_LIMIT_US 10000000u

/**
 * @brief Result of evaluating the worst-case communication load.
 */
struct CommLoadResult {
    bool pass = false;                 /**< verdict */
    uint32_t poll_cycle_us = 0;        /**< poll-cycle duration */
    uint32_t lease_us = 0;             /**< evaluated lease duration */
    uint32_t utilization_permille = 0; /**< bus utilization in permille */
};

/**
 * @brief Evaluate the worst-case bus budget at @p baud for @p vc_count VCs.
 *
 * Uses the real irr_wire_budget_compute (32 VCs / 115200 8N1 is the product
 * worst case).
 *
 * @param baud      Bus baud rate (0 selects the 115200 default).
 * @param vc_count  Number of VCs (0 selects the 32-VC worst case).
 * @return          The computed load and verdict.
 */
CommLoadResult evaluateCommLoad(uint32_t baud, uint8_t vc_count);

/**
 * @brief Runs manual check profiles with bounded, explicit state.
 *
 * Each run has a unique id and a full planned list; results, BUSY handling,
 * safe cancellation and incomplete-run semantics are explicit.
 */
class CheckRunCoordinator {
public:
    /** @brief Maximum number of planned checks and results per run. */
    static constexpr size_t kMaxChecks = 32;

    /**
     * @brief Start a run for the given planned check list.
     * @param check_ids    Planned check identifiers.
     * @param check_count  Number of entries in @p check_ids.
     * @return             false when a run is already active (BUSY) or the
     *                     list is too large.
     */
    bool start(const uint32_t *check_ids, size_t check_count);

    /**
     * @brief Record one check result for the active run.
     * @param check_id   Check identifier.
     * @param pass       Whether the check passed.
     * @param skipped    Whether the check was skipped.
     * @param supported  Whether the check is supported.
     * @return           true when recorded; false when no run is active or
     *                   the result list is full.
     */
    bool record(uint32_t check_id, bool pass, bool skipped, bool supported);

    /**
     * @brief Record COMM_LOAD evidence together with its result.
     * @param r  Evaluated communication-load result.
     * @return   true when recorded.
     */
    bool recordCommLoad(const CommLoadResult &r);

    /**
     * @brief Request cancellation.
     *
     * Ownership is released only after outputs are verified stopped.
     *
     * @return true when a running run was cancelled.
     */
    bool cancel();
    /**
     * @brief Verify that outputs are stopped after cancellation.
     *
     * The run remains Cancelled (never PASS).
     */
    void verifyOutputsStopped();

    /**
     * @brief Mark an unfinished run incomplete (reboot mid-run).
     */
    void markIncomplete();

    /**
     * @brief Current run status.
     * @return Run status.
     */
    RunStatus status() const { return status_; }
    /**
     * @brief Identifier of the current/last run.
     * @return Run identifier.
     */
    uint32_t runId() const { return run_id_; }
    /**
     * @brief True while a run is active.
     * @return true when running.
     */
    bool running() const { return status_ == RunStatus::Running; }
    /**
     * @brief Number of recorded results.
     * @return Result count.
     */
    size_t resultCount() const { return result_count_; }
    /**
     * @brief Access a recorded result by index.
     * @param i  Result index.
     * @return   Reference to the result entry.
     */
    const CheckResult &result(size_t i) const { return results_[i]; }
    /**
     * @brief Number of planned checks.
     * @return Planned check count.
     */
    size_t plannedCount() const { return planned_count_; }
    /**
     * @brief Planned check id at index @p i.
     * @param i  Planned-list index.
     * @return   Check identifier, or 0 when out of range.
     */
    uint32_t planned(size_t i) const { return planned_[i]; }

private:
    uint32_t planned_[kMaxChecks]; /**< planned check ids */
    size_t planned_count_ = 0;     /**< number of planned checks */
    CheckResult results_[kMaxChecks]; /**< recorded results */
    size_t result_count_ = 0;      /**< number of recorded results */
    uint32_t run_id_ = 0;          /**< monotonic run identifier */
    RunStatus status_ = RunStatus::Idle; /**< current run status */
};

} /* namespace wc */
} /* namespace irr */

#endif /* IRR_CONTROLLERS_WC_CCU_CHECK_COORDINATOR_H */
