#include "input_engine.hpp"
#include <algorithm>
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
        return m_pending.empty() && m_deferred.empty();
    }

    bool InputEngine::isFull(size_t limit) const {
        return size() >= limit;
    }

    size_t InputEngine::size() const {
        return m_pending.size() + m_deferred.size();
    }

    void InputEngine::enqueue(InputEdge edge, uint64_t updateIndex) {
        edge.sequence = m_nextSequence++;
        edge.capturedAtUpdate = updateIndex;
        m_pending.push_back(edge);
        ++runtimeStats().captured;
    }

    void InputEngine::defer(InputEdge edge) {
        m_deferred.push_back(edge);
    }

    std::vector<InputEdge> InputEngine::drain() {
        std::vector<InputEdge> result;
        result.reserve(size());

        while (!m_deferred.empty()) {
            result.push_back(m_deferred.front());
            m_deferred.pop_front();
        }
        while (!m_pending.empty()) {
            result.push_back(m_pending.front());
            m_pending.pop_front();
        }

        std::stable_sort(result.begin(), result.end(),
            [](const InputEdge& a, const InputEdge& b) { return a.sequence < b.sequence; });
        return result;
    }
}
