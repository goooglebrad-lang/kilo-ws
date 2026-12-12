#ifndef IRR_SIM_API_SIM_API_H
#define IRR_SIM_API_SIM_API_H

/**
 * @file sim_api.h
 * @brief Host-only simulator API (S18).
 *
 * @req SIM-T-006
 * @req SIM-T-007
 * @req SIM-T-008
 * @req SIM-T-009
 *
 * A separate listener (default loopback 8081) exposes model edits, scoped fault
 * injection, execution control (pause/step/speed/reset) and scenario runs. It
 * drives the C++ world model and reports *ground truth* independently of the WC
 * telemetry API (port 8080). This code never links into a target image.
 */

#include <stddef.h>

#include "controllers/wc/api/wc_api.h"
#include "shared/control/time.h"
#include "shared/net/http.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialise the simulator API and load the configured topology.
 *
 * @note Resets the world, faults and sensor ring only before owner attachment. Loads the
 *       fixture selected by @ref irr_sim_api_set_fixture_path; a missing or
 *       invalid file falls back to the default topology.
 */
void irr_sim_api_init(void);

/** Explicit synthetic HOST-MODEL reset proof opt-in, after init and before attach.
 * The caller supplies profile authorization and a fresh nonzero OS nonce.
 * No wire HELLO or real-hardware qualification is implied. No HTTP proof input.
 * Bounds must be positive finite microseconds. A fault invalidates the model
 * generation until full initialization with a new nonce; attachment is sticky.
 */
bool irr_sim_api_configure_model_sessions(bool qualified, uint64_t generation,
                                         irr_time_us quiet_us, irr_time_us max_age_us);

/**
 * @brief Attach a borrowed host C++ irr::wc::CcuRuntime pointer.
 *
 * Call on the owner thread after simulator initialization and before integrated
 * ticking or command handling. The owner and its media must outlive all simulator
 * use (normally process lifetime). Attachment never commissions, arms, seeds a
 * plan or establishes clock authority. NULL and replacement are rejected;
 * reattaching the same pointer is idempotent. There is no detach/reset escape.
 * Unsupported or truncated physical inventories are rejected. Without an owner,
 * inspection and physical test UI remain available, but product watering cannot
 * start. Simulator init/reset/fixture replacement cannot reset an attached owner.
 */
bool irr_sim_api_attach_runtime(void *runtime);

/**
 * @brief Set the topology fixture path (default "configs/simui_topology.json").
 *
 * @param path  Fixture file path; NULL or an empty string is ignored.
 *
 * @note Must be called before @ref irr_sim_api_init so init can load it; a
 *       missing/invalid file falls back to the default topology.
 */
void irr_sim_api_set_fixture_path(const char *path);

/**
 * @brief Advance the world one step (unless paused). Called from the sim server loop.
 *
 * @note When paused the call returns without advancing simulated time. Virtual
 *       time advances by the base step scaled by the configured speed.
 */
void irr_sim_api_tick(void);

/**
 * @brief Set the time multiplier (x1/x2/x10 ...).
 *
 * @param speed  Multiplier; values <= 0 are ignored.
 */
void irr_sim_api_set_speed(double speed);

/**
 * @brief Current simulated time in microseconds.
 *
 * @return Simulator's virtual monotonic time.
 */
irr_time_us irr_sim_api_now_us(void);

/**
 * @brief Borrow the simulator's HTTP route table.
 *
 * @param count  Receives the number of routes in the returned array.
 * @return       Pointer to the static route table; the caller must not free it.
 */
const irr_http_route_t *irr_sim_api_routes(size_t *count);

/** Optional borrowed, isolated model-job service. No built-in substitute.
 * All callbacks run on the owner thread; tick/progress belongs to the host loop,
 * never a status GET. Context must outlive registration. NULL detaches. */
typedef struct {
    void *ctx;
    void (*catalog)(void *, const irr_http_request_t *, irr_http_response_t *);
    void (*start)(void *, const irr_http_request_t *, irr_http_response_t *);
    void (*status)(void *, const irr_http_request_t *, irr_http_response_t *);
    void (*cancel)(void *, const irr_http_request_t *, irr_http_response_t *);
} irr_sim_scenario_source_t;
bool irr_sim_api_set_scenario_source(const irr_sim_scenario_source_t *source);

/**
 * @brief Project the topology's physical/observed state into a WC world view.
 *
 * @param out  Receives the projected world view.
 *
 * @note Host-only sim <-> WC bridge (S27). Level is reported valid only when a
 *       real PC level reading is available; otherwise the WC tank model is used.
 */
void irr_sim_api_world_read(irr_wc_world_t *out);

/**
 * @brief Mutate the first PC's pump and propagate the topology.
 *
 * @param run  true to run the pump, false to stop it.
 * @return     false for starts: product pump starts require owner admission.
 *             Stops request owner abort when attached, or stop physical test state.
 *
 * @note Host-only sim <-> WC bridge (S27).
 */
bool irr_sim_api_world_set_pump(bool run);

/**
 * @brief Mutate the first PC's valve and propagate the topology.
 *
 * @param valve_id  One-based line/valve index.
 * @param open      true to open, false to close.
 * @return          false for opens: product valve opens require owner admission.
 *                  Closes request owner abort when attached, or close physical
 *                  test state. Unknown valve IDs are rejected.
 *
 * @note Host-only sim <-> WC bridge (S27); a failed id is mapped to 404 by the
 *       WC API.
 */
bool irr_sim_api_world_set_valve(uint8_t valve_id, bool open);

/**
 * @brief Read-only network/VC topology projection (S28/S29).
 *
 * @param out  Receives the discovered PC + VC bus nodes (all PCs, with per-PC
 *             serial/online/address and a flat all-PC VC list).
 *
 * @note The snapshot is discovery-derived, not a direct topology projection.
 */
void irr_sim_api_world_read_topology(irr_wc_topology_t *out);

/**
 * @brief Read the currently modeled soil-moisture sensor serial.
 *
 * The simulator models a soil sensor on each VC and exposes one active serial
 * (the first VC in the world topology); the WC calibration capture endpoint uses
 * it only to qualify sensor identity.
 *
 * @return Exact nonzero sensor serial, or 0 when the world topology has no VC.
 *
 * @note Read-only; never supplies calibration values.
 */
uint32_t irr_sim_api_world_soil_sensor_serial(void);

/**
 * @brief Read the host-only watering-loop run state (T11).
 *
 * @param out  Receives the current watering status and plan summary.
 */
void irr_sim_api_world_read_watering_status(irr_wc_watering_status_t *out);

/**
 * @brief Set a PSU power line state (D3/D4/D15).
 *
 * @param line  Power line: 0 for PWR1, 1 for PWR2.
 * @param on    true to enable, false to disable.
 * @return      true on success; false for an unknown line.
 */
bool irr_sim_api_world_set_power(uint8_t line, bool on);

/**
 * @brief Signal ready-for-power-off (D3/D4/D15).
 *
 * @return true (the host-only model always accepts the transition).
 */
bool irr_sim_api_world_poweroff(void);

/**
 * @brief Select the active pump (D3/D4/D15).
 *
 * @param select  Pump selection: 0 auto, 1 main, 2 reserve.
 * @return        true on success; false for an unknown selection or when there
 *                is no PC.
 */
bool irr_sim_api_world_set_pump_select(uint8_t select);

/**
 * @brief Reset simulator statistics (D3/D4/D15).
 *
 * @param scope  Reset scope: 0 pumps, 1 valves, 2 diagnostics, 3 all.
 * @return       true on success; false for an unknown scope.
 *
 * @note Valve counters live in the WC config store, not the simulator.
 */
bool irr_sim_api_world_reset_stats(uint32_t scope);

/**
 * @brief Issue a manual watering command.
 *
 * @param op         Watering operation (START/STOP/ABORT).
 * @param serial     Target VC serial.
 * @param volume_ul  Requested volume in microlitres; 0 selects the owner's dose.
 * @return           true when the command was accepted, false otherwise (no
 *                   runtime, unsupported/pending configuration, or unknown serial).
 *
 * @note START requires the attached owner's commissioned effective plan and
 *       readiness. STOP/ABORT use owner.abortAll(), not direct core mutation.
 */
bool irr_sim_api_world_watering_cmd(uint8_t op, uint32_t serial, uint64_t volume_ul);

/**
 * @brief Apply a zone mutation command.
 *
 * @param cmd  Zone command (add/remove/replace/reassign/retype); must not be NULL.
 * @return     true on success; false for NULL, a busy watering owner, or an
 *             invalid target.
 *
 * @note On success the topology is propagated and the RS-485 network is resynced.
 */
bool irr_sim_api_world_zone_cmd(const irr_wc_zone_cmd_t *cmd);

/**
 * @brief Read bucketed per-device/sensor telemetry history (D7).
 *
 * @param device      Device serial to match.
 * @param sensor      Sensor name to match.
 * @param start       Inclusive start epoch (seconds).
 * @param end         Exclusive end epoch (seconds).
 * @param bucket_sec  Bucket width in seconds; 0 leaves the output empty.
 * @param out         Receives the bucketed min/max/sum/count/mean values.
 *
 * @note Buckets the simulator's rolling sensor ring over [start, end).
 */
void irr_sim_api_world_read_sensor_history(const char *device, const char *sensor,
                                           int64_t start, int64_t end,
                                           uint32_t bucket_sec,
                                           irr_wc_sensor_history_t *out);

/**
 * @brief Reader callback that fills a WC watering configuration.
 *
 * @param out  Receives the current watering configuration.
 */
typedef void (*irr_sim_watering_cfg_fn)(irr_wc_watering_cfg_t *out);

/**
 * @brief Register a WC watering-config reader.
 *
 * @param fn  Callback to install, or NULL to clear it.
 *
 * @note Legacy UI hook, retained as a no-op. Configuration must be committed to
 *       the attached owner; this callback cannot create watering authority.
 */
void irr_sim_api_set_watering_cfg_source(irr_sim_watering_cfg_fn fn);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SIM_API_SIM_API_H */
