#include "pairing_runner.hpp"

#include <chrono>
#include <exception>
#include <optional>
#include <stdexcept>
#include <utility>

#include "edgecross/core/bounded_queue.hpp"
#include "edgecross/core/pairing.hpp"
#include "edgecross/net/quic_link.hpp"

namespace edgecross::app {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

namespace {

// A code is shown this long, unless a device pairs.
constexpr auto showing_time = 10min;
// The exchange takes well under a second; a device that takes longer may be
// in between and trying to learn the code bit by bit, so its attempt ends and
// the code changes.
constexpr auto attempt_time = 30s;
// After pairing, the device that showed the code waits this long for the other
// one to close the connection, so that its last message arrives.
constexpr auto goodbye_time = 3s;

std::string_view to_string(PairingState::Phase phase) {
    switch (phase) {
        case PairingState::Phase::idle: return "idle";
        case PairingState::Phase::showing: return "showing";
        case PairingState::Phase::connecting: return "connecting";
        case PairingState::Phase::paired: return "paired";
        case PairingState::Phase::failed: return "failed";
    }
    return "idle";
}

std::string capitalized(std::string text) {
    if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] = static_cast<char>(text[0] - 'a' + 'A');
    return text;
}

std::string name_or(const std::string& name, const char* fallback) { return name.empty() ? fallback : name; }

core::LinkConfig pairing_config(const PairingSetup& setup, std::variant<core::ConnectTo, core::ListenOn> role) {
    core::LinkConfig config;
    config.role = std::move(role);
    config.device_name = setup.self.name;
    config.certificate = setup.identity.certificate;
    config.private_key = setup.identity.private_key;
    return config;
}

}  // namespace

nlohmann::json to_json(const PairingState& state) {
    nlohmann::json json{{"state", to_string(state.phase)}};
    if (!state.code.empty()) json["code"] = state.code;
    if (!state.device.empty()) json["device"] = state.device;
    if (!state.message.empty()) json["message"] = state.message;
    return json;
}

Pairing::Pairing(std::function<PairingSetup()> setup, PairedStore& store, StateReport report)
    : setup_(std::move(setup)), store_(store), report_(std::move(report)) {}

Pairing::~Pairing() { stop_thread(); }

void Pairing::show_code() {
    start([this] { run_showing(); });
}

void Pairing::enter_code(const core::ConnectTo& address, std::uint32_t code) {
    start([this, address, code] { run_entering(address, code); });
}

void Pairing::cancel() {
    stop_thread();
    report({});
}

void Pairing::start(std::function<void()> work) {
    const std::lock_guard lock(mutex_);
    cancelled_.store(true);
    if (thread_.joinable()) thread_.join();
    cancelled_.store(false);
    thread_ = std::thread([this, work = std::move(work)] {
        try {
            work();
        } catch (const std::exception& error) {
            report({PairingState::Phase::failed, {}, {}, capitalized(error.what()) + "."});
        }
    });
}

void Pairing::stop_thread() {
    const std::lock_guard lock(mutex_);
    cancelled_.store(true);
    if (thread_.joinable()) thread_.join();
}

void Pairing::report(PairingState state) { report_(state); }

void Pairing::run_showing() {
    const PairingSetup setup = setup_();
    std::uint32_t code = core::new_pairing_code();
    report({PairingState::Phase::showing, core::format_pairing_code(code), {}, {}});

    core::BoundedQueue<core::LinkEvent> events(1000);
    net::QuicLink link(pairing_config(setup, core::ListenOn{setup.port}),
                       [&](core::LinkEvent event) { events.push(std::move(event)); }, net::QuicLink::Purpose::pairing);

    std::optional<core::PairingSession> session;
    std::uint64_t connection = 0;
    std::string address;  // of the device in the attempt
    auto attempt_ends = Clock::time_point::max();
    const auto showing_ends = Clock::now() + showing_time;

    // A code that took part in a failed attempt may be partly known: never use it again.
    const auto new_code = [&](const std::string& why) {
        session.reset();
        connection = 0;
        attempt_ends = Clock::time_point::max();
        code = core::new_pairing_code();
        report({PairingState::Phase::showing, core::format_pairing_code(code), {}, why});
    };

    while (!cancelled_.load()) {
        const auto now = Clock::now();
        if (now >= showing_ends) {
            report({PairingState::Phase::failed, {}, {},
                    "No device paired within 10 minutes. Show a new code to try again."});
            return;
        }
        if (session && now >= attempt_ends) {
            link.close(core::CloseReason::protocol_error);
            new_code("Pairing with " + name_or(session->peer_name(), "the other device") +
                     " took too long. Enter this new code instead.");
        }
        const auto event = events.wait_pop(100ms);
        if (!event) continue;
        if (const auto* opened = std::get_if<core::LinkOpened>(&event->what)) {
            connection = event->connection;
            address = opened->peer_address;
            session.emplace(core::PairingRole::shows_code, code, setup.self, setup.identity.certificate_der,
                            opened->peer_certificate, link);
            session->start();
            attempt_ends = now + attempt_time;
            continue;
        }
        if (!session || event->connection != connection) continue;  // left over from an earlier attempt
        if (const auto* bytes = std::get_if<core::LinkStreamBytes>(&event->what)) {
            if (const auto error = session->on_stream_bytes(bytes->bytes)) {
                link.close(error->reason);
                new_code(error->reason == core::CloseReason::wrong_code
                             ? "The code entered on " + name_or(error->peer, "the other device") +
                                   " was wrong. Enter this new code instead."
                             : capitalized(error->message) + ". Enter this new code instead.");
                continue;
            }
            if (session->paired()) {
                core::PairedDevice device{session->peer_name(), session->peer_certificate(), std::nullopt};
                if (!address.empty()) device.address = core::ConnectTo{address, core::default_link_port};
                store_.add(std::move(device));
                report({PairingState::Phase::paired, {}, session->peer_name(), {}});
                const auto goodbye_ends = Clock::now() + goodbye_time;
                while (Clock::now() < goodbye_ends) {
                    const auto last = events.wait_pop(100ms);
                    if (last && std::holds_alternative<core::LinkClosed>(last->what)) break;
                }
                return;
            }
        } else if (const auto* closed = std::get_if<core::LinkClosed>(&event->what)) {
            const std::string peer = name_or(session->peer_name(), "the other device");
            if (closed->peer_code == static_cast<std::uint64_t>(core::CloseReason::wrong_code)) {
                new_code("The code entered on " + peer + " was wrong. Enter this new code instead.");
            } else {
                new_code("Pairing with " + peer + " stopped. Enter this new code instead.");
            }
        }
    }
}

void Pairing::run_entering(const core::ConnectTo& address, std::uint32_t code) {
    report({PairingState::Phase::connecting, {}, {}, {}});
    const PairingSetup setup = setup_();
    const auto failed = [this](std::string message) {
        report({PairingState::Phase::failed, {}, {}, std::move(message)});
    };

    core::BoundedQueue<core::LinkEvent> events(1000);
    net::QuicLink link(pairing_config(setup, address), [&](core::LinkEvent event) { events.push(std::move(event)); },
                       net::QuicLink::Purpose::pairing);
    link.connect();

    std::optional<core::PairingSession> session;
    const auto ends = Clock::now() + attempt_time;
    while (!cancelled_.load()) {
        if (Clock::now() >= ends) {
            link.close(core::CloseReason::protocol_error);
            failed("Pairing took too long. Check the code on the other device and enter it again.");
            return;
        }
        const auto event = events.wait_pop(100ms);
        if (!event) continue;
        if (const auto* opened = std::get_if<core::LinkOpened>(&event->what)) {
            session.emplace(core::PairingRole::enters_code, code, setup.self, setup.identity.certificate_der,
                            opened->peer_certificate, link);
            session->start();
        } else if (const auto* bytes = std::get_if<core::LinkStreamBytes>(&event->what)) {
            if (!session) continue;
            if (const auto error = session->on_stream_bytes(bytes->bytes)) {
                link.close(error->reason);
                failed(error->reason == core::CloseReason::wrong_code
                           ? "The code does not match. " + name_or(error->peer, "The other device") +
                                 " now shows a new code: enter that one."
                           : capitalized(error->message) + ".");
                return;
            }
            if (session->paired()) {
                store_.add({session->peer_name(), session->peer_certificate(), address});
                link.close(core::CloseReason::normal);
                report({PairingState::Phase::paired, {}, session->peer_name(), {}});
                return;
            }
        } else if (const auto* closed = std::get_if<core::LinkClosed>(&event->what)) {
            const std::string peer = session ? name_or(session->peer_name(), "The other device") : "The other device";
            if (closed->peer_code == static_cast<std::uint64_t>(core::CloseReason::wrong_code)) {
                failed("The code does not match. " + peer + " now shows a new code: enter that one.");
            } else if (closed->peer_code) {
                failed(capitalized(core::describe_peer_close(*closed->peer_code)) + ".");
            } else if (!session) {
                failed(capitalized(closed->error) + ". Check the address, and that the other device shows a code.");
            } else {
                failed(capitalized(closed->error) + ".");
            }
            return;
        }
    }
}

}  // namespace edgecross::app
