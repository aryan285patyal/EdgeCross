#pragma once

#include <chrono>
#include <cstdint>

#include "edgecross/core/bounded_queue.hpp"
#include "edgecross/core/input_link.hpp"
#include "edgecross/core/peer_link.hpp"

namespace edgecross::core {

// Link events for a Controlled; the network threads put them in.
using ControlledInbox = BoundedQueue<LinkEvent>;
inline constexpr std::size_t controlled_inbox_capacity = 4096;

// The device that is controlled. Replays the input the other device sends,
// and releases every held key and button as soon as control ends or the
// connection is gone.
//
// Call everything from one thread; the inbox may be filled from others.
class Controlled final : private DeviceLinkHandler {
public:
    Controlled(DeviceInfo self, ControlledInbox& inbox, PeerLink& link, InputSink& sink, MonitorSource monitors,
               StatusReport report, LinkStateReport state_report = [](const LinkState&) {});

    // Waits up to `wait` for something to happen, then handles everything
    // that is waiting. Exceptions from the sink pass through; call stop() then.
    void run_once(std::chrono::milliseconds wait);

    // Releases everything and closes the connection. Never throws.
    void stop(CloseReason reason) noexcept;

    // Asks the controlling device to lock the pointer to the device it is on,
    // or to unlock it. Does nothing while it is not connected.
    void request_lock(bool locked);

private:
    void on_ready(const DeviceInfo& peer) override;
    void on_message(const v1::StreamMessage& message) override;
    void on_message(const v1::DatagramMessage& message) override;
    void on_disconnected() override;

    ControlledInbox& inbox_;
    InputReceiver receiver_;
    MonitorSource monitors_;
    DeviceLink link_;
    LinkStateReport state_report_;
    LinkState state_;
};

}  // namespace edgecross::core
