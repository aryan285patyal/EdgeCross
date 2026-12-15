#include "local_api.hpp"

#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>
#include <iostream>
#include <utility>

#include "edgecross/core/crypto.hpp"
#include "edgecross/platform/paths.hpp"
#include "edgecross/version.hpp"

namespace edgecross::app {

namespace fs = std::filesystem;

namespace {

// The secret for "engine.prove" (docs/ipc.md): 32 random bytes, as hex, in a
// file only the user can read. Made once, kept afterwards.
std::optional<std::vector<std::uint8_t>> load_or_create_secret(const fs::path& file) {
    std::error_code error;
    if (fs::exists(file, error)) {
        std::ifstream in(file, std::ios::binary);
        std::string hex;
        in >> hex;
        if (in && hex.size() == 64) {
            std::vector<std::uint8_t> secret;
            for (std::size_t i = 0; i < hex.size(); i += 2) {
                secret.push_back(static_cast<std::uint8_t>(std::stoi(hex.substr(i, 2), nullptr, 16)));
            }
            return secret;
        }
    }
    try {
        const std::vector<std::uint8_t> secret = core::random_bytes(32);
        fs::create_directories(file.parent_path(), error);
        fs::path temporary = file;
        temporary += ".new";
        {
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            fs::permissions(temporary, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace,
                            error);
            out << core::to_hex(secret) << "\n";
            out.close();
            if (!out) return std::nullopt;
        }
        fs::rename(temporary, file, error);
        if (error) return std::nullopt;
        return secret;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

}  // namespace

LocalApi::LocalApi(const std::string& endpoint, StopRequest& stop, core::EngineInfo info,
                   const std::function<void(core::JsonRpcDispatcher&)>& more_methods)
    : server_(endpoint, dispatcher_) {
    core::register_engine_methods(dispatcher_, std::move(info));
    try {
        if (auto secret = load_or_create_secret(platform::settings_folder() / "local-api.key")) {
            core::register_proof_method(dispatcher_, std::move(*secret));
        } else {
            std::cerr << "edgecross-engine: cannot keep local-api.key, so the settings app cannot check this engine"
                      << std::endl;
        }
    } catch (const std::exception& error) {  // no settings folder
        std::cerr << "edgecross-engine: " << error.what() << std::endl;
    }
    if (more_methods) more_methods(dispatcher_);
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
