#include "edgecross/core/controlled.hpp"

#include <exception>
#include <utility>

namespace edgecross::core {

Controlled::Controlled(DeviceInfo self, ControlledInbox& inbox, PeerLink& link, InputSink& sink,
                       MonitorSource monitors, StatusReport report)
    : inbox_(inbox), receiver_(sink), monitors_(std::move(monitors)),
      link_(std::move(self), link, *this, std::move(report)) {}

void Controlled::run_once(std::chrono::milliseconds wait) {
    for (auto event = inbox_.wait_pop(wait); event; event = inbox_.pop()) link_.handle(*event);
    link_.close_if_events_were_lost(inbox_.dropped());
}

void Controlled::stop(CloseReason reason) noexcept {
    try {
        receiver_.disconnect();
    } catch (const std::exception&) {
        // The sink is what failed; closing the session releases its keys.
    }
    link_.close(reason, "");
}

void Controlled::on_ready(const DeviceInfo& peer) {
    link_.report_connected(peer);
    link_.send_monitors(monitors_());
}

void Controlled::on_message(const v1::StreamMessage& message) { receiver_.handle(message); }
void Controlled::on_message(const v1::DatagramMessage& message) { receiver_.handle(message); }
void Controlled::on_disconnected() { receiver_.disconnect(); }

}  // namespace edgecross::core
