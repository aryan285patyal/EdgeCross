#include "edgecross/core/controller.hpp"

#include <utility>

namespace edgecross::core {

Controller::Controller(DeviceInfo self, ControllerInbox& inbox, PeerLink& link, RemoteModeControl& capture,
                       MonitorSource monitors, std::optional<LayoutConfig> layout, StatusReport report,
                       LinkStateReport state_report)
    : name_(self.name), inbox_(inbox), capture_(capture), monitors_(std::move(monitors)), layout_(std::move(layout)),
      sender_(link), link_(std::move(self), link, *this, std::move(report)),
      state_report_(std::move(state_report)) {
    state_.locked = false;  // the capture tells about a lock at the start
    capture_.disallow_remote_mode();  // until the other device is connected
}

void Controller::run_once(std::chrono::milliseconds wait) {
    for (auto event = inbox_.queue_.wait_pop(wait); event; event = inbox_.queue_.pop()) handle(*event);
    sender_.flush();
    clipboard_.poll(link_);
    link_.close_if_events_were_lost(inbox_.queue_.dropped());
    const auto now = std::chrono::steady_clock::now();
    link_.ping_if_due(now);
    if (link_.ready() && monitor_check_.due(now)) check_monitors();
}

// Monitors plugged in, unplugged or changed here while connected (issue #13).
void Controller::check_monitors() {
    DeviceMonitors now = monitors_();
    // Every device has a monitor, so none means they could not be read this time.
    if (now.monitors.empty()) return;
    const MonitorChanges changes = compare_monitors(ours_.monitors, now.monitors);
    if (!changes.any()) return;
    const bool were_known = !ours_.monitors.empty();
    ours_ = std::move(now);
    link_.send_monitors(ours_);
    if (!peer_monitors_) return;
    apply_layout();
    if (were_known) tell_about(name_, changes);
}

void Controller::tell_about(const std::string& device, const MonitorChanges& changes) {
    // Without a layout the pointer never crossed at an edge, so nothing changed for the user.
    if (!layout_ || layout_->placements.empty()) return;
    const Notice notice = monitors_changed(device, changes, *layout_, composed_.get(), peer_name_);
    link_.report(notice.details);
    notice_report_(notice);
}

void Controller::set_switching(SwitchOptions options, std::map<std::string, double> speeds) {
    switching_ = std::move(options);
    speeds_ = std::move(speeds);
    const auto speed = speeds_.find(peer_name_);
    switching_.remote_speed = speed == speeds_.end() ? 1 : speed->second;
    capture_.set_options(switching_);
}

void Controller::stop(CloseReason reason) {
    capture_.disallow_remote_mode();
    link_.close(reason, "");
}

void Controller::handle(const ControllerInbox::Event& event) {
    if (const auto* input = std::get_if<InputEvent>(&event)) {
        sender_.send(*input);
    } else if (const auto* link = std::get_if<LinkEvent>(&event)) {
        link_.handle(*link);
    } else if (std::holds_alternative<ControllerInbox::Left>(event)) {
        if (sender_.active()) link_.report("This device has control again.");
        sender_.leave();
        if (link_.ready()) set_phase(LinkState::Phase::connected);
    } else if (const auto* lock = std::get_if<ControllerInbox::LockChanged>(&event)) {
        state_.locked = lock->locked;
        state_report_(state_);
        if (link_.ready()) link_.send_lock(lock->locked);
    } else if (link_.ready()) {
        sender_.enter(std::get<ControllerInbox::Entered>(event).at, peer_exact_pointer_);
        clipboard_.send_if_changed(link_);
        link_.report("Controlling " + peer_name_ + ".");
        set_phase(LinkState::Phase::controlling);
    } else {
        capture_.leave_remote_mode();  // the connection was lost at the same moment
    }
}

void Controller::on_ready(const DeviceInfo& peer) {
    peer_name_ = display_name(peer);
    clipboard_.on_connected();
    if (!speeds_.empty()) set_switching(switching_, speeds_);  // the speed of this device
    link_.report_connected(peer);
    ours_ = monitors_();
    monitor_check_.restart(std::chrono::steady_clock::now());
    link_.send_monitors(ours_);
    link_.send_lock(*state_.locked);
    if (shared_layout_) link_.send_layout(*shared_layout_);
    if (capture_blocked_) {
        link_.send_problem(ProblemKind::capture_blocked, false);
        state_.problem = problem_here(ProblemKind::capture_blocked, peer_name_);
    } else {
        state_.problem.reset();
    }
    set_phase(LinkState::Phase::connected);
}

void Controller::on_message(const v1::BulkMessage& message) {
    if (message.has_clipboard()) clipboard_.receive(message.clipboard());
}

void Controller::ask_peer_to_try_again() {
    if (link_.ready()) link_.send_try_again();
}

void Controller::set_capture_blocked(bool blocked) {
    if (blocked == capture_blocked_) return;
    capture_blocked_ = blocked;
    if (link_.ready()) link_.send_problem(ProblemKind::capture_blocked, !blocked);
    const bool showing = state_.problem && state_.problem->kind == ProblemKind::capture_blocked;
    if (blocked && !state_.problem) {
        show_problem(problem_here(ProblemKind::capture_blocked, peer_name_));
    } else if (!blocked && showing) {
        show_problem(std::nullopt);
    }
}

void Controller::show_problem(std::optional<Problem> problem) {
    state_.problem = std::move(problem);
    state_report_(state_);
}

void Controller::on_link_problem(ProblemKind kind, const std::string& peer) {
    show_problem(problem_here(kind, peer.empty() ? peer_name_ : peer));
}

void Controller::on_peer_problem(const v1::Problem& problem) {
    const ProblemKind kind = from_wire(problem.kind());
    if (problem.solved()) {
        if (state_.problem && state_.problem->on_other_device && state_.problem->kind == kind) {
            show_problem(std::nullopt);
        }
        return;
    }
    // Input would go nowhere. A new connection allows it again once the other
    // device sends its monitors.
    capture_.disallow_remote_mode();
    sender_.reset();
    link_.report(peer_name_ + ": " + problem_there(kind, peer_name_).title + ".");
    state_.phase = LinkState::Phase::connected;
    show_problem(problem_there(kind, peer_name_));
}

void Controller::set_phase(LinkState::Phase phase) {
    state_.phase = phase;
    state_.peer = phase == LinkState::Phase::disconnected ? "" : peer_name_;
    state_report_(state_);
}

// Only the controlling device sends input, so anything else is ignored.
void Controller::on_message(const v1::StreamMessage& message) {
    if (message.has_monitors()) on_peer_monitors(from_wire(message.monitors()));
    if (message.has_lock()) capture_.set_locked(message.lock().locked());
    if (message.has_problem()) on_peer_problem(message.problem());
    if (message.has_layout()) layout_events_.received(from_wire(message.layout()));
}
void Controller::on_message(const v1::DatagramMessage&) {}

void Controller::share_layout(const SharedLayout& layout) {
    shared_layout_ = layout;
    if (link_.ready()) link_.send_layout(layout);
    if (layout.config.placements.empty()) return;
    layout_ = layout.config;
    if (peer_monitors_) apply_layout();
}

void Controller::on_peer_monitors(const DeviceMonitors& theirs) {
    const std::optional<DeviceMonitors> before = std::exchange(peer_monitors_, theirs);
    peer_exact_pointer_ = theirs.exact_pointer;
    layout_events_.peer_monitors(peer_name_, theirs);
    link_.report("Monitors of " + peer_name_ + ": " + describe(theirs.monitors) + ".");
    apply_layout();
    // The first ones of a connection are no change.
    if (!before) return;
    const MonitorChanges changes = compare_monitors(before->monitors, theirs.monitors);
    if (changes.any()) tell_about(peer_name_, changes);
}

// Arranges this device's and the other one's monitors as layout_ says, and
// lets the pointer cross where they touch.
void Controller::apply_layout() {
    const DeviceMonitors& theirs = *peer_monitors_;
    const std::vector<Monitor>& ours = ours_.monitors;
    link_.report("Monitors of " + name_ + ": " + describe(ours) + ".");
    ComposedLayout composed;
    if (layout_) composed = compose_layout(*layout_, name_, ours, peer_name_, theirs.monitors);
    for (const std::string& problem : composed.problems) link_.report(problem);
    if (composed.layout && !theirs.exact_pointer) {
        link_.report(peer_name_ + " cannot place its pointer exactly, so it gets movement amounts instead.");
    }
    composed_ = composed.layout;
    capture_.allow_remote_mode(std::move(composed.layout));
}

void Controller::on_disconnected() {
    peer_monitors_.reset();
    composed_.reset();
    capture_.disallow_remote_mode();
    if (sender_.active()) link_.report("The connection was lost, so this device has control again.");
    sender_.reset();
    if (state_.problem && state_.problem->on_other_device && state_.problem->kind == ProblemKind::capture_blocked) {
        state_.problem.reset();
    }
    set_phase(LinkState::Phase::disconnected);
}

}  // namespace edgecross::core
