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
        std::uint32_t levelObjects = 0;
        std::uint32_t objectsAhead = 0;
        float playerX = 0.f;
        float playerY = 0.f;
        float nearestObjectDistance = -1.f;
        bool deathCounted = false;
        bool levelScanned = false;
        PlayLayer* currentLayer = nullptr;
    };

    LiveTelemetry g_live;

    void scanLevel(PlayLayer* layer, float playerX) {
        g_live.levelObjects = 0;
        g_live.objectsAhead = 0;
        g_live.nearestObjectDistance = -1.f;

        if (!layer || !layer->m_objects) return;

        auto count = layer->m_objects->count();
        g_live.levelObjects = static_cast<std::uint32_t>(count);

        for (unsigned int i = 0; i < count; ++i) {
            auto object = typeinfo_cast<GameObject*>(layer->m_objects->objectAtIndex(i));
            if (!object) continue;

            float objectX = object->getPositionX();
            float distance = objectX - playerX;

            if (distance > 0.f && distance <= 300.f) {
                g_live.objectsAhead++;
                if (g_live.nearestObjectDistance < 0.f ||
                    distance < g_live.nearestObjectDistance) {
                    g_live.nearestObjectDistance = distance;
                }
            }
        }

        g_live.levelScanned = true;
        log::info("GD-NEURO: level scan complete. Objects: {}, objects within 300 units: {}.",
            g_live.levelObjects, g_live.objectsAhead);
    }
}

class $modify(NeuroPlayLayer, PlayLayer) {
    void update(float dt) {
        PlayLayer::update(dt);

        if (g_live.currentLayer != this) {
            g_live.currentLayer = this;
            g_live.attempts++;
            g_live.deathCounted = false;
            g_live.levelScanned = false;
            log::info("GD-NEURO: READING THE LEVEL...");
        }

        auto player = m_player1;
        if (!player) return;

        g_live.observations++;
        g_live.playerX = player->getPositionX();
        g_live.playerY = player->getPositionY();

        // Wait until the level's object array is populated before scanning.
        if (!g_live.levelScanned && m_objects && m_objects->count() > 0) {
            scanLevel(this, g_live.playerX);
        }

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
        if (!MenuLayer::init()) return false;

        auto menu = this->getChildByID("bottom-menu");
        if (!menu) {
            log::warn("GD-NEURO: bottom-menu was not found.");
            return true;
        }

        auto label = CCLabelBMFont::create("NEURO", "goldFont.fnt");
        if (!label) return true;

        auto button = CCMenuItemSpriteExtra::create(
            label, this, menu_selector(NeuroMenuLayer::onNeuroPressed)
        );
        if (!button) return true;

        button->setID("gd-neuro-button"_spr);
        menu->addChild(button);
        menu->updateLayout();

        log::info("GD-NEURO v0.3.0 loaded. Experimental level scanner ready.");
        return true;
    }

    void onNeuroPressed(CCObject*) {
        std::string coach = "WAIT — no safe click timing is available yet.";
        if (g_live.nearestObjectDistance >= 0.f) {
            coach = "OBJECT AHEAD — prepare and watch the gameplay.";
        } else if (g_live.levelScanned) {
            coach = "WAIT — no nearby level objects detected.";
        }

        auto message = fmt::format(
            "GD-NEURO v0.3.0\n\n"
            "LEVEL SCANNER: {}\n"
            "Objects in level: {}\n"
            "Objects within 300 units: {}\n"
            "Nearest object distance: {}\n\n"
            "LIVE PLAYER DATA\n"
            "Frame observations: {}\n"
            "PlayLayer entries: {}\n"
            "Deaths observed: {}\n"
            "Player position: x={:.1f}, y={:.1f}\n\n"
            "COACH: {}\n\n"
            "This is preliminary object-awareness, not precise jump timing. "
            "The scanner does not yet distinguish every hazard type.",
            g_live.levelScanned ? "COMPLETE" : "WAITING FOR LEVEL",
            g_live.levelObjects,
            g_live.objectsAhead,
            g_live.nearestObjectDistance < 0.f
                ? std::string("unknown")
                : fmt::format("{:.1f}", g_live.nearestObjectDistance),
            g_live.observations,
            g_live.attempts,
            g_live.deaths,
            g_live.playerX,
            g_live.playerY,
            coach
        );

        FLAlertLayer::create("GD-NEURO COACH", message, "OK")->show();
    }
};
