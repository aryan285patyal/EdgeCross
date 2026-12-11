// edgecross-engine: the background program that will capture, send and inject
// input. For now it only serves the local API the UI talks to.
#include <atomic>
#include <cstring>
#include <exception>
#include <iostream>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#endif

#include "edgecross/core/json_rpc.hpp"
#include "edgecross/ipc/endpoint.hpp"
#include "edgecross/ipc/server.hpp"
#include "edgecross/version.hpp"

namespace {

// Exit codes (also used by the UI's integration tests).
constexpr int exit_ok = 0;
constexpr int exit_error = 1;
constexpr int exit_already_running = 2;
constexpr int exit_usage = 64;

std::atomic<edgecross::ipc::Server*> g_server{nullptr};

#ifdef _WIN32
BOOL WINAPI on_console_event(DWORD) {
    if (auto* server = g_server.load()) server->stop();
    return TRUE;
}
void install_stop_handlers() { SetConsoleCtrlHandler(on_console_event, TRUE); }
#else
void on_signal(int) {
    if (auto* server = g_server.load()) server->stop();
}
void install_stop_handlers() {
    struct sigaction action {};
    action.sa_handler = on_signal;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);
}
#endif

void print_usage(std::ostream& out) {
    out << "Usage: edgecross-engine [--endpoint <path>] [--version] [--help]\n"
           "\n"
           "  --endpoint <path>  Listen on this pipe/socket instead of the default\n"
           "                     (" << edgecross::ipc::default_endpoint() << ")\n"
           "  --version          Print the version and exit\n"
           "  --help             Print this help and exit\n";
}

}  // namespace

int main(int argc, char** argv) {
    std::string endpoint = edgecross::ipc::default_endpoint();

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--version") {
            std::cout << "edgecross-engine " << EDGECROSS_VERSION << '\n';
            return exit_ok;
        }
        if (arg == "--help") {
            print_usage(std::cout);
            return exit_ok;
        }
        if (arg == "--endpoint" && i + 1 < argc) {
            endpoint = argv[++i];
            continue;
        }
        std::cerr << "edgecross-engine: unknown argument: " << arg << "\n\n";
        print_usage(std::cerr);
        return exit_usage;
    }

    edgecross::core::JsonRpcDispatcher dispatcher;
    edgecross::core::register_engine_methods(dispatcher, {EDGECROSS_VERSION});

    try {
        edgecross::ipc::Server server(endpoint, dispatcher);
        server.listen();

        g_server.store(&server);
        install_stop_handlers();

        // The UI's integration tests wait for this exact line.
        std::cout << "EdgeCross engine " << EDGECROSS_VERSION << " listening on " << endpoint
                  << std::endl;
        server.run();
        g_server.store(nullptr);

        std::cout << "EdgeCross engine stopped" << std::endl;
        return exit_ok;
    } catch (const edgecross::ipc::AlreadyRunning& error) {
        g_server.store(nullptr);
        std::cerr << "edgecross-engine: " << error.what() << std::endl;
        return exit_already_running;
    } catch (const std::exception& error) {
        g_server.store(nullptr);
        std::cerr << "edgecross-engine: " << error.what() << std::endl;
        return exit_error;
    }
}
