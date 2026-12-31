#include "dapath/progress.hpp"
#include <cassert>
#include <limits>

int main() {
    dapath::PathProgress p;
    assert(p.tenths() == 0);
    p.record(.5);
    assert(p.tenths() == 25);
    p.record(1.);
    p.record(0.);
    assert(p.tenths() == 50);

    p.plan(.8);
    assert(p.tenths() == 410);
    p.plan(.1);
    p.check(.2);
    assert(p.tenths() == 508);
    for (int i = 0; i < 100; ++i) {
        p.record(1.);
        p.plan(.7);
        p.check(.1);
    }
    assert(p.tenths() == 508);
    p.plan(std::numeric_limits<double>::infinity());
    p.check(std::numeric_limits<double>::quiet_NaN());
    p.check(-1.);
    assert(p.tenths() == 508);

    p.plan(1.);
    p.check(0.);
    assert(p.tenths() == 598);
    p.check(1.5);
    p.check(0.);
    assert(p.tenths() == 990);

    using namespace std::chrono_literals;
    const auto now = dapath::PathProgress::Clock::now();
    assert(!p.showingClear(now));
    p.finish(now);
    p.finish(now + 1s);
    p.plan(0.);
    assert(p.tenths() == 1000);
    assert(p.showingClear(now + 1s));
    assert(!p.showingClear(now + 2s));

    p = {};
    assert(!p.showingClear(now));
    assert(p.tenths() == 0);
    p.check(.5); // A resumed route can go straight to verification.
    assert(p.tenths() == 520);
    p.plan(1.);
    assert(p.tenths() == 745);
    p.check(.2);
    assert(p.tenths() == 745);
}
