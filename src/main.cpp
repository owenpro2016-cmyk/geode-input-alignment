#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include "input_engine.hpp"

#include <algorithm>
#include <string>

using namespace geode::prelude;

namespace {
    void flushPending(GJBaseGameLayer* layer, ia::InputEngine& engine) {
        if (engine.empty()) return;

        auto& stats = ia::runtimeStats();
        auto events = engine.drain();

        engine.setDispatching(true);
        for (const auto& edge : events) {
            layer->handleButton(edge.down, edge.button, edge.player1);
            ++stats.delivered;
        }
        engine.setDispatching(false);

        ++stats.flushes;
        if (Mod::get()->getSettingValue<bool>("log-buffer-events")) {
            log::info(
                "[Input Alignment] flushed {} edges; delivered={}",
                events.size(),
                stats.delivered
            );
        }
    }
}

class $modify(InputAlignmentLayer, GJBaseGameLayer) {
    struct Fields {
        ia::InputEngine engine;
        uint64_t updateIndex = 0;
    };

    void handleButton(bool down, int button, bool isPlayer1) {
        auto* mod = Mod::get();
        auto& stats = ia::runtimeStats();

        if (m_fields->engine.isDispatching()) {
            // The flush routine accounts for replayed edges after this call.
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }

        if (!mod->getSettingValue<bool>("enabled")) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            ++stats.delivered;
            return;
        }

        const auto configuredLimit = mod->getSettingValue<int64_t>("max-queued-edges");
        const auto limit = static_cast<size_t>(std::max<int64_t>(8, configuredLimit));

        // Flush the older events before forwarding a new event. This preserves
        // chronological order when the queue reaches its safety limit.
        if (m_fields->engine.isFull(limit)) {
            ++stats.overflows;
            flushPending(this, m_fields->engine);
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            ++stats.delivered;
            return;
        }

        m_fields->engine.enqueue({ down, button, isPlayer1 }, m_fields->updateIndex);
        stats.peakQueue = std::max(stats.peakQueue, m_fields->engine.size());
    }

    void update(float dt) {
        auto& stats = ia::runtimeStats();
        ++m_fields->updateIndex;
        ++stats.updateCount;
        stats.lastDelta = dt;

        // A setting change must not silently discard a queued press/release.
        // Drain pending events before the normal game update, even if buffering
        // was switched off since the previous frame.
        if (!m_fields->engine.empty()) {
            flushPending(this, m_fields->engine);
        }

        GJBaseGameLayer::update(dt);
    }
};

class $modify(InputAlignmentPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        // PlayLayer::init in the 2.2091 bindings requires both arguments.
        if (!PlayLayer::init(level, dontCreateObjects)) return false;

        if (Mod::get()->getSettingValue<bool>("show-floating-button")) {
            addFloatingButton();
        }
        return true;
    }

    void addFloatingButton() {
        auto* menu = CCMenu::create();
        if (!menu) return;

        menu->setID("input-alignment-floating-menu"_spr);
        menu->setPosition(ccp(0, 0));

        // Use a built-in Geometry Dash sprite so the mod package has
        // no external texture dependency for the floating diagnostics button.
        auto* sprite = CCSprite::createWithSpriteFrameName("GJ_infoIcon_001.png");
        if (!sprite) return;
        sprite->setColor(ccc3(80, 220, 255));

        // Scale the visual node rather than the menu item so the click
        // animation does not reset its size.
        sprite->setScale(0.62f);

        auto* button = CCMenuItemSpriteExtra::create(
            sprite,
            this,
            menu_selector(InputAlignmentPlayLayer::onInputAlignmentButton)
        );
        if (!button) return;

        button->setID("input-alignment-floating-button"_spr);

        const auto winSize = CCDirector::get()->getWinSize();
        button->setPosition(ccp(winSize.width - 31.f, winSize.height * 0.56f));
        menu->addChild(button);
        this->addChild(menu, 9999);
    }

    void onInputAlignmentButton(CCObject*) {
        auto* mod = Mod::get();
        const auto enabled = mod->getSettingValue<bool>("enabled");
        const auto showStats = mod->getSettingValue<bool>("show-runtime-stats");
        const auto& stats = ia::runtimeStats();

        std::string body = fmt::format(
            "Buffering: <co>{}</c>\nMaximum queued edges: {}",
            enabled ? "ENABLED" : "DISABLED",
            mod->getSettingValue<int64_t>("max-queued-edges")
        );

        if (showStats) {
            body += fmt::format(
                "\n\n<cy>Runtime diagnostics</c>"
                "\nCaptured edges: {}"
                "\nDelivered edges: {}"
                "\nQueue flushes: {}"
                "\nQueue overflows: {}"
                "\nPeak queue depth: {}"
                "\nGame-layer updates: {}"
                "\nLast update delta: {:.5f} s",
                stats.captured,
                stats.delivered,
                stats.flushes,
                stats.overflows,
                stats.peakQueue,
                stats.updateCount,
                stats.lastDelta
            );
        }

        body += "\n\n<cr>Frame-boundary prototype: this is not exact physics-subtick scheduling.</c>";

        FLAlertLayer::create("Input Alignment", body.c_str(), "Close")->show();
    }
};
