#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include "Brain.hpp"

#include <cmath>
#include <cstdint>
#include <vector>
#include <limits>
#include <algorithm>

using namespace geode::prelude;

namespace {
    // Present but completely dormant in v0.3.0.
    gdneuro::Brain g_brain;

    constexpr float kPhysicsHz    = 240.f;
    constexpr float kPhysicsDt    = 1.f / kPhysicsHz;
    constexpr int   kHorizonTicks = 96;          // ~0.4 s
    constexpr float kCacheEpsPos  = 0.5f;
    constexpr float kCacheEpsVel  = 0.05f;

    struct LiveTelemetry {
        std::uint64_t observations     = 0;
        std::uint32_t playLayerEntries = 0;   // NOT claimed to be attempt count
        std::uint32_t deaths           = 0;
        float playerX                  = 0.f;
        float playerY                  = 0.f;
        float yVelocity                = 0.f;
        bool  deathCounted             = false;
        bool  isCube                   = false;
        PlayLayer* currentLayer        = nullptr;
    };

    struct TrajectoryCache {
        bool  valid             = false;
        bool  enabled           = true;      // session ON/OFF toggle
        bool  wasCube           = false;
        bool  needsRedraw       = true;
        float lastX             = 0.f;
        float lastY             = 0.f;
        float lastYVel          = 0.f;
        float lastGravity       = 0.f;
        float lastGravityMod    = 1.f;
        float lastXSpeedPerTick = 0.f;       // added to cache key
        bool  lastUpsideDown    = false;
        bool  lastOnGround      = false;
        std::vector<cocos2d::CCPoint> points;
        cocos2d::CCDrawNode* drawNode = nullptr;
    };

    LiveTelemetry   g_live;
    TrajectoryCache g_traj;

    float g_prevX    = 0.f;
    bool  g_hasPrevX = false;

    void destroyDrawNode() {
        if (!g_traj.drawNode) return;
        g_traj.drawNode->removeFromParentAndCleanup(true);
        g_traj.drawNode = nullptr;
        g_traj.needsRedraw = true;
    }

    void ensureDrawNode(PlayLayer* layer) {
        if (!layer) return;
        if (g_traj.drawNode && g_traj.drawNode->getParent() == layer) return;

        destroyDrawNode();
        g_traj.drawNode = cocos2d::CCDrawNode::create();
        if (!g_traj.drawNode) return;
        g_traj.drawNode->setID("gd-neuro-trajectory"_spr);
        layer->addChild(g_traj.drawNode, 1000);
        g_traj.needsRedraw = true;
    }

    bool isCubeMode(PlayerObject* player) {
        if (!player) return false;
        return !player->m_isShip
            && !player->m_isBird
            && !player->m_isBall
            && !player->m_isDart
            && !player->m_isRobot
            && !player->m_isSpider
            && !player->m_isSwing;
    }

    void invalidateTrajectory() {
        g_traj.valid = false;
        g_traj.points.clear();
        g_traj.needsRedraw = true;
        if (g_traj.drawNode) {
            g_traj.drawNode->clear();
        }
    }

    void resetHorizontalMeasurement() {
        g_hasPrevX = false;
        g_prevX    = 0.f;
    }

    // Snapshot helper used by both airborne and grounded paths.
    void snapshotCacheState(PlayerObject* player, float xSpeedPerTick, bool wasCube) {
        g_traj.lastX             = player->getPositionX();
        g_traj.lastY             = player->getPositionY();
        g_traj.lastYVel          = static_cast<float>(player->m_yVelocity);
        g_traj.lastGravity       = static_cast<float>(player->m_gravity);
        g_traj.lastGravityMod    = player->m_gravityMod;
        g_traj.lastXSpeedPerTick = xSpeedPerTick;
        g_traj.lastUpsideDown    = player->m_isUpsideDown;
        g_traj.lastOnGround      = player->m_isOnGround;
        g_traj.wasCube           = wasCube;
    }

    // Airborne free-fall approximation only.
    // Gravity integration remains an unverified simplification of real PlayerObject physics.
    void recomputeTrajectory(PlayerObject* player, float xSpeedPerTick) {
        g_traj.points.clear();
        g_traj.needsRedraw = true;

        if (!player || !g_traj.enabled) {
            g_traj.valid = false;
            return;
        }

        // Grounded: cache an empty result so we do not recompute every frame.
        if (player->m_isOnGround) {
            g_traj.valid = true;          // empty but valid cache
            snapshotCacheState(player, xSpeedPerTick, true);
            return;
        }

        const float x0   = player->getPositionX();
        const float y0   = player->getPositionY();
        double yVel      = player->m_yVelocity;
        const float grav = static_cast<float>(player->m_gravity);
        const float gMod = player->m_gravityMod;
        const bool  up   = player->m_isUpsideDown;
        const float flip = up ? -1.f : 1.f;

        float x = x0;
        float y = y0;

        g_traj.points.reserve(static_cast<size_t>(kHorizonTicks) + 1);
        g_traj.points.push_back({x, y});

        for (int i = 0; i < kHorizonTicks; ++i) {
            yVel += static_cast<double>(-grav * gMod * kPhysicsDt * flip);
            y    += static_cast<float>(yVel * kPhysicsDt);
            x    += xSpeedPerTick;
            g_traj.points.push_back({x, y});
        }

        g_traj.valid = true;
        snapshotCacheState(player, xSpeedPerTick, true);
    }

    bool cacheNeedsUpdate(PlayerObject* player, float xSpeedPerTick) {
        if (!g_traj.valid) return true;
        if (!player) return true;

        const bool nowCube = isCubeMode(player);
        if (nowCube != g_traj.wasCube) return true;

        if (std::fabs(player->getPositionX() - g_traj.lastX) > kCacheEpsPos) return true;
        if (std::fabs(player->getPositionY() - g_traj.lastY) > kCacheEpsPos) return true;
        if (std::fabs(static_cast<float>(player->m_yVelocity) - g_traj.lastYVel) > kCacheEpsVel) return true;
        if (std::fabs(static_cast<float>(player->m_gravity) - g_traj.lastGravity) > 0.001f) return true;
        if (std::fabs(player->m_gravityMod - g_traj.lastGravityMod) > 0.001f) return true;
        if (player->m_isUpsideDown != g_traj.lastUpsideDown) return true;
        if (player->m_isOnGround  != g_traj.lastOnGround)  return true;

        // Horizontal speed tolerance: relative + small absolute floor.
        // Avoids both over-invalidation on normal noise and under-invalidation on real speed changes.
        const float speedTol = std::max(0.05f * std::fabs(g_traj.lastXSpeedPerTick), 0.02f);
        if (std::fabs(xSpeedPerTick - g_traj.lastXSpeedPerTick) > speedTol) return true;

        return false;
    }

    void drawCachedTrajectory() {
        if (!g_traj.drawNode) return;
        if (!g_traj.needsRedraw) return;

        g_traj.drawNode->clear();
        g_traj.needsRedraw = false;

        if (!g_traj.valid || !g_traj.enabled || g_traj.points.size() < 2) return;

        auto const& pts = g_traj.points;
        for (size_t i = 1; i < pts.size(); ++i) {
            g_traj.drawNode->drawSegment(
                pts[i - 1], pts[i], 1.2f,
                cocos2d::ccc4f(0.2f, 1.0f, 0.4f, 0.75f)
            );
        }
    }
} // namespace

class $modify(NeuroPlayLayer, PlayLayer) {
    void update(float dt) {
        // Correct non-recursive base call (Geode $modify pattern).
        PlayLayer::update(dt);

        // Layer change / new entry
        if (g_live.currentLayer != this) {
            destroyDrawNode();
            invalidateTrajectory();
            resetHorizontalMeasurement();

            g_live.currentLayer = this;
            g_live.playLayerEntries++;
            g_live.deathCounted = false;
            log::info("GD-NEURO: new PlayLayer entry.");
        }

        auto* player = m_player1;
        if (!player) {
            invalidateTrajectory();
            return;
        }

        g_live.observations++;
        g_live.playerX   = player->getPositionX();
        g_live.playerY   = player->getPositionY();
        g_live.yVelocity = static_cast<float>(player->m_yVelocity);
        g_live.isCube    = isCubeMode(player);

        // Death telemetry
        if (player->m_isDead && !g_live.deathCounted) {
            g_live.deaths++;
            g_live.deathCounted = true;
            log::info("GD-NEURO: death at x={:.1f}, y={:.1f}.",
                g_live.playerX, g_live.playerY);
            invalidateTrajectory();
        }

        // Not drawing: disabled, non-Cube, or dead
        if (!g_traj.enabled || !g_live.isCube || player->m_isDead) {
            invalidateTrajectory();
            g_prevX    = g_live.playerX;
            g_hasPrevX = true;
            return;
        }

        ensureDrawNode(this);

        // Measured horizontal displacement this render frame
        float measuredDx = 0.f;
        if (g_hasPrevX) {
            measuredDx = g_live.playerX - g_prevX;
        }
        g_prevX    = g_live.playerX;
        g_hasPrevX = true;

        // Convert to per-physics-tick speed using real update dt.
        float xSpeedPerTick = 0.f;
        if (dt > 1e-6f && std::isfinite(dt) && std::isfinite(measuredDx)) {
            xSpeedPerTick = (measuredDx / dt) * kPhysicsDt;
        }

        if (cacheNeedsUpdate(player, xSpeedPerTick)) {
            recomputeTrajectory(player, xSpeedPerTick);
        }

        drawCachedTrajectory();
    }

    void onQuit() {
        destroyDrawNode();
        invalidateTrajectory();
        resetHorizontalMeasurement();
        g_live.currentLayer = nullptr;
        PlayLayer::onQuit();
    }

    void resetLevel() {
        destroyDrawNode();
        invalidateTrajectory();
        resetHorizontalMeasurement();
        g_live.deathCounted = false;
        PlayLayer::resetLevel();
    }
};

class $modify(NeuroMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;

        auto* menu = this->getChildByID("bottom-menu");
        if (!menu) {
            log::warn("GD-NEURO: bottom-menu was not found.");
            return true;
        }

        auto* label = CCLabelBMFont::create("NEURO", "goldFont.fnt");
        if (!label) return true;

        auto* button = CCMenuItemSpriteExtra::create(
            label, this, menu_selector(NeuroMenuLayer::onNeuroPressed)
        );
        if (!button) return true;

        button->setID("gd-neuro-button"_spr);
        menu->addChild(button);
        menu->updateLayout();

        log::info("GD-NEURO v0.3.0 loaded. Cube trajectory coach ready (Brain dormant).");
        return true;
    }

    void onNeuroPressed(CCObject*) {
        g_traj.enabled = !g_traj.enabled;

        if (!g_traj.enabled) {
            destroyDrawNode();
            invalidateTrajectory();
        }

        const char* status = g_traj.enabled ? "ON" : "OFF";
        const char* mode   = g_live.isCube ? "Cube" : "Non-Cube (prediction idle)";
        const char* cache  = g_traj.valid
            ? (g_traj.points.empty() ? "valid (empty/grounded)" : "valid")
            : "invalid";

        auto message = fmt::format(
            "GD-NEURO v0.3.0 – Trajectory Coach\n\n"
            "Trajectory: {}\n"
            "Mode: {}\n"
            "Cache: {}\n"
            "Horizon: {} ticks (~{:.2f} s)\n\n"
            "LIVE TELEMETRY\n"
            "Frame observations: {}\n"
            "PlayLayer entries: {}\n"
            "Deaths observed: {}\n"
            "Player: x={:.1f}, y={:.1f}, yVel={:.2f}\n\n"
            "LIMITATIONS\n"
            "• Cube + airborne free-fall approximation only\n"
            "• Grounded Cube caches empty path (no floor clip)\n"
            "• Uses live m_gravity / m_gravityMod / flip\n"
            "• Gravity integration is an unverified simplification\n"
            "• No collision, slopes, pads, orbs, portals\n"
            "• Horizontal speed measured from real dt + cached\n"
            "• Visual aid only – zero input injection\n"
            "• Brain remains completely dormant\n\n"
            "Tap NEURO again to toggle the overlay.",
            status,
            mode,
            cache,
            kHorizonTicks,
            kHorizonTicks / kPhysicsHz,
            g_live.observations,
            g_live.playLayerEntries,
            g_live.deaths,
            g_live.playerX,
            g_live.playerY,
            g_live.yVelocity
        );

        FLAlertLayer::create("GD-NEURO COACH", message, "OK")->show();
    }
};
