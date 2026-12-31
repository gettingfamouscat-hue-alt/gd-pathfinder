#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>

namespace dapath {

// One search can revisit the same stretch many times. Keep the furthest
// planned and checked points separately, so retries never add credit.
class PathProgress {
public:
    using Clock = std::chrono::steady_clock;

    void record(double fraction) {
        reading = std::max(reading, unit(fraction));
    }

    void plan(double fraction) {
        reading = 1.;
        planned = std::max(planned, unit(fraction));
    }

    void check(double fraction) {
        plan(fraction);
        checked = std::max(checked, unit(fraction));
    }

    void finish(Clock::time_point now = Clock::now()) {
        if (!complete) {
            complete = true;
            finishedAt = now;
        }
    }

    bool showingClear(Clock::time_point now = Clock::now()) const {
        return complete && now - finishedAt < std::chrono::seconds(2);
    }

    // Estimated coverage, in tenths of a percent. Recording has a small
    // share. Even a run past the end portal still needs GD to accept it.
    int tenths() const {
        if (complete) return 1000;
        return static_cast<int>(std::lround(50 * reading + 450 * planned + 490 * checked));
    }

private:
    static double unit(double f) {
        return std::isfinite(f) ? std::clamp(f, 0., 1.) : 0.;
    }

    double reading = 0., planned = 0., checked = 0.;
    bool complete = false;
    Clock::time_point finishedAt{};
};

} // namespace dapath
