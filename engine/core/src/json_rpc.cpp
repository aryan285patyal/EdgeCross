#include "edgecross/core/json_rpc.hpp"

#include <exception>
#include <utility>

#include "edgecross/core/crypto.hpp"

namespace edgecross::core {

namespace {

using nlohmann::json;

std::string dump_line(const json& value) {
    // dump() without indentation never emits a newline: strings escape "\n".
    return value.dump(-1, ' ', false, json::error_handler_t::replace);
}

json error_object(const json& id, int code, std::string_view message) {
    return json{{"jsonrpc", "2.0"},
                {"id", id},
                {"error", {{"code", code}, {"message", message}}}};
}

bool is_valid_id(const json& id) {
    return id.is_string() || id.is_number() || id.is_null();
}

}  // namespace

void JsonRpcDispatcher::register_method(std::string name, Method method) {
    methods_.insert_or_assign(std::move(name), std::move(method));
}

std::optional<std::string> JsonRpcDispatcher::handle(std::string_view request_line) const {
    json request = json::parse(request_line, nullptr, /*allow_exceptions=*/false);
    if (request.is_discarded()) {
        return dump_line(error_object(nullptr, rpc_error::parse_error, "Parse error"));
    }
    if (!request.is_object()) {
        return dump_line(error_object(nullptr, rpc_error::invalid_request,
                                      "Request must be a JSON object"));
    }

    const bool is_notification = !request.contains("id");
    const json id = is_notification ? json(nullptr) : request["id"];
    if (!is_valid_id(id)) {
        return dump_line(error_object(nullptr, rpc_error::invalid_request,
                                      "\"id\" must be a string, number or null"));
    }

    auto reply_error = [&](int code, std::string_view message) -> std::optional<std::string> {
        if (is_notification) return std::nullopt;
        return dump_line(error_object(id, code, message));
    };

    const auto version = request.find("jsonrpc");
    if (version == request.end() || *version != "2.0") {
        return reply_error(rpc_error::invalid_request, "\"jsonrpc\" must be \"2.0\"");
    }
    const auto method_name = request.find("method");
    if (method_name == request.end() || !method_name->is_string()) {
        return reply_error(rpc_error::invalid_request, "\"method\" must be a string");
    }

    const auto method = methods_.find(method_name->get_ref<const std::string&>());
    if (method == methods_.end()) {
        return reply_error(rpc_error::method_not_found, "Method not found");
    }

    const auto params_it = request.find("params");
    const json params = params_it == request.end() ? json(nullptr) : *params_it;

    try {
        json result = method->second(params);
        if (is_notification) return std::nullopt;
        return dump_line(json{{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}});
    } catch (const JsonRpcError& error) {
        return reply_error(error.code(), error.what());
    } catch (const std::exception&) {
        return reply_error(rpc_error::internal_error, "Internal error");
    }
}

std::string make_error_response(int code, std::string_view message) {
    return dump_line(error_object(nullptr, code, message));
}

void register_proof_method(JsonRpcDispatcher& dispatcher, std::vector<std::uint8_t> secret) {
    dispatcher.register_method("engine.prove", [secret = std::move(secret)](const json& params) {
        const json* nonce = params.is_object() && params.contains("nonce") ? &params["nonce"] : nullptr;
        if (nonce == nullptr || !nonce->is_string() || nonce->get_ref<const std::string&>().size() < 32 ||
            nonce->get_ref<const std::string&>().size() > 256) {
            throw JsonRpcError(rpc_error::invalid_params, "\"nonce\" must be a text of 32 to 256 characters");
        }
        const std::string message = "EdgeCross local API|" + nonce->get<std::string>();
        const Sha256 proof = hmac_sha256(secret, {reinterpret_cast<const std::uint8_t*>(message.data()), message.size()});
        return json{{"proof", to_hex(proof)}};
    });
}

void register_engine_methods(JsonRpcDispatcher& dispatcher, EngineInfo info) {
    if (info.fix) {
        dispatcher.register_method("problem.fix", [fix = info.fix](const json& params) {
            const json* action = params.is_object() && params.contains("action") ? &params["action"] : nullptr;
            for (const FixAction known : {FixAction::try_again, FixAction::ask_other_device}) {
                if (action != nullptr && action->is_string() && action->get<std::string>() == to_string(known)) {
                    fix(known);
                    return json::object();
                }
            }
            // open-link is the settings app's job.
            throw JsonRpcError(rpc_error::invalid_params, R"(action must be "try-again" or "ask-other-device")");
        });
    }
    dispatcher.register_method("engine.status", [version = info.version, details = info.details](const json&) {
        json status = details ? details() : json::object();
        status["version"] = version;
        status["state"] = "running";
        return status;
    });
}

}  // namespace edgecross::core
