#include "input_engine.hpp"
#include <algorithm>
#include <cmath>
#include <utility>

namespace ia {
    namespace {
        using Clock = std::chrono::steady_clock;
        // GD's standard physics cadence is 240 steps/second. Quantizing only
        // the due time keeps real press/release edges aligned to physics without
        // manufacturing additional button events.
        Clock::time_point alignPhysicsTime(Clock::time_point value) {
            constexpr double tickSeconds = 1.0 / 240.0;
            const double ticks = std::chrono::duration<double>(value.time_since_epoch()).count() / tickSeconds;
            const auto nextTick = std::ceil(ticks - 1e-9);
            return Clock::time_point(std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<double>(nextTick * tickSeconds)));
        }
    }

    RuntimeStats& runtimeStats() {
        static RuntimeStats stats;
        return stats;
    }

    bool InputEngine::isDispatching() const { return m_dispatching; }
    void InputEngine::setDispatching(bool value) { m_dispatching = value; }
    bool InputEngine::empty() const { return m_pending.empty() && m_deferred.empty(); }
    bool InputEngine::isFull(size_t limit) const { return size() >= limit; }
    size_t InputEngine::size() const { return m_pending.size() + m_deferred.size(); }

    void InputEngine::enqueue(InputEdge edge, uint64_t updateIndex, bool spamEnabled,
        int targetCps, float delayMs, bool alignToPhysics) {
        const auto now = Clock::now();
        edge.sequence = m_nextSequence++;
        edge.capturedAtUpdate = updateIndex;
        auto& stats = runtimeStats();

        if (edge.down) {
            if (m_lastDown.time_since_epoch().count() != 0) {
                const double interval = std::chrono::duration<double>(now - m_lastDown).count();
                if (interval > 0.001 && interval < 2.0) {
                    const double measured = 1.0 / interval;
                    m_smoothedCps = m_smoothedCps <= 0.0
                        ? measured : (m_smoothedCps * 0.75 + measured * 0.25);
                    stats.estimatedCps = m_smoothedCps;
                }
            }
            m_lastDown = now;
        }

        const auto delay = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double, std::milli>(
                std::clamp(static_cast<double>(delayMs), 1.0, 100.0)));

        if (spamEnabled && edge.down) {
            targetCps = std::clamp(targetCps, 10, 18);
            const int measuredCps = m_smoothedCps > 0.0
                ? static_cast<int>(std::lround(m_smoothedCps)) : targetCps;
            const int effectiveCps = std::clamp(std::min(targetCps, measuredCps), 1, 18);
            stats.activeCps = effectiveCps;
            const auto spacing = std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<double>(1.0 / static_cast<double>(effectiveCps)));
            auto due = now + delay;
            if (m_lastDue.time_since_epoch().count() != 0)
                due = std::max(due, m_lastDue + spacing);
            if (alignToPhysics) due = alignPhysicsTime(due);
            edge.dueAt = due;
            m_lastDue = due;
        }
        else if (spamEnabled) {
            // A release is paired with the last scheduled press. It is never
            // held back by another complete CPS interval.
            edge.dueAt = m_lastDue.time_since_epoch().count() != 0
                ? std::max(now + std::chrono::milliseconds(1), m_lastDue)
                : now + std::chrono::milliseconds(1);
            m_lastDue = Clock::time_point{};
        }
        else {
            auto due = now + delay;
            if (alignToPhysics) due = alignPhysicsTime(due);
            edge.dueAt = due;
            stats.activeCps = 0;
        }

        m_pending.push_back(edge);
        ++stats.captured;
    }

    void InputEngine::defer(InputEdge edge) { m_deferred.push_back(edge); }

    std::vector<InputEdge> InputEngine::drain() {
        std::vector<InputEdge> result;
        result.reserve(size());
        const auto now = Clock::now();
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
