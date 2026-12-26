#include <dapath/explorer.hpp>
#include <dapath/finishes.hpp>
#include <dapath/inputs.hpp>
#include <dapath/flight_edits.hpp>
#include "../dp/src/dp/natural.hpp"

#include <cstdio>
#include <cstdlib>
#include <sstream>

using dapath::Action;
using dapath::Explorer;

static void check(bool ok, char const* what) {
    if (!ok) {
        std::fprintf(stderr, "Explorer test failed: %s\n", what);
        std::exit(1);
    }
}

static void limits() {
    Explorer e(false, false, 50, 3);
    for (unsigned attempt = 1; attempt <= 3; ++attempt) {
        check(e.tick() == 0 && e.attempts() == attempt, "attempt counter");
        check(e.attemptsLeft() == 3 - attempt, "comparison budget");
        for (unsigned t = 0; t != 20; ++t) {
            auto a = e.next(float(t), 0, 50, 0, true);
            check(a.mask <= 1 && a.cps <= 50 && e.tick() == t + 1, "P1 classic constraints");
        }
        check(e.retry() == (attempt != 3), "attempt budget");
    }
    check(e.tick() == 20 && e.attempts() == 3 && !e.retry(), "last run retained");
    Explorer zero(true, true, -1, 0);
    check(!zero.retry(), "zero budget means one attempt");
}

static void waveEdits() {
    using namespace dapath::flight;
    Tape source;
    std::ostringstream rows;
    rows << "tick,x,y,vy,mode,grounded,dual,y2,vy2,flip2,act,flip,frame,rotspent,rotchan,rotrev,dead,key\n";
    for (unsigned i = 0; i < 200; ++i) {
        const bool press = (i % 2 == 0);
        source.push_back({i, 1, false, press});
        rows << i+1 << ',' << i << ',' << (press ? 200 : 202)
             << ",0,4,0,0,0,0,0," << press << ",0,0,0,0,0,0,0\n";
    }
    std::istringstream trace(rows.str());
    const auto options = candidates(source, trace, 0);
    check(options.size() == 2, "try full and local wave smoothing");
    for (auto const& tape : options) {
        check(tape.size() < source.size(), "fewer wave inputs");
        std::size_t j = 0;
        int balance = 0;
        bool held = false;
        for (unsigned i = 0; i < source.size(); ++i) {
            if (j < tape.size() && tape[j].frame == i) held = tape[j++].down;
            balance += int(held) - int(source[i].down);
            check(std::abs(balance) <= 1, "stay within two wave steps");
            if (i == 95 || i == 191 || i == 199)
                check(!balance && held == source[i].down, "rejoin at the same height and direction");
        }
    }
    std::istringstream tooShort(rows.str()), dual(rows.str()), bad("tick,x,y,vy,mode,\n2,0,0");
    check(candidates(source, tooShort, 250).empty(), "ignore early partials");
    check(candidates(source, bad, 0).empty(), "ignore truncated trace");
    source.back().player2 = true;
    check(candidates(source, dual, 0).empty(), "protect second player");
}

static void shipGlides() {
    using namespace dapath::flight;
    const Tape source{{1,1,false,true}, {6,1,false,false},
                      {32,1,false,true}, {64,1,false,false},
                      {137,1,false,true}, {161,1,false,false},
                      {178,1,false,true}, {198,1,false,false}};
    std::ostringstream rows;
    rows << "tick,x,y,vy,mode,grounded,dual,y2,vy2,flip2,act,flip,frame,rotspent,rotchan,rotrev,dead,key\n";
    for (unsigned i = 0; i < 210; ++i) {
        bool held = (i > 1 && i <= 6) || (i > 32 && i <= 64)
            || (i > 137 && i <= 161) || (i > 178 && i <= 198);
        rows << i + 1 << ',' << i << ",220,1," << (i >= 18 && i < 170)
             << ",0,0,0,0,0," << held << ",0,0,0,0,0,0,0\n";
    }
    std::istringstream trace(rows.str());
    auto options = candidates(source, trace, 0);
    auto expected = source;
    expected.erase(expected.begin() + 4, expected.begin() + 6);
    check(options.size() == 1 && options.front() == expected, "glide only through the ship exit");
    std::istringstream mismatched(rows.str());
    auto late = source;
    ++late[4].frame;
    check(candidates(late, mismatched, 0).empty(), "reject a stale trace one tick out of sync");
    dapath::FinishChoices choices;
    auto test = source;
    choices.prepare(test, 210, 3, std::move(options));
    choices.take(test);
    check(test == expected, "try coasting first");
    choices.take(test);
    check(test == source, "keep original if the glide clips a gate");
    Buttons ship(210, 0);
    std::fill(ship.begin() + 18, ship.begin() + 151, 1);
    std::vector<Tape> protectedTapes;
    tryGlides(source, ship, protectedTapes);
    check(protectedTapes.empty(), "do not remove a press spanning the next portal");

    const Tape wide{{1,1,false,true}, {6,1,false,false},
                    {1118,1,false,true}, {1218,1,false,false}};
    Buttons arc(1362, 1);
    tryGlides(wide, arc, protectedTapes);
    check(protectedTapes.size() == 1 && protectedTapes.front() == Tape(wide.begin(), wide.begin() + 2),
          "test a full lift followed by a glide before the exit");
    protectedTapes.clear();
    arc.resize(1500, 1);
    tryGlides(wide, arc, protectedTapes);
    check(protectedTapes.empty(), "leave steering far from the exit alone");
}

static void finalists() {
    using Tape = std::vector<dapath::gdr2::Input>;
    dapath::FinishChoices choices;
    const Tape raw{{2, 1, false, true}, {4, 1, false, false},
                   {6, 1, false, true}, {10, 1, false, false},
                   {20, 1, true, true}, {27, 1, true, false}};
    auto current = raw;
    choices.prepare(current, 100, 8);
    check(choices.total() == 4, "three distinct alternatives and the original");
    std::uint64_t previous = 0;
    while (choices.available()) {
        choices.take(current);
        auto cost = choices.roughness(current);
        check(cost >= previous, "try smoother routes first");
        previous = cost;
        dapath::gdr2::Replay replay;
        replay.inputs = current;
        check(dapath::gdr2::decode(dapath::gdr2::encode(replay)) == replay, "dual replay order");
        if (choices.available()) check(current != raw, "distinct from opening route");
    }
    check(current == raw, "original survives failed alternatives");
    choices.prepare(current, 100, 1);
    check(choices.total() == 2, "only one attempt left");
    choices.take(current);
    check(choices.roughness(current) < choices.roughness(raw), "first verified candidate improves");

    current = raw;
    choices.prepare(current, 100, 0);
    check(choices.total() == 1, "no bonus attempt when budget exhausted");
    choices.take(current);
    check(current == raw, "still verify original at budget");

    current = {{0, 3, false, true}, {25, 1, false, true}, {43, 1, false, false}};
    choices.prepare(current, 100, 8);
    check(choices.total() == 1, "no edits to ordinary holds");
    current = {{0, 3, false, true}, {1, 3, false, false}, {1, 2, false, true}};
    choices.prepare(current, 100, 8);
    choices.take(current);
    check(current == Tape{{1, 2, false, true}}, "remove brief platformer reversal");

    current = {{35, 1, false, true}, {36, 1, false, false}};
    choices.prepare(current, 100, 3);
    check(choices.total() == 3, "try removing and lengthening a single tap");
    while (choices.available()) {
        choices.take(current);
        if (current.size() == 2 && current[0].frame == 35 && current[1].frame == 36) break;
    }
    check(!choices.available() && current.size() == 2 && current[1].frame == 36,
          "only the original can pass a single-tick gate");
}

// Failing a timing gate always kills the simulated player a few steps
// later. The planner receives no gate locations or other hints.
static void timing() {
    Explorer e(false, false, 0, 1500);
    do {
        bool alive = true;
        bool hit = true;
        for (int t = 0; t < 345 && alive; ++t) {
            auto a = e.next(float(t), 0, 305, 0, true);
            check(a.cps == 0 && a.mask <= 1, "bursts disabled");
            if (t == 88 || t == 198 || t == 298) hit = a.mask == 0;
            if (t == 89 || t == 199 || t == 299) hit = hit && a.mask == 1;
            if (t == 90 || t == 200 || t == 300) hit = hit && a.mask == 0;
            if (t == 107 || t == 211 || t == 336) alive = hit;
        }
        if (alive) return;
    } while (e.retry());
    check(false, "multiple single tick windows");
}

static void swiftClicks() {
    auto exercise = [](bool platformer, bool twoPlayer, int rate, bool enabled) {
        Explorer e(platformer, twoPlayer, rate, 64, enabled);
        bool instant = false, shortest = false, intermediate = false;
        do {
            Action previous{};
            int taps = 0;
            for (int t = 0; t < 80; ++t) {
                auto a = e.next(float(t), 0, 500, 0, false);
                if (a.swift) {
                    check(enabled && e.attempts() > 6, "swift only after ordinary steering fails");
                    check(!(previous.mask & 1) && !(a.mask & 1) && !a.cps,
                          "swift starts and finishes released without a burst");
                    check(a.swift <= 1000 && ++taps == 1, "single local swift");
                    if (a.swift == 1000) instant = true;
                    else if (a.swift == 1) shortest = true;
                    else intermediate = true;
                }
                previous = a;
            }
        } while (e.retry());
        check(instant == enabled, "plain same-tick swift");
        const bool split = enabled && !platformer && !twoPlayer;
        check(shortest == split && intermediate == split, "thousandth and intermediate release offsets");
    };
    exercise(false, false, 0, true);
    exercise(false, false, 10000, true);
    exercise(false, false, 10000, false);
    exercise(false, true, 0, true);
    exercise(true, false, 0, true);

    // The first jump clears one obstacle, but the hold is too long for
    // the next. Shortening it should not restore the hold a tick later.
    Explorer edge(false, false, 0, 32);
    for (int t = 0; t < 90; ++t) edge.next(float(t), 0, 500, 0, true);
    check(edge.retry(), "hold for the first obstacle");
    bool found = false;
    do {
        bool shortened = false;
        for (int t = 0; t < 120; ++t) {
            const auto a = edge.next(float(t), 0, 500, 0, true);
            if (t == 50 && a.swift == 1) shortened = true;
            if (shortened) check(!(a.mask & 1) && (!a.swift || t == 50), "replace the entire hold");
        }
        found = shortened;
    } while (!found && edge.retry());
    check(found, "shorten a recent press at its original tick");

    Explorer reused(false, false, 0, 32);
    do {
        for (int t = 0; t < 79; ++t) reused.next(float(t), 0, 500, 0, true);
        if (!reused.next(79, 0, 500, 0, true).swift) continue;
        for (int t = 80; t < 119; ++t) reused.next(float(t), 0, 500, 0, true);
        check(reused.retry(), "save a successful swift in the next prefix");
        for (int t = 0; t < 79; ++t) reused.next(float(t), 0, 500, 0, true);
        const auto a = reused.next(79, 0, 500, 0, true);
        check((a.mask & 1) && !a.swift, "a new hold replaces a saved swift");
        return;
    } while (reused.retry());
    check(false, "probe a swift at the last collision tick");
}

static void clearance() {
    struct Block {
        int type;
        double cx, cy, hw, hh, radius = 0;
        bool slope = false, oneway = false;
    } tile{0, 0, 15, 15, 15}, next{0, 30, 15, 15, 15}, spike{2, 29, 45, 3, 6};
    struct Cube {
        double xAbs, y;
        int mode = 0, frame = 0;
        bool grounded = true, flip = false, rev = false;
    } cube{29, 45};
    std::vector<Block*> floor{&tile};
    check(natural::footingCost(cube, floor, 15) > 0, "avoid takeoff at final pixel");
    floor.push_back(&next);
    check(natural::footingCost(cube, floor, 15) == 0, "adjacent platforms share support");
    std::vector<Block*> hazard{&spike};
    const int late = natural::clearanceCost(cube, hazard, 15);
    cube.y += 60;
    check(natural::clearanceCost(cube, hazard, 15) < late, "prefer room over spikes");
    check(natural::edgeCost(0, true, 0) > natural::edgeCost(0, true, 20), "prefer longer holds");
}

static void openJump() {
    Explorer e(false, false, 10000, 3);
    for (int t = 0; t < 120; ++t) e.next(float(t), 0, 400, 0, true);
    check(e.retry(), "first obstacle");
    int first = -1, held = 0;
    for (int t = 0; t < 120; ++t) {
        Action a = e.next(float(t), 0, 400, 0, true);
        check(!a.cps, "no burst on first jump");
        if (a.mask == 1) {
            if (first < 0) first = t;
            ++held;
        }
    }
    check(first >= 64 && first <= 88 && held >= 18, "early ordinary jump before single ticks");
}

static void burst() {
    Explorer e(false, false, 99999, 20);
    do {
        int clicks = 0;
        for (int t = 0; t < 240; ++t) {
            auto a = e.next(float(t), 0, 500, 0, false);
            check(a.cps <= 10000, "burst rate clamped");
            clicks += a.cps;
        }
        if (clicks == 240 * 10000) return;
    } while (e.retry());
    check(false, "sustained 10,000 CPS probe");
}

static void burstWindow() {
    Explorer e(false, false, 7200, 20);
    // Simulate ordinary retries hitting the same wall. The open approach
    // stays quiet and the first burst uses the configured rate immediately.
    for (int attempt = 0; attempt < 6; ++attempt) {
        for (int t = 0; t < 340; ++t)
            check(!e.next(float(t), 0, 800, 0, false).cps, "ordinary probes before escalation");
        check(e.retry(), "repeated wall");
    }
    dapath::InputClock clock;
    int presses = 0;
    for (int t = 0; t < 500; ++t) {
        auto a = e.next(float(t), 0, 800, 0, false);
        const bool inside = t >= 316 && t < 346;
        check(a.cps == (inside ? 7200 : 0), "localized full-speed burst");
        clock.apply(t, a.mask, a.cps, 240, [&](const auto& edge) { presses += edge.down; });
        check(clock.held() == (inside && t % 2 == 0), "wave changes direction each tick");
    }
    check(presses == 900, "movement never adds counter presses");
    check(e.retry(), "second obstacle");
    for (int t = 0; t < 700; ++t) {
        auto a = e.next(float(t), 0, 800, 0, false);
        if (t >= 346) check(!a.cps, "no burst after the constriction");
    }

    // Failed edits far before the longest surviving path are not evidence
    // that its final obstacle requires spam.
    Explorer varied(false, false, 10000, 12);
    for (int t = 0; t < 400; ++t) varied.next(float(t), 0, 800, 0, false);
    for (int i = 0; i < 9; ++i) {
        check(varied.retry(), "early failure retry");
        const int end = i == 8 ? 400 : 310 - i * 15;
        for (int t = 0; t < end; ++t)
            check(!varied.next(float(t), 0, 800, 0, false).cps, "unrelated failures stay quiet");
    }
}

static void rateOverrides() {
    for (unsigned hz : {120u, 240u, 360u, 480u, 20000u}) {
        const auto ticks = [hz](unsigned n) { return (n * hz + 120) / 240; };
        Explorer e(false, false, 240, 10, true, hz);
        for (int attempt = 1; attempt <= 8; ++attempt) {
            for (unsigned t = 0; t < hz; ++t) {
                const auto a = e.next(float(t), 0, 800, 0, false);
                if (attempt == 2) {
                    const unsigned start = hz - ticks(40);
                    check(bool(a.mask) == (t >= start && t < start + ticks(22)), "scaled jump window");
                }
                if (attempt == 7) {
                    check(a.cps == (t >= hz - ticks(24) ? 240 : 0), "scaled burst window");
                    if (hz > 240) check(!a.mask, "input clock controls sub-TPS bursts");
                }
                if (attempt == 8) check(bool(a.mask) == (t + 1 == hz), "single real tick adjustment");
            }
            check(e.retry(), "retry at custom TPS");
        }

        Explorer wave(false, false, 0, 8, false, hz);
        for (int attempt = 1; attempt <= 7; ++attempt) {
            for (unsigned t = 0; t < hz; ++t) {
                const auto a = wave.next(float(t), 0, 800, 0, false, true);
                const unsigned start = hz - ticks(24);
                if (attempt == 2) check(bool(a.mask) == (t >= start), "scaled wave lift");
                if (attempt == 7) check(bool(a.mask) == (t >= start && (t - start) % 2 == 0),
                                        "wave can still reverse every physics tick");
            }
            check(wave.retry(), "retry wave at custom TPS");
        }

        Explorer ship(false, false, 0, 3, false, hz);
        for (unsigned t = 0; t < hz; ++t) ship.next(float(t), 0, 800, 0, false, false, true);
        check(ship.retry(), "retry ship at custom TPS");
        for (unsigned t = 0; t < hz; ++t) {
            const auto a = ship.next(float(t), 0, 800, 0, false, false, true);
            const unsigned start = hz - ticks(44);
            check(bool(a.mask) == (t >= start && t < start + ticks(42)), "scaled ship lift");
        }
    }
}

static void shipSteering() {
    Explorer open(false, false, 10000, 8);
    auto step = [&](int t, bool ship) {
        const auto a = open.next(float(t), 0, 800, 0, false, false, ship);
        check(!a.cps, "ship steers without burst clicks");
        return bool(a.mask & 1);
    };
    for (int t = 0; t < 340; ++t)
        check(!step(t, t >= 270), "no clicks when coasting works");
    check(open.retry(), "first ship obstacle");
    for (int t = 0; t < 380; ++t)
        check(step(t, t >= 270) == (t >= 296 && t < 338), "one broad lift");
    check(open.retry(), "second ship obstacle");
    for (int t = 0; t < 500; ++t)
        check(step(t, t >= 270) == (t >= 296 && t < 354), "adjust release instead of tapping");

    Explorer tight(false, false, 10000, 16);
    bool singleTick = false;
    for (int attempt = 1; attempt < 15; ++attempt) {
        int held = 0;
        for (int t = 0; t < 80; ++t) {
            auto a = tight.next(float(t), 0, 800, 0, false, false, t >= 60);
            check(!a.cps, "try ship movement before counter presses");
            if (a.mask & 1) ++held;
            if (t == 79 && held == 1 && a.mask == 1) singleTick = true;
        }
        check(tight.retry(), "retry ship obstacle");
    }
    check(singleTick, "keep single-tick ship corrections");
    for (int t = 0; t < 100; ++t) {
        const bool ship = t >= 60 && t < 77;
        auto a = tight.next(float(t), 0, 800, 0, false, false, ship);
        check(a.cps == (ship ? 10000 : 0), "counter gate stops at ship exit");
    }
}

static void waveSteering() {
    Explorer open(false, false, 10000, 12);
    for (int t = 0; t < 340; ++t) open.next(float(t), 0, 800, 0, false, t >= 300);
    check(open.retry(), "retry wave obstacle");
    int presses = 0;
    bool down = false;
    for (int t = 0; t < 700; ++t) {
        auto a = open.next(float(t), 0, 800, 0, false, t >= 300 && t < 342);
        if (!down && (a.mask & 1)) ++presses;
        down = (a.mask & 1) != 0;
        check(!a.cps && (down == (t >= 316 && t < 342)), "one hold until wave exit");
    }
    check(presses == 1, "no wave spam on open route");

    // Each new failure at the same point increases the steering frequency
    // only after ordinary holds have failed. Even the one-tick zigzag uses
    // only the physics inputs needed for motion.
    Explorer narrow(false, false, 10000, 15);
    for (int expected : {0, 1, 1, 1, 2, 6, 24}) {
        int changes = 0;
        down = false;
        for (int t = 0; t < 340; ++t) {
            auto a = narrow.next(float(t), 0, 800, 0, false, t >= 316);
            check(!a.cps && (t >= 316 || !a.mask), "no extra presses for wave movement");
            if (down != bool(a.mask & 1)) ++changes;
            down = (a.mask & 1) != 0;
        }
        check(changes == expected, "wave steering escalation");
        check(narrow.retry(), "retry narrow wave");
    }
    for (int t = 0; t < 340; ++t) narrow.next(float(t), 0, 800, 0, false, t >= 316);
    check(narrow.retry(), "counter gate probe");
    for (int t = 0; t < 347; ++t) {
        auto a = narrow.next(float(t), 0, 800, 0, false, t >= 316 && t < 343);
        check(a.cps == (t >= 316 && t < 343 ? 10000 : 0), "counter gate stops at portal");
    }
    check(narrow.retry(), "retry after wave exit");
    for (int t = 0; t < 550; ++t) {
        auto a = narrow.next(float(t), 0, 800, 0, false, t >= 316 && t < 343);
        if (t >= 343) check(!a.cps, "no burst extension through portal");
    }
}

static void players() {
    Explorer e(false, true, 10000, 20);
    do {
        Action a;
        for (int t = 0; t < 32; ++t) {
            a = e.next(float(t), 0, 80, 0, false);
            check(!(a.mask & ~9), "classic excludes movement");
            if (a.mask == 8) return;
        }
    } while (e.retry());
    check(false, "independent P2 jump");
}

static void platform() {
    // A blocked run must cause a jump even on the first try.
    Explorer e(true, true, 0, 10);
    for (int i = 0; i < 20; ++i) {
        auto a = e.next(20, 0, -50, 0, true);
        check((a.mask & 54) == 18, "both travel left");
        if (a.mask == 27) return;
    }
    check(false, "jump when blocked");
}

static void exploration() {
    Explorer e(true, true, 1500, 200);
    bool changedDirection = false;
    do {
        while (!e.stalled() && e.tick() < 1500) {
            auto a = e.next(0, 0, 500, 0, true);
            check((a.mask & 6) != 6 && (a.mask & 48) != 48, "no contradictory directions");
            check(a.mask < 64 && a.cps <= 1500, "limited actions");
            if (a.mask & 18) changedDirection = true;
        }
        check(e.stalled(), "stationary platformer stalls");
    } while (e.retry());
    check(changedDirection, "can backtrack to find a detour");
}

// The shortcut gives the highest score until two earlier obstacles on
// the slower route have both been solved. Ordinary retries at its dead end
// cannot influence the fork. No hidden state is supplied to the planner.
static void shortcut(bool platformer) {
    Explorer e(platformer, false, 10000, 90);
    bool sawTrap = false, sawFirst = false, sawSecond = false;
    do {
        bool detour = false, jumped = false, alive = true;
        for (int t = 0; t <= 950 && alive; ++t) {
            // In platformer mode the side passage initially leads away
            // from the goal. The closest point stays at the fork.
            float x = platformer && detour && t < 660 ? float(640 - t) : float(t);
            auto a = e.next(x, 0, 1000, 0, true);
            if (t == 320) detour = (a.mask & (platformer ? 2 : 1)) != 0;
            if (t == 800 && !detour) {
                sawTrap = true;
                alive = false;
            }
            if (!detour) continue;
            if (t == 451 || t == 621) jumped = (a.mask & 1) && !a.cps;
            if (t == 489 || t == 659) {
                alive = jumped;
                if (!alive && t == 489) sawFirst = true;
                if (!alive && t == 659) sawSecond = true;
            }
        }
        if (alive) {
            check(sawTrap && sawFirst && sawSecond, "retained progress on shorter branch");
            return;
        }
    } while (e.retry());
    check(false, platformer ? "direction detour around shortcut" : "jump detour around shortcut");
}

int main() {
    limits();
    waveEdits();
    shipGlides();
    finalists();
    timing();
    swiftClicks();
    clearance();
    openJump();
    burst();
    burstWindow();
    rateOverrides();
    shipSteering();
    waveSteering();
    players();
    platform();
    exploration();
    shortcut(false);
    shortcut(true);
    std::puts("Explorer tests passed");
}
