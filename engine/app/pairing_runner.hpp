#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "edgecross/core/link_config.hpp"
#include "edgecross/core/link_session.hpp"
#include "edgecross/net/identity.hpp"
#include "paired_store.hpp"

namespace edgecross::app {

// How pairing goes, for "engine.status" (docs/ipc.md).
struct PairingState {
    enum class Phase {
        idle,
        showing,     // this device shows `code` and waits
        connecting,  // the code was entered here; pairing with the other device
        paired,      // with `device`
        failed,      // see `message`
    };
    Phase phase = Phase::idle;
    std::string code;     // "123 456", while showing
    std::string device;   // the other device, once it said its name
    std::string message;  // what went wrong, for the user

    friend bool operator==(const PairingState&, const PairingState&) = default;
};

[[nodiscard]] nlohmann::json to_json(const PairingState& state);

// What pairing needs to know about this device.
struct PairingSetup {
    core::DeviceInfo self;
    net::Identity identity;
    std::uint16_t port = core::default_link_port;  // where to wait while showing a code
};

// Pairs this device with another one, one attempt at a time, on its own
// thread (docs/pairing.md). Thread-safe.
class Pairing {
public:
    using StateReport = std::function<void(const PairingState&)>;

    // `setup` is asked at the start of every attempt; it may throw
    // std::runtime_error, which ends the attempt with its message.
    Pairing(std::function<PairingSetup()> setup, PairedStore& store, StateReport report);
    ~Pairing();
    Pairing(const Pairing&) = delete;
    Pairing& operator=(const Pairing&) = delete;

    // Each ends the attempt before, if any.
    void show_code();
    void enter_code(const core::ConnectTo& address, std::uint32_t code);
    void cancel();

private:
    void start(std::function<void()> work);
    void stop_thread();
    void run_showing();
    void run_entering(const core::ConnectTo& address, std::uint32_t code);
    void report(PairingState state);

    const std::function<PairingSetup()> setup_;
    PairedStore& store_;
    const StateReport report_;
    std::mutex mutex_;  // for start/stop
    std::atomic<bool> cancelled_{false};
    std::thread thread_;
};

}  // namespace edgecross::app
