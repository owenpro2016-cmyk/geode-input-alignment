#include "input_engine.hpp"
#include <algorithm>
#include <cmath>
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

    void InputEngine::enqueue(InputEdge edge, uint64_t updateIndex, bool spamEnabled, int targetCps, float delayMs) {
        using Clock = std::chrono::steady_clock;
        const auto now = Clock::now();
        edge.sequence = m_nextSequence++;
        edge.capturedAtUpdate = updateIndex;

        auto& stats = runtimeStats();

        // Measure the user's real tap rhythm from press-to-press intervals.
        // Smooth it to avoid one unusually fast/slow tap changing the estimate.
        if (edge.down) {
            if (m_lastDown.time_since_epoch().count() != 0) {
                const double interval = std::chrono::duration<double>(now - m_lastDown).count();
                if (interval > 0.001 && interval < 2.0) {
                    const double measured = 1.0 / interval;
                    m_smoothedCps = m_smoothedCps <= 0.0
                        ? measured
                        : (m_smoothedCps * 0.75 + measured * 0.25);
                    stats.estimatedCps = m_smoothedCps;
                }
            }
            m_lastDown = now;
        }

        if (spamEnabled) {
            if (edge.down) {
                targetCps = std::clamp(targetCps, 10, 18);
                // Only pace new presses. A held button must remain down until
                // the real release arrives; release edges must never receive
                // another CPS interval or the hold can feel truncated.
                const int measuredCps = m_smoothedCps > 0.0
                    ? static_cast<int>(std::lround(m_smoothedCps))
                    : targetCps;
                const int effectiveCps = std::clamp(std::min(targetCps, measuredCps), 1, 18);
                stats.activeCps = effectiveCps;
                const auto edgeSpacing = std::chrono::duration_cast<Clock::duration>(
                    std::chrono::duration<double>(0.5 / static_cast<double>(effectiveCps)));
                const auto delay = std::chrono::duration_cast<Clock::duration>(
                    std::chrono::duration<double, std::milli>(
                        std::clamp(static_cast<double>(delayMs), 0.08, 100.0)));
                auto due = now + delay;
                if (m_lastDue.time_since_epoch().count() != 0) {
                    due = std::max(due, m_lastDue + edgeSpacing);
                }
                edge.dueAt = due;
                m_lastDue = due;
            }
            else {
                // Release follows its matching press, but is never delayed by
                // another full spam interval once the press has been delivered.
                edge.dueAt = m_lastDue.time_since_epoch().count() != 0
                    ? std::max(now + std::chrono::milliseconds(1), m_lastDue)
                    : now + std::chrono::milliseconds(1);
                m_lastDue = Clock::time_point{};
            }
        }
        else {
            const auto delay = std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<double, std::milli>(
                    std::clamp(static_cast<double>(delayMs), 1.0, 100.0)));
            edge.dueAt = now + delay;
            stats.activeCps = 0;
        }
        m_pending.push_back(edge);
        ++runtimeStats().captured;
    }

    void InputEngine::defer(InputEdge edge) {
        m_deferred.push_back(edge);
    }

    std::vector<InputEdge> InputEngine::drain() {
        std::vector<InputEdge> result;
        result.reserve(size());
        const auto now = std::chrono::steady_clock::now();

        while (!m_deferred.empty() && m_deferred.front().dueAt <= now) {
            result.push_back(m_deferred.front());
            m_deferred.pop_front();
        }
        while (!m_pending.empty() && m_pending.front().dueAt <= now) {
            result.push_back(m_pending.front());
            m_pending.pop_front();
        }

        std::stable_sort(result.begin(), result.end(),
            [](const InputEdge& a, const InputEdge& b) { return a.sequence < b.sequence; });
        return result;
    }
}
