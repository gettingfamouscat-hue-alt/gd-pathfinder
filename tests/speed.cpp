#include <dapath/speed.hpp>

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

using namespace std::chrono_literals;
using dapath::SolvePacer;

static void check(bool ok, const char* label) {
    if (!ok) {
        std::fprintf(stderr, "Pacing test failed: %s\n", label);
        std::exit(1);
    }
}

int main() {
    using Clock = SolvePacer::Clock;
    const Clock::time_point start{};
    for (int rate : {60, 144, 165, 240, 360, 720, 1000}) {
        for (int hz : {20, 30, 60, 144, 165, 240, 360, 1000}) {
            SolvePacer p;
            check(p.frame(start, rate) == 1, "first update");
            int calls = 0;
            for (int i = 1; i <= hz; ++i)
                calls += p.frame(start + (Clock::duration(1s) * i) / hz, rate);
            check(calls == 15 * rate, "one second at 15x");
        }
    }
    SolvePacer p;
    p.frame(start, 60);
    check(p.frame(start + 1ms, 60) == 0, "fractional frame");
    check(p.frame(start + 2ms, 60) == 1, "fractional time carried");
    check(p.frame(start + 10s, 60) == 45, "classic lag cap");
    check(p.frame(start + 10s, 60) == 0, "no remaining whole steps");
    check(p.frame(start + 11s, 240) == 1, "mode change");
    check(p.frame(start + 20s, 240) == 180, "burst lag cap");
    p.reset();
    check(p.frame(start + 30s, 240) == 1, "resume after pause");
    std::puts("Solve pacing tests passed");
}
