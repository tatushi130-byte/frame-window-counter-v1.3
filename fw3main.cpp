#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/ui/GeodeUI.hpp>

#include <chrono>
#include <string>

#include "fwcore3.hpp"

using namespace geode::prelude;

namespace {
    fw::Tracker& tracker() {
        static fw::Tracker t;
        return t;
    }

    double nowSec() {
        using Clock = std::chrono::steady_clock;
        return std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
    }

    fw::Ranges readRanges() {
        auto* mod = Mod::get();
        fw::Ranges r;
        for (int i = 0; i < fw::kBuckets; ++i) {
            r[i].lo = static_cast<int>(mod->getSettingValue<int64_t>(fmt::format("b{}-min", i + 1)));
            r[i].hi = static_cast<int>(mod->getSettingValue<int64_t>(fmt::format("b{}-max", i + 1)));
        }
        return r;
    }

    fw::Config readConfig() {
        auto* mod = Mod::get();
        fw::Config c;
        c.renderMode = mod->getSettingValue<std::string>("mode") == "Render frames";
        c.tps = static_cast<int>(mod->getSettingValue<int64_t>("tps"));
        c.samples = static_cast<int>(mod->getSettingValue<int64_t>("samples"));
        c.gapSec = static_cast<double>(mod->getSettingValue<int64_t>("gap-ms")) / 1000.0;
        return c;
    }
}

// ---------------------------------------------------------------- HUD node
class FrameWindowHud : public CCNode {
protected:
    CCLabelBMFont* m_label = nullptr;   // stats, bottom right
    CCLabelBMFont* m_hist = nullptr;    // histogram, left side

    bool init() override {
        if (!CCNode::init()) return false;

        m_label = CCLabelBMFont::create("Window: -", "bigFont.fnt");
        m_label->setAnchorPoint({1.f, 0.f});
        m_label->setAlignment(kCCTextAlignmentRight);
        this->addChild(m_label);

        // histogram lives in its own node pinned to the left edge, vertically centred
        m_hist = CCLabelBMFont::create("", "bigFont.fnt");
        m_hist->setAnchorPoint({0.f, 0.5f});
        m_hist->setAlignment(kCCTextAlignmentLeft);

        auto winSize = CCDirector::get()->getWinSize();
        m_hist->setPosition({-(winSize.width - 8.f) + 8.f, winSize.height * 0.5f - 8.f});
        this->addChild(m_hist);

        this->setPosition({winSize.width - 8.f, 8.f});
        this->setID("frame-window-hud"_spr);
        this->scheduleUpdate();
        return true;
    }

    void update(float) override {
        auto* mod = Mod::get();
        tracker().tickRender();                       // one rendered frame passed

        auto s = tracker().stats();
        std::string text;
        if (s.n == 0) {
            // no spam burst right now, but still show the frames between the last two clicks
            if (tracker().hasLastWindow()) {
                text = fmt::format("Window: {:.1f} f\nClicks: {}", tracker().lastWindow(), tracker().totalClicks());
            } else {
                text = fmt::format("Window: -\nClicks: {}", tracker().totalClicks());
            }
        } else {
            text = fmt::format(
                "Window: {:.1f} f\nAvg {:.1f}  Min {:.1f}  Max {:.1f}\nCPS {:.1f}  Consistency {:.0f}%\nClicks: {}",
                s.last, s.mean, s.min, s.max, s.cps, s.consistency, tracker().totalClicks()
            );
        }

        auto scale = static_cast<float>(mod->getSettingValue<double>("scale"));
        auto opacity = static_cast<GLubyte>(mod->getSettingValue<int64_t>("opacity"));

        m_label->setVisible(mod->getSettingValue<bool>("show-stats"));
        m_label->setString(text.c_str());
        m_label->setScale(scale);
        m_label->setOpacity(opacity);

        // histogram: row 10 on top, row 1 at the bottom; each row label comes from the player's own ranges
        std::string hist;
        auto ranges = readRanges();
        auto counts = tracker().histogram(ranges);
        for (int i = fw::kBuckets - 1; i >= 0; --i) {
            hist += fmt::format("{}: {}{}", fw::label(ranges[i]), counts[i], i ? "\n" : "");
        }
        m_hist->setVisible(mod->getSettingValue<bool>("show-histogram"));
        m_hist->setString(hist.c_str());
        m_hist->setScale(scale);
        m_hist->setOpacity(opacity);
    }

public:
    static FrameWindowHud* create() {
        auto ret = new FrameWindowHud();
        if (ret && ret->init()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};

// ---------------------------------------------------------------- hooks
class $modify(FwPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;

        tracker().reset();
        if (auto hud = FrameWindowHud::create()) {
            m_uiLayer->addChild(hud, 100);
        }
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        tracker().reset();      // every attempt starts with clean numbers
    }
};

class $modify(FwPlayerObject, PlayerObject) {
    bool pushButton(PlayerButton button) {
        // player 1 only, so dual mode does not count one click twice
        if (button == PlayerButton::Jump && !m_isSecondPlayer && PlayLayer::get()) {
            tracker().click(nowSec(), readConfig());
        }
        return PlayerObject::pushButton(button);
    }
};

// Settings button inside the pause menu (top right) -> opens this mod's settings page
class $modify(FwPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        auto winSize = CCDirector::get()->getWinSize();
        auto sprite = ButtonSprite::create("FW Settings");
        sprite->setScale(0.7f);

        auto button = CCMenuItemSpriteExtra::create(
            sprite, nullptr, this, menu_selector(FwPauseLayer::onFwSettings)
        );

        auto menu = CCMenu::create();
        menu->setID("fw-settings-menu"_spr);
        menu->setPosition({winSize.width - 70.f, winSize.height - 28.f});
        menu->addChild(button);
        this->addChild(menu, 10);
    }

    void onFwSettings(CCObject*) {
        openSettingsPopup(Mod::get(), false);
    }
};
