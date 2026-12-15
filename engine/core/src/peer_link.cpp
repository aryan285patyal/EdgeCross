#include "edgecross/core/peer_link.hpp"

#include <utility>

namespace edgecross::core {

namespace {

// Which problem a closed connection means for the user, if any.
std::optional<ProblemKind> problem_of_close(std::optional<std::uint64_t> peer_code, bool was_ready) {
    if (!peer_code) return was_ready ? std::optional(ProblemKind::connection_lost) : std::nullopt;
    // The other device found the versions do not work together.
    if (*peer_code == static_cast<std::uint64_t>(CloseReason::peer_too_old)) return ProblemKind::update_this_device;
    if (*peer_code == static_cast<std::uint64_t>(CloseReason::peer_too_new)) return ProblemKind::update_other_device;
    return std::nullopt;  // it ended on purpose, and told why with a Problem message if needed
}

}  // namespace

ProblemKind from_wire(v1::ProblemKind kind) {
    switch (kind) {
        case v1::PROBLEM_KIND_REMOTE_CONTROL_DENIED: return ProblemKind::remote_control_denied;
        case v1::PROBLEM_KIND_REMOTE_CONTROL_STOPPED: return ProblemKind::remote_control_stopped;
        case v1::PROBLEM_KIND_REMOTE_CONTROL_UNAVAILABLE: return ProblemKind::remote_control_unavailable;
        case v1::PROBLEM_KIND_CAPTURE_BLOCKED: return ProblemKind::capture_blocked;
        default: return ProblemKind::cannot_be_controlled;  // a kind added after this version
    }
}

v1::ProblemKind to_wire(ProblemKind kind) {
    switch (kind) {
        case ProblemKind::remote_control_denied: return v1::PROBLEM_KIND_REMOTE_CONTROL_DENIED;
        case ProblemKind::remote_control_stopped: return v1::PROBLEM_KIND_REMOTE_CONTROL_STOPPED;
        case ProblemKind::remote_control_unavailable: return v1::PROBLEM_KIND_REMOTE_CONTROL_UNAVAILABLE;
        case ProblemKind::capture_blocked: return v1::PROBLEM_KIND_CAPTURE_BLOCKED;
        default: return v1::PROBLEM_KIND_UNSPECIFIED;
    }
}

DeviceLink::DeviceLink(DeviceInfo self, PeerLink& link, DeviceLinkHandler& handler, StatusReport report)
    : self_(std::move(self)), link_(link), handler_(handler), report_(std::move(report)) {}

void DeviceLink::handle(const LinkEvent& event) {
    if (std::holds_alternative<LinkOpened>(event.what)) {
        end_session();
        connection_ = event.connection;
        session_ = std::make_unique<LinkSession>(self_, link_, handler_);
        session_->start();
        return;
    }
    if (const auto* closed = std::get_if<LinkClosed>(&event.what)) {
        const bool was_ready = event.connection == connection_ && ready();
        if (session_ && event.connection == connection_) end_session();
        if (event.connection != closed_connection_) {
            report_("Not connected: " + (closed->peer_code ? describe_peer_close(*closed->peer_code) : closed->error) +
                    ".");
            if (closed->refused) {
                handler_.on_link_problem(ProblemKind::not_paired, "");
            } else if (const auto kind = problem_of_close(closed->peer_code, was_ready)) {
                handler_.on_link_problem(*kind, "");
            }
        }
        return;
    }
    if (!session_ || event.connection != connection_) return;  // left over from an earlier connection
    if (const auto* stream = std::get_if<LinkStreamBytes>(&event.what)) {
        if (const auto error = session_->on_stream_bytes(stream->bytes)) {
            close(error->reason, error->message);
            if (error->reason == CloseReason::peer_too_old) {
                handler_.on_link_problem(ProblemKind::update_other_device, error->peer);
            } else if (error->reason == CloseReason::peer_too_new) {
                handler_.on_link_problem(ProblemKind::update_this_device, error->peer);
            }
        }
    } else if (const auto* datagram = std::get_if<LinkDatagram>(&event.what)) {
        if (const auto sent_us = session_->on_datagram(datagram->bytes)) on_pong(*sent_us);
    } else if (const auto* bulk = std::get_if<LinkBulkBytes>(&event.what)) {
        if (const auto error = session_->on_bulk_bytes(bulk->bytes)) close(error->reason, error->message);
    }
}

void DeviceLink::close(CloseReason reason, const std::string& why) {
    closed_connection_ = session_ ? connection_ : 0;
    link_.close(reason);
    end_session();
    if (!why.empty()) report_("Not connected: " + why + ".");
}

void DeviceLink::close_if_events_were_lost(std::uint64_t dropped) {
    if (dropped == dropped_) return;
    dropped_ = dropped;
    close(CloseReason::overloaded, "this device could not keep up with the input");
}

void DeviceLink::report_connected(const DeviceInfo& peer) const {
    report("Connected to " + display_name(peer) + " (EdgeCross " + peer.app_version + ").");
}

void DeviceLink::send_monitors(const DeviceMonitors& monitors) {
    v1::StreamMessage message;
    *message.mutable_monitors() = to_wire(monitors);
    send_message(link_, message);
}

void DeviceLink::send_lock(bool locked) {
    v1::StreamMessage message;
    message.mutable_lock()->set_locked(locked);
    send_message(link_, message);
}

void DeviceLink::send_problem(ProblemKind kind, bool solved) {
    v1::StreamMessage message;
    message.mutable_problem()->set_kind(to_wire(kind));
    message.mutable_problem()->set_solved(solved);
    send_message(link_, message);
}

void DeviceLink::send_try_again() {
    v1::StreamMessage message;
    message.mutable_try_again();
    send_message(link_, message);
}

void DeviceLink::send_layout(const SharedLayout& layout) {
    v1::StreamMessage message;
    *message.mutable_layout() = to_wire(layout);
    send_message(link_, message);
}

bool DeviceLink::send_clipboard(const ClipboardContent& content) {
    v1::BulkMessage message;
    for (const ClipboardItem& item : content.items) {
        v1::ClipboardItem& wire = *message.mutable_clipboard()->add_items();
        wire.set_mime_type(item.mime_type);
        wire.set_data(item.data);
    }
    return ready() && send_message(link_, message);
}

void DeviceLink::ping_if_due(std::chrono::steady_clock::time_point now) {
    if (!ready() || now < next_ping_) return;
    next_ping_ = now + ping_interval;
    v1::DatagramMessage message;
    message.mutable_ping()->set_sent_us(static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count()));
    link_.send_datagram(message.SerializeAsString());
}

void DeviceLink::on_pong(std::uint64_t sent_us) {
    const auto now = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch());
    const auto sample = now - std::chrono::microseconds(sent_us);
    // Not one of ours, or from before a restart of the clock.
    if (sample < std::chrono::microseconds(0) || sample > std::chrono::seconds(10)) return;
    // Smoothed like TCP's round-trip time, so that one late answer does not jump.
    round_trip_ = round_trip_ ? (*round_trip_ * 7 + sample) / 8 : sample;
}

void DeviceLink::end_session() {
    const bool was_ready = ready();
    next_ping_ = {};
    round_trip_.reset();
    session_.reset();
    if (was_ready) handler_.on_disconnected();
}

}  // namespace edgecross::core
