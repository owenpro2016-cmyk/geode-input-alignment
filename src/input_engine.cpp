#include "input_engine.hpp"

#include <utility>

namespace ia {
    RuntimeStats& runtimeStats() {
        static RuntimeStats stats;
        return stats;
    }

    bool InputEngine::isDispatching() const {
        return m_dispatching;
    }

    void InputEngine::setDispatching(bool value) {
        m_dispatching = value;
    }

    bool InputEngine::empty() const {
        return m_pending.empty();
    }

    bool InputEngine::isFull(size_t limit) const {
        return m_pending.size() >= limit;
    }

    size_t InputEngine::size() const {
        return m_pending.size();
    }

    void InputEngine::enqueue(InputEdge edge, uint64_t updateIndex) {
        edge.sequence = m_nextSequence++;
        edge.capturedAtUpdate = updateIndex;
        m_pending.push_back(edge);
        ++runtimeStats().captured;
    }

    std::vector<InputEdge> InputEngine::drain() {
        std::vector<InputEdge> result;
        result.reserve(m_pending.size());

        while (!m_pending.empty()) {
            result.push_back(m_pending.front());
            m_pending.pop_front();
        }

        return result;
    }
}
