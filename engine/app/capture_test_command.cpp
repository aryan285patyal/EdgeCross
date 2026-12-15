#include "capture_test_command.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "exit_codes.hpp"

#ifdef _WIN32
#include <chrono>
#include <memory>
#include <optional>
#include <thread>

#include "edgecross/core/bounded_queue.hpp"
#include "edgecross/core/remote_mode.hpp"
#include "edgecross/platform/windows_capture.hpp"
#include "stop_request.hpp"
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

// Hands events from the hook thread to this thread, like the ControllerInbox
// that --link uses.
using InputEventQueue = core::BoundedQueue<core::InputEvent>;

class QueueingListener final : public core::CaptureListener {
public:
    explicit QueueingListener(InputEventQueue& queue) : queue_(queue) {}
    void on_enter_remote_mode(std::optional<core::Point>) override {}
    void on_leave_remote_mode(std::optional<core::Point>) override {}
    void on_lock_changed(bool) override {}
    void forward(const core::InputEvent& event) override { queue_.push(event); }

private:
    InputEventQueue& queue_;
};

int run(int seconds) {
    using namespace std::chrono;

    const StopRequest stop;  // destroyed last: closing the window waits until the cursor is back
    InputEventQueue queue(4096);
    QueueingListener listener(queue);
    auto capture = std::make_unique<platform::WindowsCapture>(listener);

    std::cout << "Capturing keyboard and mouse for " << seconds << " s.\n"
              << "  Ctrl+Alt+F12  enter or leave remote mode\n"
              << "  Ctrl+C        stop early (only outside remote mode)\n\n"
              << std::flush;

    bool was_remote = false;
    std::uint64_t taken = 0;
    const auto deadline = steady_clock::now() + seconds * 1s;
    auto next_report = steady_clock::now() + 1s;
    while (!stop.requested() && steady_clock::now() < deadline) {
        while (queue.pop()) ++taken;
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
    std::cout << "\nStopped. " << core::describe(stats) << ".\n"
              << "  Events taken from the queue: " << taken << ", dropped: " << queue.dropped() << '\n'
              << "  Hook calls: " << timing.calls << ", slowest: " << timing.slowest_microseconds
              << " microseconds\n";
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
