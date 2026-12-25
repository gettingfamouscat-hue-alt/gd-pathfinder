#pragma once

#include "dapath/gdr2.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <istream>
#include <string>
#include <vector>

namespace dapath::flight {
using Tape = std::vector<gdr2::Input>;
using Buttons = std::vector<std::uint8_t>;

// Reorder a short run of constant-speed diagonals. Balance is the difference
// in held ticks from the recorded path. Staying within one tick of balance
// limits displacement to two vertical steps. Rejoin with the same balance and
// direction. Only a fresh playthrough can confirm that every corner is safe.
inline int simplifyWave(Buttons& buttons, std::size_t begin, std::size_t end) {
    constexpr int inf = 1000000, scale = 128;
    std::array<int, 6> cost;
    cost.fill(inf);
    cost[2 + buttons[begin]] = 0;
    int turns = 0;
    std::array<std::array<std::uint8_t, 6>, 96> parent{};
    if (end - begin > parent.size() || end - begin < 8) return 0;
    for (auto i = begin + 1; i < end; ++i) {
        turns += buttons[i] != buttons[i - 1];
        std::array<int, 6> next;
        next.fill(inf);
        for (int state = 0; state < 6; ++state) {
            if (cost[state] == inf) continue;
            for (int down : {0, 1}) {
                const int balance = state / 2 - 1 + down - buttons[i];
                if (std::abs(balance) > 1) continue;
                const int key = (balance + 1) * 2 + down;
                const int score = cost[state] + ((state & 1) != down ? scale : 0) + std::abs(balance);
                if (score < next[key]) {
                    next[key] = score;
                    parent[i - begin][key] = static_cast<std::uint8_t>(state);
                }
            }
        }
        cost = next;
    }
    int state = 2 + buttons[end - 1];
    const int saved = turns - cost[state] / scale;
    if (saved < 2) return 0;
    for (auto i = end - 1; i > begin; --i) {
        buttons[i] = static_cast<std::uint8_t>(state & 1);
        state = parent[i - begin][state];
    }
    return saved;
}

struct Sample {
    int tick, mode, dual, action, flip, frame, dead;
    double y;
};

// The last lift before an exit can be a correction for a stretch the
// ship never has to fly. Try coasting through it. Keep whole press/release
// pairs inside a single ship segment, preserving the next mode's inputs.
inline void tryGlides(const Tape& source, const Buttons& ship, std::vector<Tape>& trials) {
    std::vector<std::size_t> drops;
    std::size_t edge = 0;
    for (std::size_t begin = 0; begin < ship.size();) {
        if (!ship[begin]) { ++begin; continue; }
        std::size_t end = begin + 1;
        while (end < ship.size() && ship[end] == ship[begin]) ++end;
        while (edge < source.size() && source[edge].frame < end) ++edge;
        if (edge >= 2 && !source[edge - 1].down && source[edge - 2].down) {
            const auto start = source[edge - 2].frame;
            const auto release = source[edge - 1].frame;
            // Measure from release so a normal half-second lift is eligible.
            // Try at most the last arc, with up to 2/3 s of flight after it.
            // The game verifies the entire route before export.
            if (start > begin && release > start && release - start <= 120 && end - release <= 160)
                drops.push_back(edge - 2);
        }
        begin = end;
    }
    if (drops.empty()) return;
    Tape coast;
    coast.reserve(source.size() - drops.size() * 2);
    std::size_t from = 0;
    for (auto i : drops) {
        coast.insert(coast.end(), source.begin() + from, source.begin() + i);
        from = i + 2;
    }
    coast.insert(coast.end(), source.begin() + from, source.end());
    if (!coast.empty()) trials.push_back(std::move(coast));
    if (drops.size() > 1) {
        // A tight earlier section shouldn't force a tap at the final exit.
        auto last = source;
        auto it = last.begin() + drops.back();
        last.erase(it, it + 2);
        trials.push_back(std::move(last));
    }
}

inline std::vector<Tape> candidates(const Tape& source, std::istream& trace, double minimumX) {
    if (source.size() < 4 || source.size() > 250000) return {};
    for (const auto& e : source)
        if (e.player2 || e.button != 1) return {};
    std::string line;
    if (!std::getline(trace, line) || line.find("tick,x,y,vy,mode,") != 0) return {};
    Buttons buttons, ship;
    Sample prev{};
    bool held = false;
    std::size_t edge = 0, begin = 0, bestBegin = 0, bestEnd = 0;
    std::size_t firstBegin = 0, firstEnd = 0;
    int bestSaved = 0, total = 0;
    double slope = 0, x = 0;
    auto finish = [&](std::size_t end) {
        if (end > begin) {
            const int saved = simplifyWave(buttons, begin, end);
            if (saved && !firstEnd) {
                firstBegin = begin;
                firstEnd = end;
            }
            if (saved > bestSaved) {
                bestBegin = begin;
                bestEnd = end;
                bestSaved = saved;
            }
            total += saved;
        }
        begin = end;
    };
    while (std::getline(trace, line)) {
        Sample cur{};
        if (std::sscanf(line.c_str(), "%d,%lf,%lf,%*f,%d,%*d,%d,%*f,%*f,%*d,%d,%d,%d,%*d,%*d,%*d,%d",
                &cur.tick, &x, &cur.y, &cur.mode, &cur.dual, &cur.action, &cur.flip, &cur.frame, &cur.dead) != 9
            || cur.tick != prev.tick + 1 || cur.tick > 500000 || cur.dead || cur.dual) return {};
        const auto i = buttons.size();
        // In the solver's ship trace, row i + 1 still carries the input
        // from frame i - 1. Check it before consuming the edge at frame i.
        if (cur.mode == 1 && cur.action != static_cast<int>(held)) return {};
        if (edge < source.size() && source[edge].frame == i) {
            if (source[edge].down == held) return {};
            held = source[edge++].down;
        }
        buttons.push_back(held);
        // Keep inverted and upright segments separate.
        ship.push_back(cur.mode == 1 && !cur.frame ? (cur.flip ? 2 : 1) : 0);
        if (i > 0) {
            // The trace records the button at row t, movement at t+1.
            const double step = (cur.y - prev.y) * (prev.action ? 1. : -1.);
            const bool wave = prev.mode == 4 && cur.mode == 4 && prev.flip == cur.flip
                && !prev.frame && !cur.frame && buttons[i - 1] == prev.action
                && std::isfinite(step) && std::abs(step) > .1 && std::abs(step) <= 6.;
            if (!wave) {
                finish(i - 1);
                begin = i;
            } else {
                if (i - 1 - begin >= 96 || std::abs(step - slope) > .01) finish(i - 1);
                slope = step;
            }
        }
        prev = cur;
    }
    if (buttons.size() < 2 || edge != source.size() || !(x >= minimumX)) return {};
    finish(buttons.size() - 1);
    std::vector<Tape> result;
    tryGlides(source, ship, result);
    if (!total) return result;
    auto edits = [&](std::size_t a, std::size_t b) {
        Tape result;
        for (const auto& e : source) if (e.frame < a) result.push_back(e);
        bool down = !result.empty() && result.back().down;
        for (auto i = a; i < b; ++i) {
            if ((buttons[i] != 0) == down) continue;
            down = buttons[i] != 0;
            result.push_back({i, 1, false, down});
        }
        for (const auto& e : source) if (e.frame >= b) result.push_back(e);
        return result;
    };
    result.push_back(edits(0, buttons.size()));
    // A different section may need its original taps. Try the single most
    // improved block and the first affected block independently. A tight
    // later gate should not prevent cleaning up an earlier open passage.
    if (bestSaved < total) result.push_back(edits(bestBegin, bestEnd));
    if (firstBegin != bestBegin) result.push_back(edits(firstBegin, firstEnd));
    return result;
}
} // namespace dapath::flight
