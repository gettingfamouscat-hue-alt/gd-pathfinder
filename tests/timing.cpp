#include <dapath/timing.hpp>
#include <cassert>
#include <limits>

using namespace dapath::timing;

int main() {
    assert(frameRate(1. / 360, 60, 0) == 360.);
    assert(frameRate(1. / 60, 60, 144) == 144.);
    assert(frameRate(0., 165, 0) == 165.);
    assert(frameRate(std::numeric_limits<double>::quiet_NaN(), 0., 0) == 60.);
    assert(physicsRate(144, Physics::Game, 480, 0) == 480);
    assert(physicsRate(144, Physics::Game, 240, 360) == 360);
    assert(physicsRate(144, Physics::Game, 0, 1) == 240);
    assert(physicsRate(144, Physics::Cbf22, 240, 0) == 288);
    assert(physicsRate(240, Physics::Cbf22, 240, 0) == 240);
    assert(physicsRate(360, Physics::Cbf22, 240, 0) == 360);
    assert(physicsRate(144, Physics::Cbf21, 240, 0) == 576);
    Profile p{144., 240};
    assert(p.trialDelta() == 1.f / 144.f && p.replayRate(true) == 144 && !p.replayRate(false));
    const auto key = p.key();
    p.cbs = true;
    assert(key != p.key());
    p.cbs = false;
    p.cbf = true;
    assert(key != p.key() && !p.live());
    p.physics = Physics::Cbf22;
    assert(p.live() && !p.trialDelta() && !p.replayRate(true));
}
