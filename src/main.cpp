#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include "Brain.hpp"

using namespace geode::prelude;

namespace {
    gdneuro::Brain g_brain;
}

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

        log::info("GD-NEURO prototype loaded. Known Q-states: {}",
            g_brain.knownStates());

        return true;
    }

    void onNeuroPressed(CCObject*) {
        auto message = fmt::format(
            "GD-NEURO v0.1.0 is loaded.\n\n"
            "Learning core: READY\n"
            "Known states: {}\n"
            "Exploration: {:.0f}%\n\n"
            "Live gameplay observation and jump control are not connected yet.",
            g_brain.knownStates(),
            g_brain.explorationRate() * 100.f
        );

        FLAlertLayer::create("GD-NEURO", message, "OK")->show();
    }
};
