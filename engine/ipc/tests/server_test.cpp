#include "edgecross/ipc/server.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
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

// A unique endpoint for one test. On Linux its directory is removed afterwards.
class TestEndpoint {
public:
    explicit TestEndpoint(const char* name) {
        const auto id = std::to_string(EDGECROSS_GETPID()) + "-" + name;
#ifdef _WIN32
        path_ = R"(\\.\pipe\edgecross-test-)" + id;
#else
        directory_ = std::filesystem::temp_directory_path() / ("edgecross-test-" + id);
        path_ = (directory_ / "engine.sock").string();
#endif
    }
    ~TestEndpoint() {
        if (!directory_.empty()) {
            std::error_code ignored;
            std::filesystem::remove_all(directory_, ignored);
        }
    }
    TestEndpoint(const TestEndpoint&) = delete;
    TestEndpoint& operator=(const TestEndpoint&) = delete;

    operator const std::string&() const { return path_; }

private:
    std::string path_;
    std::filesystem::path directory_;
};

}  // namespace

TEST(Server, SecondServerOnTheSameEndpointIsRejected) {
    JsonRpcDispatcher dispatcher;
    const TestEndpoint endpoint("dup");
    Server first(endpoint, dispatcher);
    first.listen();
    Server second(endpoint, dispatcher);
    EXPECT_THROW(second.listen(), AlreadyRunning);
}

TEST(Server, EndpointIsFreeAgainAfterTheServerIsDestroyed) {
    JsonRpcDispatcher dispatcher;
    const TestEndpoint endpoint("reuse");
    {
        Server first(endpoint, dispatcher);
        first.listen();
    }
    Server second(endpoint, dispatcher);
    EXPECT_NO_THROW(second.listen());
}

TEST(Server, StopMakesRunReturn) {
    JsonRpcDispatcher dispatcher;
    const TestEndpoint endpoint("stop");
    Server server(endpoint, dispatcher);
    server.listen();
    auto running = std::async(std::launch::async, [&] { server.run(); });
    server.stop();
    EXPECT_EQ(running.wait_for(std::chrono::seconds(5)), std::future_status::ready);
}

TEST(Server, StopBeforeRunStillReturns) {
    JsonRpcDispatcher dispatcher;
    const TestEndpoint endpoint("early-stop");
    Server server(endpoint, dispatcher);
    server.listen();
    server.stop();
    auto running = std::async(std::launch::async, [&] { server.run(); });
    EXPECT_EQ(running.wait_for(std::chrono::seconds(5)), std::future_status::ready);
}
