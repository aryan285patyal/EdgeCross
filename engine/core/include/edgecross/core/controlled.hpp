#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "edgecross/core/bounded_queue.hpp"
#include "edgecross/core/clipboard_sync.hpp"
#include "edgecross/core/input_link.hpp"
#include "edgecross/core/monitor_watch.hpp"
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

    // This device cannot take input any more, or never could: releases what
    // is held, ignores input from now on and tells the other device about the
    // problem, now and on every new connection. Never throws.
    void fail(ProblemKind kind) noexcept;

    // Returns once whether the other device asked to start sharing again.
    [[nodiscard]] bool take_try_again() noexcept { return std::exchange(try_again_, false); }

    // Asks the controlling device to lock the pointer to the device it is on,
    // or to unlock it. Does nothing while it is not connected.
    void request_lock(bool locked);

    // For the layout editor (docs/layout.md).
    void set_layout_events(LayoutEvents events) { layout_events_ = std::move(events); }
    // Gives the other device this layout, now and after every new connection.
    void share_layout(const SharedLayout& layout);

    // The round trip to the other device, measured while connected.
    [[nodiscard]] std::optional<std::chrono::microseconds> round_trip() const { return link_.round_trip(); }

    // Receives what a monitor plugged in or unplugged on either device did to
    // the layout (issue #13).
    void set_notice_report(NoticeReport report) { notice_report_ = std::move(report); }
    // How often to read this device's monitors while connected; for tests.
    void check_monitors_every(std::chrono::milliseconds interval) { monitor_check_ = MonitorCheck(interval); }
    // Shares the clipboard with the other device (issue #37); null shares
    // nothing. `clipboard` must outlive this.
    void set_clipboard(Clipboard* clipboard) { clipboard_.set_clipboard(clipboard); }
    // Turns clipboard sharing on or off (docs/settings.md).
    void set_clipboard_sharing(bool on) { clipboard_.set_enabled(on); }

private:
    void check_monitors();
    void on_peer_monitors(const DeviceMonitors& theirs);
    void tell_about(const std::string& device, const MonitorChanges& changes);
    void on_ready(const DeviceInfo& peer) override;
    void on_message(const v1::StreamMessage& message) override;
    void on_message(const v1::DatagramMessage& message) override;
    void on_message(const v1::BulkMessage& message) override;
    void on_disconnected() override;
    void on_link_problem(ProblemKind kind, const std::string& peer) override;
    void on_peer_problem(const v1::Problem& problem);
    void release_all() noexcept;

    const std::string name_;
    ControlledInbox& inbox_;
    InputReceiver receiver_;
    MonitorSource monitors_;
    DeviceLink link_;
    LinkStateReport state_report_;
    LinkState state_;
    std::string peer_name_;
    std::optional<ProblemKind> failed_;
    bool try_again_ = false;
    LayoutEvents layout_events_;
    std::optional<SharedLayout> shared_layout_;
    DeviceMonitors ours_;                          // as last read, while connected
    std::optional<DeviceMonitors> peer_monitors_;  // while connected
    MonitorCheck monitor_check_;
    NoticeReport notice_report_ = [](const Notice&) {};
    ClipboardSync clipboard_{[this](const Notice& notice) { notice_report_(notice); }};
};

}  // namespace edgecross::core
