#include "discovery_runner.hpp"

#include <chrono>
#include <exception>
#include <memory>
#include <optional>
#include <utility>

#include "edgecross/net/multicast_socket.hpp"

namespace edgecross::app {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

namespace {

constexpr auto receive_wait = 200ms;
constexpr auto least_between_answers = 1s;  // RFC 6762 section 6
constexpr auto interface_check_interval = 30s;
constexpr auto retry_interval = 10s;
// Someone looking at the list asks again soon, but not on every look.
constexpr auto least_between_hurries = 5s;

}  // namespace

Discovery::Discovery(core::Announcement self, HeardReport heard)
    : self_(std::move(self)), heard_(std::move(heard)), nearby_(self_.id) {}

Discovery::~Discovery() {
    stop_.store(true);
    if (thread_.joinable()) thread_.join();
}

void Discovery::start() {
    const std::lock_guard lock(mutex_);
    if (started_.exchange(true)) return;
    thread_ = std::thread([this] { run(); });
}

std::vector<core::NearbyDevice> Discovery::nearby() {
    const std::lock_guard lock(mutex_);
    hurry_ = true;
    return nearby_.devices();
}

std::string Discovery::error() const {
    const std::lock_guard lock(mutex_);
    return error_;
}

void Discovery::run() {
    while (!stop_.load()) {
        std::unique_ptr<net::MulticastSocket> socket;
        try {
            socket = std::make_unique<net::MulticastSocket>(std::string(core::mdns_group), core::mdns_port);
        } catch (const std::exception& problem) {
            {
                const std::lock_guard lock(mutex_);
                error_ = std::string("Cannot look for other devices: ") + problem.what() + ".";
            }
            for (auto waited = 0ms; waited < retry_interval && !stop_.load(); waited += 100ms) {
                std::this_thread::sleep_for(100ms);
            }
            continue;
        }
        {
            const std::lock_guard lock(mutex_);
            error_.clear();
        }

        const std::string announcement = core::announcement_packet(self_);
        const std::string query = core::discovery_query();
        auto now = Clock::now();
        core::QuerySchedule schedule(now);
        auto next_announcement = now;  // RFC 6762 section 8.3: twice, one second apart
        int announcements_left = 2;
        auto next_answer = now;
        auto next_interface_check = now + interface_check_interval;
        auto last_hurry = now;

        while (!stop_.load()) {
            if (auto packet = socket->receive(receive_wait)) {
                now = Clock::now();
                if (core::asks_for_devices(packet->bytes)) {
                    if (now >= next_answer) {
                        socket->send(announcement);
                        next_answer = now + least_between_answers;
                    }
                } else {
                    for (const core::HeardAnnouncement& heard : core::read_announcements(packet->bytes)) {
                        std::optional<core::NearbyDevice> changed;
                        {
                            const std::lock_guard lock(mutex_);
                            if (nearby_.heard(heard, packet->from, now) && heard.ttl_seconds > 0) {
                                changed = core::NearbyDevice{heard.device, packet->from};
                            }
                        }
                        if (changed && heard_) heard_(*changed);
                    }
                }
            }
            now = Clock::now();
            if (announcements_left > 0 && now >= next_announcement) {
                socket->send(announcement);
                --announcements_left;
                next_announcement = now + 1s;
            }
            bool hurry = false;
            {
                const std::lock_guard lock(mutex_);
                hurry = std::exchange(hurry_, false);
                nearby_.expire(now);
            }
            if (hurry && now - last_hurry >= least_between_hurries) {
                schedule.hurry(now);
                last_hurry = now;
            }
            if (schedule.due(now)) socket->send(query);
            if (now >= next_interface_check) {
                socket->refresh_interfaces();
                next_interface_check = now + interface_check_interval;
            }
        }
        socket->send(core::announcement_packet(self_, 0));  // goodbye
    }
}

}  // namespace edgecross::app
