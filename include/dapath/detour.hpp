#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

namespace dapath {

struct RouteGate {
    double left, right;
    int mode; // A mode to require, or -1 to exclude the recorded lane.
    double low, high;
};

struct Detour {
    long long anchor;
    double wallX;
    std::vector<RouteGate> gates;
    bool portals() const { return gates.front().mode >= 0; }
    bool crossed(double x) const { return x > gates.back().right + 12; }
};

// A probe changes a single search. Never put a speculative gate in the level's
// collision map. A failed probe must leave the ordinary repair available.
class Detours {
    std::vector<Detour> tried;

    bool seen(const Detour& d) const {
        const auto& gate = d.gates.front();
        for (const auto& prev : tried) {
            const auto& old = prev.gates.front();
            if (old.mode != gate.mode || std::abs(old.left - gate.left) > 36) continue;
            if (!d.portals() && std::abs(old.low - gate.low) > 24) continue;
            if (d.gates.size() == prev.gates.size() &&
                (d.portals() || std::abs(d.wallX - prev.wallX) < 60)) return true;
        }
        return false;
    }

public:
    void clear() { tried.clear(); }
    void remember(const Detour& d) {
        if (tried.size() >= 64) tried.erase(tried.begin());
        tried.push_back(d);
    }

    // Rows are recorded at 240 Hz. Work backwards over a continuous forward
    // stretch, avoiding guesses across teleports, reverse sections or missing data.
    template<class Portals, class ReadRow>
    std::optional<Detour> next(long long death, long long pin, const Portals& portals,
                                ReadRow row, bool stalled) const {
        const long long floor = std::max({2LL, pin, death - 4800});
        const long long end = death - 2;
        if (end - floor < 96) return {};
        auto last = row(end);
        if (!last || !std::isfinite(last->x)) return {};
        long long start = end;
        long long sameMode = end;
        auto right = last;
        while (start > floor) {
            auto left = row(start - 1);
            if (!left || !(right->x >= left->x && right->x - left->x < 12)) break;
            if (sameMode == start && left->mode == last->mode) --sameMode;
            --start;
            right = left;
        }
        if (end - start < 96 || last->x - right->x < 48) return {};

        // A skipped sequence often marks the beginning of a bypass. Start a
        // second before the FIRST miss so steering is still possible.
        auto it = std::upper_bound(portals.begin(), portals.end(), row(sameMode)->x,
            [](double x, const auto& portal) { return x < portal.x; });
        std::vector<RouteGate> missed;
        long long before = 0;
        long long t = sameMode;
        for (; it != portals.end() && it->x + 80 < last->x; ++it) {
            while (t < end && row(t + 1)->x < it->x) ++t;
            if (it->mode == last->mode) {
                missed.clear();
                continue;
            }
            if (t - start < 48 || death - t < 96) continue;
            if (missed.empty()) before = t;
            if (missed.empty() || it->x > missed.back().right + 30)
                missed.push_back({it->x + 45, it->x + 65, it->mode, -1.e18, 1.e18});
        }
        if (!missed.empty() && (stalled || missed.size() >= 2 || death - before >= 360)) {
            if (missed.size() > 2) missed.resize(2);
            Detour d{std::max(start, before - 240), last->x, missed};
            if (!seen(d)) return d;
            // A second portal may be entirely optional.
            if (d.gates.size() == 2) {
                d.gates.pop_back();
                if (!seen(d)) return d;
            }
        }

        // With no portal clue, move the exclusion progressively earlier. A
        // narrow gate leaves the rest of the old route available for rejoining.
        for (long long lookback : {300, 540, 960, 1800, 3300, 144, 72}) {
            long long sample = death - lookback;
            if (sample < start + 48) continue;
            auto p = row(sample);
            if (!std::isfinite(p->y) || last->x - p->x < 30) continue;
            auto anchor = std::max(start, sample - std::max(288LL, lookback / 2));
            if (p->x - row(anchor)->x < 32) continue;
            Detour d{anchor, last->x, {{p->x - 6, p->x + 6, -1, p->y - 22, p->y + 22}}};
            if (!seen(d)) return d;
        }
        return {};
    }
};

} // namespace dapath
