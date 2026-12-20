#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <deque>

using namespace geode::prelude;

namespace {
    struct InputEdge {
        bool down;
        int button;
        bool player1;
    };
}

class $modify(InputAlignmentLayer, GJBaseGameLayer) {
    struct Fields {
        std::deque<InputEdge> pending;
        bool dispatching = false;
    };

    void handleButton(bool down, int button, bool isPlayer1) {
        auto* mod = Mod::get();
        if (!mod->getSettingValue<bool>("enabled") || m_fields->dispatching) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }

        auto maxEdges = static_cast<size_t>(
            mod->getSettingValue<int64_t>("max-queued-edges")
        );

        if (m_fields->pending.size() >= maxEdges) {
            // Never drop an edge: fail open and deliver this one immediately.
            m_fields->dispatching = true;
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            m_fields->dispatching = false;
            return;
        }

        m_fields->pending.push_back({ down, button, isPlayer1 });
    }

    void update(float dt) {
        if (Mod::get()->getSettingValue<bool>("enabled") && !m_fields->pending.empty()) {
            // Replay all captured press/release edges in their original order,
            // immediately before the game's normal update.
            m_fields->dispatching = true;
            while (!m_fields->pending.empty()) {
                auto edge = m_fields->pending.front();
                m_fields->pending.pop_front();
                GJBaseGameLayer::handleButton(edge.down, edge.button, edge.player1);
            }
            m_fields->dispatching = false;
        } else if (!Mod::get()->getSettingValue<bool>("enabled")) {
            m_fields->pending.clear();
        }

        GJBaseGameLayer::update(dt);
    }
};
