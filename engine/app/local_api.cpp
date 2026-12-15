#include "local_api.hpp"

#include <exception>
#include <iostream>
#include <utility>

#include "edgecross/version.hpp"

namespace edgecross::app {

LocalApi::LocalApi(const std::string& endpoint, StopRequest& stop, core::EngineInfo info)
    : server_(endpoint, dispatcher_) {
    core::register_engine_methods(dispatcher_, std::move(info));
    server_.listen();
    thread_ = std::thread([this, &stop] {
        try {
            server_.run();
        } catch (const std::exception& error) {
            std::cerr << "edgecross-engine: " << error.what() << std::endl;
            failed_.store(true);
            stop.request();
        }
    });
}

LocalApi::~LocalApi() {
    server_.stop();
    thread_.join();
}

}  // namespace edgecross::app
