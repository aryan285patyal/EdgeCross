#include "edgecross/core/inject_test.hpp"

#include <gtest/gtest.h>

#include "fake_input_sink.hpp"

using namespace edgecross::core;
using edgecross::core::testing::FakeInputSink;

TEST(InjectTest, MovesClicksScrollsThenTypes) {
    FakeInputSink sink;
    InjectTestPlan plan;
    plan.x = 300;
    plan.y = 200;
    plan.scroll_clicks = 2;
    plan.text = "Hi";

    run_inject_test(sink, plan, [](std::chrono::milliseconds) {});

    EXPECT_EQ(sink.calls, (std::vector<std::string>{
                              "move 300,200",
                              "button left down", "button left up",
                              "scroll 0,120", "scroll 0,120",
                              "scroll 0,-120", "scroll 0,-120",
                              "key 0xE1 down", "key 0x0B down", "key 0x0B up", "key 0xE1 up",
                              "key 0x0C down", "key 0x0C up"}));
}

TEST(InjectTest, PausesBetweenSteps) {
    FakeInputSink sink;
    InjectTestPlan plan;
    plan.text = "x";
    int pauses = 0;
    run_inject_test(sink, plan, [&](std::chrono::milliseconds) { ++pauses; });
    EXPECT_GE(pauses, 3);
}
