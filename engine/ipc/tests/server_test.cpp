#include "edgecross/ipc/server.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <future>
#include <string>

#ifdef _WIN32
#include <process.h>
#define EDGECROSS_GETPID _getpid
#else
#include <unistd.h>
#define EDGECROSS_GETPID getpid
#endif

using edgecross::core::JsonRpcDispatcher;
using edgecross::ipc::AlreadyRunning;
using edgecross::ipc::Server;

namespace {

std::string test_endpoint(const char* name) {
    const auto id = std::to_string(EDGECROSS_GETPID()) + "-" + name;
#ifdef _WIN32
    return R"(\\.\pipe\edgecross-test-)" + id;
#else
    return "/tmp/edgecross-test-" + id + "/engine.sock";
#endif
}

}  // namespace

TEST(Server, SecondServerOnTheSameEndpointIsRejected) {
    JsonRpcDispatcher dispatcher;
    const auto endpoint = test_endpoint("dup");
    Server first(endpoint, dispatcher);
    first.listen();
    Server second(endpoint, dispatcher);
    EXPECT_THROW(second.listen(), AlreadyRunning);
}

TEST(Server, EndpointIsFreeAgainAfterTheServerIsDestroyed) {
    JsonRpcDispatcher dispatcher;
    const auto endpoint = test_endpoint("reuse");
    {
        Server first(endpoint, dispatcher);
        first.listen();
    }
    Server second(endpoint, dispatcher);
    EXPECT_NO_THROW(second.listen());
}

TEST(Server, StopMakesRunReturn) {
    JsonRpcDispatcher dispatcher;
    Server server(test_endpoint("stop"), dispatcher);
    server.listen();
    auto running = std::async(std::launch::async, [&] { server.run(); });
    server.stop();
    EXPECT_EQ(running.wait_for(std::chrono::seconds(5)), std::future_status::ready);
}

TEST(Server, StopBeforeRunStillReturns) {
    JsonRpcDispatcher dispatcher;
    Server server(test_endpoint("early-stop"), dispatcher);
    server.listen();
    server.stop();
    auto running = std::async(std::launch::async, [&] { server.run(); });
    EXPECT_EQ(running.wait_for(std::chrono::seconds(5)), std::future_status::ready);
}
