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
            mod->getSettingValue<bool>("input-spam-adaptive"),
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
        auto* mod = Mod::get();
        const auto& stats = ia::runtimeStats();
        std::string body = fmt::format(
            "Buffering: <co>{}</c>\nQueue limit: {}\nPreserve short taps: {}\nWait for full tick: {}\nWait for last callback: {}",
            mod->getSettingValue<bool>("enabled") ? "ENABLED" : "DISABLED",
            mod->getSettingValue<int64_t>("max-queued-edges"),
            mod->getSettingValue<bool>("preserve-short-taps") ? "ON" : "OFF",
            mod->getSettingValue<bool>("wait-for-full-tick") ? "ON" : "OFF",
            mod->getSettingValue<bool>("wait-for-last-tick") ? "ON" : "OFF");

        if (mod->getSettingValue<bool>("show-runtime-stats")) {
            const double averageAge = stats.queuedDelivered
                ? static_cast<double>(stats.totalQueueAgeUpdates) / stats.queuedDelivered : 0.0;
            body += fmt::format(
                "\n\n<cy>PHYSICS CALLBACKS</c>\nTotal: {}\nHalf-tick: {}\nFull-tick: {}\nLast-tick: {}"
                "\nLast physics dt: {} s\nLast callback half-tick: {}\nLast callback last-tick: {}"
                "\n\n<cy>INPUT QUEUE</c>\nCaptured: {}\nDelivered: {}\nFlushes: {}\nOverflows: {}"
                "\nPeak queue depth: {}\nCurrent queue depth: {}\nLast flush edges: {}\nLast flush average age: {} updates"
                "\nLifetime average age: {} updates\nMaximum observed age: {} updates"
                "\n\n<cy>RENDER/UPDATE (not physics ticks)</c>\nUpdate calls: {}\nLast update dt: {} s",
                stats.physicsCalls, stats.halfTickCalls, stats.fullTickCalls, stats.lastTickCalls,
                static_cast<double>(stats.lastPhysicsDelta), stats.lastWasHalfTick ? "yes" : "no",
                stats.lastWasLastTick ? "yes" : "no", stats.captured, stats.delivered,
                stats.flushes, stats.overflows, stats.peakQueue, stats.currentQueueDepth, stats.lastFlushEdges,
                stats.lastFlushAgeUpdates, averageAge, stats.maxQueueAgeUpdates,
                stats.updateCount, static_cast<double>(stats.lastDelta));
        }
        body += "\n\n<cr>Scheduling only: gravity, jump force, velocity and hitboxes are unchanged. Short-tap preservation may add up to one physics callback to a release.</c>";
        FLAlertLayer::create("Input Alignment Diagnostics", body.c_str(), "Close")->show();
    }
};
