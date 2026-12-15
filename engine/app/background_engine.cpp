#include "background_engine.hpp"

#include <atomic>
#include <chrono>
#include <exception>
#include <functional>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "edgecross/core/tray.hpp"
#include "edgecross/platform/tray.hpp"
#include "edgecross/version.hpp"
#include "exit_codes.hpp"
#include "local_api.hpp"
#include "real_link.hpp"
#include "settings_app.hpp"
#include "stop_request.hpp"

namespace edgecross::app {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

constexpr auto look_for_link_file_interval = 2s;
constexpr auto retry_interval = 10s;

// Windows ends the process about 5 s after it announced the end of the session.
constexpr auto session_end_timeout = 4s;

// The engine's status, shown by the tray icon. Thread-safe.
class ShownStatus {
public:
    void update(const std::function<void(core::EngineStatus&)>& change) {
        const std::lock_guard lock(mutex_);
        change(status_);
        if (tray_ != nullptr) tray_->show(core::tray_view(status_));
    }
    void show_on(core::Tray* tray) {
        const std::lock_guard lock(mutex_);
        tray_ = tray;
        if (tray_ != nullptr) tray_->show(core::tray_view(status_));
    }

private:
    std::mutex mutex_;
    core::EngineStatus status_;
    core::Tray* tray_ = nullptr;
};

// What the user chose in the tray menu, for the thread that runs the link.
class LinkRequests {
public:
    void lock(bool locked) {
        const std::lock_guard guard(mutex_);
        locked_ = locked;
    }
    std::optional<bool> take_lock() {
        const std::lock_guard guard(mutex_);
        return std::exchange(locked_, std::nullopt);
    }
    void try_again() { try_again_.store(true); }
    bool take_try_again() { return try_again_.exchange(false); }

private:
    std::mutex mutex_;
    std::optional<bool> locked_;
    std::atomic<bool> try_again_{false};
};

std::unique_ptr<core::Tray> start_tray(core::Tray::ActionHandler on_action, std::function<void()> on_session_end) {
    try {
#ifdef _WIN32
        return platform::make_tray(std::move(on_action), std::move(on_session_end));
#else
        (void)on_session_end;  // Linux sends a signal
        return platform::make_tray(std::move(on_action));
#endif
    } catch (const std::exception& error) {
        print_line(std::string("There is no tray icon: ") + error.what());
        return nullptr;
    }
}

class BackgroundLink {
public:
    BackgroundLink(fs::path link_file, const StopRequest& stop, ShownStatus& status, LinkRequests& requests)
        : link_file_(std::move(link_file)), stop_(stop), status_(status), requests_(requests) {}

    // Keeps the link running until a stop is requested.
    void run() {
        while (!stop_.requested()) {
            if (std::error_code ignored; !fs::exists(link_file_, ignored)) {
                status_.update([](core::EngineStatus& status) {
                    status.set_up = false;
                    status.problem.clear();
                });
                wait(look_for_link_file_interval);
                continue;
            }
            status_.update([](core::EngineStatus& status) { status.set_up = true; });
            run_once();
        }
    }

private:
    // Runs the link. If it fails, waits until trying again makes sense.
    void run_once() {
        LinkProblem problem;
        try {
            run_link(load_link_config(link_file_),
                     {[this] { return stop_.requested(); }, report_,
                      [this](const core::LinkState& state) {
                          status_.update([&](core::EngineStatus& status) {
                              status.link = state;
                              status.problem.clear();
                          });
                      },
                      [this] { return requests_.take_lock(); }});
            return;
        } catch (const std::exception& error) {
            report_(error.what());
            problem = describe_link_failure(error);
        }
        requests_.take_try_again();  // an old one
        status_.update([&](core::EngineStatus& status) {
            status.link = {};
            status.problem = problem.text;
        });
        wait(problem.temporary ? std::optional(retry_interval) : std::nullopt);
    }

    // Ends early when the user wants to try again or stop.
    void wait(std::optional<std::chrono::steady_clock::duration> duration) {
        const auto start = std::chrono::steady_clock::now();
        while (!stop_.requested()) {
            if (requests_.take_try_again()) {
                status_.update([](core::EngineStatus& status) { status.problem.clear(); });
                return;
            }
            if (duration && std::chrono::steady_clock::now() - start >= *duration) return;
            std::this_thread::sleep_for(100ms);
        }
    }

    const fs::path link_file_;
    const StopRequest& stop_;
    ShownStatus& status_;
    LinkRequests& requests_;
    const core::StatusReport report_ = status_printer();
};

void run_link_and_tray(const fs::path& link_file, StopRequest& stop) {
    ShownStatus status;
    LinkRequests requests;
    std::promise<void> link_stopped;

    const auto on_action = [&](core::TrayAction action) {
        switch (action) {
            case core::TrayAction::lock: requests.lock(true); break;
            case core::TrayAction::unlock: requests.lock(false); break;
            case core::TrayAction::try_again: requests.try_again(); break;
            case core::TrayAction::open_settings: {
                std::string notice;
                try {
                    open_settings_app();
                } catch (const std::exception& error) {
                    notice = std::string("Cannot open the settings: ") + error.what();
                }
                status.update([&](core::EngineStatus& shown) { shown.notice = notice; });
                break;
            }
            case core::TrayAction::quit: stop.request(); break;
        }
    };
    // Windows ends the process when this returns, so wait until the cursor is back.
    const auto on_session_end = [&stop, stopped = link_stopped.get_future().share()] {
        stop.request();
        stopped.wait_for(session_end_timeout);
    };

    const std::unique_ptr<core::Tray> tray = start_tray(on_action, on_session_end);  // destroyed first
    status.show_on(tray.get());
    BackgroundLink(link_file, stop, status, requests).run();
    link_stopped.set_value();
}

}  // namespace

int run_background_engine(const BackgroundOptions& options) {
    StopRequest stop;  // destroyed last: Windows may end the process afterwards
    const LocalApi api(options.endpoint, stop);
    // Tests wait for this exact line.
    print_line("EdgeCross engine " EDGECROSS_VERSION " listening on " + options.endpoint);
    if (options.api_only) {
        while (!stop.requested()) std::this_thread::sleep_for(50ms);
    } else {
        run_link_and_tray(options.link_file, stop);
    }
    print_line("EdgeCross engine stopped");
    return api.failed() ? exit_code::error : exit_code::ok;
}

}  // namespace edgecross::app
