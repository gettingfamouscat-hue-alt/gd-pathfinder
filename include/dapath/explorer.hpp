#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <utility>
#include <vector>

namespace dapath {

// One physics step. Bits 0..2 are P1 jump/left/right, 3..5 are P2.
// cps requests extra P1 clicks. The adapter should end the step at mask.
// swift requests one P1 tap. 1..999 is the release offset in thousandths
// of this tick. 1000 sends both edges together before the physics step.
struct Action {
    std::uint8_t mask = 0;
    std::uint16_t cps = 0;
    std::uint16_t swift = 0;
};

// Feedback search for a level that can be restarted but cannot be cloned.
// Replay the strongest prefix, edit a short interval near the failure, then
// steer online. Keep a second route for detours that temporarily lose ground.
class Explorer {
    using Tick = std::size_t;
    Tick hz_;
    // Search windows were tuned at 240 TPS. Individual input edges, swift
    // fractions and retry counts still use the actual physics grid.
    Tick ticks(Tick at240) const {
        return (std::max)(Tick{1}, (at240 * hz_ + 120) / 240);
    }
    static constexpr double worst = -(std::numeric_limits<double>::max)();
    struct Route {
        std::vector<Action> path;
        double score = worst;
        Tick peak = 0;
        Tick repeats = 0;
        Tick waveTicks = 0; // continuous P1 wave stretch at the end of this run
        Tick shipTicks = 0;
        Tick lastFlightEnd = 0;
    };
    bool platformer_, twoPlayer_, allowSwift_;
    std::uint16_t cap_, swiftWidth_ = 0;
    Tick budget_, attempt_ = 1, plateau_ = 0;
    std::uint32_t rng_ = 0x07a219d3u;
    Route trial_, best_, detour_;
    enum class Probe { Main, Fork, Detour };
    Probe probe_ = Probe::Main;
    Tick forkIndex_ = 0, detourMisses_ = 0, swiftIndex_ = 0;
    Tick cut_ = 0, until_ = 0, idle_ = 0, blocked_ = 0, jumpUntil_ = 0;
    float lastX_ = 0, lastY_ = 0, lastRunX_ = 0;
    enum class Edit { Flip, Jump, Release, Both, Wave, Burst, Strafe, Coast, Tap, Swift, Copy };
    Edit edit_ = Edit::Flip;
    std::uint8_t jump_ = 1;
    bool left_ = false;
    Tick waveSpan_ = 1;
    bool waveDown_ = false, waveOnly_ = false, shipOnly_ = false;
    Action replacement_{};

    Tick random(Tick count) {
        rng_ ^= rng_ << 13;
        rng_ ^= rng_ >> 17;
        rng_ ^= rng_ << 5;
        return rng_ % count;
    }

    // Shift an existing input transition by one tick without inserting a
    // second press. Especially useful on tight release and dual timings.
    bool shiftEdge(Route const& route, Tick n) {
        Tick found = 0, edge = 0;
        for (Tick i = n; i > 1 && n - i < hz_; --i) {
            auto a = route.path[i - 1], b = route.path[i - 2];
            if (a.swift || b.swift) continue;
            if ((a.mask != b.mask || a.cps != b.cps) && random(++found) == 0)
                edge = i - 1;
        }
        if (!found) return false;
        bool earlier = random(2) != 0;
        edit_ = Edit::Copy;
        cut_ = earlier ? edge - 1 : edge;
        until_ = cut_ + 1;
        replacement_ = route.path[earlier ? edge : edge - 1];
        return true;
    }

    Tick editEnd(Route const& route) const {
        // A retreat may put the closest point at the fork. Work on the
        // obstacle at the end of a detour instead of undoing the turn.
        if (platformer_ && probe_ != Probe::Detour && route.path.size() > route.peak + ticks(120))
            return route.peak + 1;
        return route.path.size();
    }

    void fork(Tick n) {
        // A shortcut can survive much longer than the intended route. Sweep
        // earlier decisions deliberately instead of always fixing its exit.
        // Revisit each window with an offset on later passes.
        constexpr Tick halfSeconds[] = {4, 2, 6, 3, 5, 1, 8, 7};
        constexpr Tick count = sizeof(halfSeconds) / sizeof(halfSeconds[0]);
        const Tick index = forkIndex_++;
        const Tick window = platformer_ ? index / 2 : index;
        const Tick lead = ticks(halfSeconds[window % count] * 120 + 24);
        const Tick offset = (window / count * ticks(47)) % ticks(120);
        cut_ = n > lead + offset ? n - lead - offset : (window * ticks(47)) % (n - ticks(48));
        // Also revisit actual choices: undo an earlier tap or burst that
        // entered a side route, even if it fell between the fixed windows.
        if (window % 3 == 1) {
            Tick found = 0;
            for (Tick t = n - ticks(96); t > 0 && n - t <= 5 * hz_; --t) {
                auto prev = best_.path[t - 1], a = best_.path[t];
                if (((a.mask & ~prev.mask) || (a.cps && !prev.cps) || a.swift) && random(++found) == 0)
                    cut_ = t;
            }
        }
        until_ = cut_ + ticks(48);
        probe_ = Probe::Fork;
        jump_ = twoPlayer_ && (window / count) % 2 ? 8 : 1;
        if (platformer_ && index % 2 == 0) {
            edit_ = Edit::Strafe;
            left_ = !(best_.path[cut_].mask & (jump_ << 1));
        } else {
            bool pressed = false;
            for (Tick i = cut_; i < (std::min)(until_, n); ++i) {
                Action a = best_.path[i];
                if ((a.mask & jump_) || (jump_ == 1 && (a.cps || a.swift))) pressed = true;
            }
            edit_ = pressed ? Edit::Release : Edit::Jump;
        }
    }

    // A ship keeps climbing after release. Try moving the most recent edge
    // before adding another pulse, then try one uninterrupted lift or glide.
    void shipProbe(Route const& parent, Tick n, Tick misses) {
        shipOnly_ = true;
        const Tick start = n - parent.shipTicks;
        const bool held = (parent.path[n - 1].mask & 1) != 0;
        if (misses < 2) {
            Tick edge = n - 1;
            while (edge > start && n - edge <= ticks(72) &&
                   bool(parent.path[edge - 1].mask & 1) == held) --edge;
            if (edge > start && n - edge <= ticks(72)) {
                // Extend the last arc on the first retry, shorten it on the next.
                cut_ = misses ? edge - (std::min)(edge - start, ticks(16)) : edge;
                until_ = misses ? edge : edge + ticks(16);
                edit_ = (misses ? held : !held) ? Edit::Jump : Edit::Release;
                return;
            }
        }
        constexpr Tick lead[] = {44, 64, 28, 48, 20, 8};
        constexpr Tick span[] = {42, 50, 32, 24, 16, 8};
        cut_ = n - (std::min)(parent.shipTicks, ticks(lead[misses]));
        until_ = (std::min)(n + ticks(4), cut_ + ticks(span[misses]));
        edit_ = held ? Edit::Release : Edit::Jump;
    }

    // Try shortening the most recent press, then work backwards from the
    // collision. A tap may start only with the button up. Leave burst gates
    // and the even-numbered sweep of full physics ticks alone.
    bool swiftProbe(const Route& parent, Tick n) {
        const Tick window = ticks(96);
        std::vector<Tick> sites;
        sites.reserve((std::min)(n, window));
        bool foundPress = false;
        for (Tick end = n; end && n - end < window; --end) {
            const auto i = end - 1;
            const auto a = parent.path[i];
            if (a.cps || a.swift) continue;
            if (i && ((parent.path[i - 1].mask & 1) || parent.path[i - 1].cps)) continue;
            sites.push_back(i);
            if (!foundPress && (a.mask & 1)) {
                std::swap(sites.front(), sites.back());
                foundPress = true;
            }
        }
        if (sites.empty()) return false;
        const bool split = !platformer_ && !twoPlayer_;
        const Tick index = swiftIndex_++;
        const Tick site = split ? index / 3 : index;
        cut_ = sites[site % sites.size()];
        until_ = cut_ + 1;
        // Replace the entire hold so it cannot restart on the following tick.
        if (parent.path[cut_].mask & 1) {
            while (until_ < n && (parent.path[until_].mask & 1) && !parent.path[until_].cps)
                ++until_;
        }
        constexpr std::uint16_t offsets[] = {500, 250, 750, 999};
        swiftWidth_ = !split || index % 3 == 0 ? 1000 :
                      index % 3 == 1 ? 1 : offsets[site % 4];
        edit_ = Edit::Swift;
        return true;
    }

    void plan() {
        probe_ = Probe::Main;
        waveOnly_ = shipOnly_ = false;
        Tick misses = plateau_;
        // One in four attempts can pursue a losing branch. Keep every even
        // attempt available for the main route's exhaustive one-tick sweep.
        if (plateau_ >= 11 && plateau_ % 4 == 3 && editEnd(best_) > ticks(96)) {
            if (detour_.path.empty() || detourMisses_ >= 10) {
                fork(editEnd(best_));
                return;
            }
            probe_ = Probe::Detour;
            misses = detourMisses_;
        }
        auto const& parent = probe_ == Probe::Detour ? detour_ : best_;
        Tick n = editEnd(parent);

        // Try ordinary jumps around the middle of a typical cube arc first.
        // Reserve brief taps and burst probes for obstacles that resist them.
        Tick lead = 1, length = 1;
        jump_ = 1;
        // Start with a single deliberate steering change. Only try shorter
        // zigzags after repeated failures. Even one reversal per physics tick
        // needs no extra counter presses. Preserve the independent P2 probes.
        const bool wave = n == parent.path.size() && parent.waveTicks != 0;
        const bool ship = n == parent.path.size() && parent.shipTicks != 0;
        if (ship && misses < 6) {
            shipProbe(parent, n, misses);
            return;
        }
        if (wave && misses <= 5 && (misses < 3 || parent.repeats >= 3)
            && !(twoPlayer_ && (misses == 1 || misses == 4))) {
            constexpr Tick lookback[] = {24, 12, 6, 24, 24, 24};
            constexpr Tick span[] = {30, 18, 12, 12, 4, 1};
            cut_ = n - (std::min)(parent.waveTicks, ticks(lookback[misses]));
            until_ = n + ticks(6);
            waveDown_ = !(parent.path[cut_].mask & 1);
            waveSpan_ = span[misses] == 1 ? 1 : ticks(span[misses]);
            waveOnly_ = true;
            edit_ = Edit::Wave;
            return;
        }
        // Only escalate after repeated failures at this particular obstacle.
        // Start fast and local, then widen backwards for longer click gates.
        // Do not keep the burst going into unexplored parts of the level.
        if (cap_ && parent.repeats >= 3 && (!ship || misses >= 13) &&
            (misses == 5 || misses == 7 || misses == 9 || misses % 16 == 13)) {
            lead = misses == 5 ? ticks(24) : misses == 7 ? ticks(96) : misses == 9 ? hz_ :
                   ticks(8) + random(ticks(72));
            if (wave) {
                if (misses == 7) lead = ticks(24);
                else if (misses == 9) lead = ticks(96);
                else if (misses == 13) lead = hz_;
                lead = (std::min)(lead, parent.waveTicks);
                waveOnly_ = true;
            } else if (ship) {
                if (misses == 13) lead = ticks(24);
                else if (misses == 29) lead = ticks(96);
                else if (misses == 45) lead = hz_;
                lead = (std::min)(lead, parent.shipTicks);
                shipOnly_ = true;
            }
            cut_ = n > lead ? n - lead : 0;
            until_ = n + ticks(6);
            edit_ = Edit::Burst;
            return;
        }
        // A new failure just after a burst stopped can be a longer corridor.
        // Extend only that proven prefix, one short section at a time.
        if (!wave && !ship && !misses && cap_ && n && !parent.path[n - 1].cps) {
            for (Tick i = n; i > parent.lastFlightEnd && n - i <= ticks(8); --i) {
                if (parent.path[i - 1].cps) {
                    cut_ = i;
                    until_ = n + ticks(24);
                    edit_ = Edit::Burst;
                    return;
                }
            }
        }
        if (allowSwift_ && probe_ == Probe::Main && parent.repeats >= 3 &&
            misses >= 7 && misses % 2 && (misses < 16 || misses % 16 == 1 || misses % 16 == 5)
            && swiftProbe(parent, n)) return;
        switch (misses) {
            case 0: lead = ticks(40); length = ticks(22); edit_ = Edit::Flip; break;
            case 1: lead = ticks(52); length = ticks(32); edit_ = twoPlayer_ ? Edit::Both : Edit::Jump; break;
            case 2: lead = ticks(24); length = ticks(18); edit_ = Edit::Flip; break;
            case 3: lead = ticks(68); length = ticks(24); edit_ = Edit::Jump; break;
            case 4: lead = ticks(8); length = ticks(6); edit_ = Edit::Flip; jump_ = twoPlayer_ ? 8 : 1; break;
            case 5: lead = ticks(84); length = ticks(22); edit_ = Edit::Jump; break;
            default: {
                if (misses % 2 == 0) {
                    // Keep every tick reachable, including at nonstandard rates.
                    const Tick window = ticks(96);
                    Tick stride = ticks(37);
                    while (std::gcd(stride, window) != 1) ++stride;
                    lead = 1 + ((misses / 2 - 3) * stride) % window;
                    edit_ = Edit::Flip;
                    length = 1;
                } else {
                    if (random(6) == 0 && shiftEdge(parent, n)) return;
                    // Most edits are local. Widen periodically to change an
                    // earlier orb, landing, direction, or route through a fork.
                    Tick window = random(6) == 0 ? (std::min)(n, 2 * hz_ + ticks(misses * 4)) : ticks(96);
                    if (misses > 96 && random(16) == 0) window = n;
                    lead = 1 + random((std::max)(Tick{1}, (std::min)(n, window)));
                    length = 1 + random(1 + random(ticks(96)));
                    jump_ = twoPlayer_ && random(2) ? 8 : 1;
                    switch (random(platformer_ ? 9 : 6)) {
                        case 0: edit_ = Edit::Jump; break;
                        case 1: edit_ = Edit::Flip; break;
                        case 2: edit_ = Edit::Release; break;
                        case 3: edit_ = twoPlayer_ ? Edit::Both : Edit::Tap; break;
                        case 4: edit_ = Edit::Jump; length = ticks(18) + random(ticks(15)); break;
                        case 5: edit_ = Edit::Tap; break;
                        case 6: case 7: edit_ = Edit::Strafe; left_ = random(2) != 0; break;
                        default: edit_ = Edit::Coast; break;
                    }
                }
            }
        }
        cut_ = n > lead ? n - lead : 0;
        until_ = cut_ + length;
    }

    Action steer(float dx, float dy, bool grounded) {
        if (!platformer_) return {};
        std::uint8_t command = dx < -2.f ? 2 : (dx > 2.f ? 4 : 0);
        if (blocked_ >= ticks(8) && grounded) {
            jumpUntil_ = tick() + ticks(18);
            blocked_ = 0;
        }
        if (std::abs(dx) < 50.f && dy > 10.f && grounded && tick() >= jumpUntil_ + ticks(6))
            jumpUntil_ = tick() + ticks(18);
        if (tick() < jumpUntil_) command |= 1;
        if (twoPlayer_) command |= static_cast<std::uint8_t>(command << 3);
        return {command, 0};
    }

    Action mutate(Action a, Tick t) const {
        a.swift = 0;
        switch (edit_) {
            case Edit::Copy: return replacement_;
            case Edit::Flip: a.mask ^= jump_; break;
            case Edit::Jump: a.mask |= jump_; break;
            case Edit::Release: a.mask = static_cast<std::uint8_t>(a.mask & ~jump_); break;
            case Edit::Both: a.mask ^= 9; break;
            case Edit::Tap:
                a.mask = static_cast<std::uint8_t>((a.mask & ~jump_) | (t == cut_ ? jump_ : 0));
                break;
            case Edit::Swift:
                a.mask = static_cast<std::uint8_t>(a.mask & ~1);
                a.cps = 0;
                if (t == cut_) a.swift = swiftWidth_;
                return a;
            case Edit::Wave: {
                const bool down = (((t - cut_) / waveSpan_) % 2 == 0) == waveDown_;
                a.mask = static_cast<std::uint8_t>((a.mask & ~1) | (down ? 1 : 0));
                a.cps = 0;
                return a;
            }
            case Edit::Burst: {
                // Multiple edges in one physics step can fire counters, but
                // the wave needs a different final state on consecutive ticks.
                // With >=1 press per tick this costs no additional presses.
                const bool down = cap_ >= hz_ && (!t || !(trial_.path.back().mask & 1));
                a.mask = static_cast<std::uint8_t>((a.mask & ~1) | (down ? 1 : 0));
                a.cps = cap_;
                return a;
            }
            case Edit::Strafe:
            case Edit::Coast: {
                int shift = jump_ == 8 ? 3 : 0;
                int direction = edit_ == Edit::Coast ? 0 : (left_ ? 2 : 4);
                a.mask = static_cast<std::uint8_t>((a.mask & ~(6 << shift)) | (direction << shift));
                return a;
            }
        }
        if (jump_ == 1 || edit_ == Edit::Both) a.cps = 0;
        return a;
    }

public:
    Explorer(bool platformer, bool twoPlayer, int maxCps, unsigned maxAttempts,
             bool allowSwift = true, unsigned ticksPerSecond = 240)
        : hz_(ticksPerSecond ? ticksPerSecond : 240),
          platformer_(platformer), twoPlayer_(twoPlayer), allowSwift_(allowSwift),
          cap_(static_cast<std::uint16_t>(std::clamp(maxCps, 0, 10000))),
          budget_((std::max)(1u, maxAttempts)) {}

    Tick tick() const { return trial_.path.size(); }
    Tick attempts() const { return attempt_; }
    Tick attemptsLeft() const { return budget_ - attempt_; }
    bool stalled() const {
        return idle_ >= (platformer_ ? 2 : 8) * hz_ ||
            (platformer_ && tick() >= trial_.peak + 6 * hz_);
    }

    Action next(float x, float y, float targetX, float targetY, bool grounded, bool wave = false,
                bool naturalShip = false) {
        auto t = tick();
        const bool ship = naturalShip && !wave && !platformer_ && !twoPlayer_;
        trial_.waveTicks = wave ? trial_.waveTicks + 1 : 0;
        trial_.shipTicks = ship ? trial_.shipTicks + 1 : 0;
        if (wave || ship) trial_.lastFlightEnd = t + 1;
        if (!t || std::abs(x - lastX_) > .25f || std::abs(y - lastY_) > .25f) {
            lastX_ = x;
            lastY_ = y;
            idle_ = 0;
        } else ++idle_;
        if (!t || std::abs(x - lastRunX_) > .25f) {
            lastRunX_ = x;
            blocked_ = 0;
        } else ++blocked_;

        auto dx = targetX - x, dy = targetY - y;
        // Classic levels can reverse and teleport. Staying alive longer is
        // preferable to increasing X there. Platformers must get closer.
        double score = platformer_ ? -std::hypot(dx, dy) : static_cast<double>(t);
        if (score > trial_.score) {
            trial_.score = score;
            trial_.peak = t;
        }
        auto const& prefix = probe_ == Probe::Detour ? detour_.path : best_.path;
        // Once a fork changes the route, inputs recorded beyond it are stale.
        const Tick replayEnd = probe_ == Probe::Fork ? cut_ : prefix.size();
        auto a = t < replayEnd ? prefix[t] : steer(dx, dy, grounded);
        if (t >= cut_ && t < until_) {
            if ((waveOnly_ && !wave) || (shipOnly_ && !ship)) until_ = t;
            else a = mutate(a, t);
        }
        // An edit just before a saved tap may have left jump held.
        if (a.swift && t && ((trial_.path.back().mask & 1) || trial_.path.back().cps))
            a.swift = 0;
        trial_.path.push_back(a);
        return a;
    }

    bool retry() {
        if (attempt_ >= budget_) return false;
        ++attempt_;
        if (trial_.score > best_.score) {
            std::swap(best_, trial_);
            detour_.path.clear();
            forkIndex_ = swiftIndex_ = plateau_ = 0;
        } else {
            const bool sameEnd = trial_.score == best_.score && trial_.path.size() == best_.path.size();
            if (probe_ != Probe::Fork) {
                auto& parent = probe_ == Probe::Detour ? detour_ : best_;
                const Tick oldEnd = editEnd(parent), newEnd = editEnd(trial_);
                if (oldEnd <= newEnd + ticks(8) && newEnd <= oldEnd + ticks(8)) ++parent.repeats;
            }
            if (probe_ == Probe::Fork) {
                detour_.path.clear();
                // Keep the shorter route even while the main attempts reach
                // their usual dead end. An unchanged outcome gives no lead.
                if (!sameEnd && trial_.path.size() > cut_ + ticks(12)) {
                    std::swap(detour_, trial_);
                    detourMisses_ = 0;
                }
            } else if (probe_ == Probe::Detour) {
                // An edit that falls back into the exact original trap must
                // not displace a viable branch just because it lasted longer.
                if (!sameEnd && (trial_.score > detour_.score ||
                    (trial_.score == detour_.score && trial_.path.size() > detour_.path.size()))) {
                    std::swap(detour_, trial_);
                    detourMisses_ = 0;
                } else ++detourMisses_;
            }
            ++plateau_;
        }
        trial_.path.clear();
        trial_.score = worst;
        trial_.repeats = trial_.waveTicks = trial_.peak = idle_ = blocked_ = jumpUntil_ = 0;
        trial_.shipTicks = trial_.lastFlightEnd = 0;
        plan();
        return true;
    }
};

} // namespace dapath
