#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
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
    uint64_t ageTotal = 0, ageMax = 0, delivered = 0;
    std::vector<std::pair<int, bool>> pressedThisTick;

    engine.setDispatching(true);
    for (const auto& edge : events) {
        const auto age = updateIndex >= edge.capturedAtUpdate ? updateIndex - edge.capturedAtUpdate : 0;
        ageTotal += age;
        ageMax = std::max(ageMax, age);
        if (edge.down) {
            pressedThisTick.emplace_back(edge.button, edge.player1);
        } else if (Mod::get()->getSettingValue<bool>("preserve-short-taps")) {
            auto it = std::find(pressedThisTick.begin(), pressedThisTick.end(),
                std::make_pair(edge.button, edge.player1));
            if (it != pressedThisTick.end()) {
                // A tap must span at least one physics callback.
                engine.defer(edge);
                pressedThisTick.erase(it);
                continue;
            }
        }
        layer->handleButton(edge.down, edge.button, edge.player1);
        ++stats.delivered;
        ++delivered;
    }
    engine.setDispatching(false);

    ++stats.flushes;
    stats.queuedDelivered += delivered;
    stats.currentQueueDepth = engine.size();
    stats.lastFlushEdges = delivered;
    stats.lastFlushAgeUpdates = events.empty() ? 0 : ageTotal / events.size();
    stats.totalQueueAgeUpdates += ageTotal;
    stats.maxQueueAgeUpdates = std::max(stats.maxQueueAgeUpdates, ageMax);
    if (Mod::get()->getSettingValue<bool>("log-buffer-events")) {
        log::info("[Input Alignment] physics flush: {} delivered, {} waiting, avg age={} updates, max age={} updates",
            delivered, engine.size(), stats.lastFlushAgeUpdates, ageMax);
    }
}
}

class $modify(InputAlignmentLayer, GJBaseGameLayer) {
    static void onModify(auto& self) {
        (void) self.setHookPriority("GJBaseGameLayer::handleButton", Priority::VeryEarly);
        (void) self.setHookPriority("GJBaseGameLayer::processCommands", Priority::VeryEarly);
    }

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
        const bool bufferEnabled = mod->getSettingValue<bool>("buffer-enabled");
        const bool straightFly = mod->getSettingValue<bool>("straight-fly-stabilizer") &&
            isPlayer1 && m_player1 && m_player1->m_isShip;
        if (!bufferEnabled && !straightFly) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            ++stats.captured;
            ++stats.delivered;
            return;
        }

        const bool spam = bufferEnabled && mod->getSettingValue<bool>("input-spam-enabled");
        const int cps = static_cast<int>(std::clamp<int64_t>(
            mod->getSettingValue<int64_t>("input-spam-target-cps"), 10, 18));
        const float latency = straightFly ? 1.f : (bufferEnabled ? static_cast<float>(
            std::clamp<int64_t>(mod->getSettingValue<int64_t>("buffer-latency-ms"), 1, 100)) : 1.f);
        const float spamLatency = static_cast<float>(std::clamp<int64_t>(
            mod->getSettingValue<int64_t>("input-spam-delay-ms"), 1, 100));

        // Only physical edges enter the queue. The queue is drained at the
        // PlayerObject update boundary, immediately before actual player physics.
        // Straight Fly uses a 1 ms minimum and never synthesizes clicks.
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

        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }

    void update(float dt) {
        ++m_fields->updateIndex;
        auto& stats = ia::runtimeStats();
        ++stats.updateCount;
        stats.lastDelta = dt;
        GJBaseGameLayer::update(dt);
    }

public:
    void flushForPhysics() {
        auto& stats = ia::runtimeStats();
        const bool fullAllowed = !Mod::get()->getSettingValue<bool>("wait-for-full-tick") ||
            !stats.lastWasHalfTick;
        const bool lastAllowed = !Mod::get()->getSettingValue<bool>("wait-for-last-tick") ||
            stats.lastWasLastTick;
        if (fullAllowed && lastAllowed)
            flushPending(this, m_fields->engine, m_fields->updateIndex);
    }
};

class $modify(InputAlignmentPlayer, PlayerObject) {
    static void onModify(auto& self) {
        (void) self.setHookPriority("PlayerObject::update", Priority::VeryEarly);
    }

    void update(float dt) {
        auto* layer = PlayLayer::get();
        if (layer && this == layer->m_player1) {
            auto* baseLayer = static_cast<GJBaseGameLayer*>(layer);
            static_cast<InputAlignmentLayer*>(baseLayer)->flushForPhysics();
        }
        PlayerObject::update(dt);
    }
};
