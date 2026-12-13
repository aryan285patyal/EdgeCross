#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

#include "edgecross/core/input.hpp"

namespace edgecross::core {

// Carries captured events from the capture thread (inside the OS input hook,
// which must return quickly) to the thread that forwards them. Fixed
// capacity: push never allocates or blocks for long, and drops the event when
// the queue is full.
class InputEventQueue {
public:
    explicit InputEventQueue(std::size_t capacity);

    // False if the queue was full and the event was dropped.
    bool push(const InputEvent& event);
    [[nodiscard]] std::optional<InputEvent> pop();

    [[nodiscard]] std::uint64_t dropped() const noexcept { return dropped_.load(); }

private:
    std::mutex mutex_;
    std::vector<InputEvent> slots_;
    std::size_t head_ = 0;  // next to pop
    std::size_t size_ = 0;
    std::atomic<std::uint64_t> dropped_{0};
};

}  // namespace edgecross::core
