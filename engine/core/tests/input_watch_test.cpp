#include "edgecross/core/input_watch.hpp"

#include <gtest/gtest.h>

using edgecross::core::InputWatch;

namespace {

class InputWatchTest : public ::testing::Test {
protected:
    // What one sample finds after the user moved the mouse.
    bool user_acts(bool wants_other_device, bool capture_sees_it = false) {
        ++sample.last_input;
        return nothing_happens(wants_other_device, capture_sees_it);
    }

    bool nothing_happens(bool wants_other_device = false, bool capture_sees_it = false) {
        if (capture_sees_it) ++sample.captured;
        sample.wants_other_device = wants_other_device;
        return watch.update(sample, [this] {
            ++questions;
            return admin_app_in_front;
        });
    }

    InputWatch watch;
    InputWatch::Sample sample;
    bool admin_app_in_front = true;
    int questions = 0;
};

}  // namespace

TEST_F(InputWatchTest, NoticesAnAppThatBlocksTheWayToTheOtherDevice) {
    EXPECT_FALSE(nothing_happens());
    EXPECT_FALSE(user_acts(true));
    EXPECT_TRUE(user_acts(true));
}

TEST_F(InputWatchTest, StaysBlockedWhileTheAppIsInFront) {
    (void)nothing_happens();
    (void)user_acts(true);
    (void)user_acts(true);
    EXPECT_TRUE(user_acts(false));
    EXPECT_TRUE(nothing_happens());
    admin_app_in_front = false;
    EXPECT_FALSE(nothing_happens());
}

TEST_F(InputWatchTest, NeedsTwoSamplesInARow) {
    (void)nothing_happens();
    EXPECT_FALSE(user_acts(true));
    EXPECT_FALSE(nothing_happens(true));
    EXPECT_FALSE(user_acts(true));
    EXPECT_FALSE(user_acts(false));
    EXPECT_FALSE(user_acts(true));
}

TEST_F(InputWatchTest, WorkingInSuchAnAppIsFine) {
    for (int i = 0; i < 10; ++i) EXPECT_FALSE(user_acts(false));
}

TEST_F(InputWatchTest, NothingIsBlockedWhileTheCaptureSeesTheInput) {
    for (int i = 0; i < 10; ++i) EXPECT_FALSE(user_acts(true, true));
}

TEST_F(InputWatchTest, ItIsOverOnceTheCaptureSeesInputAgain) {
    for (int i = 0; i < 3; ++i) (void)user_acts(true);
    EXPECT_FALSE(user_acts(true, true));
}

TEST_F(InputWatchTest, OrdinaryAppsBlockNothing) {
    admin_app_in_front = false;
    for (int i = 0; i < 10; ++i) EXPECT_FALSE(user_acts(true));
}

TEST_F(InputWatchTest, AsksAboutTheAppOnlyWhenInputWentMissing) {
    for (int i = 0; i < 10; ++i) (void)user_acts(true, true);
    for (int i = 0; i < 10; ++i) (void)user_acts(false);
    for (int i = 0; i < 10; ++i) (void)nothing_happens(true);
    EXPECT_EQ(questions, 0);
}
