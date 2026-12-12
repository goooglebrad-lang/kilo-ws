#ifndef IRR_SHARED_CONTROL_MOISTURE_H
#define IRR_SHARED_CONTROL_MOISTURE_H

/**
 * @file moisture.h
 * @brief Moisture campaign core (S13), shared C11 with explicit contexts.
 *
 * @req WC-T-001
 * @req WC-T-002
 *
 * A bounded moisture dose is released only inside the watering window while the
 * sensor reads dry; after each dose the campaign waits for the post-soak delay
 * before re-evaluating. Soak and rolling-cap aging use only local monotonic
 * microseconds, never civil time. A compact conservative bucket retains every
 * charge until 24h after the most recent dose (possibly longer than exact
 * rolling debits, never shorter). The optional campaign elapsed cap uses the
 * first-dose monotonic instant within this boot. Recovered active campaigns
 * have unknown age and cannot continue with an enabled cap. An invalid civil clock blocks
 * dosing for a cap-enabled campaign. This policy state is not the shared tank
 * ledger or a durable admission transaction. Calibrated sensor bindings and
 * durable evidence remain the owner's responsibility.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/quality.h"
#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Civil epoch bounds for a Gregorian year 1..9999.
 * Persisted campaign starts are positive (0 means none) and must not exceed
 * the year-9999 bound. Negative epochs are outside the supported civil domain. */
#define IRR_MOISTURE_EPOCH_MIN INT64_C(-62135596800)
#define IRR_MOISTURE_EPOCH_MAX INT64_C(253402300799)

/** @brief Moisture campaign policy configuration. */
typedef struct {
    uint64_t dose_ul;               /**< Per-dose volume, microlitres. */
    uint64_t daily_cap_ul;          /**< Rolling daily cap, microlitres. */
    int32_t dry_threshold_permille; /**< Below this the soil is dry. */
    int32_t wet_threshold_permille; /**< At/above this the target is reached. */
    uint32_t soak_minutes;          /**< Post-soak validation delay. */
    irr_time_us max_sample_age_us;  /**< Maximum acceptable sensor sample age. */
    irr_time_us sensor_warmup_us;   /**< Sensor warm-up duration. */
    uint64_t campaign_cap_ul;       /**< Per-campaign volume cap. */
    uint32_t max_campaign_doses;    /**< Per-campaign dose count cap. */
    uint32_t campaign_max_elapsed_s;/**< Campaign elapsed cap; 0 disables. */
} irr_moisture_config_t;

/** @brief Moisture campaign state. */
typedef enum {
    IRR_MOISTURE_IDLE = 0,          /**< No dose in progress. */
    IRR_MOISTURE_AWAITING_SOAK = 1, /**< Waiting for the post-soak delay. */
    IRR_MOISTURE_TARGET_REACHED = 2,/**< Wet threshold reached. */
    IRR_MOISTURE_INHIBITED = 3,     /**< Inhibited (window/fault/quality). */
    IRR_MOISTURE_LIMIT_REACHED = 4  /**< Campaign or daily limit reached. */
} irr_moisture_state_t;

/** @brief Typed evidence for why a campaign stopped or could not dose. */
typedef enum {
    IRR_MOISTURE_LIMIT_NONE = 0,             /**< No typed limit/unavailable. */
    IRR_MOISTURE_LIMIT_ELAPSED = 1,          /**< Elapsed cap reached or age unknown. */
    IRR_MOISTURE_LIMIT_CLOCK_UNAVAILABLE = 2 /**< A cap is set but time is invalid. */
} irr_moisture_limit_reason_t;

/** @brief Moisture campaign context. */
typedef struct {
    irr_moisture_config_t cfg;      /**< Active configuration. */
    irr_moisture_state_t state;     /**< Current state. */
    uint64_t reserved_ul;           /**< Reserved volume not yet confirmed. */
    irr_time_us soak_started_us;    /**< Start of the post-soak wait. */
    irr_time_us last_dose_us;       /**< Time of the most recent dose. */
    irr_time_us last_now_us;        /**< Last monotonic instant evaluated. */
    uint32_t doses_reserved;        /**< Doses reserved but not confirmed. */
    uint64_t campaign_ul;           /**< Volume used by the campaign. */
    uint32_t campaign_doses;        /**< Doses used by the campaign. */
    int64_t campaign_start_epoch_s; /**< Civil epoch of the first campaign dose; 0 = none. */
    irr_time_us campaign_start_us;  /**< First dose monotonic instant in this boot. */
    bool campaign_age_known;        /**< Anchor is valid in this boot. */
    irr_time_us warmup_started_us;  /**< Start of sensor warm-up. */
    irr_time_us warmup_duration_us; /**< Sensor warm-up duration in effect. */
    irr_time_us soak_duration_us;   /**< Soak duration in effect. */
    bool warmup_started;            /**< Warm-up has started. */
    bool limit_pending;             /**< A limit is pending confirmation. */
    bool recovery_open;             /**< Recovery evidence has been applied. */
} irr_moisture_t;

/**
 * @brief Owner-supplied recovery evidence.
 *
 * Not a serialized storage layout. Daily and campaign buckets are independent
 * after rearm. Pending restrictions and prior longer timing bounds must survive
 * config edits and recovery together.
 */
typedef struct {
    uint64_t reserved_ul;           /**< Reserved volume to restore. */
    uint32_t doses_reserved;        /**< Reserved dose count to restore. */
    uint64_t campaign_ul;           /**< Campaign volume to restore. */
    uint32_t campaign_doses;        /**< Campaign dose count to restore. */
    int64_t campaign_start_epoch_s; /**< Persisted civil start epoch; 0 = none/legacy. */
    irr_moisture_state_t state;     /**< State at the previous shutdown. */
    irr_time_us soak_duration_us;   /**< Soak duration in effect at shutdown. */
    irr_time_us warmup_duration_us; /**< Warm-up duration at shutdown. */
    bool limit_pending;             /**< Limit was pending at shutdown. */
} irr_moisture_recovery_t;

/** @brief Inputs for one campaign evaluation. */
typedef struct {
    irr_telemetry_t moisture;   /**< Soil moisture, permille (value*10^scale). */
    irr_time_us now_us;         /**< Current monotonic instant. */
    bool window_open;           /**< Watering window open (from scheduler). */
} irr_moisture_inputs_t;

/** @brief Result of one campaign evaluation. */
typedef struct {
    irr_moisture_state_t state; /**< Resulting state. */
    bool dose_now;              /**< A dose should be released now. */
    uint64_t dose_ul;           /**< Dose volume when @ref dose_now is true. */
    irr_moisture_limit_reason_t limit_reason; /**< Typed limit/unavailable cause. */
    int64_t elapsed_s;          /**< Monotonic campaign elapsed seconds when known. */
    uint32_t cap_s;             /**< Configured elapsed cap, seconds; 0 disabled. */
    bool elapsed_known;         /**< True when start and valid civil time exist. */
} irr_moisture_outputs_t;

/**
 * @brief Initialise a moisture campaign.
 * @param m    Campaign context.
 * @param cfg  Configuration.
 */
void irr_moisture_init(irr_moisture_t *m, const irr_moisture_config_t *cfg);

/**
 * @brief Validate a campaign configuration.
 * @param cfg  Configuration.
 * @return     true when every field is within its documented range.
 */
bool irr_moisture_config_valid(const irr_moisture_config_t *cfg);

/* Read-only elapsed evidence; false means no usable start or civil clock. */
bool irr_moisture_elapsed(const irr_moisture_t *m, int64_t civil_now_s,
                          bool civil_valid, int64_t *elapsed_s);

/**
 * @brief Restore validated aggregate evidence after reboot.
 *
 * Unknown downtime does not age reservations or soak: both rebase
 * conservatively to this boot instant. Legacy civil-day/epoch inputs must not
 * be converted into elapsed time. A restored campaign start epoch is durable
 * civil evidence only when the campaign counters are already nonzero; older
 * records decode it as 0. No persisted version proves monotonic age across a
 * reboot, so an active recovered campaign with an enabled cap fails closed.
 * Bootstrap-only: call once on a freshly initialized
 * context, before evaluation or mutation. Invalid evidence inhibits that
 * context; restore cannot reset a live campaign. Encoding/authoritative
 * storage is an owner duty.
 *
 * @param m        Campaign context.
 * @param e       Restored evidence.
 * @param now_us  Current monotonic instant.
 * @return         true when the evidence was accepted.
 */
bool irr_moisture_restore(irr_moisture_t *m, const irr_moisture_recovery_t *evidence,
                          irr_time_us now_us);

/**
 * @brief Apply a new configuration to a live campaign.
 * @param m      Campaign context.
 * @param cfg    New configuration.
 * @param now_us Current monotonic instant.
 * @return       true when the configuration was accepted.
 */
bool irr_moisture_reconfigure(irr_moisture_t *m, const irr_moisture_config_t *cfg,
                              irr_time_us now_us);

/**
 * @brief Re-arm the campaign after a limit or target stop.
 * @param m      Campaign context.
 * @param now_us Current monotonic instant.
 * @return       true when the campaign was re-armed.
 */
bool irr_moisture_rearm(irr_moisture_t *m, irr_time_us now_us);

/**
 * @brief Evaluate the campaign and decide whether a dose is due now.
 * @param m    Campaign context.
 * @param in   Evaluation inputs.
 * @param out  Receives the evaluation result.
 */
void irr_moisture_update(irr_moisture_t *m, const irr_moisture_inputs_t *in,
                         irr_moisture_outputs_t *out);

/**
 * @brief Evaluate the campaign with authoritative civil time.
 *
 * Identical to irr_moisture_update except that a configured campaign elapsed
 * cap can also retain civil evidence. When @p civil_valid is false a cap-enabled campaign
 * returns IRR_MOISTURE_LIMIT_CLOCK_UNAVAILABLE and never doses; it never falls
 * use civil time to measure elapsed age. @p civil_now_s is the local civil
 * epoch (UTC plus the fixed offset) in seconds.
 *
 * @param m             Campaign context.
 * @param in            Evaluation inputs.
 * @param civil_now_s   Authoritative local civil epoch seconds.
 * @param civil_valid   false when the clock is unavailable/expired.
 * @param out           Receives the evaluation result and bounded evidence.
 */
void irr_moisture_update_civil(irr_moisture_t *m, const irr_moisture_inputs_t *in,
                               int64_t civil_now_s, bool civil_valid,
                               irr_moisture_outputs_t *out);

/**
 * @brief Record a released dose and enter the post-soak wait.
 * @param m       Campaign context.
 * @param dose_ul Released volume in microlitres.
 * @param now_us  Current monotonic instant.
 * @return        true when the dose was recorded.
 */
bool irr_moisture_record_dose(irr_moisture_t *m, uint64_t dose_ul,
                              irr_time_us now_us);

/**
 * @brief Record a released dose with authoritative civil time.
 *
 * The first dose records a boot-monotonic anchor regardless of cap setting.
 * Civil start is optional evidence only. A cap-enabled campaign refuses a dose
 * when civil time is invalid, monotonic age is unknown, or the cap is reached.
 *
 * @param m           Campaign context.
 * @param dose_ul     Released volume in microlitres.
 * @param now_us      Current monotonic instant.
 * @param civil_now_s Authoritative local civil epoch seconds.
 * @param civil_valid false when the clock is unavailable/expired.
 * @return            true when the dose was recorded.
 */
bool irr_moisture_record_dose_civil(irr_moisture_t *m, uint64_t dose_ul,
                                    irr_time_us now_us, int64_t civil_now_s,
                                    bool civil_valid);

/**
 * @brief Hold the campaign while admitted work is queued/active.
 *
 * Defers soak and bucket aging. The owner must continue holding until a
 * correlated terminal result; loss/cancellation without such evidence remains
 * conservative, not automatic permission.
 *
 * @param m      Campaign context.
 * @param now_us Current monotonic instant.
 * @return       true when the hold was recorded.
 */
bool irr_moisture_hold(irr_moisture_t *m, irr_time_us now_us);

/**
 * @brief Explicitly terminate the campaign (target reached / manual stop).
 * @param m  Campaign context.
 */
void irr_moisture_reach_target(irr_moisture_t *m);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_MOISTURE_H */
