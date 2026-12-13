#include "edgecross/core/bounded_queue.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <stdexcept>
#include <thread>

#include "edgecross/core/input.hpp"

using namespace edgecross::core;
using namespace std::chrono_literals;
using InputEventQueue = BoundedQueue<InputEvent>;

TEST(BoundedQueue, EmptyQueueHasNothing) {
    InputEventQueue queue(4);
    EXPECT_EQ(queue.pop(), std::nullopt);
}

TEST(BoundedQueue, KeepsOrder) {
    InputEventQueue queue(4);
    EXPECT_TRUE(queue.push(KeyEvent{0x04, true}));
    EXPECT_TRUE(queue.push(MotionEvent{3, 4}));
    EXPECT_EQ(queue.pop(), (InputEvent{KeyEvent{0x04, true}}));
    EXPECT_EQ(queue.pop(), (InputEvent{MotionEvent{3, 4}}));
    EXPECT_EQ(queue.pop(), std::nullopt);
}

TEST(BoundedQueue, DropsAndCountsWhenFull) {
    InputEventQueue queue(2);
    EXPECT_TRUE(queue.push(MotionEvent{1, 0}));
    EXPECT_TRUE(queue.push(MotionEvent{2, 0}));
    EXPECT_FALSE(queue.push(MotionEvent{3, 0}));
    EXPECT_EQ(queue.dropped(), 1u);
    EXPECT_EQ(queue.pop(), (InputEvent{MotionEvent{1, 0}}));
    EXPECT_EQ(queue.pop(), (InputEvent{MotionEvent{2, 0}}));
}

TEST(BoundedQueue, WrapsAround) {
    InputEventQueue queue(2);
    for (int i = 0; i < 10; ++i) {
        ASSERT_TRUE(queue.push(MotionEvent{i, 0}));
        ASSERT_EQ(queue.pop(), (InputEvent{MotionEvent{i, 0}}));
    }
    EXPECT_EQ(queue.dropped(), 0u);
}

TEST(BoundedQueue, DeliversEverythingAcrossThreads) {
    InputEventQueue queue(1024);
    constexpr int count = 10000;
    std::thread producer([&] {
        for (int i = 0; i < count; ++i) {
            while (!queue.push(MotionEvent{i, 0})) std::this_thread::yield();
        }
    });
    int expected = 0;
    while (expected < count) {
        if (auto event = queue.pop()) {
            ASSERT_EQ(std::get<MotionEvent>(*event).dx, expected);
            ++expected;
        }
    }
    producer.join();
}

TEST(BoundedQueue, WaitPopGivesUpAfterTheTimeout) {
    InputEventQueue queue(2);
    EXPECT_EQ(queue.wait_pop(5ms), std::nullopt);
}

TEST(BoundedQueue, WaitPopWakesWhenAnItemArrives) {
    InputEventQueue queue(2);
    std::thread producer([&] {
        std::this_thread::sleep_for(20ms);
        queue.push(MotionEvent{1, 2});
    });
    const auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(queue.wait_pop(10s), (InputEvent{MotionEvent{1, 2}}));
    EXPECT_LT(std::chrono::steady_clock::now() - start, 5s);
    producer.join();
}

TEST(BoundedQueue, NeedsRoomForAnItem) {
    EXPECT_THROW(InputEventQueue(0), std::invalid_argument);
}
