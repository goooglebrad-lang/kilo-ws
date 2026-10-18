#ifndef IRR_SIM_WORLD_PUMP_H
#define IRR_SIM_WORLD_PUMP_H

/*
 * Pump with priming and coasting transients. Flow ramps from zero to max over
 * prime_time_s after turn-on and back to zero over coast_time_s after turn-off,
 * so the simulator cannot assume instantaneous on/off flow.
 */

namespace irr {

enum class PumpState {
    Off = 0,
    Priming = 1,
    Running = 2,
    Coasting = 3
};

class Pump {
public:
    void init(double max_flow_lps, double prime_time_s, double coast_time_s);

    void set_on(bool on);
    void step(double dt);

    double flow_lps() const;
    PumpState state() const;
    bool priming() const;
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
