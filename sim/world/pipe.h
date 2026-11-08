#ifndef IRR_SIM_WORLD_PIPE_H
#define IRR_SIM_WORLD_PIPE_H

/**
 * @file pipe.h
 * @brief Linear pipe pressure/flow relation.
 *
 * @req SIM-T-006
 *
 * flow = max(0, (p_in - p_out) / R), where R is the resistance in Pa*s/L.
 * Models pressure dynamics with a one-way (non-negative) flow constraint.
 */

namespace irr {

/**
 * @brief Linear resistive pipe with one-way flow.
 */
class Pipe {
public:
    /**
     * @brief Configure the pipe resistance.
     * @param resistance_pa_s_per_l  Resistance in Pa*s/L; values <= 0 use 1.0.
     */
    void init(double resistance_pa_s_per_l);

    /**
     * @brief Compute flow for a pressure difference.
     * @param p_in_pa   Inlet pressure in pascals.
     * @param p_out_pa  Outlet pressure in pascals.
     * @return          Non-negative flow in L/s; zero when @p p_in_pa <= @p p_out_pa.
     */
    double flow_lps(double p_in_pa, double p_out_pa) const;
    /**
     * @brief Configured resistance.
     * @return Resistance in Pa*s/L.
     */
    double resistance() const;

private:
    double resistance_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_PIPE_H */
