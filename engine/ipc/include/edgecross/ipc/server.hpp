#pragma once

#include <memory>
#include <stdexcept>
#include <string>

#include "edgecross/core/json_rpc.hpp"

namespace edgecross::ipc {

// Another engine already owns the endpoint.
class AlreadyRunning : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Serves the engine's local API to the UI: a named pipe on Windows, a Unix
// domain socket on Linux. Neither can be reached from the network, and both
// are restricted to the current user.
class Server {
public:
    Server(std::string endpoint, const core::JsonRpcDispatcher& dispatcher);
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // Claims the endpoint. Throws AlreadyRunning if another engine owns it, or
    // std::system_error / std::runtime_error on any other failure.
    void listen();

    // Accepts clients until stop() is called. Each client is served on its own
    // thread; all of them are closed and joined before run() returns.
    void run();

    // Makes run() return. Safe to call from a POSIX signal handler or a Windows
    // console control handler, and from any thread.
    void stop() noexcept;

    [[nodiscard]] const std::string& endpoint() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace edgecross::ipc
