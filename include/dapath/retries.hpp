#pragma once
#include "dapath/gdr2.hpp"

namespace dapath::retries {
using Tape = std::vector<gdr2::Input>;

// Reconsider the last jump without disturbing the approach. A buffered
// landing can jump again while held without sending a new edge to a ring.
// Only combine two players when their entire input sequence is synchronized.
inline std::vector<Tape> nearFailure(const Tape& source, std::uint64_t tick, bool swift) {
    if (source.empty() || source.size() > 50000) return {};
    const bool both = std::any_of(source.begin(), source.end(), [](const auto& e) { return e.player2; });
    const std::size_t step = both ? 2 : 1;
    if (source.size() % step) return {};
    std::size_t press = source.size();
    bool held = false;
    for (std::size_t i = 0; i < source.size(); i += step) {
        const auto& e = source[i];
        if (e.player2 || e.button != 1 || e.subframe || e.down == held ||
            (i && e.frame <= source[i - step].frame)) return {};
        if (both && source[i + 1] != gdr2::Input{e.frame, 1, true, e.down}) return {};
        if (e.frame <= tick && e.down) press = i;
        held = e.down;
    }
    if (press == source.size() || tick - source[press].frame > 192) return {};
    std::vector<Tape> trials;
    const auto release = press + step;
    const auto after = (std::min)(source.size(), release + step);
    auto remove = [&](std::size_t begin, std::size_t end) {
        Tape v(source);
        v.erase(v.begin() + begin, v.begin() + end);
        trials.push_back(std::move(v));
    };
    // Join the two holds through a landing, or extend a lone tap until
    // the next release. Do not inject a fresh press over the orb.
    if (press && source[press].frame - source[press - step].frame <= 96)
        remove(press - step, release);
    else if (release < source.size() && source[release].frame <= tick)
        remove(release, (std::min)(source.size(), after + step));

    if (press || source[press].frame > 0) remove(press, after);
    if (swift && tick - source[press].frame <= 96) {
        Tape tap(source);
        if (release == source.size()) {
            tap.push_back({source[press].frame, 1, false, false});
            if (both) tap.push_back({source[press].frame, 1, true, false});
        } else {
            for (std::size_t i = release; i < after; ++i) tap[i].frame = source[press].frame;
        }
        // GDR2 places every P1 event before P2 on a tie. Test the tap in
        // the exact order that the decoded replay will feed to the game.
        if (both) std::swap(tap[press + 1], tap[release]);
        trials.push_back(tap);
        if (!both) {
            tap[release].subframe = 1;
            trials.push_back(std::move(tap));
        }
    }
    return trials;
}
} // namespace dapath::retries
