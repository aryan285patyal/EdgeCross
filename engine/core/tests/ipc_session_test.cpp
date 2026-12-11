#include "edgecross/core/ipc_session.hpp"

#include <gtest/gtest.h>

using edgecross::core::EngineInfo;
using edgecross::core::IpcSession;
using edgecross::core::JsonRpcDispatcher;
using edgecross::core::register_engine_methods;
namespace rpc_error = edgecross::core::rpc_error;
using nlohmann::json;

namespace {

constexpr std::string_view status_request =
    R"({"jsonrpc":"2.0","id":1,"method":"engine.status"})";

class IpcSessionTest : public ::testing::Test {
protected:
    IpcSessionTest() { register_engine_methods(dispatcher, EngineInfo{"0.0.1"}); }
    JsonRpcDispatcher dispatcher;
};

std::vector<json> parse_lines(const std::string& bytes) {
    std::vector<json> out;
    std::size_t start = 0;
    while (start < bytes.size()) {
        auto end = bytes.find('\n', start);
        EXPECT_NE(end, std::string::npos) << "response not newline-terminated";
        if (end == std::string::npos) break;
        out.push_back(json::parse(bytes.substr(start, end - start)));
        start = end + 1;
    }
    return out;
}

}  // namespace

TEST_F(IpcSessionTest, AnswersARequestSplitAcrossReads) {
    IpcSession session(dispatcher);
    EXPECT_EQ(session.on_bytes(status_request.substr(0, 10)), "");
    auto responses = parse_lines(session.on_bytes(std::string(status_request.substr(10)) + "\n"));
    ASSERT_EQ(responses.size(), 1u);
    EXPECT_EQ(responses[0]["result"]["version"], "0.0.1");
    EXPECT_FALSE(session.should_close());
}

TEST_F(IpcSessionTest, AnswersSeveralRequestsInOrder) {
    IpcSession session(dispatcher);
    auto responses = parse_lines(session.on_bytes(
        R"({"jsonrpc":"2.0","id":1,"method":"engine.status"})" "\n"
        R"({"jsonrpc":"2.0","id":2,"method":"nope"})" "\n"));
    ASSERT_EQ(responses.size(), 2u);
    EXPECT_EQ(responses[0]["id"], 1);
    EXPECT_EQ(responses[1]["id"], 2);
    EXPECT_EQ(responses[1]["error"]["code"], rpc_error::method_not_found);
}

TEST_F(IpcSessionTest, IgnoresBlankLines) {
    IpcSession session(dispatcher);
    EXPECT_EQ(session.on_bytes("\n  \r\n"), "");
}

TEST_F(IpcSessionTest, NotificationsProduceNoOutput) {
    IpcSession session(dispatcher);
    EXPECT_EQ(session.on_bytes(R"({"jsonrpc":"2.0","method":"engine.status"})" "\n"), "");
}

TEST_F(IpcSessionTest, OversizedRequestGetsAnErrorAndClosesTheConnection) {
    IpcSession session(dispatcher, 16);
    auto responses = parse_lines(session.on_bytes(std::string(100, 'x')));
    ASSERT_EQ(responses.size(), 1u);
    EXPECT_TRUE(responses[0]["id"].is_null());
    EXPECT_EQ(responses[0]["error"]["code"], rpc_error::invalid_request);
    EXPECT_TRUE(session.should_close());
    EXPECT_EQ(session.on_bytes(std::string(status_request) + "\n"), "");
}
