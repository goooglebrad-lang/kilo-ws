#ifndef IRR_SIM_WORLD_VALVE_H
#define IRR_SIM_WORLD_VALVE_H

/*
 * Valve gate. When open, inlet flow passes through; when closed, only a
 * configurable leak (a hydraulic fault, injected through the model input)
 * passes. The leak is an explicit input so an unobservable parallel leak can be
 * represented without fabricating a firmware diagnosis.
 */

namespace irr {

class Valve {
public:
    void init(bool normally_closed = true);

    void set_open(bool open);
    bool open() const;

    /* Fault input: leakage while "closed", in L/s. */
    void set_leak_lps(double leak);

    /* Flow that passes the valve given an available inlet flow (L/s). */
    double pass_lps(double inlet_lps) const;

private:
    bool open_;
    double leak_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_VALVE_H */
