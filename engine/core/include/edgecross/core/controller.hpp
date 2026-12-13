#pragma once

#include <chrono>
#include <cstdint>
#include <variant>

#include "edgecross/core/bounded_queue.hpp"
#include "edgecross/core/input_link.hpp"
#include "edgecross/core/peer_link.hpp"
#include "edgecross/core/remote_mode.hpp"

namespace edgecross::core {

// Collects captured input and link events for a Controller. The capture hook
// and the network threads put them in without waiting.
class ControllerInbox final : public CaptureListener {
public:
    struct RemoteModeChanged {
        bool remote;
    };
    using Event = std::variant<InputEvent, RemoteModeChanged, LinkEvent>;

    explicit ControllerInbox(std::size_t capacity = 4096) : queue_(capacity) {}

    void on_remote_mode_changed(bool remote) override { queue_.push(RemoteModeChanged{remote}); }
    void forward(const InputEvent& event) override { queue_.push(event); }
    void on_link_event(LinkEvent event) { queue_.push(std::move(event)); }

private:
    friend class Controller;
    BoundedQueue<Event> queue_;
};

// The device with the keyboard and mouse. Sends the input captured in remote
// mode to the other device, and only lets the user enter remote mode while
// that device is connected: if the connection drops, control comes back here.
//
// Call everything from one thread; the inbox may be filled from others.
class Controller final : private DeviceLinkHandler {
public:
    Controller(DeviceInfo self, ControllerInbox& inbox, PeerLink& link, RemoteModeControl& capture,
               StatusReport report);

    // Waits up to `wait` for something to happen, then handles everything
    // that is waiting.
    void run_once(std::chrono::milliseconds wait);

    // Takes control back and closes the connection.
    void stop();

private:
    void handle(const ControllerInbox::Event& event);
    void on_ready(const DeviceInfo& peer) override;
    void on_message(const v1::StreamMessage& message) override;
    void on_message(const v1::DatagramMessage& message) override;
    void on_disconnected() override;

    ControllerInbox& inbox_;
    RemoteModeControl& capture_;
    InputSender sender_;
    DeviceLink link_;
    std::string peer_name_;
};

}  // namespace edgecross::core
