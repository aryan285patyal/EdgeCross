#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <thread>

#include "edgecross/core/json_rpc.hpp"
#include "edgecross/ipc/server.hpp"
#include "edgecross/version.hpp"
#include "stop_request.hpp"

namespace edgecross::app {

// Serves the engine's local API on its own thread while it exists. Only one
// engine can do that per user, so this also keeps a second one from starting.
class LocalApi {
public:
    // Throws ipc::AlreadyRunning if another engine serves it. If serving fails
    // later on, it requests a stop.
    // `more_methods` may register methods beyond the engine's own.
    LocalApi(const std::string& endpoint, StopRequest& stop, core::EngineInfo info = {EDGECROSS_VERSION},
             const std::function<void(core::JsonRpcDispatcher&)>& more_methods = {});
    ~LocalApi();
    LocalApi(const LocalApi&) = delete;
    LocalApi& operator=(const LocalApi&) = delete;

    [[nodiscard]] bool failed() const noexcept { return failed_.load(); }

private:
    core::JsonRpcDispatcher dispatcher_;
    ipc::Server server_;
    std::atomic<bool> failed_{false};
    std::thread thread_;
};

}  // namespace edgecross::app
