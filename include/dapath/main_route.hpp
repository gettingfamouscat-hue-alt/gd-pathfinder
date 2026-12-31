#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace dapath {

struct RouteObject {
    int type;
    double x, y, width, height;
    bool fixed = true;
};

inline int portalMode(int type) {
    switch (type) {
        case 6:  return 0;
        case 5:  return 1;
        case 16: return 2;
        case 19: return 3;
        case 26: return 4;
        case 27: return 5;
        case 33: return 6;
        case 41: return 7;
        default: return -1;
    }
}

// Each checkpoint is sampled on the first forward step across its left edge.
// The interval is wide enough to include that whole step at any normal speed.
struct RouteCheck {
    double x;
    int mode;
    double low, high;
    bool accepts(double y, int m) const {
        return (mode < 0 || m == mode) && y >= low && y <= high;
    }
};

class MainRoute {
    std::vector<RouteCheck> checks;

public:
    const std::vector<RouteCheck>& rules() const { return checks; }

    const RouteCheck* violation(double from, double x, double y, int mode) const {
        if (checks.empty() || !(x > from && x - from <= 12.) ||
            x < checks.front().x || from >= checks.back().x) return nullptr;
        auto it = std::upper_bound(checks.begin(), checks.end(), from,
            [](double v, const RouteCheck& c) { return v < c.x; });
        if (it != checks.end() && it->x <= x && !it->accepts(y, mode)) return &*it;
        return nullptr;
    }

    static MainRoute build(std::vector<RouteObject> objects) {
        MainRoute result;
        std::erase_if(objects, [](const auto& o) {
            return !std::isfinite(o.x) || !std::isfinite(o.y) || o.x < 0. ||
                   (o.type != 0 && o.type != 2 && o.type != 47 && portalMode(o.type) < 0);
        });
        std::sort(objects.begin(), objects.end(), [](const auto& a, const auto& b) { return a.x < b.x; });

        // Use physical objects to distinguish an ordinary section from empty
        // space. Ignore isolated props, very large art and moving obstacles.
        std::vector<const RouteObject*> portals, blocks;
        for (const auto& o : objects) {
            if (portalMode(o.type) >= 0) portals.push_back(&o);
            else if (o.fixed && o.width <= 180. && o.height <= 240.) blocks.push_back(&o);
        }

        auto& out = result.checks;
        for (size_t i = 0; i < portals.size(); ++i) {
            const auto& p = *portals[i];
            // A grouped portal can move, disappear or be enabled by a trigger.
            // Adjacent choices and rapid mode sequences need the game's own rules.
            if (!p.fixed || p.width > 60. || p.height > 180. || p.width > p.height ||
                (i && p.x - portals[i-1]->x < 100.) ||
                (i+1 < portals.size() && portals[i+1]->x - p.x < 100.)) continue;
            bool nearPlay = p.y >= 60. && p.y <= 300.;
            auto it = std::lower_bound(blocks.begin(), blocks.end(), p.x - 270.,
                [](const auto* b, double x) { return b->x < x; });
            int nearby = 0;
            for (; !nearPlay && it != blocks.end() && (*it)->x <= p.x + 270.; ++it) {
                if (std::abs((*it)->y - p.y) <= 180. && ++nearby >= 3) nearPlay = true;
            }
            if (nearPlay) out.push_back({p.x + 48., portalMode(p.type), -1.e9, 1.e9});
        }

        // A sustained field of gameplay objects provides a conservative outer
        // boundary. Leave space for normal jumps and glides, and don't infer
        // a lane from an open gap or one vertical stack of objects.
        double next = 0.;
        for (size_t i = 0; i < blocks.size(); ++i) {
            const double x = blocks[i]->x + 225.;
            if (x < next) continue;
            next = x + 210.;
            auto p = std::lower_bound(portals.begin(), portals.end(), x - 240.,
                [](const auto* o, double v) { return o->x < v; });
            if (p != portals.end() && (*p)->x <= x + 240.) continue;
            double lo = 1.e9, hi = -1.e9;
            int occupied = 0;
            for (size_t j = i; j < blocks.size() && blocks[j]->x <= x + 225.; ++j) {
                const auto& b = *blocks[j];
                const int zone = b.x < x - 75. ? 1 : b.x > x + 75. ? 4 : 2;
                occupied |= zone;
                lo = std::min(lo, b.y - b.height * .5);
                hi = std::max(hi, b.y + b.height * .5);
            }
            if (occupied == 7) out.push_back({x, -1, lo - 240., hi + 240.});
        }
        std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.x < b.x; });
        return result;
    }
};

} // namespace dapath
