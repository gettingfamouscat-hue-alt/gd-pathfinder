#include "dapath/inputs.hpp"
#include "dapath/explorer.hpp"
#include "mod/plan_edges.hpp"
#include <cassert>
#include <iostream>

int main() try {
    using namespace dapath;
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
