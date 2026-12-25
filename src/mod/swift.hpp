#pragma once

#include <cstdint>
class GJBaseGameLayer;

namespace dapath::game {

// One release can be scheduled between two parts of a player update. The
// level and its command counter still take exactly one ordinary physics step.
struct PendingRelease {
    GJBaseGameLayer* layer = nullptr;
    std::uint16_t offset = 0;
};
inline PendingRelease pendingRelease;
inline bool splitMissed = false;
inline bool loggedSplit = false;

inline void clearRelease() {
    pendingRelease = {};
    splitMissed = false;
    loggedSplit = false;
}
inline void deferRelease(GJBaseGameLayer* layer, std::uint16_t offset) {
    pendingRelease = {layer, offset};
}
} // namespace dapath::game
