#pragma once
#include <string>
#include <cstdint>
class PlayLayer;
class GJBaseGameLayer;

namespace dapath::game {
    // GD passes isHalfTick on both halves of a CBS step. Replay frames
    // count whole physics ticks even when only some ticks are split.
    struct CommandStep {
        enum Part { Whole, First, Second } part = Whole;

        bool start(bool half) {
            part = !half ? Whole : part == First ? Second : First;
            return part != Second;
        }

        // Thousandths of this player update. A negative offset waits for
        // the second half, zero releases exactly at its leading edge.
        int releaseOffset(int offset) const {
            if (part == Whole) return offset;
            if (part == First) return offset < 500 ? offset * 2 : -1;
            return offset > 500 ? (offset - 500) * 2 : 0;
        }
    };
    inline CommandStep commandStep;

    bool hasReplay(int level, std::uint64_t hash);
    void select(int level, std::uint64_t hash, bool replay);
    bool begin(bool burst, bool replay);
    std::string verifiedSeed(int level, const std::string& settings, const std::string& path);
    bool playingFile();
    bool active();
    void sampleBurstProgress(PlayLayer* layer);
    bool pending();
    void reset(PlayLayer* layer);
    void commands(GJBaseGameLayer* layer);
    void death();
    void betweenUpdates(PlayLayer* layer);
    bool takeClear(PlayLayer* layer);
    void classicClear(PlayLayer* layer, bool sequence);
    void openReplays();
    std::string badge();
}
