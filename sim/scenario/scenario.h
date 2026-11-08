#ifndef IRR_SIM_SCENARIO_SCENARIO_H
#define IRR_SIM_SCENARIO_SCENARIO_H

/**
 * @file scenario.h
 * @brief Versioned YAML scenario schema (host-only).
 *
 * @req SIM-F-002
 *
 * A scenario references a configuration fixture, lists timestamped external
 * inputs (which set named observations) and declares assertions. Time is given
 * in milliseconds relative to the run start; assertions use `always`, `never`
 * and `eventually_within` with explicit comparison operators.
 */

#include <cstdint>
#include <string>
#include <vector>

namespace irr {

/**
 * @brief Comparison operator used by assertions.
 */
enum class CmpOp {
    LT, /**< less than */
    LE, /**< less than or equal */
    EQ, /**< equal */
    GE, /**< greater than or equal */
    GT  /**< greater than */
};

/**
 * @brief Parse a comparison-operator name.
 *
 * @param s   Operator name ("lt", "le", "eq", "ge", "gt").
 * @param op  Receives the parsed operator on success.
 * @return    true when @p s is recognised.
 */
bool parseCmpOp(const std::string &s, CmpOp &op);

/**
 * @brief Apply a comparison operator.
 *
 * @param op  Operator to apply.
 * @param a   Left-hand value.
 * @param b   Right-hand value.
 * @return    Result of comparing @p a and @p b with @p op; false for an
 *            unrecognised operator.
 */
bool applyCmpOp(CmpOp op, int64_t a, int64_t b);

/**
 * @brief A timestamped scenario input that sets a named observation.
 */
struct ScenarioInput {
    int64_t at_ms = 0;        /**< time relative to run start, in milliseconds */
    std::string observation;  /**< observation name to set */
    int64_t set = 0;          /**< value to assign */
};

/**
 * @brief Assertion quantifier.
 */
enum class AssertionKind {
    ALWAYS,            /**< must hold at every sampled point */
    NEVER,             /**< must never hold */
    EVENTUALLY_WITHIN, /**< must hold within @ref Assertion::within_ms */
    FINALLY            /**< must hold at the end of the run */
};

/**
 * @brief A scenario assertion over a named observation.
 */
struct Assertion {
    AssertionKind kind = AssertionKind::ALWAYS; /**< assertion quantifier */
    std::string observation;                    /**< observation to check */
    CmpOp op = CmpOp::EQ;                       /**< comparison operator */
    int64_t value = 0;                          /**< comparison threshold */
    int64_t within_ms = 0;                      /**< EVENTUALLY_WITHIN only */
};

/**
 * @brief Kind of timed action applied during a scenario run.
 *
 * A timed action drives the real controller cores and world model during a
 * scenario run. Each action is applied at its `at_ms` instant (virtual time);
 * between actions the runtime steps the controllers and physics.
 */
enum class ActionType {
    PcStart,      /**< start a PC delivery order */
    PcStop,       /**< request terminal PC stop */
    PcRenew,      /**< renew the active PC permit */
    PcReset,      /**< re-arm the PC into IDLE */
    VcCommand,    /**< deliver an addressed VC command */
    VcReset,      /**< re-arm a VC from FAULT */
    FaultInject,  /**< activate a scoped world fault */
    FaultClear,   /**< clear a scoped world fault */
    SetSignal,    /**< override a discrete input signal */
    AddWater,     /**< add water to the world tank */
    WcEnqueue,    /**< enqueue a WC delivery request */
    WcLink,       /**< set a device link up/down */
    WcAbort,      /**< manual WC delivery abort */
    WcInhibit,    /**< inhibit a destination (uncertain isolation) */
    ClockSet,     /**< set the virtual calendar clock (epoch s) */
    ClockAdvance, /**< advance the virtual calendar clock (s) */
    SchedInit,    /**< initialize the recurrence scheduler */
    SchedClaim,   /**< claim the due occurrence */
    SchedAdvance, /**< advance the scheduler, counting missed occurrences */
    MoistInit,    /**< initialize the moisture campaign */
    MoistReading, /**< set the soil moisture reading */
    MoistWindow,  /**< open/close the watering window */
    MoistRecord,  /**< record a released moisture dose */
    ClockValid,   /**< set the RTC validity flag (SC23) */
    SaLoad,       /**< load a standalone program */
    SaReadback,   /**< read-back verify the loaded program */
    SaEnable,     /**< enable standalone authority */
    SaDisable,    /**< disable standalone authority */
    SaMode,       /**< change AUTO/SLAVE/TEST mode */
    SaDelivery,   /**< mark delivery started/stopped */
    MaintInit,    /**< initialize maintenance state */
    MaintBegin,   /**< begin a bounded fill/blow-out */
    MaintApply,   /**< apply a bounded volume */
    MaintEnd,     /**< end the maintenance operation */
    MaintRefill,  /**< tank refill (reconcile + clear empty fault) */
    MaintRecord,  /**< record consumed water */
    MaintSeed,    /**< seed service counters */
    MaintReset,   /**< selected service-counter reset */
    MaintPoweroff,/**< ready-for-power-off */
    MaintEmpty,   /**< set the empty-tank fault flag */
    MaintSetAvailable, /**< set available tank volume (initial state) */
    SchedRestore, /**< restore a persisted scheduler claim (SC20) */
    MoistRestore, /**< restore durable moisture state (SC67) */
    CalInit,      /**< initialize calibration setpoints */
    CalSet,       /**< apply a validated calibration edit */
    UiInit,       /**< initialize local UI state */
    UiFault,      /**< report the physical fault condition */
    UiAck,        /**< acknowledge the fault */
    UiSet,        /**< set a local UI flag */
    BootAdd,      /**< add a boot integrity check */
    BootStart,    /**< start boot integrity */
    BootRecord,   /**< record a boot check result */
    BootFinalize, /**< finalize boot integrity */
    CheckStart,   /**< start a manual check-run */
    CheckRecord,  /**< record a check-run result */
    CheckCancel,  /**< request check-run cancellation */
    CheckVerify,  /**< verify outputs stopped (release ownership) */
    CheckIncomplete, /**< mark the running run incomplete (reboot) */
    StoreInit,    /**< initialize the two-slot config store */
    StoreCommit,  /**< commit a config generation */
    StoreRecover, /**< recover the last valid generation */
    StoreFault,   /**< inject a media fault */
    StoreCorrupt, /**< corrupt both config slots */
    DiscAdd,      /**< add a device to discovery */
    DiscAssign,   /**< run address assignment */
    LeaseInit,    /**< initialize the idempotent lease */
    LeaseRenew,   /**< renew the lease */
    LinkInit,     /**< initialize the link supervisor */
    LinkRequest,  /**< issue a link request */
    LinkAccept,   /**< accept an incoming response */
    LinkNewSession, /**< bump the session (reboot/rekey) */
    FramePack,    /**< pack a link frame */
    FrameUnpack,  /**< unpack the stored frame */
    FrameCorrupt, /**< corrupt a byte of the stored frame */
    FrameTruncate,/**< truncate the stored frame */
    FrameIsFor,   /**< test address match */
    HistInit,     /**< initialize the bounded ring history */
    HistAppend,   /**< append a history sample */
    HistRecover,  /**< recover the ring from the medium */
    HistFault,    /**< inject a media fault into the history medium */
    UpdateInit,   /**< initialize the update workflow */
    UpdateBegin,  /**< begin a chunked image transfer */
    UpdateChunk,  /**< stage the next chunk */
    UpdateFinalize, /**< verify length + content hash */
    UpdateActivate, /**< commit activation */
    UpdateReject, /**< discard the staged image */
    UpdateMaintenance, /**< declare maintenance ownership */
    UpdateRecover, /**< load durable progress after reboot */
    UpdateFault,   /**< inject a media fault into the staging medium */
    QueryAggregate, /**< bucket aggregation over the ring history */
    QueryRange,     /**< cursor-paginated range query over the ring history */
    CommAdd,       /**< add a device to the commissioning inventory */
    CommBind,      /**< bind a serial to a destination */
    CommReplace,   /**< replace a device serial (SC86) */
    CommArm,       /**< arm a device */
    CommDisarm,    /**< disarm a device */
    CommFind,      /**< select a device for observation */
    CommValidate,  /**< validate the topology */
    CommSeed,      /**< seed device lifetime counters */
    SupLink,       /**< supervisor: set a device link up/down */
    SupLease,      /**< supervisor: set a device lease expiry */
    SupPermit,     /**< supervisor: test the permit inequality (SC78) */
    RevInit,       /**< initialize revision staging */
    RevStage,      /**< stage a revision */
    RevCommit,     /**< commit + reconcile */
    RevUnarm,      /**< safe unarmed fallback */
    RevFault,      /**< inject a media fault into the revision store */
    LoopInit,      /**< enable the end-to-end watering loop */
    LoopAdd,       /**< add a schedule/moisture plan entry */
    LoopManual     /**< manual one-shot delivery through the loop */
};

/**
 * @brief A timed action and its type-specific parameters.
 *
 * Only the fields relevant to a given @ref ActionType are parsed and used.
 */
struct Action {
    ActionType type = ActionType::SetSignal; /**< action kind */
    int64_t at_ms = 0;                       /**< time relative to run start, in milliseconds */

    /* PcStart */
    int valve = 0;           /**< outlet 0..3 */
    int64_t volume_ul = 0;   /**< target dose, microlitres */
    int64_t deadline_us = 0; /**< absolute completion deadline */
    int64_t permit_us = 0;   /**< permit expiry */

    /* PcRenew */
    int64_t renew_us = 0;    /**< relative permit duration from the action */

    /* VcCommand / VcReset */
    std::string vc;          /**< device id (fixture) */
    int cmd = 0;             /**< irr_vc_command_kind_t */
    int64_t arg_us = 0;      /**< lease duration for OPEN/RENEW */

    /* FaultInject / FaultClear */
    int scope = 0;           /**< FaultScope */
    int fault_id = 0;        /**< fault identifier within the scope */

    /* SetSignal */
    std::string signal;      /**< "enclosure_wet", "vc.<id>.open_feedback", ... */
    int64_t value = 0;       /**< signal value */

    /* AddWater */
    int64_t ml = 0;          /**< water to add, millilitres */

    /* WcEnqueue */
    int destination = 0;     /**< destination index 0..31 */
    std::string pc;          /**< PC device id (fixture) */
    std::string device;      /**< device id for WcLink */
    int up = 0;              /**< WcLink: 1 = up, 0 = down */

    /* Clock / scheduler / moisture */
    int64_t epoch = 0;           /**< ClockSet: UTC epoch seconds */
    int64_t seconds = 0;         /**< ClockAdvance: seconds */
    std::string recur;           /**< SchedInit: daily | weekly | n_days */
    int64_t weekday_mask = 0;    /**< SchedInit: bit0=Monday .. bit6=Sunday */
    int64_t n_days = 0;          /**< SchedInit: N_DAYS interval */
    int64_t anchor_epoch = 0;    /**< SchedInit: N_DAYS anchor epoch */
    int64_t hour = 0;            /**< SchedInit: occurrence hour (UTC) */
    int64_t minute = 0;          /**< SchedInit: occurrence minute */
    int64_t window_minutes = 0;  /**< SchedInit: delivery window */
    int64_t daily_cap_ul = 0;    /**< MoistInit: rolling daily cap */
    int64_t dry_threshold = 0;   /**< MoistInit: below = dry (permille) */
    int64_t wet_threshold = 0;   /**< MoistInit: at/above = target (permille) */
    int64_t soak_minutes = 0;    /**< MoistInit: post-soak delay */
    int64_t max_sample_age_us = 0;   /**< MoistInit: max accepted sample age */
    int64_t sensor_warmup_us = 0;    /**< MoistInit: sensor warm-up delay */
    int64_t campaign_cap_ul = 0;     /**< MoistInit: campaign volume cap */
    int64_t max_campaign_doses = 0;  /**< MoistInit: campaign dose-count cap */
    int64_t campaign_ul = 0;     /**< MoistRestore: non-expiring campaign debit */
    int64_t campaign_doses = 0;  /**< MoistRestore: campaign dose count */
    int64_t saved_soak_us = 0;   /**< MoistRestore: saved soak duration */
    int64_t saved_warmup_us = 0; /**< MoistRestore: saved warm-up duration */
    int64_t limit_pending = 0;   /**< MoistRestore: pending limit flag */
    std::string moisture_sensor; /**< loop.add: moisture sensor device id */
    int64_t reading = 0;         /**< MoistReading: soil moisture (permille) */
    int64_t quality = 2;         /**< MoistReading: 2 valid, 1 stale, 0 invalid */
    int64_t window = 1;          /**< MoistWindow: 1 open, 0 closed */

    /* Standalone / maintenance / clock validity */
    std::string op;              /**< MaintBegin: fill | blowout */
    int64_t capacity_ul = 0;     /**< MaintInit: tank capacity */
    int64_t limit_ul = 0;        /**< MaintBegin: bounded volume limit */
    int64_t match = 1;           /**< SaReadback: 1 match, 0 mismatch */
    std::string mode;            /**< SaMode: slave | auto | test */
    int64_t active = 0;          /**< SaDelivery: 1 started, 0 stopped */
    int64_t cycles = 0;          /**< MaintReset: reset cycle counters */
    int64_t runtime = 0;         /**< MaintReset: reset runtime counter */
    int64_t stop = 0;            /**< MaintPoweroff: stop_done */
    int64_t flush = 0;           /**< MaintPoweroff: flush_done */
    int64_t pump_cycles = 0;     /**< MaintSeed: pump_cycles */
    int64_t valve_cycles = 0;    /**< MaintSeed: valve_cycles */
    int64_t pump_runtime_s = 0;  /**< MaintSeed: pump_runtime_s */
    int64_t lifetime_volume_ul = 0; /**< MaintSeed: lifetime volume */

    /* Scheduler/moisture restore, calibration, local UI */
    std::string field;           /**< CalSet / UiSet field name */
    int64_t reserved_ul = 0;     /**< MoistRestore: retained rolling charges */
    int64_t state = 0;           /**< MoistRestore: moisture state */
    int64_t doses = 0;           /**< MoistRestore: retained dose count */

    /* Boot integrity / check-run */
    int64_t id = 0;              /**< check id */
    int64_t dependency = -1;     /**< BootAdd: dependency check id, -1 none */
    int64_t blocking = 1;        /**< BootAdd: blocks readiness */
    int64_t pass = 0;            /**< BootRecord / CheckRecord */
    int64_t skipped = 0;         /**< CheckRecord */
    int64_t supported = 1;       /**< CheckRecord */
    std::string plan;            /**< CheckStart: comma-separated check ids */

    /* Discovery / lease / link */
    int64_t session = 0;         /**< LinkAccept: session */
    int64_t seq = 0;             /**< LinkAccept: sequence */
    int64_t dst = 0;             /**< FramePack: dst address */
    int64_t src = 0;             /**< FramePack: src address */

    /* History */
    int64_t channel = 0;         /**< HistAppend: sample channel */
    int64_t flags = 0;           /**< HistAppend: sample flags */
    int64_t ts_epoch = 0;        /**< HistAppend: sample timestamp (epoch s) */

    /* Update */
    int64_t role = 0;            /**< UpdateInit/UpdateBegin: irr_update_role_t */
    int64_t updatable = 1;       /**< UpdateInit: role is updatable */
    int64_t version = 0;         /**< UpdateBegin: image version */
    int64_t length = 0;          /**< UpdateBegin: image length */
    int64_t hash = 0;            /**< UpdateBegin: image content hash */
    int64_t len = 0;             /**< UpdateChunk: chunk length in bytes */

    /* Query */
    int64_t start_epoch = 0;     /**< QueryAggregate: half-open range start */
    int64_t end_epoch = 0;       /**< QueryAggregate: half-open range end */
    int64_t bucket_sec = 0;      /**< QueryAggregate: bucket width (s) */
    int64_t cursor = 0;          /**< QueryRange: start cursor */
    int64_t out_len = 0;         /**< QueryRange: max samples to return */

    /* Commissioning / supervisor */
    int64_t serial = 0;          /**< comm.* / sup.*: device serial */
    int64_t address = 0;         /**< comm.add/replace: bus address */
    int64_t old_serial = 0;      /**< comm.replace: serial to replace */
    int64_t new_serial = 0;      /**< comm.replace: replacement serial */
    int64_t expiry_us = 0;       /**< sup.lease: lease expiry */
    int64_t margin_us = 0;       /**< sup.permit: stop/clock-drift margin */
    int64_t pc_permit_us = 0;    /**< sup.permit: PC permit duration */
    int64_t lifetime_cycles = 0; /**< comm.seed: lifetime cycles */

    /* Watering loop */
    int64_t dose_ul = 0;         /**< loop.add: moisture per-dose volume */
    int64_t schedule_enabled = 0;/**< loop.add: schedule-driven entry */
    int64_t moisture_enabled = 0;/**< loop.add: moisture-driven entry */
};

/**
 * @brief A parsed scenario, including its referenced fixture and timeline.
 */
struct Scenario {
    int schema = 0;                    /**< schema version; must be 1 */
    std::string id;                    /**< non-empty scenario identifier */
    std::string config;                /**< fixture name resolved against the config dir */
    uint64_t seed = 0;                 /**< optional deterministic seed */
    int64_t duration_ms = 0;           /**< run duration in milliseconds, > 0 */
    std::vector<ScenarioInput> inputs; /**< timestamped input sets */
    std::vector<Action> actions;       /**< timed controller/world actions */
    std::vector<Assertion> assertions; /**< assertions evaluated over the run */
};

/**
 * @brief Outcome of parsing a scenario document.
 */
struct ScenarioResult {
    bool ok = false;    /**< true when parsing and validation succeeded */
    std::string error;  /**< human-readable error when @ref ScenarioResult::ok is false */
    Scenario scenario;  /**< parsed scenario when @ref ScenarioResult::ok is true */
};

/**
 * @brief Parse and validate a YAML scenario document.
 *
 * @param yamlText    YAML document text.
 * @param sourceName  Name used to prefix error messages (usually the file path).
 * @return            Parse result; @ref ScenarioResult::ok is false and
 *                    @ref ScenarioResult::error is set on any schema violation.
 *
 * @note Parsing is strict: duplicate keys, unknown fields, unknown action or
 *       assertion names and out-of-range timestamps are rejected rather than
 *       defaulted.
 */
ScenarioResult parseScenario(const std::string &yamlText, const std::string &sourceName);

} // namespace irr

#endif
