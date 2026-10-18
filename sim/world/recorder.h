#ifndef IRR_SIM_WORLD_RECORDER_H
#define IRR_SIM_WORLD_RECORDER_H

/*
 * Recording and replay of manual conditions plus numerical diagnostics. Frames
 * capture a timestamp and a fixed-width value vector so a recorded run can be
 * replayed deterministically and compared against the live model.
 */

#include <cstdint>
#include <vector>

namespace irr {

class Recorder {
public:
    struct Frame {
        int64_t t_us;
        std::vector<double> values;
    };

    void record(int64_t t_us, const double *values, int n);
    void clear();

    size_t size() const;
    const Frame &at(size_t i) const;

    /* Diagnostics: integral (trapezoidal) of one recorded column. */
    double integrate(size_t column, double dt_s) const;

private:
    std::vector<Frame> frames_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_RECORDER_H */
