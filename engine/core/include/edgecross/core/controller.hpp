#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>

#include "edgecross/core/bounded_queue.hpp"
#include "edgecross/core/clipboard_sync.hpp"
#include "edgecross/core/input_link.hpp"
#include "edgecross/core/layout.hpp"
#include "edgecross/core/monitor_watch.hpp"
#include "edgecross/core/peer_link.hpp"
#include "edgecross/core/remote_mode.hpp"

namespace edgecross::core {

// Collects captured input and link events for a Controller. The capture hook
// and the network threads put them in without waiting.
class ControllerInbox final : public CaptureListener {
public:
    struct Entered {
        std::optional<Point> at;
    };
    struct Left {};
    struct LockChanged {
        bool locked;
    };
    using Event = std::variant<InputEvent, Entered, Left, LockChanged, LinkEvent>;

    explicit ControllerInbox(std::size_t capacity = 4096) : queue_(capacity) {}

    void on_enter_remote_mode(std::optional<Point> at) override { queue_.push(Entered{at}); }
    void on_leave_remote_mode(std::optional<Point>) override { queue_.push(Left{}); }
    void on_lock_changed(bool locked) override { queue_.push(LockChanged{locked}); }
    void forward(const InputEvent& event) override { queue_.push(event); }
    void on_link_event(LinkEvent event) { queue_.push(std::move(event)); }

private:
    friend class Controller;
    BoundedQueue<Event> queue_;
};

// The device with the keyboard and mouse. Sends the input captured in remote
// mode to the other device, and only lets the user enter remote mode while
// that device is connected: if the connection drops, control comes back here.
// Once it knows both devices' monitors, it arranges them as `layout` says, so
// the pointer can cross at the edges.
//
// Call everything from one thread; the inbox may be filled from others.
class Controller final : private DeviceLinkHandler {
public:
    // Without a layout, only hotkeys switch between the devices.
    Controller(DeviceInfo self, ControllerInbox& inbox, PeerLink& link, RemoteModeControl& capture,
               MonitorSource monitors, std::optional<LayoutConfig> layout, StatusReport report,
               LinkStateReport state_report = [](const LinkState&) {});

    // Waits up to `wait` for something to happen, then handles everything
    // that is waiting.
    void run_once(std::chrono::milliseconds wait);

    // Takes control back and closes the connection, telling the other device why.
    void stop(CloseReason reason = CloseReason::normal);

    // Locks the pointer to the device it is on, or unlocks it.
    void set_locked(bool locked) { capture_.set_locked(locked); }

    // Asks the other device to start sharing again after it reported a
    // problem. Does nothing while it is not connected.
    void ask_peer_to_try_again();

    // Whether Windows keeps the capture from seeing the input, because an app
    // running as administrator is in front. Both devices show it.
    void set_capture_blocked(bool blocked);

    // For the layout editor (docs/layout.md).
    void set_layout_events(LayoutEvents events) { layout_events_ = std::move(events); }
    // Gives the other device this layout, now and after every new connection.
    // From now on, switching uses it too, if it places any monitor.
    void share_layout(const SharedLayout& layout);

    // The round trip to the other device, measured while connected.
    [[nodiscard]] std::optional<std::chrono::microseconds> round_trip() const { return link_.round_trip(); }

    // Receives what a monitor plugged in or unplugged on either device did to
    // the layout (issue #13).
    void set_notice_report(NoticeReport report) { notice_report_ = std::move(report); }
    // Hotkeys, dead corners, the lock key and the speed on each other device
    // by its name (docs/settings.md). Take effect at once.
    void set_switching(SwitchOptions options, std::map<std::string, double> speeds);

    // How often to read this device's monitors while connected; for tests.
    void check_monitors_every(std::chrono::milliseconds interval) { monitor_check_ = MonitorCheck(interval); }
    // Shares the clipboard with the other device (issue #37); null shares
    // nothing. `clipboard` must outlive this.
    void set_clipboard(Clipboard* clipboard) { clipboard_.set_clipboard(clipboard); }
    // Turns clipboard sharing on or off (docs/settings.md).
    void set_clipboard_sharing(bool on) { clipboard_.set_enabled(on); }

private:
    void check_monitors();
    void tell_about(const std::string& device, const MonitorChanges& changes);
    void handle(const ControllerInbox::Event& event);
    void on_ready(const DeviceInfo& peer) override;
    void on_message(const v1::StreamMessage& message) override;
    void on_message(const v1::DatagramMessage& message) override;
    void on_message(const v1::BulkMessage& message) override;
    void on_disconnected() override;
    void on_link_problem(ProblemKind kind, const std::string& peer) override;
    void on_peer_problem(const v1::Problem& problem);
    void show_problem(std::optional<Problem> problem);
    void on_peer_monitors(const DeviceMonitors& theirs);
    void apply_layout();
    void set_phase(LinkState::Phase phase);

    const std::string name_;
    ControllerInbox& inbox_;
    RemoteModeControl& capture_;
    MonitorSource monitors_;
    std::optional<LayoutConfig> layout_;
    InputSender sender_;
    DeviceLink link_;
    LinkStateReport state_report_;
    LinkState state_;
    std::string peer_name_;
    bool peer_exact_pointer_ = false;
    std::optional<DeviceMonitors> peer_monitors_;  // while connected
    DeviceMonitors ours_;                          // as last read, while connected
    MonitorCheck monitor_check_;
    std::shared_ptr<const Layout> composed_;  // the layout in use; null if the pointer cannot cross
    NoticeReport notice_report_ = [](const Notice&) {};
    SwitchOptions switching_;
    std::map<std::string, double> speeds_;
    LayoutEvents layout_events_;
    std::optional<SharedLayout> shared_layout_;
    bool capture_blocked_ = false;
    ClipboardSync clipboard_{[this](const Notice& notice) { notice_report_(notice); }};
};

}  // namespace edgecross::core
