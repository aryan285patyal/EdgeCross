#include "edgecross/core/controlled.hpp"

#include <exception>
#include <utility>

namespace edgecross::core {

Controlled::Controlled(DeviceInfo self, ControlledInbox& inbox, PeerLink& link, InputSink& sink,
                       MonitorSource monitors, StatusReport report, LinkStateReport state_report)
    : inbox_(inbox), receiver_(sink), monitors_(std::move(monitors)),
      link_(std::move(self), link, *this, std::move(report)),
      state_report_(std::move(state_report)) {}

void Controlled::run_once(std::chrono::milliseconds wait) {
    for (auto event = inbox_.wait_pop(wait); event; event = inbox_.pop()) link_.handle(*event);
    link_.close_if_events_were_lost(inbox_.dropped());
    link_.ping_if_due(std::chrono::steady_clock::now());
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

void Controlled::on_ready(const DeviceInfo& peer) {
    peer_name_ = display_name(peer);
    link_.report_connected(peer);
    std::optional<Problem> problem;
    if (failed_) {
        // Without monitors the other device never sends input here.
        link_.send_problem(*failed_, false);
        problem = problem_here(*failed_, peer_name_);
    } else {
        link_.send_monitors(monitors_());
    }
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
    if (message.has_monitors()) return layout_events_.peer_monitors(peer_name_, from_wire(message.monitors()));
    if (failed_) return;  // nothing can be replayed
    receiver_.handle(message);
    if (message.has_enter()) {
        state_.phase = LinkState::Phase::controlled;
    } else if (message.has_leave()) {
        state_.phase = LinkState::Phase::connected;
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
    std::optional<Problem> problem = std::move(state_.problem);
    if (problem && problem->on_other_device) problem.reset();  // only the other device could tell when it is over
    state_ = {};
    state_.problem = std::move(problem);
    state_report_(state_);
    if (!failed_) receiver_.disconnect();  // what the sink throws passes through, as in run_once()
}

}  // namespace edgecross::core
