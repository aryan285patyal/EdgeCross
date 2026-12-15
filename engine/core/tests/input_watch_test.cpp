#include "edgecross/core/input_watch.hpp"

#include <gtest/gtest.h>

using edgecross::core::InputWatch;

namespace {

class InputWatchTest : public ::testing::Test {
protected:
    // What one sample finds after the user moved the mouse.
    bool user_acts(bool admin_app_in_front, bool wants_other_device, bool capture_sees_it = false) {
        ++sample.last_input;
        if (capture_sees_it) ++sample.captured;
        sample.may_hide_input = admin_app_in_front;
        sample.wants_other_device = wants_other_device;
        return watch.update(sample);
    }

    InputWatch watch;
    InputWatch::Sample sample;
};

}  // namespace

TEST_F(InputWatchTest, NoticesAnAppThatBlocksTheWayToTheOtherDevice) {
    EXPECT_FALSE(user_acts(true, true));
    EXPECT_FALSE(user_acts(true, true));
    EXPECT_TRUE(user_acts(true, true));
    EXPECT_TRUE(user_acts(true, false));  // as long as it is in front
    EXPECT_TRUE(watch.update(sample));    // also without input
    EXPECT_FALSE(user_acts(false, true));
}

TEST_F(InputWatchTest, WorkingInSuchAnAppIsFine) {
    for (int i = 0; i < 10; ++i) EXPECT_FALSE(user_acts(true, false));
}

TEST_F(InputWatchTest, NothingIsBlockedWhileTheCaptureSeesTheInputOrThereIsNone) {
    for (int i = 0; i < 10; ++i) EXPECT_FALSE(user_acts(true, true, true));
    for (int i = 0; i < 10; ++i) EXPECT_FALSE(watch.update(sample));
}

TEST_F(InputWatchTest, ItIsOverOnceTheCaptureSeesInputAgain) {
    for (int i = 0; i < 3; ++i) (void)user_acts(true, true);
    EXPECT_FALSE(user_acts(true, true, true));
}

TEST_F(InputWatchTest, OrdinaryAppsBlockNothing) {
    for (int i = 0; i < 10; ++i) EXPECT_FALSE(user_acts(false, true));
}
