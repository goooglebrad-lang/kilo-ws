#ifndef IRR_SIM_WORLD_TANK_H
#define IRR_SIM_WORLD_TANK_H

/*
 * Water tank with strict conservation: volume stays within [0, capacity].
 * Excess inflow is rejected (returned) and outflow is clamped to the available
 * volume, so water is never created or destroyed.
 */

namespace irr {

class Tank {
public:
    void init(double capacity_l);

    /* Returns the rejected overflow (liters). */
    double add(double liters);
    /* Returns the volume actually removed (liters). */
    double remove(double liters);

    double volume() const;
    double capacity() const;
    double level_ratio() const;

private:
    double capacity_;
    double volume_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_TANK_H */
