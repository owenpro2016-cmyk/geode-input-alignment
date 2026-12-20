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
        int aiButton = 1;
    };

    void handleButton(bool down, int button, bool isPlayer1) {
        auto* mod = Mod::get();
        if (isPlayer1 && mod->getSettingValue<bool>("wave-ai-enabled") &&
            m_player1 && m_player1->m_isDart) {
            m_fields->manualPreference = down;
            m_fields->aiButton = button;
            return;
        }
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

        auto* mod = Mod::get();
        auto* player = m_player1;
        const bool controlWave = mod->getSettingValue<bool>("wave-ai-enabled") &&
            player && player->m_isDart;
        if (controlWave) {
            if (!m_fields->aiActive) {
                GJBaseGameLayer::handleButton(false, m_fields->aiButton, true);
                m_fields->aiHeld = false;
                m_fields->aiActive = true;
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
            GJBaseGameLayer::handleButton(false, m_fields->aiButton, true);
            m_fields->aiActive = false;
            m_fields->aiHeld = false;
        }
    }
};

class $modify(InputAlignmentPlayLayer, PlayLayer) {
    struct Fields {
        CCMenu* floatingMenu = nullptr;
    };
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
        m_fields->floatingMenu = menu;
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
            const bool value = mod->getSettingValue<bool>("wave-ai-enabled");
            createQuickPopup("Wave AI", fmt::format(
                "Predictive Wave steering: <cy>{}</c>\\nUses your hold/release rhythm as a preference and selects the safer direction ahead.",
                value ? "ON" : "OFF"), "Toggle", "Next",
                [this, value](FLAlertLayer*, bool toggle) {
                    if (toggle) Mod::get()->setSettingValue<bool>("wave-ai-enabled", !value);
                    showQuickSettings(4);
                });
        }
        else if (page == 4) {
            const bool value = mod->getSettingValue<bool>("wave-ai-trajectory");
            createQuickPopup("Invisible Show Trajectory", fmt::format(
                "Collision prediction: <cy>{}</c>\\nTests both diagonal paths against upcoming collision blocks. No visible line is drawn.",
                value ? "ON" : "OFF"), "Toggle", "Next",
                [this, value](FLAlertLayer*, bool toggle) {
                    if (toggle) Mod::get()->setSettingValue<bool>("wave-ai-trajectory", !value);
                    showQuickSettings(5);
                });
        }
        else if (page == 5) {
            const int64_t value = mod->getSettingValue<int64_t>("wave-ai-bias");
            const char* label = value == 1 ? "Prefer UP" : value == 2 ? "Prefer DOWN" : "AUTO / follow my hold";
            createQuickPopup("Wave Direction", fmt::format(
                "Current preference: <cy>{}</c>\\nToggle cycles Auto -> Up -> Down.",
                label), "Toggle", "Next",
                [this, value](FLAlertLayer*, bool toggle) {
                    if (toggle) Mod::get()->setSettingValue<int64_t>("wave-ai-bias", (value + 1) % 3);
                    showQuickSettings(6);
                });
        }
        else if (page == 6) {
            const bool value = mod->getSettingValue<bool>("show-floating-button");
            createQuickPopup("Floating Button", fmt::format(
                "Floating icon: <cy>{}</c>", value ? "ON" : "OFF"), "Toggle", "Close",
                [this, value](FLAlertLayer*, bool toggle) {
                    if (!toggle) return;
                    const bool next = !value;
                    Mod::get()->setSettingValue<bool>("show-floating-button", next);
                    if (m_fields->floatingMenu) {
                        m_fields->floatingMenu->removeFromParent();
                        m_fields->floatingMenu = nullptr;
                    }
                    if (next) addFloatingButton();
                });
        }
    }
};
