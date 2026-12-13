#include "edgecross/core/controller.hpp"

#include <utility>

namespace edgecross::core {

Controller::Controller(DeviceInfo self, ControllerInbox& inbox, PeerLink& link, RemoteModeControl& capture,
                       StatusReport report)
    : inbox_(inbox), capture_(capture), sender_(link),
      link_(std::move(self), link, *this, std::move(report)) {
    capture_.allow_remote_mode(false);  // until the other device is connected
}

void Controller::run_once(std::chrono::milliseconds wait) {
    for (auto event = inbox_.queue_.wait_pop(wait); event; event = inbox_.queue_.pop()) handle(*event);
    sender_.flush();
    link_.close_if_events_were_lost(inbox_.queue_.dropped());
}

void Controller::stop() {
    capture_.allow_remote_mode(false);
    link_.close(CloseReason::normal, "");
}

void Controller::handle(const ControllerInbox::Event& event) {
    if (const auto* input = std::get_if<InputEvent>(&event)) {
        sender_.send(*input);
    } else if (const auto* link = std::get_if<LinkEvent>(&event)) {
        link_.handle(*link);
    } else if (!std::get<ControllerInbox::RemoteModeChanged>(event).remote) {
        if (sender_.active()) link_.report("This device has control again.");
        sender_.leave();
    } else if (link_.ready()) {
        sender_.enter();
        link_.report("Controlling " + peer_name_ + ".");
    } else {
        capture_.leave_remote_mode();  // the connection was lost at the same moment
    }
}

void Controller::on_ready(const DeviceInfo& peer) {
    peer_name_ = display_name(peer);
    link_.report_connected(peer);
    capture_.allow_remote_mode(true);
}

// Only the controlling device sends input, so there is nothing to handle yet.
void Controller::on_message(const v1::StreamMessage&) {}
void Controller::on_message(const v1::DatagramMessage&) {}

void Controller::on_disconnected() {
    capture_.allow_remote_mode(false);
    if (sender_.active()) link_.report("The connection was lost, so this device has control again.");
    sender_.reset();
}

}  // namespace edgecross::core
