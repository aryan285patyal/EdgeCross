#include "edgecross/core/input_event_queue.hpp"

#include <stdexcept>

namespace edgecross::core {

InputEventQueue::InputEventQueue(std::size_t capacity) : slots_(capacity) {
    if (capacity == 0) throw std::invalid_argument("InputEventQueue needs room for at least one event");
}

bool InputEventQueue::push(const InputEvent& event) {
    const std::lock_guard lock(mutex_);
    if (size_ == slots_.size()) {
        dropped_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    slots_[(head_ + size_) % slots_.size()] = event;
    ++size_;
    return true;
}

std::optional<InputEvent> InputEventQueue::pop() {
    const std::lock_guard lock(mutex_);
    if (size_ == 0) return std::nullopt;
    InputEvent event = slots_[head_];
    head_ = (head_ + 1) % slots_.size();
    --size_;
    return event;
}

}  // namespace edgecross::core
