#include "dapath/inputs.hpp"
#include "dapath/explorer.hpp"
#include "dapath/retries.hpp"
#include "dapath/finishes.hpp"
#include "mod/plan_edges.hpp"
#include "dapath.hpp"
#include <cassert>
#include <iostream>
#include <sstream>

static void substepChecks() {
    dapath::game::CommandStep step;
    int ticks = 0;
    for (bool half : {false, true, true, true, true, false})
        ticks += step.start(half);
    assert(ticks == 4);
    for (int offset = 1; offset < 1000; ++offset) {
        assert(step.start(true));
        const int first = step.releaseOffset(offset);
        assert(!step.start(true));
        if (offset < 500) assert(first == offset * 2);
        else {
            assert(first < 0);
            assert(step.releaseOffset(offset) == (offset - 500) * 2);
        }
        assert(step.start(false));
        assert(step.releaseOffset(offset) == offset);
    }
    assert(step.start(true));
    assert(step.start(false)); // A whole tick always starts a new frame.
}

static void swiftChecks() {
    using namespace dapath;
    gdr2::Replay r;
    InputClock clock;
    auto send = [&](auto input) { r.inputs.push_back(input); };
    clock.apply(5, 0, 0, 240, send, 1000);
    clock.apply(7, 0, 0, 240, send, 1);
    clock.apply(9, 0, 0, 240, send, 999);
    assert(!clock.held() && r.inputs.size() == 6);
    assert(r.inputs[0].down && !r.inputs[1].down && !r.inputs[1].subframe);
    assert(r.inputs[2].frame == 7 && r.inputs[3].frame == 7 && r.inputs[3].subframe == 1);
    assert(r.inputs[5].subframe == 999 && supportedTiming(r));
    assert(gdr2::decode(gdr2::encode(r)) == r);
    auto invalid = r;
    invalid.inputs[3].down = true;
    assert(!supportedTiming(invalid));
    invalid = r;
    invalid.inputs[3].frame = 8;
    assert(!supportedTiming(invalid));
    FinishChoices choices;
    auto original = r.inputs;
    choices.prepare(original, 30, 3);
    assert(choices.total() == 1);
    choices.take(original);
    assert(original == r.inputs);
    const std::vector<p1::InputCmd> plan{{5,true},{5,false,false,1}};
    std::ostringstream text;
    p1::writeInputLines(text, plan);
    assert(text.str() == "input=5,1\ninput=5,0,1\n");
    r.inputs.clear();
    addPlan(r, plan, 6, false, 2);
    assert(r.inputs.size() == 2 && r.inputs.back().subframe == 1 && supportedTiming(r));
}

static void orbChecks() {
    using namespace dapath;
    using retries::Tape;
    const Tape jump{{15,1,false,true},{40,1,false,false},{47,1,false,true},{58,1,false,false}};
    auto trials = retries::nearFailure(jump, 60, true);
    assert(trials.size() == 4);
    assert(trials[0] == Tape({jump.front(), jump.back()})); // hold through the orb
    assert(trials[1] == Tape({jump[0], jump[1]}));         // skip it
    assert(trials[2].back().frame == 47 && !trials[2].back().subframe);
    assert(trials[3].back().frame == 47 && trials[3].back().subframe == 1);
    assert(retries::nearFailure(jump, 60, false).size() == 2);
    assert(retries::nearFailure(jump, 600, true).empty());
    FinishChoices choices;
    Tape tape;
    choices.retry(jump, trials);
    for (const auto& trial : trials) {
        choices.take(tape);
        assert(tape == trial);
    }
    choices.take(tape);
    assert(!choices.available() && tape == jump);
    // Both players must remain held across a landing. No new edge on the ring.
    const Tape paired{{137,1,false,true},{137,1,true,true},
                      {224,1,false,false},{224,1,true,false},
                      {241,1,false,true},{241,1,true,true},
                      {327,1,false,false},{327,1,true,false}};
    auto two = retries::nearFailure(paired, 250, true);
    assert(two.size() == 3);
    assert(two.front() == Tape({paired[0],paired[1],paired[6],paired[7]}));
    for (const auto& route : two) {
        for (const auto& e : route) assert(!e.subframe);
        gdr2::Replay replay;
        replay.inputs = route;
        assert(gdr2::decode(gdr2::encode(replay)) == replay);
    }
    auto separate = paired;
    ++separate[3].frame;
    assert(retries::nearFailure(separate, 250, true).empty());
}

int main() try {
    using namespace dapath;
    substepChecks();
    swiftChecks();
    orbChecks();
    for (unsigned hz : {240, 360, 6000, 20000}) {
        gdr2::Replay r;
        r.framerate = hz;
        r.duration = 1;
        InputClock clock;
        for (unsigned i = 0; i < hz; ++i) {
            clock.apply(i, 0, 10000, hz, [&](auto e) { r.inputs.push_back(e); });
        }
        assert(clock.held() == 0);
        assert(r.inputs.size() == 20000);
        for (std::size_t i = 0; i < r.inputs.size(); ++i) {
            const auto& e = r.inputs[i];
            assert(e.button == 1 && !e.player2 && e.down == (i % 2 == 0));
            assert(e.frame < hz);
            if (hz == 20000) assert(e.frame == i);
        }
        assert(gdr2::decode(gdr2::encode(r)) == r);
    }
    gdr2::Replay route;
    route.platformer = true;
    InputClock clock;
    auto collect = [&](auto e) { route.inputs.push_back(e); };
    clock.apply(0, 1 | 4 | 8 | 16, 0, 240, collect);
    clock.apply(1, 1 | 4 | 8 | 16, 0, 240, collect);
    assert(route.inputs.size() == 4);
    clock.apply(2, 1 | 2 | 32, 0, 240, collect);
    assert(route.inputs.size() == 9);
    assert(route.inputs[4].button == 3 && !route.inputs[4].down);
    assert(route.inputs[7].button == 3 && route.inputs[7].player2 && route.inputs[7].down);
    clock.apply(3, 1, 10000, 240, collect);
    assert(clock.held() == 1);
    assert(route.inputs.size() == 9 + 2 + 82);
    assert(gdr2::decode(gdr2::encode(route)) == route);

    std::vector<p1::InputCmd> plan{{0,true},{2,false},{2,true},{3,true,true},{5,false},{9,false,true}};
    gdr2::Replay a, b;
    addPlan(a, plan, 5, true, plan.size());
    addPlan(b, plan, 20, false, 4);
    assert(a.inputs.size() == 4 && a.inputs.back().player2);
    assert(b.inputs.size() == 3 && b.inputs.back().down);
    assert(gdr2::decode(gdr2::encode(a)) == a);
    assert(safeStem("../NUL?/<>", 999) == "DaPath-NUL-999");

    // A mock counter gate fails at the 240th step until the requested
    // 10,000 presses have arrived. No hint about the gate goes to Explorer.
    Explorer explorer(false, false, 10000, 50);
    gdr2::Replay solved;
    for (;;) {
        InputClock inputs;
        solved.inputs.clear();
        unsigned presses = 0;
        for (unsigned tick = 0; tick < 240; ++tick) {
            auto command = explorer.next(tick * 1.3f, 105, 320, 105, true);
            inputs.apply(tick, command.mask, command.cps, 240, [&](auto e) {
                presses += e.down;
                solved.inputs.push_back(e);
            });
        }
        if (presses == 10000) break;
        if (!explorer.retry()) throw std::runtime_error("Counter search failed");
    }
    unsigned verified = 0;
    const auto decoded = gdr2::decode(gdr2::encode(solved));
    for (const auto& e : decoded.inputs) verified += e.down;
    assert(verified == 10000 && explorer.attempts() > 1);
    std::cout << "Input scheduling and replay conversion passed.\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
