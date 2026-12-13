#include "edgecross/core/input_link.hpp"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

#include "fake_input_sink.hpp"

using namespace edgecross;
using namespace edgecross::core;
using edgecross::core::testing::FakeInputSink;
using Calls = std::vector<std::string>;

namespace {

// Delivers messages from an InputSender to an InputReceiver, except the
// datagrams a test decides to lose or delay.
class Wire : public LinkTransport {
public:
    explicit Wire(InputReceiver& receiver) : receiver_(receiver) {}

    bool send_stream(std::string bytes) override {
        FrameDecoder decoder(1000);
        for (const std::string& frame : decoder.push(bytes)) {
            v1::StreamMessage message;
            EXPECT_TRUE(message.ParseFromString(frame));
            ++stream_messages;
            receiver_.handle(message);
        }
        return true;
    }
    bool send_datagram(std::string bytes) override {
        datagrams.push_back(bytes);
        if (!hold_datagrams) deliver(bytes);
        return true;
    }
    void deliver(const std::string& bytes) {
        v1::DatagramMessage message;
        EXPECT_TRUE(message.ParseFromString(bytes));
        receiver_.handle(message);
    }

    bool hold_datagrams = false;
    int stream_messages = 0;
    std::vector<std::string> datagrams;

private:
    InputReceiver& receiver_;
};

class InputLinkTest : public ::testing::Test {
protected:
    // Sends one event the way the engine does when nothing else is waiting.
    void send(const InputEvent& event) {
        sender.send(event);
        sender.flush();
    }

    FakeInputSink sink;
    InputReceiver receiver{sink};
    Wire wire{receiver};
    InputSender sender{wire};
};

}  // namespace

TEST_F(InputLinkTest, ReplaysEveryKindOfInput) {
    sender.enter();
    send(MotionEvent{5, -3});
    send(ButtonEvent{MouseButton::left, true});
    send(ButtonEvent{MouseButton::left, false});
    send(ButtonEvent{MouseButton::forward, true});
    send(ButtonEvent{MouseButton::forward, false});
    send(WheelEvent{0, 120});
    send(KeyEvent{hid::a, true});
    send(KeyEvent{hid::a, false});
    EXPECT_EQ(sink.calls, (Calls{"move by 5,-3", "button left down", "button left up", "button forward down",
                                 "button forward up", "scroll 0,120", "key 0x04 down", "key 0x04 up"}));
}

TEST_F(InputLinkTest, OnlyMotionUsesDatagrams) {
    sender.enter();
    send(ButtonEvent{MouseButton::left, true});
    send(KeyEvent{hid::a, true});
    send(WheelEvent{0, 15});
    sender.leave();
    EXPECT_TRUE(wire.datagrams.empty());
    EXPECT_EQ(wire.stream_messages, 5);  // Enter, three events, Leave
    sender.enter();
    send(MotionEvent{1, 1});
    EXPECT_EQ(wire.datagrams.size(), 1u);
    EXPECT_EQ(wire.stream_messages, 6);
}

TEST_F(InputLinkTest, SmoothScrollingKeepsItsSmallSteps) {
    sender.enter();
    send(WheelEvent{-7, 15});
    EXPECT_EQ(sink.calls, (Calls{"scroll -7,15"}));
}

TEST_F(InputLinkTest, ABurstOfMotionBecomesOneDatagram) {
    sender.enter();
    sender.send(MotionEvent{1, 0});
    sender.send(MotionEvent{2, 5});
    sender.send(MotionEvent{3, 0});
    sender.flush();
    sender.flush();
    EXPECT_EQ(wire.datagrams.size(), 1u);
    EXPECT_EQ(sink.calls, (Calls{"move by 6,5"}));
}

TEST_F(InputLinkTest, ALostDatagramIsMadeUpForByTheNext) {
    sender.enter();
    wire.hold_datagrams = true;
    send(MotionEvent{10, 0});
    wire.hold_datagrams = false;
    send(MotionEvent{1, 1});
    EXPECT_EQ(sink.calls, (Calls{"move by 11,1"}));
}

TEST_F(InputLinkTest, ALateDatagramDoesNotMoveThePointerBack) {
    sender.enter();
    wire.hold_datagrams = true;
    send(MotionEvent{10, 0});
    send(MotionEvent{10, 0});
    wire.deliver(wire.datagrams[1]);
    wire.deliver(wire.datagrams[0]);
    wire.deliver(wire.datagrams[1]);  // the network may also repeat one
    EXPECT_EQ(sink.calls, (Calls{"move by 20,0"}));
}

TEST_F(InputLinkTest, AClickLandsInTheRightPlaceEvenIfTheMotionBeforeItIsLost) {
    sender.enter();
    wire.hold_datagrams = true;
    send(MotionEvent{10, 4});
    send(ButtonEvent{MouseButton::left, true});
    sender.send(MotionEvent{1, 0});  // not flushed yet
    sender.send(WheelEvent{0, 120});
    sender.flush();
    EXPECT_EQ(sink.calls, (Calls{"move by 10,4", "button left down", "move by 1,0", "scroll 0,120"}));
    EXPECT_EQ(wire.datagrams.size(), 1u);  // the second motion travelled with the scroll
}

TEST_F(InputLinkTest, MotionBeforeAKeyIsSentBeforeIt) {
    sender.enter();
    sender.send(MotionEvent{3, 0});
    sender.send(KeyEvent{hid::a, true});
    EXPECT_EQ(sink.calls, (Calls{"move by 3,0", "key 0x04 down"}));
}

TEST_F(InputLinkTest, DatagramsFromAnEarlierSessionAreIgnored) {
    sender.enter();
    wire.hold_datagrams = true;
    send(MotionEvent{50, 50});
    sender.leave();
    sender.enter();
    wire.deliver(wire.datagrams[0]);
    EXPECT_TRUE(sink.calls.empty());
    wire.hold_datagrams = false;
    send(MotionEvent{1, 2});
    EXPECT_EQ(sink.calls, (Calls{"move by 1,2"}));
}

// Datagrams and the stream are not ordered with each other, so over a real
// network the first motion often arrives before the Enter it belongs to.
TEST_F(InputLinkTest, MotionThatOvertakesItsEnterIsAppliedAfterIt) {
    v1::DatagramMessage early;
    early.mutable_motion()->set_session(1);
    early.mutable_motion()->set_sequence(1);
    early.mutable_motion()->set_total_dx(9);
    receiver.handle(early);
    EXPECT_TRUE(sink.calls.empty());
    sender.enter();
    EXPECT_EQ(sink.calls, (Calls{"move by 9,0"}));
}

TEST_F(InputLinkTest, MotionMayOvertakeALeaveAndAnEnter) {
    sender.enter();
    v1::DatagramMessage early;
    early.mutable_motion()->set_session(2);
    early.mutable_motion()->set_sequence(1);
    early.mutable_motion()->set_total_dx(9);
    receiver.handle(early);
    sender.leave();
    EXPECT_TRUE(sink.calls.empty());
    sender.enter();
    EXPECT_EQ(sink.calls, (Calls{"move by 9,0"}));
}

TEST_F(InputLinkTest, EarlyMotionFromALostConnectionIsForgotten) {
    v1::DatagramMessage early;
    early.mutable_motion()->set_session(1);
    early.mutable_motion()->set_sequence(1);
    early.mutable_motion()->set_total_dx(9);
    receiver.handle(early);
    receiver.disconnect();
    sender.enter();
    EXPECT_TRUE(sink.calls.empty());
}

TEST_F(InputLinkTest, LeaveReleasesWhatIsStillHeld) {
    sender.enter();
    send(KeyEvent{hid::left_shift, true});
    send(KeyEvent{hid::a, true});
    send(KeyEvent{hid::a, false});
    send(ButtonEvent{MouseButton::right, true});
    sink.calls.clear();
    sender.leave();
    EXPECT_EQ(sink.calls, (Calls{"key 0xE1 up", "button right up"}));
}

TEST_F(InputLinkTest, LosingTheConnectionReleasesWhatIsStillHeld) {
    sender.enter();
    send(KeyEvent{hid::a, true});
    sink.calls.clear();
    receiver.disconnect();
    receiver.disconnect();
    EXPECT_EQ(sink.calls, (Calls{"key 0x04 up"}));
}

TEST_F(InputLinkTest, AnEnterWithoutALeaveAlsoReleasesWhatIsHeld) {
    sender.enter();
    send(KeyEvent{hid::a, true});
    sender.reset();
    sink.calls.clear();
    sender.enter();
    EXPECT_EQ(sink.calls, (Calls{"key 0x04 up"}));
}

TEST_F(InputLinkTest, RepeatsAndStrayReleasesAreNotReplayed) {
    // The receiving desktop repeats held keys itself.
    sender.enter();
    send(KeyEvent{hid::a, true});
    send(KeyEvent{hid::a, true});
    send(KeyEvent{hid::a, false});
    send(KeyEvent{hid::a, false});
    send(ButtonEvent{MouseButton::left, false});
    EXPECT_EQ(sink.calls, (Calls{"key 0x04 down", "key 0x04 up"}));
}

TEST_F(InputLinkTest, NothingIsSentOrReplayedOutsideRemoteControl) {
    send(KeyEvent{hid::a, true});
    send(MotionEvent{1, 1});
    sender.leave();
    EXPECT_EQ(wire.stream_messages, 0);
    v1::StreamMessage key;
    key.mutable_key()->set_hid_usage(hid::a);
    key.mutable_key()->set_pressed(true);
    receiver.handle(key);
    EXPECT_TRUE(sink.calls.empty());
}

TEST_F(InputLinkTest, UnknownKeysAndButtonsFromThePeerAreSkipped) {
    sender.enter();
    v1::StreamMessage message;
    message.mutable_key()->set_hid_usage(0x12345);
    message.mutable_key()->set_pressed(true);
    receiver.handle(message);
    message.mutable_button()->set_button(static_cast<v1::Button>(42));
    message.mutable_button()->set_pressed(true);
    receiver.handle(message);
    message.mutable_button()->set_button(v1::BUTTON_UNSPECIFIED);
    receiver.handle(message);
    EXPECT_TRUE(sink.calls.empty());
}

TEST(InputReceiver, SkipsKeysThisMachineDoesNotHave) {
    class NoF24 : public FakeInputSink {
        void key(HidUsage usage, bool pressed) override {
            if (usage == hid::f24) throw std::invalid_argument("no such key");
            FakeInputSink::key(usage, pressed);
        }
    } sink;
    InputReceiver receiver(sink);
    Wire wire(receiver);
    InputSender sender(wire);
    sender.enter();
    sender.send(KeyEvent{hid::f24, true});
    sender.send(KeyEvent{hid::a, true});
    sender.leave();
    EXPECT_EQ(sink.calls, (Calls{"key 0x04 down", "key 0x04 up"}));
}

TEST(InputReceiver, ForgetsWhatWasHeldEvenIfReleasingFails) {
    class Broken : public FakeInputSink {
        void key(HidUsage, bool pressed) override {
            if (!pressed) throw std::runtime_error("sharing was stopped");
        }
    } sink;
    InputReceiver receiver(sink);
    Wire wire(receiver);
    InputSender sender(wire);
    sender.enter();
    sender.send(KeyEvent{hid::a, true});
    EXPECT_THROW(receiver.disconnect(), std::runtime_error);
    EXPECT_NO_THROW(receiver.disconnect());
}
