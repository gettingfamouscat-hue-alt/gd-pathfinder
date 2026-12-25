#include "../dp/src/dp/natural.hpp"
#include <cassert>
#include <cstdio>
#include <vector>

int main() {
    using namespace natural;
    // Comfortable arcs have room to move. Prefer leaving a wall over
    // coasting on it, even though motion at the wall can be perfectly flat.
    assert(shipCost(.28, -2) == shipCost(.03, 1));
    assert(shipCost(.60, -4.8) == 0);
    assert(shipCost(.28, 2) < shipCost(1., 0.));
    assert(shipCost(.25, -1.5) < shipCost(.25, 6.4));
    assert(shipCost(.6, -4.) == shipCost(.6, 4.));
    assert(edgeCost(1, true, 1) > edgeCost(1, true, 22));
    assert(edgeCost(1, false, 22) > edgeCost(1, false, 48));
    assert(edgeCost(1, true, 48) == edgeCost(1, false, 48));
    assert(120 * shipCost(1., 0.) > 4 * edgeCost(1, false, 30));

    struct Body {
        double xAbs, y;
        int mode = 4, mini = 0, rev = 0, frame = 0;
        double bandFloor = 90, bandCeil = 390;
    } s{100, 240};
    struct Obstacle {
        double cx, cy, hw, hh;
        int type = 0, slope = 0, oneway = 0;
        double radius = 0;
    } floor{100, 205, 20, 15}, roof{100, 275, 20, 15};
    std::vector<Obstacle*> near;
    const auto open = flightWindow(s, near, 6, 1.3);
    assert(!open.tight && open.offset == 0);
    near = {&floor, &roof};
    const auto narrow = flightWindow(s, near, 6, 1.3);
    assert(narrow.tight && narrow.width == 28 && narrow.offset == 0);
    // Steering costs more than using available height, even when there is
    // very little room. A short correction remains legal in both cases.
    FlightWindow side{28, .90, true};
    assert(shipCost(narrow, 0, true, 30) > 50 * shipCost(side, 1, false, 30));
    assert(shipCost(narrow, 1, true, 1) > shipCost(narrow, 1, true, 30));
    assert(shipCost(open, 2, true, 32) > shipCost(open, 2, true, 90));
    assert(shipCost(open, 2, false, 1) == 0);
    assert(waveCost(open, true, 1) > waveCost(open, true, 32));
    assert(waveCost(open, true, 32) > waveCost(narrow, true, 1));
    assert(waveCost(open, false, 2) < waveCost(open, true, 2));
    // A broad diagonal in a tight channel should beat a series of tiny
    // alternating moves down its centre. The extremes still cost something.
    auto nearWall = narrow;
    nearWall.offset = .98;
    assert(waveCost(nearWall, false, 4) > waveCost(narrow, false, 4));
    assert(12 * waveCost(nearWall, false, 4) < waveCost(narrow, true, 4));
    assert(waveCost(narrow, true, 0) > waveCost(narrow, true, 8));

    struct Node { int mode, action, tight; float vy; };
    const Node keep{4, 1, 150, 5.f};
    assert(smootherFlight(Node{4, 1, 75, 5.f}, keep));
    assert(!smootherFlight(Node{4, 1, 150, 5.f}, keep));
    assert(!smootherFlight(Node{4, 0, 75, 5.f}, keep));
    assert(!smootherFlight(Node{4, 1, 75, 4.f}, keep));
    assert(!smootherFlight(Node{1, 1, 75, 5.f}, keep));
    assert(smootherFlight(Node{1, 0, 75, -3.f}, Node{1, 0, 120, -3.f}));
    assert(!smootherFlight(Node{1, 0, 75, -3.f}, Node{1, 0, 120, 3.f}));
    // Switch back to roomy timing as soon as the gap ends.
    s.xAbs = 150;
    assert(!flightWindow(s, near, 6, 1.3).tight);

    Obstacle ship{151, 180, 16, 42, 5}, wave{151, 320, 16, 42, 26};
    Body next = s;
    next.xAbs = 152;
    near = {&ship};
    assert(bypassCost(s, next, near) > 0);
    near.push_back(&wave);
    assert(!bypassCost(s, next, near));
    next.mode = 1;
    assert(!bypassCost(s, next, near));
    next.xAbs = 170;
    assert(!bypassCost(s, next, near));
    std::puts("Flight preference tests passed");
}
