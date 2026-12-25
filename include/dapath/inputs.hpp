#pragma once

#include "dapath/gdr2.hpp"
#include <algorithm>
#include <cstdint>
#include <span>

namespace dapath {

// The current substep driver supports a single release of P1 jump after a
// same-tick press. Reject unfamiliar offsets instead of rounding them away.
inline bool supportedTiming(const gdr2::Replay& replay) {
    for (std::size_t i = 0; i < replay.inputs.size(); ++i) {
        const auto& e = replay.inputs[i];
        if (!e.subframe) continue;
        if (e.subframe >= 1000 || e.down || e.player2 || e.button != 1 || !i || replay.platformer)
            return false;
        const auto& down = replay.inputs[i - 1];
        if (!down.down || down.player2 || down.button != 1 || down.frame != e.frame || down.subframe ||
            (i + 1 < replay.inputs.size() && replay.inputs[i + 1].frame == e.frame)) return false;
    }
    return true;
}

// Keep one schedule for the simulator and the file. Repeated edges on a tick
// can activate click counters. Physics sees only that tick's final held state.
class InputClock {
    unsigned remainder_ = 0;
    unsigned halfPhase_ = 0;
    unsigned splitRate_ = 0;
    std::uint8_t held_ = 0;

public:
    std::uint8_t held() const { return held_; }

    template<class Send>
    void apply(std::uint64_t tick, std::uint8_t mask, unsigned cps, unsigned tps, Send send,
               unsigned swift = 0) {
        if (!tps) throw std::invalid_argument("Invalid tick rate");
        const auto change = [&](unsigned bit, bool down, std::uint16_t offset = 0) {
            const unsigned flag = 1u << bit;
            if (((held_ & flag) != 0) == down) return;
            held_ ^= static_cast<std::uint8_t>(flag);
            send(gdr2::Input{tick, static_cast<std::uint8_t>(bit % 3 + 1), bit >= 3, down, offset});
        };

        // GDR2 stores each player separately and merges P1 before P2 at a
        // tie. Apply that same order to GD before recording it. Release the
        // old direction before pressing its opposite within each player.
        const auto directions = [&](unsigned base) {
            for (unsigned i : {base + 1, base + 2})
                if (!(mask & (1u << i))) change(i, false);
            for (unsigned i : {base + 1, base + 2})
                if (mask & (1u << i)) change(i, true);
        };
        directions(0);
        cps = (std::min)(cps, 10000u);
        if (swift && swift <= 1000 && !cps && !(mask & 1) && !(held_ & 1)) {
            splitRate_ = remainder_ = 0;
            change(0, true);
            change(0, false, static_cast<std::uint16_t>(swift == 1000 ? 0 : swift));
        } else if (cps && cps * 2 <= tps && !(mask & 1u)) {
            // If there is space for both edges, let the press affect motion.
            // This also works at 20 kTPS when the game actually runs that fast.
            if (splitRate_ != cps) halfPhase_ = tps - cps * 2;
            splitRate_ = cps;
            remainder_ = 0;
            halfPhase_ += cps * 2;
            if (halfPhase_ >= tps) {
                halfPhase_ -= tps;
                change(0, !(held_ & 1));
            }
        } else {
            splitRate_ = 0;
            remainder_ = cps ? remainder_ + cps : 0;
            unsigned presses = remainder_ / tps;
            remainder_ %= tps;
            while (presses--) {
                change(0, false);
                change(0, true);
            }
            change(0, (mask & 1u) != 0);
        }
        directions(3);
        change(3, (mask & 8u) != 0);
    }
};

// Classic solver edges may contain a release and a fresh press on the same
// tick. Preserve both in order. Do not export predictions past the finish.
template<class Plan>
void addPlan(gdr2::Replay& replay, const Plan& plan, std::uint64_t ticks,
             bool twoPlayer, std::size_t dispatched) {
    const auto count = (std::min)(dispatched, plan.size());
    replay.inputs.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto& edge = plan[i];
        if (edge.step < 0 || (edge.p2 && !twoPlayer)) continue;
        auto frame = static_cast<std::uint64_t>(edge.step);
        if (frame >= ticks) break;
        replay.inputs.push_back({frame, 1, edge.p2, edge.down, edge.subframe});
    }
}

inline std::string safeStem(const std::string& name, std::uint32_t id) {
    std::string stem = "DaPath-";
    for (unsigned char c : name) {
        if (stem.size() >= 52) break;
        if (('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') || ('0' <= c && c <= '9'))
            stem += static_cast<char>(c);
        else if (stem.back() != '-') stem += '-';
    }
    if (stem.back() != '-') stem += '-';
    return stem + std::to_string(id);
}

} // namespace dapath
