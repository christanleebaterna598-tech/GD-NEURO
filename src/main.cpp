#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include "Brain.hpp"
#include <chrono>
#include <cstdint>
#include <string>

using namespace geode::prelude;

namespace {
    gdneuro::Brain g_brain;

    using Clock = std::chrono::steady_clock;

    long long msSince(Clock::time_point t) {
        if (t == Clock::time_point{}) return -1;
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            Clock::now() - t).count();
    }

    // Per-level state. Fully reset in PlayLayer::onQuit.
    // DIAGNOSTIC ONLY: provisionalAttempts and destroyEvents are unverified
    // and must NOT be used as training data for Brain.
    struct LiveTelemetry {
        std::uint64_t observations = 0;
        std::uint32_t provisionalAttempts = 0;
        std::uint32_t destroyEvents = 0;
        std::uint32_t levelObjects = 0;
        std::uint32_t objectsAhead = 0;
        float playerX = 0.f;
        float playerY = 0.f;
        float nearestObjectDistance = -1.f;
        bool destroyEventCountedThisAttempt = false;
        bool levelScanned = false;
        bool sessionActive = false;
        std::uint64_t updatesSinceReset = 0;
        Clock::time_point lastReset{};
    };

    LiveTelemetry g_live;

    // Lifetime statistics. Never cleared by onQuit.
    struct LifetimeStats {
        std::uint32_t provisionalAttempts = 0;
        std::uint32_t destroyEvents = 0;
        std::uint32_t resetCalls = 0;
        std::uint32_t ignoredResets = 0;
        std::uint64_t postUpdateCalls = 0;
        std::uint64_t orphanPostUpdates = 0;
        bool orphanLogged = false;
        Clock::time_point lastQuit{};
    };

    LifetimeStats g_total;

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
    void resetLevel() {
        PlayLayer::resetLevel();

        g_total.resetCalls++;
        const bool first = !g_live.sessionActive;
        const bool hadTicks = g_live.updatesSinceReset > 0;

        log::info("GD-NEURO[diag]: resetLevel #{} first={} ticksSincePrev={} "
                  "destroyEventSincePrev={} msSincePrev={}",
            g_total.resetCalls, first, g_live.updatesSinceReset,
            g_live.destroyEventCountedThisAttempt, msSince(g_live.lastReset));

        g_live.sessionActive = true;
        g_total.orphanLogged = false;

        // Provisional: this does not prove the reset is a distinct attempt.
        if (first || hadTicks) {
            g_live.provisionalAttempts++;
            g_total.provisionalAttempts++;
        } else {
            g_total.ignoredResets++;
            log::info("GD-NEURO[diag]: reset not counted (no ticks since previous).");
        }

        g_live.updatesSinceReset = 0;
        g_live.destroyEventCountedThisAttempt = false;
        g_live.lastReset = Clock::now();
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (!g_live.sessionActive) {
            log::info("GD-NEURO[diag]: destroy event ignored, no active session.");
        } else if (player && !g_live.destroyEventCountedThisAttempt) {
            g_live.destroyEventCountedThisAttempt = true;
            g_live.destroyEvents++;
            g_total.destroyEvents++;
            log::info("GD-NEURO: destroy event at x={:.1f}, y={:.1f}.",
                player->getPositionX(), player->getPositionY());
        }
        PlayLayer::destroyPlayer(player, object);
    }

    void onQuit() {
        PlayLayer::onQuit();
        log::info("GD-NEURO[diag]: onQuit. provisionalAttempts={} ticks={} destroyEvents={}.",
            g_live.provisionalAttempts, g_live.observations, g_live.destroyEvents);
        g_live = LiveTelemetry{};
        g_total.lastQuit = Clock::now();
        g_total.orphanLogged = false;
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        g_total.postUpdateCalls++;

        if (!g_live.sessionActive) {
            g_total.orphanPostUpdates++;
            if (!g_total.orphanLogged) {
                g_total.orphanLogged = true;
                log::info("GD-NEURO[diag]: postUpdate with no session, msSinceQuit={}.",
                    msSince(g_total.lastQuit));
            }
            return;
        }

        if (++g_live.updatesSinceReset == 1) {
            log::info("GD-NEURO[diag]: first tick after reset, msAfterReset={}.",
                msSince(g_live.lastReset));
        }

        auto player = m_player1;
        if (!player) return;

        g_live.observations++;
        g_live.playerX = player->getPositionX();
        g_live.playerY = player->getPositionY();

        if (!g_live.levelScanned && m_objects && m_objects->count() > 0) {
            scanLevel(this, g_live.playerX);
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
            "Attempts (provisional): {}\n"
            "Destroy events: {}\n"
            "Lifetime: {} provisional attempts, {} destroy events\n"
            "Diag resets: {} ({} not counted)\n"
            "Diag postUpdates: {} ({} orphan)\n"
            "Player position: x={:.1f}, y={:.1f}\n\n"
            "COACH: {}\n\n"
            "This is preliminary object-awareness, not precise jump timing. "
            "The scanner does not yet distinguish every hazard type. "
            "Attempt and destroy counts are diagnostic only.",
            g_live.levelScanned ? "COMPLETE" : "WAITING FOR LEVEL",
            g_live.levelObjects,
            g_live.objectsAhead,
            g_live.nearestObjectDistance < 0.f
                ? std::string("unknown")
                : fmt::format("{:.1f}", g_live.nearestObjectDistance),
            g_live.observations,
            g_live.provisionalAttempts,
            g_live.destroyEvents,
            g_total.provisionalAttempts,
            g_total.destroyEvents,
            g_total.resetCalls,
            g_total.ignoredResets,
            g_total.postUpdateCalls,
            g_total.orphanPostUpdates,
            g_live.playerX,
            g_live.playerY,
            coach
        );

        FLAlertLayer::create("GD-NEURO COACH", message, "OK")->show();
    }
};
