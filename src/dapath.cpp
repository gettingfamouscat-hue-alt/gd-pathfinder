#include "dapath.hpp"
#include "dapath/explorer.hpp"
#include "dapath/finishes.hpp"
#include "dapath/inputs.hpp"
#include "mod/tickrate.hpp"
#include "mod/playlayer_helpers.hpp"
#include "mod/main_route.hpp"
#include <Geode/utils/file.hpp>
#include <optional>

namespace dapath::game {
using namespace p1;
using namespace geode::prelude;

namespace {
enum class Phase { Disabled, Search, Verify, Saved, Failed };
enum class Next { None, Retry, Compare, Verify, Stop };

struct Run {
    Phase phase = Phase::Disabled;
    Next next = Next::None;
    std::optional<Explorer> planner;
    MainRoute route;
    std::optional<float> previousX;
    InputClock clock;
    gdr2::Replay candidate;
    FinishChoices choices;
    std::size_t cursor = 0;
    std::uint64_t best = 0, duration = 0;
    int cap = 0, limit = 0;
    bool dual = false, platform = false, requestedFullStart = false;
    bool naturalTiming = false;
    bool swift = true;
    float goalX = 0, goalY = 105;
    float startDistance = 0;
    std::string reason;
};
Run run;
std::string selection;
std::string solveSettings;
bool replaySelected = false;

std::string key(int level, std::uint64_t hash) {
    return "gdr2-" + std::to_string(level) + "-" + std::to_string(hash);
}

std::filesystem::path folder() {
    return std::filesystem::path(Mod::get()->getSaveDir().string()) / "replays";
}

std::filesystem::path lastFile(const std::string& name) {
    auto leaf = std::filesystem::path(Mod::get()->getSavedValue<std::string>(name, ""));
    if (leaf.empty() || leaf != leaf.filename() || leaf.extension() != ".gdr2") return {};
    return folder() / leaf;
}

void message(std::string text, bool success) {
    log::info("DaPath - {}", text);
    // The solver clears its own notifications when it returns to the menu.
    // Queue the file status after that cleanup so it stays readable.
    Loader::get()->queueInMainThread([text = std::move(text), success] {
        Notification::create(text, success ? NotificationIcon::Success : NotificationIcon::Warning, 6.f)->show();
    });
}

void metadata(PlayLayer* pl, gdr2::Replay& r, std::uint64_t ticks) {
    r.levelName = pl->m_level->m_levelName;
    r.levelId = static_cast<std::uint32_t>((std::max)(0, pl->m_level->m_levelID.value()));
    r.author = "DaPath TAS";
    r.description = pl->m_isPlatformer ? "DaPath platformer search" :
                    active() ? "DaPath burst search" : "DaPath classic search";
    r.framerate = tickrate::kTicksPerSecond;
    r.duration = static_cast<float>(ticks / r.framerate);
    r.platformer = pl->m_isPlatformer;
    r.ldm = pl->m_lowDetailMode;
    // libGDR's seed is a nonnegative 32-bit integer. GD uses a wider
    // field and other random streams. Do not emit a negative varint.
    r.seed = pl->m_recordSeed <= INT32_MAX ? static_cast<std::int32_t>(pl->m_recordSeed) : 0;
}

void publish(const gdr2::Replay& replay) {
    const auto directory = folder();
    std::filesystem::create_directories(directory);
    const auto stem = safeStem(replay.levelName, replay.levelId);
    auto filename = directory / (stem + ".gdr2");
    for (unsigned i = 2; std::filesystem::exists(filename); ++i)
        filename = directory / (stem + "-" + std::to_string(i) + ".gdr2");
    gdr2::save(filename, replay);
    if (!selection.empty()) {
        Mod::get()->setSavedValue<std::string>(selection, filename.filename().string());
        Mod::get()->setSavedValue<std::string>(selection + "-options", solveSettings);
    }
    log::info("Wrote {} events to {}", replay.inputs.size(), filename.string());
    message("Saved " + filename.filename().string(), true);
}

void stop(std::string reason) {
    run.next = Next::Stop;
    run.reason = std::move(reason);
}

void rejectReplay(std::string reason) {
    if (run.phase == Phase::Verify && run.choices.available()) {
        log::info("DaPath route {} rejected - {}", run.choices.current(), reason);
        run.next = Next::Compare;
    } else stop(std::move(reason));
}

// A skipped section ends the trial at its entrance. Letting it run to the
// next death would reward the bypass with a longer prefix on every retry.
bool rejectBypass(PlayLayer* pl, bool finishing = false) {
    if (run.platform || run.phase == Phase::Saved) return false;
    auto* p = pl->m_player1;
    if (!p) {
        stop("Missing player at the finish");
        return true;
    }
    const float x = p->getPositionX();
    const bool early = finishing && run.goalX > 1.f && x >= 0.f &&
        run.goalX - x > g_clearMargin && pl->getCurrentPercent() < 95.f &&
        solver::g_endTriggerFiredTick < 0;
    bool skipped = false;
    if (pl->m_gameState.m_isDualMode || p->m_isGoingLeft || p->m_isSideways || g_gameFrame != 0) {
        run.previousX.reset();
    } else {
        if (run.previousX && x > *run.previousX)
            skipped = run.route.violation(*run.previousX, x, p->getPositionY(), solver::modeOf(p)) != nullptr;
        run.previousX = x;
    }
    if (!early && !skipped) return false;
    if (run.phase == Phase::Verify)
        rejectReplay(early ? "Route ended early" : "Skipped a section");
    else run.next = Next::Retry;
    return true;
}

void detectGoal(PlayLayer* pl) {
    run.goalX = pl->m_endPortal ? pl->m_endPortal->getPositionX() : pl->m_levelLength;
    if (!run.platform) {
        if (!playingFile()) run.route = readMainRoute(pl);
        return;
    }
    // End triggers, including those to the left of spawn, are better targets
    // than a level's rightmost piece of decoration. This is only a heuristic.
    if (pl->m_objects) {
        for (auto* o : CCArrayExt<GameObject*>(pl->m_objects)) {
            if (o && o->m_objectID == 3600) {
                run.goalX = o->getPositionX();
                run.goalY = o->getPositionY();
                return;
            }
        }
    }
    if (run.goalX <= 0.f) run.goalX = 100000.f;
}

void dispatch(GJBaseGameLayer* layer, const gdr2::Input& e) {
    if (e.subframe) {
        deferRelease(layer, e.subframe);
        return;
    }
    const bool old = g_injecting;
    g_injecting = true;
    layer->handleButton(e.down, static_cast<int>(e.button), !e.player2);
    g_injecting = old;
}
} // namespace

bool hasReplay(int level, std::uint64_t hash) {
    if (!hash && !level) return false;
    std::error_code ec;
    return std::filesystem::is_regular_file(lastFile(key(level, hash)), ec);
}

void select(int level, std::uint64_t hash, bool replay) {
    selection = key(level, hash);
    solveSettings.clear();
    replaySelected = replay;
}

// A matching, previously verified clear is a better starting point than a
// partial route. Always send it through the game's complete verification.
std::string verifiedSeed(int level, const std::string& settings, const std::string& path) {
    solveSettings = settings;
    if (!fastSearch || selection.empty() || !Mod::get()->getSettingValue<bool>("pathfind-resume"))
        return {};
    try {
        const auto file = lastFile(selection);
        if (file.empty()) return {};
        const auto options = Mod::get()->getSavedValue<std::string>(selection + "-options", "");
        // Older releases did not store the options with their replay. Only
        // reuse those clears with the original default search settings.
        const auto cached = options.empty() ? "coins=0;glitch=0;sec=1;search=0;natural=1;swift=1" : options;
        // Pre-1.0.7 clears have no timing key. They can be retried as seeds
        // at their recorded TPS, but never resumed from a partial state.
        if (cached != settings && (cached.find(";fps=") != std::string::npos ||
            cached != settings.substr(0, settings.find(";fps=")) || tickrate::profile.live())) return {};
        auto r = gdr2::load(file);
        if (r.gameVersion != 22091 || r.framerate != tickrate::kTicksPerSecond ||
            r.levelId != static_cast<std::uint32_t>((std::max)(level, 0)) || r.platformer ||
            r.skippedExtensions || !r.deaths.empty() || r.inputs.empty() || !supportedTiming(r) ||
            r.description != "DaPath classic search" || r.botName != "DaPath" ||
            r.inputs.size() > 250000) return {};
        std::vector<InputCmd> seed;
        seed.reserve(r.inputs.size());
        for (const auto& e : r.inputs) {
            if (e.frame > 1'728'000 || e.button != 1) return {};
            seed.push_back({static_cast<int>(e.frame), e.down, e.player2, e.subframe});
        }
        if (!writeInputsFile(path, seed)) return {};
        writeResult("dpsolve: reusing verified inputs for this layout, checking from spawn");
        return path;
    } catch (const std::exception& e) {
        log::warn("DaPath starting a fresh search ({})", e.what());
        return {};
    }
}

bool playingFile() { return run.phase == Phase::Saved; }

bool begin(bool burst, bool replay) {
    run = Run{};
    commandStep = {};
    clearRelease();
    fastSearch = Mod::get()->getSettingValue<bool>("fast-search");
    const bool load = replay && replaySelected;
    replaySelected = false;
    if (!burst && !load) return true;
    if (load) {
        try {
            auto file = gdr2::load(lastFile(selection));
            if (file.framerate != tickrate::kTicksPerSecond) {
                message(fmt::format("Replay needs {} TPS. Current rate is {} TPS", file.framerate,
                    tickrate::kTicksPerSecondI), false);
                return false;
            }
            if (file.gameVersion != 22091 ||
                file.skippedExtensions || !file.deaths.empty() || file.duration > 86400.f || !supportedTiming(file))
                throw std::runtime_error("Unsupported timing or metadata");
            run.duration = static_cast<std::uint64_t>(file.duration * file.framerate + 0.5);
            run.candidate = std::move(file);
            run.phase = Phase::Saved;
        } catch (const std::exception& e) {
            log::warn("Could not play the selected file - {}", e.what());
            message("Could not load GDR2. Check file and TPS", false);
            return false;
        }
    } else run.phase = Phase::Search;
    run.cap = static_cast<int>(Mod::get()->getSettingValue<int64_t>("burst-rate"));
    run.limit = static_cast<int>(Mod::get()->getSettingValue<int64_t>("trial-limit"));
    run.naturalTiming = Mod::get()->getSettingValue<bool>("natural-timing");
    run.swift = Mod::get()->getSettingValue<bool>("swift-clicks");
    return true;
}

bool active() { return run.phase != Phase::Disabled && g_started && g_uiSession; }
bool pending() { return active() && run.next != Next::None; }

// Sample once per displayed frame, outside the loop that simulates inputs.
void sampleBurstProgress(PlayLayer* pl) {
    if (!run.planner || !pl->m_player1 || pending()) return;
    if (run.phase == Phase::Verify && run.duration) {
        g_pathProgress.check(static_cast<double>(g_tick) / run.duration);
    } else if (run.phase == Phase::Search && run.startDistance > 0.f) {
        auto* p = pl->m_player1;
        const float dx = run.goalX - p->getPositionX();
        const float left = run.platform ? std::hypot(dx, run.goalY - p->getPositionY()) : dx;
        g_pathProgress.plan(1. - left / run.startDistance);
    }
}

void reset(PlayLayer*) {
    // This hook can also be reached from GD's delayed respawn or the restart
    // key. Never splice an old branch's input prefix onto a fresh attempt.
    if (run.phase == Phase::Search && run.planner && run.planner->tick()) {
        if (!run.planner->retry()) stop("Attempt limit reached");
    }
    run.clock = {};
    run.cursor = 0;
    run.previousX.reset();
    if (run.phase == Phase::Search) run.candidate.inputs.clear();
    if (run.next == Next::Retry) run.next = Next::None;
}

void commands(GJBaseGameLayer* layer) {
    if (pending() || run.phase == Phase::Failed || !layer->m_player1 ||
        layer->m_playerDied || layer->m_levelEndAnimationStarted) return;
    auto* pl = PlayLayer::get();
    if (!pl || pl != layer) return;
    const auto tick = static_cast<std::uint64_t>(g_tick);
    if (!tick && layer->m_isPlatformer && layer->m_gameState.m_commandIndex > 1) {
        if (run.requestedFullStart) stop("Platformer checkpoint is still active");
        else {
            run.requestedFullStart = true;
            run.next = run.phase == Phase::Verify ? Next::Verify : Next::Retry;
        }
        return;
    }
    run.requestedFullStart = false;
    if (layer->m_startPosObject || layer->m_isPracticeMode) {
        stop("Start from the beginning outside practice");
        return;
    }
    if (!run.planner) {
        run.platform = layer->m_isPlatformer;
        run.dual = layer->m_levelSettings && layer->m_levelSettings->m_twoPlayerMode;
        if (playingFile() && (!pl->m_level || run.platform != run.candidate.platformer ||
            run.candidate.levelId != static_cast<std::uint32_t>((std::max)(0, pl->m_level->m_levelID.value())))) {
            stop("Replay does not match this level");
            return;
        }
        run.planner.emplace(run.platform, run.dual, run.cap, run.limit, run.swift, tickrate::kTicksPerSecondI);
        detectGoal(pl);
        const float dx = run.goalX - layer->m_player1->getPositionX();
        run.startDistance = run.platform ? std::hypot(dx, run.goalY - layer->m_player1->getPositionY()) : dx;
    }
    if (rejectBypass(pl)) return;
    if (run.phase == Phase::Verify || run.phase == Phase::Saved) {
        if (splitMissed || pendingRelease.offset) {
            rejectReplay("Swift timing unavailable");
            return;
        }
        const auto& events = run.candidate.inputs;
        while (run.cursor < events.size() && events[run.cursor].frame <= tick)
            dispatch(layer, events[run.cursor++]);
        if (tick > run.duration + 4 * tickrate::kTicksPerSecondI)
            rejectReplay("Replay did not reach the end");
        return;
    }

    if (run.candidate.inputs.size() > 8'000'000 || tick > 1'728'000) {
        stop("Search memory or time limit reached");
        return;
    }
    auto* p = layer->m_player1;
    const auto a = run.planner->next(p->getPositionX(), p->getPositionY(),
                                    run.goalX, run.goalY, p->m_isOnGround, p->m_isDart,
                                    run.naturalTiming && p->m_isShip);
    run.best = (std::max)(run.best, tick);
    run.clock.apply(tick, a.mask, a.cps, tickrate::kTicksPerSecondI, [&](const gdr2::Input& e) {
        run.candidate.inputs.push_back(e);
        dispatch(layer, e);
    }, layer->m_gameState.m_isDualMode && a.swift ? 1000u : a.swift);
    if (run.planner->stalled()) run.next = Next::Retry;
}

void death() {
    if (run.next == Next::Stop) return;
    if (run.phase == Phase::Search) run.next = Next::Retry;
    else rejectReplay("Replay diverged");
}

void betweenUpdates(PlayLayer* pl) {
    const auto next = run.next;
    run.next = Next::None;
    if (next == Next::Stop) {
        run.phase = Phase::Failed;
        g_cfg.fastdt = 0.f;
        endSession("dapath_unsolved");
        message(run.reason + ". No clear exported.", false);
        return;
    }
    if (next == Next::Verify || next == Next::Compare) {
        run.phase = Phase::Verify;
        run.cursor = 0;
        if (next == Next::Compare) {
            try {
                run.choices.take(run.candidate.inputs);
                // Each trial consumes exactly the events a GDR2 player reads.
                auto decoded = gdr2::decode(gdr2::encode(run.candidate));
                if (decoded != run.candidate) throw std::runtime_error("Replay round trip failed");
                run.candidate = std::move(decoded);
            } catch (const std::exception& e) {
                log::warn("DaPath could not decode route - {}", e.what());
                rejectReplay("GDR2 verification failed");
                return;
            }
            if (run.choices.current() == 1)
                message("Checking GDR2 from the start", true);
        }
    }
    if (pl && (next == Next::Verify || next == Next::Compare || next == Next::Retry)) {
        // Do not resume from an intermediate platformer checkpoint.
        if (pl->m_isPlatformer) pl->resetLevelFromStart();
        else pl->resetLevel();
    }
}

bool takeClear(PlayLayer* pl) {
    if (pending() || !run.planner || g_tick <= 0 || pl->m_playerDied) return true;
    if (run.phase == Phase::Saved || run.phase == Phase::Failed) return false;
    if (splitMissed || pendingRelease.offset) {
        if (run.phase == Phase::Verify) rejectReplay("Incomplete swift input");
        else run.next = Next::Retry;
        return true;
    }
    if (!pl->m_level || pl->m_startPosObject || pl->m_isPracticeMode) {
        stop("Incomplete route");
        return true;
    }
    if (rejectBypass(pl, true)) return true;
    try {
        if (run.phase == Phase::Search) {
            g_pathProgress.plan(1.);
            run.duration = static_cast<std::uint64_t>(g_tick);
            metadata(pl, run.candidate, run.duration);
            run.choices.prepare(run.candidate.inputs, run.duration, run.planner->attemptsLeft());
            log::info("DaPath comparing up to {} routes including the original clear", run.choices.total());
            run.next = Next::Compare;
            return true;
        }
        if (run.cursor != run.candidate.inputs.size()) {
            rejectReplay("Replay ended before its last input");
            return true;
        }
        // Better-scoring alternatives all failed. This is the first decoded
        // tape to clear from spawn, so no remaining tape can improve on it.
        log::info("DaPath route {}/{} verified", run.choices.current(), run.choices.total());
        publish(run.candidate);
        g_pathProgress.finish();
        if (g_testUiMenu) writeResult("swift: verified Burst replay");
        run.phase = Phase::Saved;
        g_cfg.fastdt = 0.f;
    } catch (const std::exception& e) {
        log::error("GDR2 export failed - {}", e.what());
        stop("GDR2 export failed. Check the Geode log");
        return true;
    }
    return false;
}

void classicClear(PlayLayer* pl, bool sequence) {
    if (!pl->m_level || g_tick <= 0 || pl->m_startPosObject || pl->m_isPracticeMode ||
        sequence || !g_prelude.empty() || !g_humanRanges.empty() || splitMissed || pendingRelease.offset) {
        message("No standalone full-level GDR2 for this route", false);
        return;
    }
    try {
        gdr2::Replay r;
        metadata(pl, r, g_tick);
        addPlan(r, g_cfg.inputs, g_tick, pl->m_levelSettings && pl->m_levelSettings->m_twoPlayerMode, g_nextInput);
        if (gdr2::decode(gdr2::encode(r)) != r) throw std::runtime_error("Replay round trip failed");
        publish(r);
    } catch (const std::exception& e) {
        log::error("GDR2 export failed - {}", e.what());
        message("GDR2 export failed. Check the Geode log", false);
    }
}

void openReplays() {
    try {
        const auto dir = folder();
        std::filesystem::create_directories(dir);
        if (!geode::utils::file::openFolder(dir.string()))
            message("Could not open the replays folder", false);
    } catch (const std::exception& e) {
        log::error("Opening replays failed - {}", e.what());
        message("Could not open the replays folder", false);
    }
}

std::string badge() {
    if (run.phase == Phase::Verify && run.choices.total() > 1)
        return "DaPath  VERIFY " + std::to_string(run.choices.current()) + " / " + std::to_string(run.choices.total());
    if (run.phase == Phase::Verify) return "DaPath  VERIFY";
    if (run.phase == Phase::Saved) return "DaPath  GDR2";
    if (run.phase == Phase::Failed) return "DaPath  UNSOLVED";
    return "DaPath  TRY " + std::to_string(run.planner ? run.planner->attempts() : 1)
        + " / " + std::to_string(run.limit) + "  BEST " + std::to_string(run.best);
}
} // namespace dapath::game
