#pragma once

#include <chrono>
#include <cstdint>

namespace dapath {

// Budget whole, fixed-size game updates. Only the fractional part carries
// across frames, so a frame cut short by a death or a CPU limit owes no work.
class SolvePacer {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr int speed = 15;

    int frame(Clock::time_point now, int updatesPerGameSecond) {
        if (updatesPerGameSecond != rate_ || now < last_) {
            rate_ = updatesPerGameSecond;
            last_ = now;
            fraction_ = 0;
            return 1;
        }
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(now - last_);
        last_ = now;
        // At most 50 ms of wall time after e.g. dragging the window.
        constexpr std::int64_t second = 1'000'000'000;
        const std::int64_t ns = elapsed.count() > second / 20 ? second / 20 : elapsed.count();
        fraction_ += ns * speed * rate_;
        const auto calls = fraction_ / second;
        fraction_ %= second;
        return static_cast<int>(calls);
    }

    void reset() { rate_ = 0; }

private:
    Clock::time_point last_{};
    std::int64_t fraction_ = 0;
    int rate_ = 0;
};

} // namespace dapath
