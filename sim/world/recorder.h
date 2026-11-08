#ifndef IRR_SIM_WORLD_RECORDER_H
#define IRR_SIM_WORLD_RECORDER_H

/**
 * @file recorder.h
 * @brief Recording and replay of manual conditions plus numerical diagnostics.
 *
 * @req SIM-T-006
 *
 * Frames capture a timestamp and a fixed-width value vector so a recorded run
 * can be replayed deterministically and compared against the live model.
 */

#include <cstdint>
#include <vector>

namespace irr {

/**
 * @brief Append-only frame recorder for deterministic replay and diagnostics.
 */
class Recorder {
public:
    /**
     * @brief One recorded sample.
     */
    struct Frame {
        int64_t t_us;              /**< Sample timestamp in microseconds. */
        std::vector<double> values; /**< Recorded value columns. */
    };

    /**
     * @brief Append a frame built from a value array.
     * @param t_us    Sample timestamp in microseconds.
     * @param values  Value array to copy; must hold at least @p n entries.
     * @param n       Number of values to copy.
     */
    void record(int64_t t_us, const double *values, int n);

    /** @brief Drop every recorded frame. */
    void clear();

    /**
     * @brief Number of recorded frames.
     * @return Recorded frame count.
     */
    size_t size() const;
    /**
     * @brief Access a recorded frame by index.
     * @param i  Zero-based frame index; must be less than size().
     * @return   Reference to the stored frame.
     */
    const Frame &at(size_t i) const;

    /**
     * @brief Trapezoidal integral of one recorded column.
     * @param column  Zero-based value-column index.
     * @param dt_s    Uniform sample interval in seconds.
     * @return        Integral over the recorded frames; zero when fewer than
     *                two frames exist or @p column is out of range.
     */
    double integrate(size_t column, double dt_s) const;

private:
    std::vector<Frame> frames_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_RECORDER_H */
