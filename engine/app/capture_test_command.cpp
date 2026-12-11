#include "capture_test_command.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "exit_codes.hpp"

#ifdef _WIN32
#include <windows.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#include "edgecross/core/input_event_queue.hpp"
#include "edgecross/core/remote_mode.hpp"
#include "edgecross/platform/windows_capture.hpp"
#endif

namespace edgecross::app {

namespace {

constexpr int default_seconds = 60;

void print_usage(std::ostream& out) {
    out << "Usage: edgecross-engine --capture-test [--seconds <n>]\n"
           "\n"
           "Captures this PC's keyboard and mouse. Press Ctrl+Alt+F12 to enter remote\n"
           "mode: the cursor disappears and local apps stop receiving input, which\n"
           "EdgeCross would send to the other PC. Press Ctrl+Alt+F12 again to return.\n"
           "Only event counts are printed, never which keys were pressed.\n"
           "\n"
           "  --seconds <n>   Stop after n seconds, leaving remote mode (default 60, max 3600)\n";
}

int parse_seconds(std::span<char* const> args) {
    if (args.empty()) return default_seconds;
    if (args.size() == 2 && std::string_view(args[0]) == "--seconds") {
        try {
            std::size_t used = 0;
            const int seconds = std::stoi(args[1], &used);
            if (used == std::string_view(args[1]).size() && seconds >= 1 && seconds <= 3600) return seconds;
        } catch (const std::exception&) {
        }
        throw std::invalid_argument("--seconds needs whole seconds from 1 to 3600");
    }
    throw std::invalid_argument("unknown option: " + std::string(args[0]));
}

#ifdef _WIN32

std::atomic<bool> stop_requested{false};
std::atomic<bool> cleaned_up{false};

BOOL WINAPI on_console_event(DWORD event) {
    stop_requested.store(true);
    // On close, logoff or shutdown Windows ends the process as soon as this
    // returns, so wait (Windows allows about 5 s) until the capture has given
    // the cursor back; it is hidden session-wide while in remote mode.
    if (event == CTRL_CLOSE_EVENT || event == CTRL_LOGOFF_EVENT || event == CTRL_SHUTDOWN_EVENT) {
        for (int waited = 0; !cleaned_up.load() && waited < 4000; waited += 10) Sleep(10);
    }
    return TRUE;
}

// Hands events from the hook thread to this thread. In the real engine the
// network layer takes them from the queue instead.
class QueueingListener final : public core::CaptureListener {
public:
    explicit QueueingListener(core::InputEventQueue& queue) : queue_(queue) {}
    void on_remote_mode_changed(bool) override {}
    void forward(const core::InputEvent& event) override { queue_.push(event); }

private:
    core::InputEventQueue& queue_;
};

int run(int seconds) {
    using namespace std::chrono;

    core::InputEventQueue queue(4096);
    QueueingListener listener(queue);
    auto capture = std::make_unique<platform::WindowsCapture>(listener);
    SetConsoleCtrlHandler(&on_console_event, TRUE);

    std::cout << "Capturing keyboard and mouse for " << seconds << " s.\n"
              << "  Ctrl+Alt+F12  enter or leave remote mode\n"
              << "  Ctrl+C        stop early (only outside remote mode)\n\n"
              << std::flush;

    bool was_remote = false;
    std::uint64_t taken = 0;
    const auto deadline = steady_clock::now() + seconds * 1s;
    auto next_report = steady_clock::now() + 1s;
    while (!stop_requested.load() && steady_clock::now() < deadline) {
        while (queue.pop()) ++taken;  // the tracer bullet (issue #6) sends these instead
        if (capture->remote() != was_remote) {
            was_remote = capture->remote();
            std::cout << (was_remote ? "Remote mode: cursor hidden and held, local input suppressed.\n"
                                     : "Normal mode: input goes to this PC again.\n")
                      << std::flush;
        }
        if (steady_clock::now() >= next_report) {
            next_report += 1s;
            if (was_remote) std::cout << "  " << core::describe(capture->stats()) << '\n' << std::flush;
        }
        std::this_thread::sleep_for(20ms);
    }

    capture->leave_remote_mode();
    while (capture->remote() && steady_clock::now() < deadline + 2s) std::this_thread::sleep_for(10ms);
    while (queue.pop()) ++taken;

    const platform::HookTiming timing = capture->timing();
    const core::CaptureStats stats = capture->stats();
    capture.reset();  // removes the hooks and restores the cursor
    cleaned_up.store(true);
    std::cout << "\nStopped. " << core::describe(stats) << ".\n"
              << "  Events taken from the queue: " << taken << ", dropped: " << queue.dropped() << '\n'
              << "  Hook calls: " << timing.calls << ", slowest: " << timing.slowest_microseconds
              << " microseconds\n";
    SetConsoleCtrlHandler(&on_console_event, FALSE);
    return exit_code::ok;
}

#endif  // _WIN32

}  // namespace

int capture_test_command(std::span<char* const> args) {
    int seconds = 0;
    try {
        if (!args.empty() && std::string_view(args[0]) == "--help") {
            print_usage(std::cout);
            return exit_code::ok;
        }
        seconds = parse_seconds(args);
    } catch (const std::invalid_argument& error) {
        std::cerr << "edgecross-engine --capture-test: " << error.what() << "\n\n";
        print_usage(std::cerr);
        return exit_code::usage;
    }

#ifdef _WIN32
    try {
        return run(seconds);
    } catch (const std::exception& error) {
        std::cerr << "edgecross-engine --capture-test: " << error.what() << '\n';
        return exit_code::error;
    }
#else
    (void)seconds;  // options are still checked, so typos fail the same way everywhere
    std::cerr << "edgecross-engine --capture-test only works on Windows for now.\n";
    return exit_code::error;
#endif
}

}  // namespace edgecross::app
