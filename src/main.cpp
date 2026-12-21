#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include "input_engine.hpp"
#include <algorithm>
#include <string>
#include <vector>
#include <cmath>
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
        } else if (Mod::get()->getSettingValue<bool>("preserve-short-taps")) {
            auto pressed = std::find(pressedThisFlush.begin(), pressedThisFlush.end(),
                std::make_pair(edge.button, edge.player1));
            if (pressed != pressedThisFlush.end()) {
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
        log::info("[Input Alignment] buffer flush: {} delivered, {} deferred, avg age={} updates, max age={} updates",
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

        // Replayed edges must go straight to the game, never back into the queue.
        if (m_fields->engine.isDispatching()) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }

        if (!mod->getSettingValue<bool>("buffer-enabled")) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            ++stats.captured;
            ++stats.delivered;
            return;
        }

        const bool spam = mod->getSettingValue<bool>("input-spam-enabled");
        const int cps = static_cast<int>(std::clamp<int64_t>(
            mod->getSettingValue<int64_t>("input-spam-target-cps"), 10, 18));
        const float latency = static_cast<float>(std::clamp<int64_t>(
            mod->getSettingValue<int64_t>("buffer-latency-ms"), 1, 100));
        const float spamLatency = static_cast<float>(std::clamp<int64_t>(
            mod->getSettingValue<int64_t>("input-spam-delay-ms"), 1, 100));
        m_fields->engine.enqueue({down, button, isPlayer1}, m_fields->updateIndex,
            spam, cps, spam ? spamLatency : latency);
        stats.currentQueueDepth = m_fields->engine.size();
        stats.peakQueue = std::max(stats.peakQueue, stats.currentQueueDepth);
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
        if ((!waitForFullTick || !isHalfTick) && (!waitForLastTick || isLastTick)) {
            flushPending(this, m_fields->engine, m_fields->updateIndex);
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }

    void update(float dt) {
        ++m_fields->updateIndex;
        auto& stats = ia::runtimeStats();
        ++stats.updateCount;
        stats.lastDelta = dt;
        GJBaseGameLayer::update(dt);
        if (Mod::get()->getSettingValue<bool>("buffer-enabled") &&
            !Mod::get()->getSettingValue<bool>("wait-for-full-tick") &&
            !Mod::get()->getSettingValue<bool>("wait-for-last-tick")) {
            flushPending(this, m_fields->engine, m_fields->updateIndex);
        }
    }
};
