#pragma once
#include <string>
#include <cstdint>
class PlayLayer;
class GJBaseGameLayer;

namespace dapath::game {
    bool hasReplay(int level, std::uint64_t hash);
    void select(int level, std::uint64_t hash, bool replay);
    bool begin(bool burst, bool replay);
    std::string verifiedSeed(int level, const std::string& settings, const std::string& path);
    bool playingFile();
    bool active();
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
