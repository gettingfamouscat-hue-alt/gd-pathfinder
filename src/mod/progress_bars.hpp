#pragma once

namespace progressbars {

constexpr int BAR_TAG = 0x51D71;
constexpr float kBarW = 200.f, kBarH = 7.f, kRowH = kBarH + 12.f;

// Only the original level's extent is comparable across retries, slices
// and searches that start partway through a level.
inline void sampleSolve(PlayLayer* pl) {
    const double length = levelslice::displayLength(pl);
    const double player = pl->m_player1 ? pl->m_player1->getPositionX() : 0.;
    if (dpsolve::g_recordAttempt) {
        if (length > 1.) g_pathProgress.record(player / length);
        return;
    }

    const auto pr = dpbridge::progress();
    if (length > 1. && g_hudVerifiedX > 0.f)
        g_pathProgress.check(g_hudVerifiedX / length);
    if (pr.running) {
        if (length > 1.) g_pathProgress.plan(pr.x / length);
        else if (pr.horizon > pr.from)
            g_pathProgress.plan(double(pr.tick - pr.from) / double(pr.horizon - pr.from));
        return;
    }
    // Locally searched sections, pending installs and paused attempts
    // can move the player without checking any more of the route.
    if (g_paused || g_secSearching || secsolve::g_active || dpsolve::g_running.load()) return;
    if (length > 1. && g_tick > 0) {
        if (dpsolve::g_planClaimsGoal) g_pathProgress.plan(1.);
        g_pathProgress.check(player / length);
    }
}

class Bar : public cocos2d::CCNode {
    cocos2d::CCSprite* m_fill = nullptr;
    cocos2d::CCLayerColor* m_rectangle = nullptr;
    cocos2d::CCLabelBMFont* m_label = nullptr;
    float m_width = 0.f;
    int m_shown = -1;

public:
    static Bar* create() {
        auto* bar = new Bar();
        if (bar && bar->init()) {
            bar->autorelease();
            return bar;
        }
        delete bar;
        return nullptr;
    }

    bool init() override {
        using namespace cocos2d;
        if (!CCNode::init()) return false;
        setTag(BAR_TAG);
        setID("progress-bars"_spr);
        setZOrder(1 << 20);

        auto* groove = CCSprite::create("slidergroove2.png");
        if (groove) m_fill = CCSprite::create("sliderBar2.png");
        if (m_fill) {
            const auto size = groove->getTextureRect().size;
            groove->setScale(kBarW / std::max(size.width, 1.f));
            groove->setAnchorPoint({0.f, 0.5f});
            groove->setPosition({0.f, kBarH / 2.f});
            groove->setID("progress-groove");
            ccTexParams params{GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT};
            m_fill->getTexture()->setTexParameters(&params);
            m_fill->setColor({90, 180, 255});
            m_fill->setAnchorPoint({0.f, 0.f});
            m_width = size.width - 4.f;
            m_fill->setPosition({2.f, (size.height - 8.f) / 2.f});
            groove->addChild(m_fill, -1);
            addChild(groove);
        } else {
            addChild(CCLayerColor::create({0, 0, 0, 150}, kBarW, kBarH));
            m_rectangle = CCLayerColor::create({90, 180, 255, 255}, 0.f, kBarH);
            addChild(m_rectangle);
        }
        m_label = CCLabelBMFont::create("", "chatFont.fnt");
        m_label->setScale(0.45f);
        m_label->setAnchorPoint({0.f, 0.f});
        m_label->setPosition({0.f, kBarH + 2.f});
        m_label->setID("progress-text");
        addChild(m_label);
        return true;
    }

    void refresh(int tenths) {
        if (m_shown == tenths) return;
        const float fraction = tenths / 1000.f;
        if (m_fill) m_fill->setTextureRect({0.f, 0.f, fraction * m_width, 8.f});
        else m_rectangle->setContentSize({fraction * kBarW, kBarH});
        char text[40];
        snprintf(text, sizeof(text), "Pathfind   %d.%d%%", tenths / 10, tenths % 10);
        m_label->setString(text);
        if (g_testUiMenu && tenths / 10 != m_shown / 10)
            writeResult("pathfind progress: " + std::to_string(tenths) + " shown");
        m_shown = tenths;
    }
};

inline void updateBars(cocos2d::CCNode* parent, bool show, float& y) {
    if (!parent) return;
    auto* bar = static_cast<Bar*>(parent->getChildByTag(BAR_TAG));
    auto* pl = PlayLayer::get();
    const bool solve = showingSolve() && g_cfg.dpSolve;
    const bool burst = dapath::game::active() && !dapath::game::playingFile();
    const bool finished = botDriving() && g_pathProgress.showingClear();
    if (pl && !g_sessionOver && !finished) {
        if (solve) sampleSolve(pl);
        else if (burst) dapath::game::sampleBurstProgress(pl);
    }
    if (!show || !pl || !(solve || burst || finished)) {
        if (bar) bar->setVisible(false);
        return;
    }
    if (!bar) {
        bar = Bar::create();
        if (!bar) return;
        parent->addChild(bar);
    }
    bar->setVisible(true);
    bar->setPosition({10.f, y - kRowH});
    y -= kRowH + 3.f;
    bar->refresh(g_pathProgress.tenths());
}

} // namespace progressbars
