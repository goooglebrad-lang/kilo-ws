#ifndef IRR_SIM_WORLD_PUMP_H
#define IRR_SIM_WORLD_PUMP_H

/**
 * @file pump.h
 * @brief Pump with priming and coasting transients.
 *
 * @req SIM-T-006
 *
 * Flow ramps from zero to max over prime_time_s after turn-on and back to zero
 * over coast_time_s after turn-off, so the simulator cannot assume
 * instantaneous on/off flow.
 */

namespace irr {

/**
 * @brief Pump ramp state.
 */
enum class PumpState {
    Off = 0,      /**< Stopped; flow is zero. */
    Priming = 1,  /**< Ramping up from zero after turn-on. */
    Running = 2,  /**< At full commanded flow. */
    Coasting = 3  /**< Ramping down after turn-off. */
};

/**
 * @brief Pump with finite priming and coasting transients.
 *
 * Flow is the configured maximum multiplied by a 0..1 ramp that advances over
 * the configured prime/coast times.
 */
class Pump {
public:
    /**
     * @brief Configure the pump and reset it to the off state.
     * @param max_flow_lps   Maximum flow in L/s; values <= 0 become 0.
     * @param prime_time_s   Ramp-up time in seconds; values <= 0 become 0.
     * @param coast_time_s   Ramp-down time in seconds; values <= 0 become 0.
     */
    void init(double max_flow_lps, double prime_time_s, double coast_time_s);

    /**
     * @brief Command the pump on or off.
     * @param on  true to run, false to stop.
     *
     * @note Going on from Off starts Priming; going off from Running starts
     *       Coasting. Other transitions are handled by the next step().
     */
    void set_on(bool on);

    /**
     * @brief Advance the ramp/state machine by one time step.
     * @param dt  Step duration in seconds; non-positive steps are ignored.
     */
    void step(double dt);

    /**
     * @brief Current flow.
     * @return Flow in L/s (maximum flow times the ramp).
     */
    double flow_lps() const;
    /**
     * @brief Current pump state.
     * @return The current ramp state.
     */
    PumpState state() const;
    /**
     * @brief Test whether the pump is priming.
     * @return true while the state is Priming.
     */
    bool priming() const;
    /**
     * @brief Test whether the pump is coasting.
     * @return true while the state is Coasting.
     */
    bool coasting() const;

private:
    double max_flow_;
    double prime_time_;
    double coast_time_;
    double ramp_;
    bool on_;
    PumpState state_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_PUMP_H */
