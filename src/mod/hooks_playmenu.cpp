// Play is always manual. Only the separate Pathfind button selects a session.
#include "mod/playlayer_helpers.hpp"
#include "dapath.hpp"
#include "mod/tickrate_read.hpp"
#include "mod/window_guard.hpp"
#include "mod/gd_compat.hpp"
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/LevelPage.hpp>
#include <Geode/modify/EditLevelLayer.hpp>
#include <Geode/binding/LevelSelectLayer.hpp>
#include <Geode/cocos/layers_scenes_transitions_nodes/CCTransition.h>
#include <algorithm>
#include <cstddef>
#include <string_view>

using namespace p1;

namespace playmenu {

// Pathfind uses GD's normal launch checks for downloaded and editor levels.
// Only the call we forward (or its native confirmation) may keep the request.
inline const GJGameLevel* forwarding = nullptr;

struct ForwardPlay {
    const GJGameLevel* previous = forwarding;
    explicit ForwardPlay(const GJGameLevel* level) { forwarding = level; }
    ~ForwardPlay() { forwarding = previous; }
};

inline void cancelRequest() {
    g_uiArmedLevel = nullptr;
    resumestore::g_uiContinue = false;
    resumestore::g_uiLevelHash = 0;
}

inline void beforePlay(GJGameLevel* level) {
    if (!forwarding || forwarding != level) cancelRequest();
}

struct LevelFacts {
    uint64_t hash = 0;
    bool platformer = false;
    int coins = 0;
};

// The key's value in a "k,v,k,v" run, or empty.
inline std::string_view valueOf(std::string_view kv, std::string_view key) {
    size_t p = 0;
    while (p < kv.size()) {
        const size_t c1 = kv.find(',', p);
        if (c1 == std::string_view::npos) break;
        const size_t c2 = kv.find(',', c1 + 1);
        const size_t e = (c2 == std::string_view::npos) ? kv.size() : c2;
        if (kv.substr(p, c1 - p) == key) return kv.substr(c1 + 1, e - c1 - 1);
        if (c2 == std::string_view::npos) break;
        p = c2 + 1;
    }
    return {};
}

inline LevelFacts readLevel(GJGameLevel* level, bool mainLevel) {
    LevelFacts f;
    // The main-level wheel builds its levels without their string (LevelSelectLayer::init asks
    // getMainLevel for none); LevelPage::playStep3 fetches it from LocalLevelManager just before
    // the level starts, and so does this.
    std::string s = mainLevel
        ? std::string(LocalLevelManager::sharedState()->getMainLevelString(
              level->m_levelID.value()))
        : std::string(level->m_levelString);
    // The main levels' files (Resources/levels/N.txt) begin with whitespace before the data --
    // Polargeist's with four spaces -- and a test for "H4sI" at position 0 left them compressed,
    // so every official level read as having no coins. Trim before looking.
    const size_t b = s.find_first_not_of(" \t\r\n");
    const size_t e = s.find_last_not_of(" \t\r\n");
    s = (b == std::string::npos) ? std::string() : s.substr(b, e - b + 1);
    f.hash = s.empty() ? 0 : resumestore::hashText(s);
    s = gdcompat::rawLevelString(std::move(s));    // the stored, compressed form: gzip ("H4sI") or zlib ("eJ", a level made before 2.0)
    if (s.empty()) {
        // No string to read (not expected on a level that can start): fall back to the fields.
        f.platformer = level->isPlatformer();
        f.coins = level->m_coins;
        return f;
    }
    const std::string_view all(s);
    const size_t head = all.find(';');
    f.platformer = valueOf(all.substr(0, head), "kA22") == "1";
    for (size_t pos = head; pos != std::string_view::npos;) {
        const size_t end = all.find(';', pos + 1);
        const auto obj = all.substr(pos + 1, end == std::string_view::npos
                                                 ? std::string_view::npos : end - pos - 1);
        const auto id = valueOf(obj, "1");
        if (id == "142" || id == "1329") ++f.coins;
        pos = end;
    }
    return f;
}

inline int savedGlitchMode() {
    const std::string s = Mod::get()->getSettingValue<std::string>("solve-glitch");
    for (int g = 0; g < UI_GLITCH_COUNT; ++g)
        if (s == uiGlitchName(g)) return g;
    return UI_GLITCH_OFF;
}
inline bool savedSecSolve() { return Mod::get()->getSettingValue<bool>("solve-section-search"); }
inline int savedSearch() {
    const std::string s = Mod::get()->getSettingValue<std::string>("solve-search");
    for (int i = 0; i < UI_SEARCH_COUNT; ++i)
        if (s == uiSearchName(i)) return i;
    return UI_SEARCH_DP;
}
inline bool savedReplayStep() { return Mod::get()->getSettingValue<bool>("replay-fixed-step"); }

// Once: the play menu's old saved choices into the settings that replace them. A setting the player has already changed is not
// overwritten (only a setting still at its default takes the old value); the marker says it was done.
inline void migrateSavedChoices() {
    auto* mod = Mod::get();
    if (!mod->getSavedValue<bool>("pathfind-coins-migrated", false)) {
        if (mod->getSavedValue<bool>("play-coins", false))
            mod->setSettingValue<bool>("pathfind-coins", true);
        mod->setSavedValue<bool>("pathfind-coins-migrated", true);
    }
    if (mod->getSavedValue<bool>("choices-in-settings", false)) return;
    int glitch = -1;
    if (mod->hasSavedValue("play-glitch-mode")) glitch = std::clamp(mod->getSavedValue<int>("play-glitch-mode", 0), 0, UI_GLITCH_COUNT - 1);
    else if (mod->hasSavedValue("play-glitch")) glitch = mod->getSavedValue<bool>("play-glitch", false) ? UI_GLITCH_ONLY : UI_GLITCH_OFF;
    if (glitch > 0 && savedGlitchMode() == UI_GLITCH_OFF) mod->setSettingValue<std::string>("solve-glitch", uiGlitchName(glitch));
    if (mod->hasSavedValue("play-secsolve") && !mod->getSavedValue<bool>("play-secsolve", true) && savedSecSolve())
        mod->setSettingValue<bool>("solve-section-search", false);
    if (mod->hasSavedValue("play-search")) {
        const int s = std::clamp(mod->getSavedValue<int>("play-search", UI_SEARCH_DP), 0, UI_SEARCH_COUNT - 1);
        if (s != UI_SEARCH_DP && savedSearch() == UI_SEARCH_DP) mod->setSettingValue<std::string>("solve-search", uiSearchName(s));
    }
    mod->setSavedValue<bool>("choices-in-settings", true);
}

inline void arm(GJGameLevel* level, const LevelFacts& facts, int mode, bool coins) {
    const int id = level->m_levelID.value();
    if (facts.platformer && mode == UI_MODE_SOLVE) mode = UI_MODE_BURST;
    dapath::game::select(id, facts.hash,
        mode == UI_MODE_REPLAY && !coins && dapath::game::hasReplay(id, facts.hash));
    g_uiMode = mode;
    g_uiCoins = mode != UI_MODE_BURST && coins;
    g_uiGlitchMode = mode == UI_MODE_SOLVE ? savedGlitchMode() : UI_GLITCH_OFF;
    g_uiGlitch = g_uiGlitchMode != UI_GLITCH_OFF;
    g_uiSecSolve = mode != UI_MODE_SOLVE || savedSecSolve();
    g_uiReplayStep = mode == UI_MODE_REPLAY && savedReplayStep();
    g_uiSearch = mode == UI_MODE_SOLVE ? savedSearch() : UI_SEARCH_DP;
    g_uiArmedLevel = level;
    resumestore::g_uiContinue = false;
    resumestore::g_uiLevelHash = mode == UI_MODE_SOLVE ? facts.hash : 0;
}

inline ButtonSprite* pathfindSprite() {
    auto* sprite = ButtonSprite::create("Pathfind", 72, true,
        "bigFont.fnt", "GJ_button_02.png", 27.f, .49f);
    // Tint the nine-slice background alone, leaving the text white.
    if (sprite->m_BGSprite) sprite->m_BGSprite->setColor({220, 147, 255});
    return sprite;
}

inline void addShortcut(cocos2d::CCNode* layer, cocos2d::SEL_MenuHandler click, bool main) {
    if (layer->getChildByID("pathfind-menu"_spr)) return;
    auto* menu = cocos2d::CCMenu::create();
    menu->setID("pathfind-menu"_spr);
    auto* item = CCMenuItemSpriteExtra::create(pathfindSprite(), layer, click);
    item->setID("pathfind-button"_spr);
    menu->addChild(item);
    const auto win = cocos2d::CCDirector::sharedDirector()->getWinSize();
    menu->setPosition(main ? ccp(win.width * .5f, win.height - 21.f)
                           : ccp(91.f, win.height - 26.f));
    layer->addChild(menu, 10);
}

// Main pages are recycled by the level wheel. Use the playable level from
// the game manager and pass that same object through to PlayLayer::init.
inline void enterMain(GJGameLevel* level) {
    auto* scene = PlayLayer::scene(level, false);
    if (!scene) {
        cancelRequest();
        Notification::create("Could not open this level", NotificationIcon::Warning)->show();
        return;
    }
    cocos2d::CCDirector::sharedDirector()->replaceScene(cocos2d::CCTransitionFade::create(.5f, scene));
}

inline bool hasPlan(int id, bool coins) {
    if (id <= 0) return false;
    std::vector<InputCmd> plan;
    return loadInputsFile(uiSolutionPath(id, coins), plan, true);
}

template<class Layer>
void pathfind(Layer* layer, CCObject* sender, bool main) {
    if ((g_started && !g_sessionOver) || forwarding || !layer->m_level ||
        typeinfo_cast<cocos2d::CCTransitionScene*>(cocos2d::CCDirector::sharedDirector()->getRunningScene())) return;
    cancelRequest();
    auto* keys = cocos2d::CCDirector::sharedDirector()->getKeyboardDispatcher();
    bool openFolder = keys && keys->getControlKeyPressed();
#ifdef GEODE_IS_MACOS
    // Control-click can be a secondary click on a Mac.
    openFolder = openFolder || (keys && keys->getCommandKeyPressed());
#endif
    if (openFolder) {
        dapath::game::openReplays();
        return;
    }
    auto* level = main ? GameLevelManager::get()->getMainLevel(layer->m_level->m_levelID.value(), false)
                       : layer->m_level;
    if (!level) return;
    const auto facts = readLevel(level, main);
    const auto id = level->m_levelID.value();
    const bool canCollect = !facts.platformer && facts.coins > 0;
    bool coins = canCollect && Mod::get()->getSettingValue<bool>("pathfind-coins");
    int mode = Mod::get()->getSettingValue<std::string>("pathfind-mode") == "Burst"
        ? UI_MODE_BURST : UI_MODE_SOLVE;
    if (keys && keys->getShiftKeyPressed()) {
        mode = UI_MODE_REPLAY;
        // Prefer the latest export. Older versions also stored text plans.
        if (dapath::game::hasReplay(id, facts.hash)) coins = false;
        else if (facts.platformer || !hasPlan(id, coins)) {
            if (!canCollect || !hasPlan(id, !coins)) {
                Notification::create("No replay for this level", NotificationIcon::Info)->show();
                return;
            }
            coins = !coins;
        }
    }
    tickrate::refresh();  // The resume key includes the current timing profile.
    arm(level, facts, mode, coins);
    if (resumestore::g_uiLevelHash && Mod::get()->getSettingValue<bool>("pathfind-resume")) {
        long long tick = -1;
        std::string why;
        resumestore::g_uiContinue = resumestore::find(id, resumeKeyFor(id), tick, why)
            == resumestore::Found::Usable;
    }
    log::info("Pathfind pressed on level {} ({}, resume={})", id, uiModeName(g_uiMode),
              resumestore::g_uiContinue);
    if (main) {
        enterMain(level);
        return;
    }
    auto* original = layer->getChildByIDRecursive("play-button");
    ForwardPlay pass(level);
    layer->onPlay(original ? static_cast<CCObject*>(original) : sender);
}

} // namespace playmenu

$on_mod(Loaded) {
    if (!gdsolver::exeguard::allowed()) return;
    playmenu::migrateSavedChoices();
    windowguard::noteLaunch();
}

static_assert(offsetof(LevelInfoLayer, m_isBusy) == gdoff::kLevelInfoBusy);
static_assert(offsetof(LevelInfoLayer, m_enterTransitionFinished) == gdoff::kLevelInfoTransitionDone);
static_assert(offsetof(LevelPage, m_isBusy) == gdoff::kLevelPageBusy);
static_assert(offsetof(EditLevelLayer, m_exiting) == gdoff::kEditLevelExiting);
static_assert(offsetof(GJGameLevel, m_requiredCoins) == gdoff::kLevelRequiredCoins);

class $modify(PlayMenuLevelInfoLayer, LevelInfoLayer) {
    GDSOLVER_HOOK_GUARD()
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;
        playmenu::addShortcut(this, menu_selector(PlayMenuLevelInfoLayer::onPathfind), false);
        return true;
    }
    void onPathfind(CCObject* sender) {
        if (m_isBusy || !m_enterTransitionFinished || !m_level || shouldDownloadLevel()) {
            Notification::create("Wait for the level to download", NotificationIcon::Info)->show();
            return;
        }
        playmenu::pathfind(this, sender, false);
    }
    void onPlay(CCObject* sender) {
        playmenu::beforePlay(m_level);
        LevelInfoLayer::onPlay(sender);
    }

    // GD can call onPlay again after confirming No Song or High Objects.
    void FLAlert_Clicked(FLAlertLayer* alert, bool btn2) {
        const int tag = alert ? alert->getTag() : 0;
        if ((tag == 9 || tag == 10) && m_level && g_uiArmedLevel == m_level) {
            if (!btn2) playmenu::cancelRequest();
            playmenu::ForwardPlay pass(btn2 ? m_level : nullptr);
            return LevelInfoLayer::FLAlert_Clicked(alert, btn2);
        }
        LevelInfoLayer::FLAlert_Clicked(alert, btn2);
    }
};

// The main-level wheel. The page past the last level (id -1) and the tower's (-2) are not
// levels; a level still locked behind secret coins gets the game's own "Locked" alert.
class $modify(PlayMenuLevelPage, LevelPage) {
    GDSOLVER_HOOK_GUARD()
    bool init(GJGameLevel* level) {
        if (!LevelPage::init(level)) return false;
        playmenu::addShortcut(this, menu_selector(PlayMenuLevelPage::onPathfind), true);
        refreshPathfind();
        return true;
    }
    void updateDynamicPage(GJGameLevel* level) {
        LevelPage::updateDynamicPage(level);
        refreshPathfind();
    }
    void refreshPathfind() {
        if (auto* menu = getChildByID("pathfind-menu"_spr))
            menu->setVisible(m_level && m_level->m_levelID.value() > 0);
    }
    void onPathfind(CCObject* sender) {
        if (m_isBusy || !m_level || m_level->m_levelID.value() <= 0) return;
        if (m_level->m_requiredCoins > GameStatsManager::sharedState()->getStat("8")) {
            LevelPage::onPlay(sender); // native locked-level alert
            return;
        }
        playmenu::pathfind(this, sender, true);
    }
    void onPlay(CCObject* sender) {
        playmenu::beforePlay(m_level);
        LevelPage::onPlay(sender);
    }
};

// A locally saved level. Its onPlay sets m_exiting and leaves; a second press finds it set.
class $modify(PlayMenuEditLevelLayer, EditLevelLayer) {
    GDSOLVER_HOOK_GUARD()
    bool init(GJGameLevel* level) {
        if (!EditLevelLayer::init(level)) return false;
        playmenu::addShortcut(this, menu_selector(PlayMenuEditLevelLayer::onPathfind), false);
        return true;
    }
    void onPathfind(CCObject* sender) {
        if (!m_exiting && m_level) playmenu::pathfind(this, sender, false);
    }
    void onPlay(CCObject* sender) {
        playmenu::beforePlay(m_level);
        EditLevelLayer::onPlay(sender);
    }
};

// Isolated UI smoke tests require a separate data-root and testuimenu=1.
// They use the same buttons and level transitions as a player.
class $modify(DaPathButtonTest, MenuLayer) {
    GDSOLVER_HOOK_GUARD()
    bool init() {
        if (!MenuLayer::init()) return false;
        static bool once = false;
        if (!once && Mod::get()->getLaunchArgument("data-root")) {
            once = true;
            this->scheduleOnce(schedule_selector(DaPathButtonTest::preview), 3.f);
        }
        return true;
    }

    void preview(float) {
        if (!g_testUiMenu) return;
        const std::string kind = g_cfg.uiShow;
        const bool shortcut = kind == "pathfind" || kind == "pathfindinfo";
        if (!shortcut && kind != "play" && kind != "playinfo") return;
        const bool info = kind == "pathfindinfo" || kind == "playinfo";
        GJGameLevel* level = nullptr;
        bool mainLevel = false;
        if (!g_cfg.levelFile.empty()) {
            std::ifstream f(g_cfg.levelFile, std::ios::binary);
            const std::string raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            level = GJGameLevel::create();
            level->m_levelName = "preview";
            level->m_levelID = g_cfg.levelId;
            level->m_levelType = info ? GJLevelType::Saved : GJLevelType::Editor;
            level->m_levelString = gdcompat::compressLevelString(raw);
        } else {
            level = GameLevelManager::get()->getMainLevel(g_cfg.levelId, false);
            mainLevel = true;
        }
        if (!level) return;
        auto* scene = mainLevel ? LevelSelectLayer::scene(g_cfg.levelId - 1)
                                : info ? LevelInfoLayer::scene(level, false)
                                       : EditLevelLayer::scene(level);
        if (!scene) return;
        CCDirector::sharedDirector()->replaceScene(scene);
        std::thread([id = g_cfg.levelId, shortcut] {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            Loader::get()->queueInMainThread([id, shortcut] {
                auto* scene = CCDirector::sharedDirector()->getRunningScene();
                auto findLayer = [id](auto&& self, CCNode* node) -> CCNode* {
                    if (!node || !node->isVisible()) return nullptr;
                    if (auto* menu = node->getChildByID("pathfind-menu"_spr); menu && menu->isVisible()) {
                        auto* page = typeinfo_cast<LevelPage*>(node);
                        if (page && (!page->m_level || page->m_level->m_levelID.value() != id)) return nullptr;
                        return node;
                    }
                    if (node->getChildrenCount())
                        for (auto* c : CCArrayExt<CCNode*>(node->getChildren()))
                            if (auto* result = self(self, c)) return result;
                    return nullptr;
                };
                auto* node = findLayer(findLayer, scene);
                if (!node) { writeResult("entry: missing level layer"); return; }
                writeResult(shortcut ? "entry: pressing Pathfind" : "entry: pressing Play");
                if (shortcut) {
                    auto* button = node->getChildByIDRecursive("pathfind-button"_spr);
                    if (auto* item = typeinfo_cast<CCMenuItemSpriteExtra*>(button)) item->activate();
                    else writeResult("entry: missing button");
                    return;
                }
                auto play = [node](auto* layer) {
                    // Simulate a previous request interrupted before level entry.
                    g_uiArmedLevel = layer->m_level;
                    auto* button = node->getChildByIDRecursive("play-button");
                    if (auto* item = typeinfo_cast<CCMenuItemSpriteExtra*>(button)) item->activate();
                    else layer->onPlay(nullptr); // Geode's optional node IDs are absent
                };
                if (auto* page = typeinfo_cast<LevelPage*>(node)) play(page);
                else if (auto* info = typeinfo_cast<LevelInfoLayer*>(node)) play(info);
                else if (auto* edit = typeinfo_cast<EditLevelLayer*>(node)) play(edit);
            });
        }).detach();
    }
};
