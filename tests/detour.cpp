#include <dapath/detour.hpp>
#include <dapath/main_route.hpp>

#include <cassert>
#include <cstdio>
#include <optional>
#include <vector>

namespace {
struct Row { double x, y; int mode; };
struct Portal { double x; int mode; };
using Portals = std::vector<Portal>;

// One world unit per tick makes the recorded lane and its timing unambiguous.
std::optional<Row> straight(long long t) {
    return Row{double(t), 105, 0};
}

void missedPortals() {
    dapath::Detours search;
    // The matching portal at 500 cancels the earlier miss. The stacked
    // portals at 800 and 820 count as one decision.
    Portals portals{{300, 4}, {500, 0}, {800, 1}, {820, 2}, {1010, 4}, {1300, 3}};
    auto next = [&](long long death) { return search.next(death, 0, portals, straight, false); };
    auto pair = next(2000);
    assert(pair && pair->portals() && pair->gates.size() == 2);
    assert(pair->anchor == 799 - 240 && pair->wallX == 1998);
    assert(pair->gates[0].mode == 1 && pair->gates[0].left == 845);
    assert(pair->gates[1].mode == 4 && pair->gates[1].right == 1075);
    assert(!pair->crossed(1087) && pair->crossed(1088));

    // Merely inspecting a proposal must not consume it. Retrying a nearby
    // death first drops the optional second portal, then switches to lanes.
    assert(next(2000)->gates.size() == 2);
    search.remember(*pair);
    auto single = next(2006);
    assert(single && single->gates.size() == 1 && single->gates.front().mode == 1);
    search.remember(*single);
    auto lane = next(2000);
    assert(lane && !lane->portals());
    search.clear();
    assert(next(2000)->gates.size() == 2);
}

void recentMiss() {
    dapath::Detours search;
    auto row = [](long long t) -> std::optional<Row> {
        return Row{double(t), 105, t < 1200 ? 1 : 0};
    };
    // A single recent miss is speculative until progress stalls. A portal
    // from before the last real mode change cannot justify a second gate.
    Portals portals{{600, 4}, {1500, 2}};
    auto first = search.next(1700, 0, portals, row, false);
    auto repeat = search.next(1700, 0, portals, row, true);
    assert(first && !first->portals());
    assert(repeat && repeat->gates.size() == 1 && repeat->gates.front().mode == 2);
}

void laneSweep() {
    dapath::Detours search;
    for (int lookback : {300, 540, 960, 1800, 3300, 144, 72}) {
        auto route = search.next(4000, 0, Portals{}, straight, true);
        assert(route && !route->portals() && route->gates.size() == 1);
        const auto& gate = route->gates.front();
        assert(gate.mode == -1 && gate.low == 83 && gate.high == 127);
        assert(gate.left == 4000 - lookback - 6 && gate.right == gate.left + 12);
        assert(route->anchor >= 2 && route->anchor < gate.left);
        search.remember(*route);
    }
    // Small changes in death timing must not restart the same failed sweep.
    assert(!search.next(4005, 0, Portals{}, straight, true));
    search.clear();
    auto fresh = search.next(4000, 0, Portals{}, straight, true);
    assert(fresh && fresh->gates.front().left == 3694);
}

void pinnedPrefix() {
    dapath::Detours search;
    auto row = [](long long t) {
        assert(t >= 1100 && t <= 1598);
        return straight(t);
    };
    auto portal = search.next(1600, 1100, Portals{{700, 1}, {1200, 4}}, row, true);
    assert(portal && portal->anchor == 1100 && portal->gates.front().mode == 4);
    auto lane = search.next(1600, 1100, Portals{}, row, true);
    assert(lane && lane->anchor == 1100 && lane->gates.front().left == 1294);
    assert(!search.next(1600, 1550, Portals{}, row, true));
}

void discontinuities() {
    dapath::Detours search;
    for (int offset : {40, -100, 0}) {
        // Reverse movement, a forward teleport, and missing rows all split
        // the trace. Only the continuous tail may supply an anchor or gate.
        auto row = [offset](long long t) -> std::optional<Row> {
            if (!offset && t == 1799) return {};
            return Row{double(t + (t < 1800 ? offset : 0)), 105, 0};
        };
        auto route = search.next(2000, 0, Portals{{1600, 1}}, row, true);
        assert(route && !route->portals() && route->anchor == 1800);
        assert(route->gates.front().left == 1850);
        assert(!search.next(1880, 0, Portals{}, row, true));
    }
}
} // namespace

static void mainRoute() {
    using dapath::MainRoute;
    using dapath::RouteObject;
    const auto route = MainRoute::build({
        {6, 1200, 105, 34, 86}, {5, 600, 195, 34, 86}
    });
    assert(route.rules().size() == 2);
    assert(!route.violation(600, 602, 105, 0)); // late contact is still possible
    assert(route.violation(647, 649, 105, 0));
    assert(!route.violation(647, 649, 170, 1));
    assert(route.violation(1246, 1248, 105, 1));
    assert(!route.violation(1246, 1248, 105, 0));
    assert(!route.violation(640, 810, 105, 0)); // teleport
    assert(!route.violation(650, 647, 105, 0)); // reverse
    for (int i = 0; i < 100; ++i)
        assert(route.violation(647, 649, 105, 0)); // no retry threshold

    const auto ambiguous = MainRoute::build({
        {5, 200, 195, 34, 86}, {26, 202, 105, 34, 86},
        {5, 400, 195, 34, 86, false}, {6, 650, 1005, 34, 86},
        {19, 810, 135, 86, 34}
    });
    assert(ambiguous.rules().empty());
    std::vector<RouteObject> blocks;
    for (int x = 120; x < 930; x += 30) {
        blocks.push_back({0, double(x), 105, 30, 30});
        blocks.push_back({2, double(x), 300, 10, 15});
    }
    const auto corridor = MainRoute::build(blocks);
    assert(!corridor.rules().empty());
    for (const auto& c : corridor.rules()) {
        assert(corridor.violation(c.x-1, c.x, 720, 1));
        assert(corridor.violation(c.x-1, c.x, -290, 4));
        assert(!corridor.violation(c.x-1, c.x, 210, 4));
    }
}

int main() {
    mainRoute();
    missedPortals();
    recentMiss();
    laneSweep();
    pinnedPrefix();
    discontinuities();
    std::puts("Detour tests passed");
}
