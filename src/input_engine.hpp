#pragma once
#include <cstddef>
#include <cstdint>
#include <chrono>
#include <deque>
#include <vector>
namespace ia {
struct InputEdge {
    bool down = false;
    int button = 0;
    bool player1 = true;
    uint64_t sequence = 0;
    uint64_t capturedAtUpdate = 0;
    std::chrono::steady_clock::time_point dueAt{};
};
struct RuntimeStats {
    uint64_t captured = 0, delivered = 0, flushes = 0, overflows = 0, updateCount = 0;
    uint64_t physicsCalls = 0, halfTickCalls = 0, fullTickCalls = 0, lastTickCalls = 0;
    uint64_t totalQueueAgeUpdates = 0, maxQueueAgeUpdates = 0, queuedDelivered = 0;
    uint64_t lastFlushAgeUpdates = 0, lastFlushEdges = 0;
    size_t peakQueue = 0, currentQueueDepth = 0;
    float lastDelta = 0.f, lastPhysicsDelta = 0.f;
    bool lastWasHalfTick = false, lastWasLastTick = false;
    double estimatedCps = 0.0;
    int activeCps = 0;
};
RuntimeStats& runtimeStats();
class InputEngine {
public:
    bool isDispatching() const;
    void setDispatching(bool value);
    bool empty() const;
    bool isFull(size_t limit) const;
    size_t size() const;
    void enqueue(InputEdge edge, uint64_t updateIndex, bool spamEnabled = false,
        int targetCps = 14, float delayMs = 1.f, bool alignToPhysics = false);
    void defer(InputEdge edge);
    std::vector<InputEdge> drain();
private:
    std::deque<InputEdge> m_pending;
    std::deque<InputEdge> m_deferred;
    bool m_dispatching = false;
    uint64_t m_nextSequence = 1;
    std::chrono::steady_clock::time_point m_lastDue{};
    std::chrono::steady_clock::time_point m_lastDown{};
    double m_smoothedCps = 0.0;
};
}
