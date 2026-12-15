#include "edgecross/core/peer_link.hpp"

#include <utility>

namespace edgecross::core {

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
        if (session_ && event.connection == connection_) end_session();
        if (event.connection != closed_connection_) {
            report_("Not connected: " + (closed->peer_code ? describe_peer_close(*closed->peer_code) : closed->error) +
                    ".");
        }
        return;
    }
    if (!session_ || event.connection != connection_) return;  // left over from an earlier connection
    if (const auto* stream = std::get_if<LinkStreamBytes>(&event.what)) {
        if (const auto error = session_->on_stream_bytes(stream->bytes)) close(error->reason, error->message);
    } else if (const auto* datagram = std::get_if<LinkDatagram>(&event.what)) {
        session_->on_datagram(datagram->bytes);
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

void DeviceLink::end_session() {
    const bool was_ready = ready();
    session_.reset();
    if (was_ready) handler_.on_disconnected();
}

}  // namespace edgecross::core
