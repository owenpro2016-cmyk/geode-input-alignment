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
bool overlaps(const cocos2d::CCRect& a, const cocos2d::CCRect& b) {
    return a.origin.x < b.origin.x + b.size.width &&
        a.origin.x + a.size.width > b.origin.x &&
        a.origin.y < b.origin.y + b.size.height &&
        a.origin.y + a.size.height > b.origin.y;
}

int wavePathClearance(PlayerObject* player, CCArray* blocks, bool hold, int steps, float dx) {
    if (!player || !blocks) return steps + 1;
    auto playerRect = player->getObjectRect();
    playerRect.size.width += 3.f;
    playerRect.size.height += 3.f;
    playerRect.origin.x -= 1.5f;
    playerRect.origin.y -= 1.5f;
    // Mini Wave moves vertically at 2x horizontal speed; m_vehicleSize is 0.6 in mini mode.
    const bool miniWave = player->m_vehicleSize < 0.99f;
    float dy = dx * (miniWave ? 2.f : 1.f);
    const bool movingUp = hold != player->m_isUpsideDown;
    if (!movingUp) dy = -dy;

    for (int step = 1; step <= steps; ++step) {
        auto probe = playerRect;
        probe.origin.x += dx * static_cast<float>(step);
        probe.origin.y += dy * static_cast<float>(step);
        for (unsigned int i = 0; i < blocks->count(); ++i) {
            auto* object = static_cast<GameObject*>(blocks->objectAtIndex(i));
            if (!object || object->m_isDisabled || object->m_isDisabled2) continue;
            if (overlaps(probe, object->getObjectRect())) return step;
        }
    }
    return steps + 1;
}

bool chooseWaveHold(PlayerObject* player, CCArray* blocks, bool manualPreference,
    bool currentHold, bool trajectoryEnabled, int lookahead, int bias, float dt) {
    const bool preferred = bias == 1 ? !player->m_isUpsideDown :
        bias == 2 ? player->m_isUpsideDown : manualPreference;
    if (!trajectoryEnabled || !blocks) return preferred;

    float dx = std::fabs(player->m_position.x - player->m_lastPosition.x);
    if (dx < 0.25f) dx = std::max(1.f, player->m_playerSpeed * std::max(dt, 1.f / 240.f));
    dx = std::clamp(dx, 1.f, 12.f);
    const int upClearance = wavePathClearance(player, blocks, true, lookahead, dx);
    const int downClearance = wavePathClearance(player, blocks, false, lookahead, dx);
    if (upClearance != downClearance) return upClearance > downClearance;
    return currentHold == preferred ? currentHold : preferred;
}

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
        bool aiActive = false;
        bool aiHeld = false;
        bool manualPreference = false;
        bool manualIsDown = false;
        bool gravityInitialized = false;
        bool lastUpsideDown = false;
        std::chrono::steady_clock::time_point manualOverrideUntil{};
        int aiButton = 1;
    };

    void handleButton(bool down, int button, bool isPlayer1) {
        auto* mod = Mod::get();
        auto& stats = ia::runtimeStats();

        // Forward physical input immediately. Deferring a down/up pair to a
        // later physics callback can leave a held button in an inconsistent
        // state on mobile, so gameplay input is never buffered.
        if (isPlayer1) {
            // Track the physical state even if the player leaves Wave before
            // releasing, so the next Wave segment cannot inherit a stale hold.
            m_fields->manualIsDown = down;
            if (mod->getSettingValue<bool>("wave-ai-enabled") &&
                m_player1 && m_player1->m_isDart) {
                m_fields->manualPreference = down;
                m_fields->aiButton = button;
                m_fields->aiHeld = down;
                m_fields->manualOverrideUntil =
                    std::chrono::steady_clock::now() + std::chrono::milliseconds(180);
            }
        }

        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        ++stats.captured;
        ++stats.delivered;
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

        auto* mod = Mod::get();
        auto* player = m_player1;
        const bool controlWave = mod->getSettingValue<bool>("wave-ai-enabled") &&
            player && player->m_isDart;
        if (controlWave) {
            // Gravity portals can change the Wave's world-space direction.
            // Do not synthesize a press/release on the transition frame:
            // keep the current button state and briefly let physics settle.
            if (!m_fields->gravityInitialized) {
                m_fields->lastUpsideDown = player->m_isUpsideDown;
                m_fields->gravityInitialized = true;
            }
            else if (m_fields->lastUpsideDown != player->m_isUpsideDown) {
                m_fields->lastUpsideDown = player->m_isUpsideDown;
                m_fields->manualOverrideUntil =
                    std::chrono::steady_clock::now() + std::chrono::milliseconds(180);
                return;
            }

            if (!m_fields->aiActive) {
                // Do not cancel a physical hold when Wave AI becomes active.
                if (!m_fields->manualIsDown) {
                    GJBaseGameLayer::handleButton(false, m_fields->aiButton, true);
                    m_fields->aiHeld = false;
                }
                else {
                    m_fields->aiHeld = true;
                }
                m_fields->aiActive = true;
            }
            if (m_fields->manualIsDown ||
                std::chrono::steady_clock::now() < m_fields->manualOverrideUntil) {
                return;
            }
            const int lookahead = static_cast<int>(std::clamp<int64_t>(
                mod->getSettingValue<int64_t>("wave-ai-lookahead"), 8, 32));
            const int bias = static_cast<int>(std::clamp<int64_t>(
                mod->getSettingValue<int64_t>("wave-ai-bias"), 0, 2));
            const bool desired = chooseWaveHold(player, m_collisionBlocks,
                m_fields->manualPreference, m_fields->aiHeld,
                mod->getSettingValue<bool>("wave-ai-trajectory"), lookahead, bias, dt);
            if (desired != m_fields->aiHeld) {
                GJBaseGameLayer::handleButton(desired, m_fields->aiButton, true);
                m_fields->aiHeld = desired;
            }
        }
        else if (m_fields->aiActive) {
            // Preserve a real finger hold when leaving Wave mode.
            if (!m_fields->manualIsDown) {
                GJBaseGameLayer::handleButton(false, m_fields->aiButton, true);
                m_fields->aiHeld = false;
            }
            m_fields->aiActive = false;
            m_fields->gravityInitialized = false;
        }
    }
};
