#pragma once

#include <cmath>
#include <string>

namespace dapath::timing {

enum class Physics { Game, Cbf22, Cbf21 };

struct Profile {
    double fps = 60;
    int tps = 240;
    Physics physics = Physics::Game;
    bool cbf = false;
    bool cbfSteps = false;
    bool cbs = false;
    bool cos = false;

    // CBF physics bypass derives the step duration from elapsed real time.
    // Calling update repeatedly within one render frame would reuse that time.
    bool live() const { return physics != Physics::Game; }
    float trialDelta() const { return live() ? 0.f : static_cast<float>(1. / fps); }
    int replayRate(bool fixed) const {
        return fixed && !live() ? static_cast<int>(std::lround(fps)) : 0;
    }
    std::string key() const {
        return ";fps=" + std::to_string(std::lround(fps * 1000.)) +
               ";tps=" + std::to_string(tps) + ";physics=" + std::to_string(static_cast<int>(physics)) +
               ";cbf=" + std::to_string(cbf) + ";steps=" + std::to_string(cbfSteps) +
               ";cbs=" + std::to_string(cbs) + ";cos=" + std::to_string(cos);
    }
};

inline bool validRate(double rate) {
    return std::isfinite(rate) && rate >= 30. && rate <= 100000.;
}

inline double frameRate(double interval, double unlockedTarget, int hint) {
    if (validRate(hint)) return hint;
    if (interval > 0 && validRate(1. / interval)) return 1. / interval;
    return validRate(unlockedTarget) ? unlockedTarget : 60.;
}

// The replay header needs a single nominal rate, even for a variable clock.
inline int physicsRate(double fps, Physics mode, int detected, int hint) {
    if (validRate(hint)) return hint;
    if (mode == Physics::Game) return validRate(detected) ? detected : 240;
    const double base = 240. / fps;
    const double steps = mode == Physics::Cbf21 ? std::fmax(4., std::round(base))
                                                : std::fmax(1., std::ceil(base - .0001));
    return static_cast<int>(std::lround(fps * steps));
}

} // namespace dapath::timing
