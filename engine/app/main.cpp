// edgecross-engine: the background program. Without arguments it serves the
// local API the UI talks to; until the UI can start a link, --link shares the
// keyboard and mouse.
#include <exception>
#include <iostream>
#include <span>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>

#include <mutex>
#else
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

#include <thread>
#endif

#include "edgecross/core/json_rpc.hpp"
#include "edgecross/ipc/endpoint.hpp"
#include "edgecross/ipc/server.hpp"
#include "edgecross/version.hpp"
#include "exit_codes.hpp"
#include "capture_test_command.hpp"
#include "inject_test_command.hpp"
#include "link_command.hpp"

namespace {

namespace exit_code = edgecross::app::exit_code;

// Calls server.stop() on Ctrl+C / console close (Windows) or SIGINT / SIGTERM
// (Linux) while it exists. Destroy it before the server: afterwards no stop
// request can reach the server.
class StopOnSignal {
public:
    explicit StopOnSignal(edgecross::ipc::Server& server);
    ~StopOnSignal();
    StopOnSignal(const StopOnSignal&) = delete;
    StopOnSignal& operator=(const StopOnSignal&) = delete;

private:
#ifndef _WIN32
    std::thread waiter_;
#endif
};

#ifdef _WIN32
// The console handler runs on its own thread, so it takes the lock before
// touching the server; the destructor clears the pointer under the same lock.
std::mutex g_server_mutex;
edgecross::ipc::Server* g_server = nullptr;

BOOL WINAPI on_console_event(DWORD) {
    std::lock_guard lock(g_server_mutex);
    if (g_server) g_server->stop();
    return TRUE;
}

StopOnSignal::StopOnSignal(edgecross::ipc::Server& server) {
    {
        std::lock_guard lock(g_server_mutex);
        g_server = &server;
    }
    SetConsoleCtrlHandler(on_console_event, TRUE);
}

StopOnSignal::~StopOnSignal() {
    SetConsoleCtrlHandler(on_console_event, FALSE);
    std::lock_guard lock(g_server_mutex);
    g_server = nullptr;
}
#else
// SIGINT/SIGTERM are blocked in every thread and consumed by one thread with
// sigwait(), so no code runs inside a signal handler. Construct this before
// the server starts any threads: they inherit the blocked mask.
sigset_t stop_signals() {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGTERM);
    return set;
}

StopOnSignal::StopOnSignal(edgecross::ipc::Server& server) {
    const sigset_t set = stop_signals();
    pthread_sigmask(SIG_BLOCK, &set, nullptr);
    waiter_ = std::thread([&server, set] {
        int signal = 0;
        sigwait(&set, &signal);
        server.stop();
    });
}

StopOnSignal::~StopOnSignal() {
    // If no signal arrived, send one so the waiter returns; it is blocked
    // everywhere, so only the waiter receives it.
    pthread_kill(waiter_.native_handle(), SIGTERM);
    waiter_.join();
}
#endif

void print_usage(std::ostream& out) {
    out << "Usage: edgecross-engine [--endpoint <path>] [--version] [--help]\n"
           "       edgecross-engine --link <file>             (see --link --help)\n"
           "       edgecross-engine --inject-test [options]   (Linux; see --inject-test --help)\n"
           "       edgecross-engine --capture-test [options]  (Windows; see --capture-test --help)\n"
           "\n"
           "  --endpoint <path>  Listen on this pipe/socket instead of the default\n"
           "                     (" << edgecross::ipc::default_endpoint() << ")\n"
           "  --version          Print the version and exit\n"
           "  --help             Print this help and exit\n";
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 2) {
        const std::string_view command = argv[1];
        const std::span<char* const> options(argv + 2, static_cast<std::size_t>(argc - 2));
        if (command == "--link") return edgecross::app::link_command(options);
        if (command == "--capture-test") return edgecross::app::capture_test_command(options);
        if (command == "--inject-test") return edgecross::app::inject_test_command(options);
    }

    std::string endpoint = edgecross::ipc::default_endpoint();

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--version") {
            std::cout << "edgecross-engine " << EDGECROSS_VERSION << '\n';
            return exit_code::ok;
        }
        if (arg == "--help") {
            print_usage(std::cout);
            return exit_code::ok;
        }
        if (arg == "--endpoint" && i + 1 < argc) {
            endpoint = argv[++i];
            continue;
        }
        std::cerr << "edgecross-engine: unknown argument: " << arg << "\n\n";
        print_usage(std::cerr);
        return exit_code::usage;
    }

    edgecross::core::JsonRpcDispatcher dispatcher;
    edgecross::core::register_engine_methods(dispatcher, {EDGECROSS_VERSION});

    try {
        edgecross::ipc::Server server(endpoint, dispatcher);
        server.listen();
        const StopOnSignal stop_on_signal(server);  // destroyed before `server`

        // The UI's integration tests wait for this exact line.
        std::cout << "EdgeCross engine " << EDGECROSS_VERSION << " listening on " << endpoint
                  << std::endl;
        server.run();
        std::cout << "EdgeCross engine stopped" << std::endl;
        return exit_code::ok;
    } catch (const edgecross::ipc::AlreadyRunning& error) {
        std::cerr << "edgecross-engine: " << error.what() << std::endl;
        return exit_code::already_running;
    } catch (const std::exception& error) {
        std::cerr << "edgecross-engine: " << error.what() << std::endl;
        return exit_code::error;
    }
}
