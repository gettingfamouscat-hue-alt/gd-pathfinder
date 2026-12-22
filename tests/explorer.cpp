#include <dapath/explorer.hpp>
#include <dapath/finishes.hpp>
#include <dapath/inputs.hpp>
#include <dapath/wave.hpp>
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
    using namespace dapath::wave;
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
    finalists();
    timing();
    clearance();
    openJump();
    burst();
    burstWindow();
    waveSteering();
    players();
    platform();
    exploration();
    shortcut(false);
    shortcut(true);
    std::puts("Explorer tests passed");
}
