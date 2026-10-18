#include "sim/world/recorder.h"

namespace irr {

void Recorder::record(int64_t t_us, const double *values, int n)
{
    Frame f;
    f.t_us = t_us;
    for (int i = 0; i < n; i++) {
        f.values.push_back(values[i]);
    }
    frames_.push_back(f);
}

void Recorder::clear()
{
    frames_.clear();
}

size_t Recorder::size() const
{
    return frames_.size();
}

const Recorder::Frame &Recorder::at(size_t i) const
{
    return frames_.at(i);
}

double Recorder::integrate(size_t column, double dt_s) const
{
    if (frames_.size() < 2 || column >= frames_[0].values.size()) {
        return 0.0;
    }
    double sum = 0.0;
    for (size_t i = 1; i < frames_.size(); i++) {
        sum += 0.5 * (frames_[i - 1].values[column] + frames_[i].values[column]);
    }
    return sum * dt_s;
}

} /* namespace irr */
