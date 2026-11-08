#ifndef IRR_SIM_WORLD_TANK_H
#define IRR_SIM_WORLD_TANK_H

/**
 * @file tank.h
 * @brief Water tank with strict conservation.
 *
 * @req SIM-T-006
 *
 * Volume stays within [0, capacity]. Excess inflow is rejected (returned) and
 * outflow is clamped to the available volume, so water is never created or
 * destroyed.
 */

namespace irr {

/**
 * @brief Conservatively bounded water tank.
 */
class Tank {
public:
    /**
     * @brief Configure the tank and empty it.
     * @param capacity_l  Capacity in liters; values <= 0 become 0.
     */
    void init(double capacity_l);

    /**
     * @brief Add water, rejecting anything beyond capacity.
     * @param liters  Requested volume in liters.
     * @return        Rejected overflow in liters (zero when all is accepted).
     */
    double add(double liters);
    /**
     * @brief Remove water, clamped to the available volume.
     * @param liters  Requested volume in liters.
     * @return        Volume actually removed in liters.
     */
    double remove(double liters);

    /**
     * @brief Current stored volume.
     * @return Volume in liters.
     */
    double volume() const;
    /**
     * @brief Configured capacity.
     * @return Capacity in liters.
     */
    double capacity() const;
    /**
     * @brief Fraction of capacity currently filled.
     * @return Level ratio in 0..1; zero when capacity is zero.
     */
    double level_ratio() const;

private:
    double capacity_;
    double volume_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_TANK_H */
