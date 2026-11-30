#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include "Brain.hpp"

using namespace geode::prelude;

namespace {
    gdneuro::Brain g_brain;

    struct LiveTelemetry {
        std::uint64_t observations = 0;
        std::uint32_t attempts = 0;
        std::uint32_t deaths = 0;
        float playerX = 0.f;
        float playerY = 0.f;
        bool deathCounted = false;
        PlayLayer* currentLayer = nullptr;
    };

    LiveTelemetry g_live;
}

class $modify(NeuroPlayLayer, PlayLayer) {
    void update(float dt) {
        PlayLayer::update(dt);

        if (g_live.currentLayer != this) {
            g_live.currentLayer = this;
            g_live.attempts++;
            g_live.deathCounted = false;
            log::info("GD-NEURO: level observation started (attempt {}).", g_live.attempts);
        }

        auto player = m_player1;
        if (!player) return;

        g_live.observations++;
        g_live.playerX = player->getPositionX();
        g_live.playerY = player->getPositionY();

        if (player->m_isDead && !g_live.deathCounted) {
            g_live.deaths++;
            g_live.deathCounted = true;
            log::info("GD-NEURO: player death observed at x={:.1f}, y={:.1f}.",
                g_live.playerX, g_live.playerY);
        }
    }
};

class $modify(NeuroMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) {
            return false;
        }

        auto menu = this->getChildByID("bottom-menu");
        if (!menu) {
            log::warn("GD-NEURO: bottom-menu was not found.");
            return true;
        }

        auto label = CCLabelBMFont::create("NEURO", "goldFont.fnt");
        if (!label) {
            log::warn("GD-NEURO: could not create menu label.");
            return true;
        }

        auto button = CCMenuItemSpriteExtra::create(
            label,
            this,
            menu_selector(NeuroMenuLayer::onNeuroPressed)
        );

        if (!button) {
            log::warn("GD-NEURO: could not create menu button.");
            return true;
        }

        button->setID("gd-neuro-button"_spr);
        menu->addChild(button);
        menu->updateLayout();

        log::info("GD-NEURO v1.0.0 telemetry observer loaded. Known Q-states: {}",
            g_brain.knownStates());

        return true;
    }

    void onNeuroPressed(CCObject*) {
        auto message = fmt::format(
            "GD-NEURO v1.0.0\n\n"
            "LIVE TELEMETRY: ACTIVE\n"
            "Frame observations: {}\n"
            "PlayLayer entries observed: {}\n"
            "Deaths observed: {}\n"
            "Last player position: x={:.1f}, y={:.1f}\n\n"
            "NOT YET IMPLEMENTED:\n"
            "- Reading and scanning level obstacles\n"
            "- Predicting trajectory\n"
            "- CLICK NOW / WAIT guidance\n"
            "- Learning from completed attempts\n\n"
            "This release observes gameplay; it does not control the player.",
            g_live.observations,
            g_live.attempts,
            g_live.deaths,
            g_live.playerX,
            g_live.playerY
        );

        FLAlertLayer::create("GD-NEURO", message, "OK")->show();
    }
};
