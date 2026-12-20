#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include "input_engine.hpp"
#include <algorithm>
#include <string>
#include <vector>
using namespace geode::prelude;

namespace {
void flushPending(GJBaseGameLayer* layer, ia::InputEngine& engine, uint64_t updateIndex) {
    if (engine.empty()) return;
    auto& stats = ia::runtimeStats();
    auto events = engine.drain();
    uint64_t flushAgeTotal = 0;
    uint64_t flushAgeMax = 0;
    uint64_t deliveredThisFlush = 0;
    std::vector<std::pair<int, bool>> pressedThisFlush;

    engine.setDispatching(true);
    for (const auto& edge : events) {
        const auto age = updateIndex >= edge.capturedAtUpdate ? updateIndex - edge.capturedAtUpdate : 0;
        flushAgeTotal += age;
        flushAgeMax = std::max(flushAgeMax, age);

        if (edge.down) {
            pressedThisFlush.emplace_back(edge.button, edge.player1);
        }
        else if (Mod::get()->getSettingValue<bool>("preserve-short-taps")) {
            auto pressed = std::find(pressedThisFlush.begin(), pressedThisFlush.end(),
                std::make_pair(edge.button, edge.player1));
            if (pressed != pressedThisFlush.end()) {
                // If press and release landed between the same two physics callbacks,
                // deliver the press now and keep its release for the next callback.
                // This prevents a short tap from collapsing into a zero-tick hold.
                engine.defer(edge);
                pressedThisFlush.erase(pressed);
                continue;
            }
        }

        layer->handleButton(edge.down, edge.button, edge.player1);
        ++stats.delivered;
        ++deliveredThisFlush;
    }
    engine.setDispatching(false);

    ++stats.flushes;
    stats.queuedDelivered += deliveredThisFlush;
    stats.currentQueueDepth = engine.size();
    stats.lastFlushEdges = deliveredThisFlush;
    stats.lastFlushAgeUpdates = events.empty() ? 0 : flushAgeTotal / events.size();
    stats.totalQueueAgeUpdates += flushAgeTotal;
    stats.maxQueueAgeUpdates = std::max(stats.maxQueueAgeUpdates, flushAgeMax);

    if (Mod::get()->getSettingValue<bool>("log-buffer-events")) {
        log::info("[Input Alignment] physics flush: {} delivered, {} deferred, avg age={} updates, max age={} updates",
            deliveredThisFlush, engine.size(), stats.lastFlushAgeUpdates, flushAgeMax);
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
        if (m_fields->engine.isFull(limit)) {
            ++stats.overflows;
            if (mod->getSettingValue<bool>("flush-on-overflow")) {
                flushPending(this, m_fields->engine, m_fields->updateIndex);
            }
            else {
                GJBaseGameLayer::handleButton(down, button, isPlayer1);
                ++stats.delivered;
                return;
            }
        }
        m_fields->engine.enqueue(
            {down, button, isPlayer1}, m_fields->updateIndex,
            mod->getSettingValue<bool>("input-spam-enabled"),
            static_cast<int>(mod->getSettingValue<int64_t>("input-spam-target-cps")),
            mod->getSettingValue<float>("input-spam-delay-ms"));
        stats.peakQueue = std::max(stats.peakQueue, m_fields->engine.size());
        stats.currentQueueDepth = m_fields->engine.size();
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto& stats = ia::runtimeStats();
        ++stats.physicsCalls;
        stats.lastPhysicsDelta = dt;
        stats.lastWasHalfTick = isHalfTick;
        stats.lastWasLastTick = isLastTick;
        if (isHalfTick) ++stats.halfTickCalls;
        else ++stats.fullTickCalls;
        if (isLastTick) ++stats.lastTickCalls;

        const bool waitForFullTick = Mod::get()->getSettingValue<bool>("wait-for-full-tick");
        const bool waitForLastTick = Mod::get()->getSettingValue<bool>("wait-for-last-tick");
        const bool fullTickAllowed = !waitForFullTick || !isHalfTick;
        const bool lastTickAllowed = !waitForLastTick || isLastTick;
        if (fullTickAllowed && lastTickAllowed) {
            flushPending(this, m_fields->engine, m_fields->updateIndex);
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }

    void update(float dt) {
        auto& stats = ia::runtimeStats();
        ++m_fields->updateIndex;
        ++stats.updateCount;
        stats.lastDelta = dt;
        GJBaseGameLayer::update(dt);
    }
};

class $modify(InputAlignmentPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (Mod::get()->getSettingValue<bool>("show-floating-button")) addFloatingButton();
        return true;
    }

    void addFloatingButton() {
        auto* menu = CCMenu::create();
        if (!menu) return;
        menu->setID("input-alignment-floating-menu"_spr);
        menu->setPosition(ccp(0, 0));
        auto* sprite = CCSprite::createWithSpriteFrameName("GJ_infoIcon_001.png");
        if (!sprite) return;
        sprite->setColor(ccc3(80, 220, 255));
        sprite->setScale(0.62f);
        auto* button = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(InputAlignmentPlayLayer::onInputAlignmentButton));
        if (!button) return;
        button->setID("input-alignment-floating-button"_spr);
        const auto winSize = CCDirector::get()->getWinSize();
        button->setPosition(ccp(winSize.width - 31.f, winSize.height * 0.56f));
        menu->addChild(button);
        this->addChild(menu, 9999);
    }

    void onInputAlignmentButton(CCObject*) {
        showQuickSettings(0);
    }

    void showQuickSettings(int page) {
        auto* mod = Mod::get();
        if (page == 0) {
            const bool value = mod->getSettingValue<bool>("enabled");
            createQuickPopup("Input Alignment", fmt::format(
                "Input buffering: <cy>{}</c>\nReplay captured press/release events on physics callbacks.",
                value ? "ON" : "OFF"), "Toggle", "Next",
                [this, value](FLAlertLayer*, bool toggle) {
                    if (toggle) Mod::get()->setSettingValue<bool>("enabled", !value);
                    showQuickSettings(1);
                });
        }
        else if (page == 1) {
            const bool value = mod->getSettingValue<bool>("input-spam-enabled");
            createQuickPopup("Input Spam", fmt::format(
                "Cadence scheduling: <cy>{}</c>\nConfigured rate: {} CPS (schedules captured taps; does not invent missing taps).",
                value ? "ON" : "OFF", mod->getSettingValue<int64_t>("input-spam-target-cps")),
                "Toggle", "Next", [this, value](FLAlertLayer*, bool toggle) {
                    if (toggle) Mod::get()->setSettingValue<bool>("input-spam-enabled", !value);
                    showQuickSettings(2);
                });
        }
        else if (page == 2) {
            const bool value = mod->getSettingValue<bool>("preserve-short-taps");
            createQuickPopup("Click Recovery", fmt::format(
                "Short-tap protection: <cy>{}</c>\nA release can be deferred one eligible callback when both edges arrive together.",
                value ? "ON" : "OFF"), "Toggle", "Next",
                [this, value](FLAlertLayer*, bool toggle) {
                    if (toggle) Mod::get()->setSettingValue<bool>("preserve-short-taps", !value);
                    showQuickSettings(3);
                });
        }
        else if (page == 3) {
            const bool value = mod->getSettingValue<bool>("show-floating-button");
            createQuickPopup("Floating Button", fmt::format(
                "Floating icon setting: <cy>{}</c>\nChanging this setting applies the visibility preference next time a level is opened.",
                value ? "ON" : "OFF"), "Toggle", "Close",
                [value](FLAlertLayer*, bool toggle) {
                    if (toggle) Mod::get()->setSettingValue<bool>("show-floating-button", !value);
                });
        }
    }
};
