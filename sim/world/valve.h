#ifndef IRR_SIM_WORLD_VALVE_H
#define IRR_SIM_WORLD_VALVE_H

/**
 * @file valve.h
 * @brief Valve gate with an explicit closed-state leak input.
 *
 * @req SIM-T-006
 *
 * When open, inlet flow passes through; when closed, only a configurable leak
 * (a hydraulic fault, injected through the model input) passes. The leak is an
 * explicit input so an unobservable parallel leak can be represented without
 * fabricating a firmware diagnosis.
 */

namespace irr {

/**
 * @brief Gate valve with a closed-state leak.
 */
class Valve {
public:
    /**
     * @brief Configure the valve's initial position and clear the leak.
     * @param normally_closed  true starts closed, false starts open.
     */
    void init(bool normally_closed = true);

    /**
     * @brief Set the valve position.
     * @param open  true to open, false to close.
     */
    void set_open(bool open);
    /**
     * @brief Test whether the valve is open.
     * @return true when open.
     */
    bool open() const;

    /**
     * @brief Set the leak that passes while the valve is closed.
     * @param leak  Leak flow in L/s; values <= 0 become 0.
     */
    void set_leak_lps(double leak);

    /**
     * @brief Flow that passes the valve given an available inlet flow.
     * @param inlet_lps  Available inlet flow in L/s.
     * @return           Inlet flow when open; otherwise the smaller of the
     *                   inlet flow and the leak, in L/s.
     */
    double pass_lps(double inlet_lps) const;

private:
    bool open_;
    double leak_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_VALVE_H */
