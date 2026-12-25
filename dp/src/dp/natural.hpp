#pragma once
#include <algorithm>
#include <cmath>

// Soft preferences only. No transition is disallowed because it is fast.
// Costs compare routes that the physics search already considers reachable.
namespace natural {
inline constexpr int holdTicks = 18;

inline int edgeCost(int mode, bool wasDown, int age) {
    if (mode == 1) {
        // A ship gains speed gradually. Give a hold (or a glide) time to
        // develop into an arc before paying for a correction.
        const int shortfall = std::max(0, 52 - age - 1);
        return 130 + shortfall * 3;
    }
    const int target = mode == 0 ? (wasDown ? holdTicks : 16) :
                       mode == 4 ? 10 : 14;
    const int missing = std::max(0, target - age - 1);
    return 10 + missing * (missing + 2) / 3;
}

// off is normalized to the local corridor, from its centre (0) to either
// boundary (1). Leave a broad comfortable zone for gentle rises and falls.
inline int shipCost(double off, double vy) {
    const double speed = std::abs(vy);
    int cost = (off > .65) + 3 * (off > .82) + 6 * (off > .94) + 8 * (off > .985);
    cost += (speed > 5.) + 2 * (speed > 6.1);
    return cost;
}

struct FlightWindow {
    double width;
    double offset;   // 0 centre, 1 touching a boundary
    bool tight;
};

inline int shipCost(const FlightWindow& room, double vy, bool changed, int age) {
    if (!room.tight)
        return shipCost(room.offset, vy) + (changed ? edgeCost(1, false, age) : 0);
    // Unlock precise steering in a small gap, but don't reward staying on
    // its centreline. A ship can safely use the full width of the gap.
    const int margin = (room.offset > .85) + 3 * (room.offset > .97);
    return margin + (changed ? 96 + 2 * std::max(0, 26 - age - 1) : 0);
}

// Measure the usable interval for the player's centre. Look a few ticks ahead
// for a bottleneck, allowing steering before the nose reaches the obstacle.
template<class Body, class Objects>
inline FlightWindow flightWindow(const Body& s, const Objects& nearby, double half, double dx) {
    double lo = std::max(0., (double)s.bandFloor) + half;
    double hi = (double)s.bandCeil - half;
    if (hi <= lo) hi = 1.e18;
    const double speed = std::abs(dx);
    const double reach = half + speed * 8;
    for (auto* o : nearby) {
        if (o->type != 0 && o->type != 2 && o->type != 47) continue;
        if (o->slope || o->oneway) continue;
        const double ahead = (o->cx - s.xAbs) * (s.rev ? -1 : 1);
        const double hw = o->radius > 0 ? o->radius : o->hw;
        if (ahead < -half - hw || ahead > reach + hw) continue;
        const double hh = o->radius > 0 ? o->radius : o->hh;
        if (o->cy + hh <= s.y) lo = std::max(lo, o->cy + hh + half);
        if (o->cy - hh >= s.y) hi = std::min(hi, o->cy - hh - half);
    }
    if (hi > 1.e8) return {hi, std::clamp(1. - ((double)s.y - lo) / 120., 0., 1.), false};
    const double width = std::max(1., hi - lo);
    const double offset = std::min(1., std::abs(2. * s.y - lo - hi) / width);
    const double vertical = s.mode == 4 ? speed * (s.mini ? 2. : 1.) : 1.5;
    return {width, offset, width < 16. + 22. * vertical};
}

inline int waveCost(const FlightWindow& room, bool changed, int age) {
    // Spending several ticks off-centre is normal for a diagonal. A narrow
    // interval unlocks single-tick steering but never makes taps cheap.
    const int margin = (room.offset > .80) + 2 * (room.offset > .95);
    if (!changed) return margin;
    const int shortfall = std::max(0, (room.tight ? 6 : 22) - age - 1);
    return margin + (room.tight ? 72 : 88) + 3 * shortfall;
}

// Compare equivalent children after steering. Keep both velocity extremes.
template<class Body>
inline bool smootherFlight(const Body& candidate, const Body& kept) {
    return (candidate.mode == 4 || candidate.mode == 1) && candidate.mode == kept.mode && candidate.vy == kept.vy
        && candidate.action == kept.action && candidate.tight < kept.tight;
}

// A bypass can be legal. Prefer the regular mode sequence when both paths
// survive. Charge once when passing the centre of an unambiguous mode portal.
template<class Body, class Objects>
inline int bypassCost(const Body& prev, const Body& next, const Objects& portals) {
    if (prev.frame || next.frame || prev.rev || next.rev ||
        next.xAbs <= prev.xAbs || next.xAbs - prev.xAbs > 12) return 0;
    int cost = 0;
    for (auto* p : portals) {
        if (p->cx <= prev.xAbs || p->cx > next.xAbs) continue;
        int mode;
        switch (p->type) {
            case 6: mode = 0; break;
            case 5: mode = 1; break;
            case 16: mode = 2; break;
            case 19: mode = 3; break;
            case 26: mode = 4; break;
            case 27: mode = 5; break;
            case 33: mode = 6; break;
            case 41: mode = 7; break;
            default: continue;
        }
        if (next.mode == mode) return 0;
        cost = 900;
    }
    return cost;
}

// Reward a solid landing and takeoff. Look across neighbouring tiles so
// seams in a long platform do not look like exposed ledges.
template<class Body, class Objects>
inline int footingCost(const Body& body, const Objects& nearby, double half) {
    if (body.frame || body.mode || !body.grounded) return 0;
    double margin = -1.;
    for (auto* obj : nearby) {
        if (obj->type != 0 || obj->slope) continue;
        const double dy = (body.y - obj->cy) * (body.flip ? -1. : 1.);
        if (std::abs(dy - half - obj->hh) > 1.5) continue;
        margin = std::max(margin, half + obj->hw - std::abs(body.xAbs - obj->cx));
        if (margin >= half) return 0;
    }
    // No supporting tile normally means the level's continuous floor.
    if (margin < 0) return 0;
    const double missing = half - margin;
    return static_cast<int>(missing * (missing + 4));
}

template<class Body, class Objects>
inline int clearanceCost(const Body& body, const Objects& nearby, double half) {
    if (body.frame != 0 || body.mode != 0) return 0;
    int worst = 0;
    for (auto* obj : nearby) {
        const double dx = (obj->cx - body.xAbs) * (body.rev ? -1. : 1.);
        const double dy = std::abs(obj->cy - body.y);
        if (obj->type == 2 || obj->type == 47) {
            const double xGap = std::abs(dx) - half - (obj->radius > 0 ? obj->radius : obj->hw);
            const double yGap = dy - half - (obj->radius > 0 ? obj->radius : obj->hh);
            // An arc centred over a spike spends fewer ticks close to it.
            // Give a small extra cost to taking off at the very last moment.
            if (xGap < 18 && yGap < 44) {
                int cost = 1 + (yGap < 30) + 2 * (yGap < 16) + 4 * (yGap < 7);
                if (dx > 0 && yGap < 18) cost += 2;
                worst = std::max(worst, cost);
            }
        } else if (obj->type == 0 && !obj->slope && !obj->oneway) {
            // Sliding along a flat floor is free. An approaching vertical
            // face is different: reward an arc that clears its leading corner.
            double gap = dx - obj->hw - half;
            if (gap > 0 && gap < 24 && dy < obj->hh + half - .5)
                worst = std::max(worst, gap < 10 ? 5 : 2);
        }
    }
    return worst;
}
} // namespace natural
