#include "edgecross/core/input_event_queue.hpp"

#include <gtest/gtest.h>

#include <thread>

using namespace edgecross::core;

TEST(InputEventQueue, EmptyQueueHasNothing) {
    InputEventQueue queue(4);
    EXPECT_EQ(queue.pop(), std::nullopt);
}

TEST(InputEventQueue, KeepsOrder) {
    InputEventQueue queue(4);
    EXPECT_TRUE(queue.push(KeyEvent{0x04, true}));
    EXPECT_TRUE(queue.push(MotionEvent{3, 4}));
    EXPECT_EQ(queue.pop(), (InputEvent{KeyEvent{0x04, true}}));
    EXPECT_EQ(queue.pop(), (InputEvent{MotionEvent{3, 4}}));
    EXPECT_EQ(queue.pop(), std::nullopt);
}

TEST(InputEventQueue, DropsAndCountsWhenFull) {
    InputEventQueue queue(2);
    EXPECT_TRUE(queue.push(MotionEvent{1, 0}));
    EXPECT_TRUE(queue.push(MotionEvent{2, 0}));
    EXPECT_FALSE(queue.push(MotionEvent{3, 0}));
    EXPECT_EQ(queue.dropped(), 1u);
    EXPECT_EQ(queue.pop(), (InputEvent{MotionEvent{1, 0}}));
    EXPECT_EQ(queue.pop(), (InputEvent{MotionEvent{2, 0}}));
}

TEST(InputEventQueue, WrapsAround) {
    InputEventQueue queue(2);
    for (int i = 0; i < 10; ++i) {
        ASSERT_TRUE(queue.push(MotionEvent{i, 0}));
        ASSERT_EQ(queue.pop(), (InputEvent{MotionEvent{i, 0}}));
    }
    EXPECT_EQ(queue.dropped(), 0u);
}

TEST(InputEventQueue, DeliversEverythingAcrossThreads) {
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
