#include "edgecross/core/controlled.hpp"

#include <exception>
#include <utility>

namespace edgecross::core {

Controlled::Controlled(DeviceInfo self, ControlledInbox& inbox, PeerLink& link, InputSink& sink,
                       MonitorSource monitors, StatusReport report, LinkStateReport state_report)
    : name_(self.name), inbox_(inbox), receiver_(sink), monitors_(std::move(monitors)),
      link_(std::move(self), link, *this, std::move(report)),
      state_report_(std::move(state_report)) {}

void Controlled::run_once(std::chrono::milliseconds wait) {
    for (auto event = inbox_.wait_pop(wait); event; event = inbox_.pop()) link_.handle(*event);
    clipboard_.poll(link_);
    link_.close_if_events_were_lost(inbox_.dropped());
    const auto now = std::chrono::steady_clock::now();
    link_.ping_if_due(now);
    if (link_.ready() && !failed_ && monitor_check_.due(now)) check_monitors();
}

// Monitors plugged in, unplugged or changed here while connected (issue #13).
// The other device recomposes the layout when it gets them.
void Controlled::check_monitors() {
    DeviceMonitors now = monitors_();
    // Every device has a monitor, so none means they could not be read this time.
    if (now.monitors.empty()) return;
    const MonitorChanges changes = compare_monitors(ours_.monitors, now.monitors);
    if (!changes.any() && now.exact_pointer == ours_.exact_pointer) return;
    const bool were_known = !ours_.monitors.empty();
    ours_ = std::move(now);
    link_.send_monitors(ours_);
    if (were_known && changes.any()) tell_about(name_, changes);
}

void Controlled::on_peer_monitors(const DeviceMonitors& theirs) {
    const std::optional<DeviceMonitors> before = std::exchange(peer_monitors_, theirs);
    layout_events_.peer_monitors(peer_name_, theirs);
    if (!before) return;  // the first ones of a connection are no change
    const MonitorChanges changes = compare_monitors(before->monitors, theirs.monitors);
    if (changes.any()) tell_about(peer_name_, changes);
}

// The other device decides where the pointer crosses; this one works out the
// same layout only to tell the user.
void Controlled::tell_about(const std::string& device, const MonitorChanges& changes) {
    if (!shared_layout_ || shared_layout_->config.placements.empty() || !peer_monitors_) return;
    const ComposedLayout composed =
        compose_layout(shared_layout_->config, name_, ours_.monitors, peer_name_, peer_monitors_->monitors);
    const Notice notice = monitors_changed(device, changes, shared_layout_->config, composed.layout.get(), peer_name_);
    link_.report(notice.details);
    notice_report_(notice);
}

void Controlled::release_all() noexcept {
    try {
        receiver_.disconnect();
    } catch (const std::exception&) {
        // The sink is what failed; closing the session releases its keys.
    }
}

void Controlled::stop(CloseReason reason) noexcept {
    release_all();
    link_.close(reason, "");
}

void Controlled::fail(ProblemKind kind) noexcept {
    release_all();
    failed_ = kind;
    try {
        if (link_.ready()) link_.send_problem(kind, false);
        if (state_.phase == LinkState::Phase::controlled) state_.phase = LinkState::Phase::connected;
        state_.problem = problem_here(kind, peer_name_);
        state_report_(state_);
    } catch (const std::exception&) {
        // Only telling about it failed; the input is ignored all the same.
    }
}

void Controlled::share_layout(const SharedLayout& layout) {
    shared_layout_ = layout;
    if (link_.ready()) link_.send_layout(layout);
}

void Controlled::request_lock(bool locked) {
    if (link_.ready()) link_.send_lock(locked);  // the answer changes state_
}

void Controlled::on_message(const v1::BulkMessage& message) {
    if (message.has_clipboard()) clipboard_.receive(message.clipboard());
}

void Controlled::on_ready(const DeviceInfo& peer) {
    peer_name_ = display_name(peer);
    clipboard_.on_connected();
    link_.report_connected(peer);
    std::optional<Problem> problem;
    if (failed_) {
        // Without monitors the other device never sends input here.
        link_.send_problem(*failed_, false);
        problem = problem_here(*failed_, peer_name_);
    } else {
        ours_ = monitors_();
        link_.send_monitors(ours_);
    }
    monitor_check_.restart(std::chrono::steady_clock::now());
    if (shared_layout_) link_.send_layout(*shared_layout_);
    state_ = {LinkState::Phase::connected, peer_name_, std::nullopt, std::move(problem)};
    state_report_(state_);
}

void Controlled::on_link_problem(ProblemKind kind, const std::string& peer) {
    if (failed_) return;  // the problem here matters more
    state_.problem = problem_here(kind, peer.empty() ? peer_name_ : peer);
    state_report_(state_);
}

void Controlled::on_peer_problem(const v1::Problem& problem) {
    if (failed_) return;
    const ProblemKind kind = from_wire(problem.kind());
    if (!problem.solved()) {
        state_.problem = problem_there(kind, peer_name_);
    } else if (state_.problem && state_.problem->on_other_device && state_.problem->kind == kind) {
        state_.problem.reset();
    } else {
        return;
    }
    state_report_(state_);
}

void Controlled::on_message(const v1::StreamMessage& message) {
    if (message.has_try_again()) {
        try_again_ = failed_.has_value();
        return;
    }
    if (message.has_problem()) return on_peer_problem(message.problem());
    if (message.has_layout()) return layout_events_.received(from_wire(message.layout()));
    if (message.has_monitors()) return on_peer_monitors(from_wire(message.monitors()));
    if (failed_) return;  // nothing can be replayed
    receiver_.handle(message);
    if (message.has_enter()) {
        state_.phase = LinkState::Phase::controlled;
    } else if (message.has_leave()) {
        state_.phase = LinkState::Phase::connected;
        clipboard_.send_if_changed(link_);
    } else if (message.has_lock()) {
        state_.locked = message.lock().locked();
    } else {
        return;
    }
    state_report_(state_);
}

void Controlled::on_message(const v1::DatagramMessage& message) {
    if (!failed_) receiver_.handle(message);
}

void Controlled::on_disconnected() {
    peer_monitors_.reset();
    std::optional<Problem> problem = std::move(state_.problem);
    if (problem && problem->on_other_device) problem.reset();  // only the other device could tell when it is over
    state_ = {};
    state_.problem = std::move(problem);
    state_report_(state_);
    if (!failed_) receiver_.disconnect();  // what the sink throws passes through, as in run_once()
}

}  // namespace edgecross::core
