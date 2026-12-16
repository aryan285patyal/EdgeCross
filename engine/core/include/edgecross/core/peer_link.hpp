#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "edgecross/core/clipboard.hpp"
#include "edgecross/core/link_session.hpp"
#include "edgecross/core/monitor.hpp"
#include "edgecross/core/problem.hpp"
#include "edgecross/core/shared_layout.hpp"

namespace edgecross::core {

// ---------- What happens to a connection, in order ----------

// The other device proved who it is, and sending works.
struct LinkOpened {
    std::vector<std::uint8_t> peer_certificate;  // DER: which paired device it is
    std::string peer_address;                    // its IP address, if known
};

struct LinkStreamBytes {
    std::string bytes;
};

struct LinkDatagram {
    std::string bytes;
};

// From the other device's bulk stream (LinkTransport::send_bulk).
struct LinkBulkBytes {
    std::string bytes;
};

// The connection ended, or connecting failed (then LinkOpened never came).
// Comes exactly once per connection, also after PeerLink::close().
struct LinkClosed {
    std::optional<std::uint64_t> peer_code;  // set if the other device closed it on purpose
    std::string error;                       // otherwise: what went wrong, for the user
    bool refused = false;                    // the other device does not accept this one's certificate
};

struct LinkEvent {
    std::uint64_t connection = 0;  // a new number for every connection
    std::variant<LinkOpened, LinkStreamBytes, LinkDatagram, LinkClosed, LinkBulkBytes> what;
};

// The connection to the other device. At most one is open at a time.
class PeerLink : public LinkTransport {
public:
    // Closes the open connection, if any, and tells the other device why.
    virtual void close(CloseReason reason) = 0;
};

// Receives sentences about the connection for the user.
using StatusReport = std::function<void(const std::string&)>;

// How the link is doing, for the tray icon and the UI.
struct LinkState {
    enum class Phase {
        disconnected,
        connected,    // each device has its own pointer
        controlling,  // this device's keyboard and mouse control the other one
        controlled,   // the other way round
    };
    Phase phase = Phase::disconnected;
    std::string peer;     // what to call the other device; empty while disconnected
    // Whether the pointer stays on the device it is on. Unknown on a controlled
    // device until the other one says so; versions without the lock never do.
    std::optional<bool> locked;
    // What keeps the devices from sharing, on either of them. Stays after the
    // connection is lost, until the next connection works.
    std::optional<Problem> problem = {};

    friend bool operator==(const LinkState&, const LinkState&) = default;
};

// Receives the state after every change.
using LinkStateReport = std::function<void(const LinkState&)>;

// Reads this device's monitors as they are now.
using MonitorSource = std::function<DeviceMonitors()>;

// Receives what a DeviceLink makes of the events.
class DeviceLinkHandler : public LinkSessionHandler {
public:
    // Comes once after every on_ready().
    virtual void on_disconnected() = 0;
    // The connection ended because of a problem the user can fix. `peer` is
    // what the other device calls itself; empty if this connection did not say.
    virtual void on_link_problem(ProblemKind kind, const std::string& peer) = 0;
};

// The ProblemKind a Problem message names, and the other way round.
[[nodiscard]] ProblemKind from_wire(v1::ProblemKind kind);
[[nodiscard]] v1::ProblemKind to_wire(ProblemKind kind);

// Follows a PeerLink from connection to connection and runs a LinkSession on
// each one. Not thread-safe.
class DeviceLink {
public:
    DeviceLink(DeviceInfo self, PeerLink& link, DeviceLinkHandler& handler, StatusReport report);

    void handle(const LinkEvent& event);
    // Ends the connection from this side; `why` is reported to the user unless empty.
    void close(CloseReason reason, const std::string& why);

    // Closes the connection if events were dropped since the last call. A lost
    // key release would leave the key stuck on the controlled device; closing
    // the connection makes it release everything. `dropped` is the total so far.
    void close_if_events_were_lost(std::uint64_t dropped);

    [[nodiscard]] bool ready() const { return session_ && session_->ready(); }

    // Everything for the user goes through here, so that the StatusReport sees
    // all messages in order and may remember the last one.
    void report(const std::string& text) const { report_(text); }
    void report_connected(const DeviceInfo& peer) const;

    // Tells the other device about this device's monitors.
    void send_monitors(const DeviceMonitors& monitors);
    void send_lock(bool locked);
    void send_problem(ProblemKind kind, bool solved);
    void send_try_again();
    void send_layout(const SharedLayout& layout);
    // Returns false if it could not be sent, for example to an older version.
    bool send_clipboard(const ClipboardContent& content);

    // Sends a Ping once a second while connected. Call it often.
    void ping_if_due(std::chrono::steady_clock::time_point now);
    // The round trip to the other device and back, smoothed; unknown while
    // not connected and with versions that do not answer Pings.
    [[nodiscard]] std::optional<std::chrono::microseconds> round_trip() const { return round_trip_; }

private:
    void end_session();
    void on_pong(std::uint64_t sent_us);

    DeviceInfo self_;
    PeerLink& link_;
    DeviceLinkHandler& handler_;
    StatusReport report_;
    std::unique_ptr<LinkSession> session_;
    std::uint64_t connection_ = 0;         // the one session_ belongs to
    std::uint64_t closed_connection_ = 0;  // the last one closed by us; already reported
    std::uint64_t dropped_ = 0;            // lost events already dealt with
    std::chrono::steady_clock::time_point next_ping_{};
    std::optional<std::chrono::microseconds> round_trip_;
};

inline constexpr std::chrono::seconds ping_interval{1};

}  // namespace edgecross::core
