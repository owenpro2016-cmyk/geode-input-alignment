#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

namespace ia {
    struct InputEdge {
        bool down = false;
        int button = 0;
        bool player1 = true;
        uint64_t sequence = 0;
        uint64_t capturedAtUpdate = 0;
    };

    struct RuntimeStats {
        uint64_t captured = 0;
        uint64_t delivered = 0;
        uint64_t flushes = 0;
        uint64_t overflows = 0;
        uint64_t updateCount = 0;
        size_t peakQueue = 0;
        float lastDelta = 0.f;
    };

    RuntimeStats& runtimeStats();

    class InputEngine {
    public:
        bool isDispatching() const;
        void setDispatching(bool value);
        bool empty() const;
        bool isFull(size_t limit) const;
        size_t size() const;

        void enqueue(InputEdge edge, uint64_t updateIndex);
        std::vector<InputEdge> drain();

    private:
        std::deque<InputEdge> m_pending;
        bool m_dispatching = false;
        uint64_t m_nextSequence = 1;
    };
}
