#pragma once

#include <bitset>
#include <cstdint>
#include <optional>

#include "edgecross/core/input.hpp"
#include "edgecross/core/link_session.hpp"
#include "edgecross/v1/peer.pb.h"

namespace edgecross::core {

// Turns captured input into messages for the controlled device.
//
// Pointer motion goes out as datagrams that carry the total movement since
// Enter: a lost or late one is made up for by the next. Everything else goes
// over the reliable stream. Clicks and scrolls repeat the totals, so they
// happen in the right place even if the datagram before them is lost.
//
// Not thread-safe.
class InputSender {
public:
    explicit InputSender(LinkTransport& transport) : transport_(transport) {}

    void enter();
    void leave();
    // Forget the current session without telling the other device, because the
    // connection is gone.
    void reset() { active_ = false; }
    [[nodiscard]] bool active() const noexcept { return active_; }

    // Motion is only added up here. Call flush() once no more events are
    // waiting, so a burst of motion becomes one datagram.
    void send(const InputEvent& event);
    void flush();

private:
    void send(const v1::StreamMessage& message);
    void fill(v1::PointerMotion& motion) const;

    LinkTransport& transport_;
    bool active_ = false;
    bool motion_waiting_ = false;
    std::uint32_t session_ = 0;
    std::uint64_t sequence_ = 0;
    std::int64_t total_dx_ = 0;
    std::int64_t total_dy_ = 0;
};

// Replays messages from the controlling device on this one, and remembers
// what is held down so that nothing stays stuck. Not thread-safe.
//
// Exceptions from the sink pass through, except std::invalid_argument, which
// means "this machine has no such key": that key is skipped.
class InputReceiver {
public:
    explicit InputReceiver(InputSink& sink) : sink_(sink) {}

    void handle(const v1::StreamMessage& message);
    void handle(const v1::DatagramMessage& message);

    // The connection is gone: releases every held key and button and waits for
    // a new Enter.
    void disconnect();

private:
    void on_enter(const v1::Enter& enter);
    void release_all();  // also ends remote control
    void on_motion(const v1::PointerMotion& motion);
    void on_button(const v1::PointerButton& button);
    void on_key(const v1::Key& key);

    InputSink& sink_;
    bool active_ = false;
    std::uint32_t session_ = 0;
    std::uint64_t sequence_ = 0;
    std::int64_t total_dx_ = 0;
    std::int64_t total_dy_ = 0;
    std::optional<v1::PointerMotion> early_motion_;  // arrived before its Enter
    std::bitset<0x100> keys_;
    std::bitset<mouse_button_count> buttons_;
};

}  // namespace edgecross::core
