#ifndef IRR_SIM_SCENARIO_RUNTIME_H
#define IRR_SIM_SCENARIO_RUNTIME_H

/**
 * @file runtime.h
 * @brief Scenario runtime (host-only).
 *
 * @req SIM-F-002
 *
 * Drives the *real* controller cores against the world model so a file-driven
 * scenario exercises actual behavior rather than a synthetic observation
 * timeline.
 *
 * The runtime instantiates the PC, VC and (optionally) WC CCU controllers
 * declared by the fixture, feeds them the world state (tank, flow pulses) plus
 * explicit input-signal overrides, and exposes the controller/world outputs as
 * named observations for assertions. Time is virtual: actions are applied at
 * their `at_ms` instant and the controllers advance one bounded step per
 * millisecond.
 */

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "sim/scenario/config.h"
#include "sim/scenario/scenario.h"

extern "C" {
#include "controllers/pc/pc_controller.h"
#include "controllers/vc/vc_controller.h"
#include "shared/control/calibration.h"
#include "shared/control/local_ui.h"
#include "shared/control/maintenance.h"
#include "shared/control/moisture.h"
#include "shared/control/scheduler.h"
#include "shared/control/standalone.h"
}

#include "shared/data/config_store.h"
#include "shared/data/history.h"
#include "shared/data/media.h"
#include "shared/data/query.h"
#include "shared/data/revision.h"
#include "shared/data/update.h"

#include "shared/comm/discovery.h"
#include "shared/comm/link.h"

#include "controllers/wc/ccu/check_coordinator.h"
#include "controllers/wc/ccu/wc_coordinator.h"
#include "controllers/wc/ccu/watering_loop.h"
#include "controllers/wc/psu/psu_controller.h"

#include "sim/world/fault.h"
#include "sim/world/system.h"

namespace irr {

/**
 * @brief Runtime state for one scenario execution.
 *
 * Instantiates the fixture's controllers and world model, applies timed
 * actions, advances virtual time and records named observations.
 */
class ScenarioRuntime {
public:
    /**
     * @brief Per-VC controller instance and its input-signal overrides.
     */
    struct VcInstance {
        std::string id;                /**< device id from the fixture */
        irr_vc_t vc;                   /**< VC controller state */
        irr_vc_outputs_t out{};        /**< last VC outputs */
        bool feedback_supported = false; /**< input: feedback sensing available */
        bool open_feedback = false;    /**< input: open feedback asserted */
        bool closed_feedback = false;  /**< input: closed feedback asserted */
        bool coil_ok = true;           /**< input: coil health */
        bool supply_ok = true;         /**< input: supply voltage health */
        bool sensor_valid = true;      /**< input: sensor validity */
    };

    /**
     * @brief Build controllers and world from the fixture.
     * @param cfg  Parsed configuration fixture.
     * @return     true after initialisation (the current implementation has no
     *             failure path).
     */
    bool init(const Config &cfg);

    /**
     * @brief Apply a timed action at the current virtual time.
     * @param a       Action to apply.
     * @return        true when applied (some actions are accepted as no-ops
     *                when their controller is absent); false with @ref error()
     *                set when the action is rejected.
     */
    bool apply(const Action &action);

    /**
     * @brief Advance controllers and physics by @p dt_us.
     * @param dt_us  Virtual step in microseconds (bounded, e.g. 1 ms).
     */
    void step(int64_t dt_us);

    /**
     * @brief Read the last-recorded value of a named observation.
     * @param name   Observation name.
     * @param value  Receives the value when the observation is recorded.
     * @return       true when @p name has a recorded value.
     */
    bool observation(const std::string &name, int64_t &value) const;

    /**
     * @brief Test whether @p name is an observation this runtime records.
     * @param name  Observation name.
     * @return      true when the name is known.
     */
    static bool knownObservation(const std::string &name);

    /**
     * @brief Test whether @p name is a settable input signal.
     * @param name  Signal name.
     * @return      true when the name may be used by the `set` action.
     */
    static bool knownSignal(const std::string &name);

    /**
     * @brief Last error recorded by @ref init or @ref apply.
     * @return    Error text; empty when no error is pending.
     */
    const std::string &error() const { return error_; }

    /**
     * @brief Whether the fixture declared a PC device.
     * @return    true when a PC controller was initialised.
     */
    bool hasPc() const { return has_pc_; }

    /**
     * @brief Current virtual time.
     * @return    Monotonic virtual time in microseconds.
     */
    int64_t nowUs() const { return now_us_; }

private:
    void buildPcInputs(irr_pc_inputs_t &in); /**< Build PC inputs from overrides and world state. */
    void stepVc(VcInstance &vc);             /**< Step one VC controller. */
    void stepWc();                           /**< Step the WC watering coordinator. */
    void stepControl();                      /**< Update scheduler/moisture observations. */
    void stepLoop();                         /**< Step the end-to-end watering loop. */
    void applyWcCommand(const irr::wc::WcCommand &cmd); /**< Apply a WC command to the cores. */
    irr::wc::WateringCoordinator::Feedback buildWcFeedback(); /**< Collect delivery feedback. */
    VcInstance *findVc(const std::string &id); /**< Find a VC instance by id. */
    uint32_t serialOf(const std::string &id, bool *found = nullptr) const; /**< Map a device id to its serial. */
    bool wcLinkUp(uint32_t serial) const; /**< Whether the harness can deliver commands or feedback. */
    void recordObservations();               /**< Record controller/world outputs as observations. */
    bool setSignal(const std::string &name, int64_t value); /**< Apply an input-signal override. */
    void ensureSupervisor();                 /**< Lazily create the commissioning supervisor. */

    Config cfg_;
    std::string error_;
    bool has_pc_ = false;
    bool has_wc_ = false;
    int64_t now_us_ = 0;
    double capacity_l_ = 50.0;

    irr_pc_t pc_;
    irr_pc_outputs_t pc_out_{};

    std::vector<VcInstance> vcs_;

    /* WC CCU coordinator state (host-only; heap is permitted in the harness). */
    std::unique_ptr<irr::wc::CommissioningCoordinator> commission_;
    std::unique_ptr<irr::wc::DeviceSupervisor> supervisor_;
    std::unique_ptr<irr::wc::WateringCoordinator> watering_;
    std::unique_ptr<irr::wc::WateringLoop> loop_;
    bool has_loop_ = false;
    std::map<std::string, uint32_t> serial_by_id_;
    std::map<uint32_t, bool> wc_links_;
    std::map<uint32_t, std::string> id_by_serial_;
    std::map<int, int> outlet_by_dest_;
    bool wc_done_ = false;
    bool wc_aborted_ = false;

    /* Calendar clock + shared C control modules (scheduler, moisture). */
    int64_t epoch_s_ = 0;
    bool clock_valid_ = true;
    irr_scheduler_t sched_{};
    bool has_sched_ = false;
    irr_moisture_t moist_{};
    bool has_moist_ = false;
    irr_telemetry_t moist_reading_{};
    uint32_t moist_sensor_serial_ = 0;
    bool moist_window_open_ = false;
    int64_t last_moist_dose_ul_ = 0;

    /* Scenario moisture source (single configured reading, harness-only). */
    /**
     * @brief Supply the configured moisture telemetry sample.
     * @param ctx        ScenarioRuntime instance.
     * @param vc_serial  Requesting sensor serial.
     * @param now_us     Current virtual time (unused).
     * @param out        Receives the telemetry sample.
     */
    static void moistureSample(void *ctx, uint32_t vc_serial, irr_time_us now_us,
                               irr_telemetry_t *out);

    /* Standalone PC program / mode authority (SC55, SC56, SC88, SC89). */
    irr_standalone_t sa_{};
    irr_standalone_program_t sa_program_{};
    bool has_sa_ = false;
    int64_t sa_mode_rejected_ = 0;

    /* Maintenance operations (SC39, SC40, SC90, SC92, SC93). */
    irr_maintenance_t maint_{};
    bool has_maint_ = false;

    /* Calibration setpoints (SC91) and local UI (SC69, SC96). */
    irr_calibration_t cal_{};
    bool has_cal_ = false;
    int64_t cal_rejected_ = 0;
    irr_local_ui_t ui_{};
    bool has_ui_ = false;

    /* Boot integrity + manual check-run (SC41, SC42, SC43, SC81, SC82). */
    std::unique_ptr<irr::wc::BootIntegrityCoordinator> boot_;
    std::unique_ptr<irr::wc::CheckRunCoordinator> check_;
    int64_t boot_finalized_ = 0;
    int64_t check_busy_rejected_ = 0;

    /* PSU power coordination (SC47, SC48, SC50). */
    irr::psu::PsuController psu_;
    irr::psu::PsuOutputs psu_out_{};
    bool psu_mains_ = true;
    bool psu_heartbeat_ = true;
    int64_t psu_battery_mv_ = 12000;
    int64_t psu_temp_mc_ = 40000;
    bool psu_shutdown_ = false;
    bool psu_update_ = false;
    bool psu_external_ = false;
    int64_t psu_rail_quality_ = 2;
    int64_t psu_temp_quality_ = 2;
    int64_t psu_battery_quality_ = 2;

    /* Two-slot config store (SC51, SC52). */
    uint8_t store_backing_[2 * IRR_CONFIG_SLOT_SIZE];
    irr_media_t store_media_{};
    irr_config_store_t store_{};
    bool has_store_ = false;
    int64_t store_recovered_ = 0;
    int64_t store_commit_result_ = 0;

    /* Discovery / lease / link supervisor (SC04, SC07, SC08, SC75). */
    irr_discovery_device_t disc_devs_[IRR_DISCOVERY_MAX_DEVICES];
    uint8_t disc_count_ = 0;
    irr_discovery_result_t disc_result_{};
    bool has_disc_ = false;
    irr_lease_t lease_{};
    bool has_lease_ = false;
    irr_link_t link_{};
    bool has_link_ = false;
    int64_t link_rx_result_ = 0;

    /* Link frame buffer (SC02, SC03, SC06). */
    uint8_t frame_buf_[IRR_LINK_FRAME_MAX];
    int64_t frame_len_ = 0;
    irr_link_frame_t frame_{};
    int64_t frame_pack_status_ = 0;
    int64_t frame_unpack_status_ = 0;
    int64_t frame_is_for_ = 0;

    /* Bounded ring history (SC53, SC54, SC83, SC84). */
    static constexpr uint32_t kHistoryMaxSlots = 256;
    uint8_t hist_backing_[kHistoryMaxSlots * IRR_HISTORY_ENTRY_SIZE];
    irr_media_t hist_media_{};
    irr_history_t hist_{};
    bool has_hist_ = false;
    uint32_t hist_capacity_ = 0;

    /* Host update workflow (SC58). */
    static constexpr uint32_t kUpdateStageSize = 64u;
    uint8_t update_backing_[2u * IRR_CONFIG_SLOT_SIZE + kUpdateStageSize];
    irr_media_t update_media_{};
    irr_config_store_t update_store_{};
    irr_update_t update_{};
    bool has_update_ = false;

    /* History aggregation (SC83). */
    static constexpr uint32_t kMaxQueryBuckets = 16;
    irr_query_bucket_t query_buckets_[kMaxQueryBuckets];
    uint32_t query_bucket_count_ = 0;
    uint32_t query_uncertain_ = 0;
    static constexpr uint32_t kMaxQuerySamples = 16;
    irr_history_sample_t query_samples_[kMaxQuerySamples];
    uint32_t query_range_count_ = 0;
    uint32_t query_next_cursor_ = 0;

    /* Standalone commissioning/supervision (SC09, SC10, SC78, SC85-SC87). */
    irr::wc::CommissioningCoordinator commissioning_;
    std::unique_ptr<irr::wc::DeviceSupervisor> commission_supervisor_;
    const irr::wc::DeviceRecord *comm_selected_ = nullptr;
    int64_t comm_result_ = 0;
    int64_t comm_topology_valid_ = 0;
    int64_t sup_permit_result_ = 0;
    bool has_comm_ = false;

    /* Revision staging / reconciliation (SC59). */
    uint8_t rev_backing_[2 * IRR_CONFIG_SLOT_SIZE];
    irr_media_t rev_media_{};
    irr_config_store_t rev_store_{};
    irr_revision_t revision_{};
    bool has_rev_ = false;
    int64_t rev_commit_result_ = 0;

    /* PC input-signal overrides (values < 0 mean "auto/derive"). */
    int64_t press_in_pa_ = -1;
    int64_t press_out_pa_ = -1;
    int64_t flow_lps_ = -1;   /* milliL/s */
    int64_t tank_level_ = -1; /* permille */
    bool enclosure_wet_ = false;
    bool main_pump_failed_ = false;
    bool reserve_pump_failed_ = false;
    bool reserve_installed_ = true;
    bool flow_sensor_ok_ = true;
    bool isolation_available_ = true;
    bool isolation_verified_ = true;
    bool vc_open_ = false;
    bool valve_open_feedback_ = false;
    bool standalone_mode_ = false;

    HydraulicSystem world_;
    FaultInjector faults_;

    std::map<std::string, int64_t> obs_;
};

} // namespace irr

#endif // IRR_SIM_SCENARIO_RUNTIME_H
