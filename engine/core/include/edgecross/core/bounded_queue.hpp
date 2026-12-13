#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace edgecross::core {

// Hands items from a thread that must not wait (the OS input hook, a network
// callback) to a thread that works on them. Fixed capacity: push never grows
// the queue or waits for room, and drops the item when the queue is full.
template <class T>
class BoundedQueue {
public:
    explicit BoundedQueue(std::size_t capacity) : slots_(capacity) {
        if (capacity == 0) throw std::invalid_argument("BoundedQueue needs room for at least one item");
    }

    // False if the queue was full and the item was dropped.
    bool push(T item) {
        {
            const std::lock_guard lock(mutex_);
            if (size_ == slots_.size()) {
                dropped_.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
            slots_[(head_ + size_) % slots_.size()] = std::move(item);
            ++size_;
        }
        not_empty_.notify_one();
        return true;
    }

    [[nodiscard]] std::optional<T> pop() {
        const std::lock_guard lock(mutex_);
        return take();
    }

    // Waits up to `timeout` for an item.
    [[nodiscard]] std::optional<T> wait_pop(std::chrono::milliseconds timeout) {
        std::unique_lock lock(mutex_);
        not_empty_.wait_for(lock, timeout, [this] { return size_ > 0; });
        return take();
    }

    [[nodiscard]] std::uint64_t dropped() const noexcept { return dropped_.load(); }

private:
    std::optional<T> take() {
        if (size_ == 0) return std::nullopt;
        std::optional<T> item(std::move(slots_[head_]));
        head_ = (head_ + 1) % slots_.size();
        --size_;
        return item;
    }

    std::mutex mutex_;
    std::condition_variable not_empty_;
    std::vector<T> slots_;
    std::size_t head_ = 0;  // next to pop
    std::size_t size_ = 0;
    std::atomic<std::uint64_t> dropped_{0};
};

}  // namespace edgecross::core
