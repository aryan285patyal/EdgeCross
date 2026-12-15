#include "edgecross/core/json_rpc.hpp"

#include <gtest/gtest.h>

#include "edgecross/core/crypto.hpp"

#include <string>
#include <vector>

using edgecross::core::EngineInfo;
using edgecross::core::JsonRpcDispatcher;
using edgecross::core::JsonRpcError;
using edgecross::core::make_error_response;
using edgecross::core::register_engine_methods;
namespace rpc_error = edgecross::core::rpc_error;
using edgecross::core::FixAction;
using nlohmann::json;

namespace {

JsonRpcDispatcher engine_dispatcher() {
    JsonRpcDispatcher dispatcher;
    register_engine_methods(dispatcher, EngineInfo{"1.2.3"});
    return dispatcher;
}

json call(const JsonRpcDispatcher& dispatcher, std::string_view line) {
    auto response = dispatcher.handle(line);
    EXPECT_TRUE(response.has_value()) << "expected a response to: " << line;
    return response ? json::parse(*response) : json{};
}

}  // namespace

TEST(JsonRpc, EngineStatusReportsVersionAndRunningState) {
    auto response = call(engine_dispatcher(),
                         R"({"jsonrpc":"2.0","id":7,"method":"engine.status"})");
    EXPECT_EQ(response["jsonrpc"], "2.0");
    EXPECT_EQ(response["id"], 7);
    EXPECT_EQ(response["result"]["version"], "1.2.3");
    EXPECT_EQ(response["result"]["state"], "running");
    EXPECT_FALSE(response.contains("error"));
}

TEST(JsonRpc, EchoesStringIds) {
    auto response = call(engine_dispatcher(),
                         R"({"jsonrpc":"2.0","id":"abc","method":"engine.status"})");
    EXPECT_EQ(response["id"], "abc");
}

TEST(JsonRpc, ResponseIsASingleLine) {
    auto response = engine_dispatcher().handle(
        R"({"jsonrpc":"2.0","id":1,"method":"engine.status"})");
    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->find('\n'), std::string::npos);
}

TEST(JsonRpc, UnknownMethodIsMethodNotFound) {
    auto response = call(engine_dispatcher(),
                         R"({"jsonrpc":"2.0","id":1,"method":"does.not.exist"})");
    EXPECT_EQ(response["id"], 1);
    EXPECT_EQ(response["error"]["code"], rpc_error::method_not_found);
}

TEST(JsonRpc, MalformedJsonIsParseErrorWithNullId) {
    auto response = call(engine_dispatcher(), "{not json");
    EXPECT_TRUE(response["id"].is_null());
    EXPECT_EQ(response["error"]["code"], rpc_error::parse_error);
}

TEST(JsonRpc, NonObjectRequestIsInvalid) {
    auto response = call(engine_dispatcher(), "[1,2,3]");
    EXPECT_TRUE(response["id"].is_null());
    EXPECT_EQ(response["error"]["code"], rpc_error::invalid_request);
}

TEST(JsonRpc, MissingVersionIsInvalid) {
    auto response = call(engine_dispatcher(), R"({"id":1,"method":"engine.status"})");
    EXPECT_EQ(response["id"], 1);
    EXPECT_EQ(response["error"]["code"], rpc_error::invalid_request);
}

TEST(JsonRpc, MissingMethodIsInvalid) {
    auto response = call(engine_dispatcher(), R"({"jsonrpc":"2.0","id":1})");
    EXPECT_EQ(response["error"]["code"], rpc_error::invalid_request);
}

TEST(JsonRpc, InvalidIdTypeIsInvalidWithNullId) {
    auto response = call(engine_dispatcher(),
                         R"({"jsonrpc":"2.0","id":{"a":1},"method":"engine.status"})");
    EXPECT_TRUE(response["id"].is_null());
    EXPECT_EQ(response["error"]["code"], rpc_error::invalid_request);
}

TEST(JsonRpc, NotificationGetsNoResponse) {
    EXPECT_FALSE(engine_dispatcher()
                     .handle(R"({"jsonrpc":"2.0","method":"engine.status"})")
                     .has_value());
}

TEST(JsonRpc, PassesParamsToTheMethod) {
    JsonRpcDispatcher dispatcher;
    dispatcher.register_method("echo", [](const json& params) { return params; });
    auto response = call(dispatcher,
                         R"({"jsonrpc":"2.0","id":1,"method":"echo","params":{"x":5}})");
    EXPECT_EQ(response["result"]["x"], 5);
}

TEST(JsonRpc, MethodCanReturnASpecificError) {
    JsonRpcDispatcher dispatcher;
    dispatcher.register_method("fail", [](const json&) -> json {
        throw JsonRpcError(rpc_error::invalid_params, "bad params");
    });
    auto response = call(dispatcher, R"({"jsonrpc":"2.0","id":1,"method":"fail"})");
    EXPECT_EQ(response["error"]["code"], rpc_error::invalid_params);
    EXPECT_EQ(response["error"]["message"], "bad params");
}

TEST(JsonRpc, UnexpectedExceptionIsInternalError) {
    JsonRpcDispatcher dispatcher;
    dispatcher.register_method("boom", [](const json&) -> json {
        throw std::runtime_error("boom");
    });
    auto response = call(dispatcher, R"({"jsonrpc":"2.0","id":1,"method":"boom"})");
    EXPECT_EQ(response["error"]["code"], rpc_error::internal_error);
}

TEST(JsonRpc, MakeErrorResponseHasNullId) {
    auto response = json::parse(make_error_response(rpc_error::invalid_request, "too big"));
    EXPECT_EQ(response["jsonrpc"], "2.0");
    EXPECT_TRUE(response["id"].is_null());
    EXPECT_EQ(response["error"]["code"], rpc_error::invalid_request);
    EXPECT_EQ(response["error"]["message"], "too big");
}

TEST(JsonRpc, EngineStatusAddsTheDetails) {
    JsonRpcDispatcher dispatcher;
    register_engine_methods(dispatcher, {"1.2.3", [] { return nlohmann::json{{"problem", nullptr}}; }, {}});
    auto response = call(dispatcher, R"({"jsonrpc":"2.0","id":1,"method":"engine.status"})");
    EXPECT_EQ(response["result"]["version"], "1.2.3");
    EXPECT_TRUE(response["result"]["problem"].is_null());
}

TEST(JsonRpc, ProblemFixRunsTheFix) {
    std::vector<FixAction> fixes;
    JsonRpcDispatcher dispatcher;
    register_engine_methods(dispatcher, {"1.2.3", {}, [&](FixAction action) { fixes.push_back(action); }});
    auto ok = call(dispatcher,
                   R"({"jsonrpc":"2.0","id":1,"method":"problem.fix","params":{"action":"ask-other-device"}})");
    EXPECT_TRUE(ok["result"].is_object());
    call(dispatcher, R"({"jsonrpc":"2.0","id":2,"method":"problem.fix","params":{"action":"try-again"}})");
    EXPECT_EQ(fixes, (std::vector{FixAction::ask_other_device, FixAction::try_again}));
    for (const char* bad : {R"({"action":"open-link"})", R"({})", R"([1])", R"({"action":3})"}) {
        auto refused = call(dispatcher, std::string(R"({"jsonrpc":"2.0","id":3,"method":"problem.fix","params":)") +
                                            bad + "}");
        EXPECT_EQ(refused["error"]["code"], rpc_error::invalid_params) << bad;
    }
    EXPECT_EQ(fixes.size(), 2u);
}

TEST(JsonRpc, ProblemFixOnlyExistsWithAFix) {
    auto response = call(engine_dispatcher(),
                         R"({"jsonrpc":"2.0","id":1,"method":"problem.fix","params":{"action":"try-again"}})");
    EXPECT_EQ(response["error"]["code"], rpc_error::method_not_found);
}

TEST(JsonRpc, ProvesKnowledgeOfTheSecret) {
    JsonRpcDispatcher dispatcher;
    const std::vector<std::uint8_t> secret{'k', 'e', 'y'};
    register_proof_method(dispatcher, secret);
    const std::string nonce(32, 'a');
    const auto response = nlohmann::json::parse(
        dispatcher.handle(R"({"jsonrpc":"2.0","id":1,"method":"engine.prove","params":{"nonce":")" + nonce + "\"}}")
            .value());
    const std::string message = "EdgeCross local API|" + nonce;
    EXPECT_EQ(response["result"]["proof"],
              edgecross::core::to_hex(edgecross::core::hmac_sha256(secret, {reinterpret_cast<const std::uint8_t*>(message.data()), message.size()})));
    const auto short_nonce = nlohmann::json::parse(
        dispatcher.handle(R"({"jsonrpc":"2.0","id":2,"method":"engine.prove","params":{"nonce":"abc"}})").value());
    EXPECT_EQ(short_nonce["error"]["code"], rpc_error::invalid_params);
}
