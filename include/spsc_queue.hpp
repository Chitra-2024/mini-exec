#pragma once
#include <array>
#include <atomic>
#include <cstddef>

// Lock-free ring buffer for ONE producer thread and ONE consumer thread.
template <class T, size_t N>
class SpscQueue {
    static_assert(N > 0 && (N & (N - 1)) == 0, "N must be a power of two");

public:
    bool push(const T& item) {                 // producer only
        const size_t head = head_.load(std::memory_order_relaxed);
        const size_t tail = tail_.load(std::memory_order_acquire);
        if (head - tail == N) return false;    // full
        buffer_[head & (N - 1)] = item;
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    bool pop(T& item) {                        // consumer only
        const size_t tail = tail_.load(std::memory_order_relaxed);
        const size_t head = head_.load(std::memory_order_acquire);
        if (head == tail) return false;        // empty
        item = buffer_[tail & (N - 1)];
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

private:
    std::array<T, N> buffer_{};
    // Separate cache lines, so the two threads do not slow each other down.
    alignas(64) std::atomic<size_t> head_{0};  // next slot to write
    alignas(64) std::atomic<size_t> tail_{0};  // next slot to read
};