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
#include <string_view>
#include <thread>
#include <utility>

#include <nlohmann/json.hpp>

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

std::string_view to_string(core::LinkState::Phase phase) {
    switch (phase) {
        case core::LinkState::Phase::disconnected: return "disconnected";
        case core::LinkState::Phase::connected: return "connected";
        case core::LinkState::Phase::controlling: return "controlling";
        case core::LinkState::Phase::controlled: return "controlled";
    }
    return "disconnected";
}

// Windows ends the process about 5 s after it announced the end of the session.
constexpr auto session_end_timeout = 4s;

// The engine's status, shown by the tray icon and the settings app. Thread-safe.
class ShownStatus {
public:
    void update(const std::function<void(core::EngineStatus&)>& change) {
        const std::lock_guard lock(mutex_);
        change(status_);
        show();
    }
    void show_on(core::Tray* tray) {
        const std::lock_guard lock(mutex_);
        tray_ = tray;
        show();
    }

    // For "engine.status" (docs/ipc.md).
    nlohmann::json details() {
        const std::lock_guard lock(mutex_);
        nlohmann::json link{{"phase", to_string(status_.link.phase)}};
        if (!status_.link.peer.empty()) link["peer"] = status_.link.peer;
        return {{"setUp", status_.set_up},
                {"link", std::move(link)},
                {"problem", status_.problem ? core::to_json(*status_.problem) : nlohmann::json(nullptr)}};
    }

private:
    void show() {
        if (tray_ == nullptr) return;
        tray_->show(core::tray_view(status_));
        if (core::deserves_notification(notified_, status_.problem)) {
            tray_->notify(*status_.problem);
            notified_ = status_.problem;
        } else if (!status_.problem && status_.link.phase != core::LinkState::Phase::disconnected) {
            notified_.reset();  // sharing works again
        }
    }

    std::mutex mutex_;
    core::EngineStatus status_;
    core::Tray* tray_ = nullptr;
    std::optional<core::Problem> notified_;  // the last notification
};

// What the user chose in the tray menu or the settings app, for the thread
// that runs the link.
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
    void ask_other_device() { ask_other_device_.store(true); }
    bool take_ask_other_device() { return ask_other_device_.exchange(false); }

private:
    std::mutex mutex_;
    std::optional<bool> locked_;
    std::atomic<bool> try_again_{false};
    std::atomic<bool> ask_other_device_{false};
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
                    status.problem.reset();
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
        core::Problem problem;
        try {
            LinkHost host{[this] { return stop_.requested(); }, report_,
                          [this](const core::LinkState& state) {
                              status_.update([&](core::EngineStatus& status) {
                                  status.link = state;
                                  status.problem = state.problem;
                              });
                          },
                          [this] { return requests_.take_lock(); }};
            host.take_try_again = [this] { return requests_.take_try_again(); };
            host.take_ask_other_device = [this] { return requests_.take_ask_other_device(); };
            host.answer_problems = true;
            run_link(load_link_config(link_file_), host);
            return;
        } catch (const std::exception& error) {
            report_(error.what());
            problem = describe_link_failure(error);
        }
        requests_.take_try_again();  // an old one
        status_.update([&](core::EngineStatus& status) {
            status.link = {};
            status.problem = problem;
        });
        wait(retry_interval);
    }

    // Ends early when the user wants to try again or stop.
    void wait(std::chrono::steady_clock::duration duration) {
        const auto start = std::chrono::steady_clock::now();
        while (!stop_.requested()) {
            if (requests_.take_try_again()) {
                status_.update([](core::EngineStatus& status) { status.problem.reset(); });
                return;
            }
            if (std::chrono::steady_clock::now() - start >= duration) return;
            std::this_thread::sleep_for(100ms);
        }
    }

    const fs::path link_file_;
    const StopRequest& stop_;
    ShownStatus& status_;
    LinkRequests& requests_;
    const core::StatusReport report_ = status_printer();
};

void open_settings(ShownStatus& status, bool show_problem) {
    std::string notice;
    try {
        open_settings_app(show_problem);
    } catch (const std::exception& error) {
        notice = std::string("Cannot open the settings: ") + error.what();
    }
    status.update([&](core::EngineStatus& shown) { shown.notice = notice; });
}

void run_link_and_tray(const fs::path& link_file, StopRequest& stop, ShownStatus& status, LinkRequests& requests) {
    std::promise<void> link_stopped;

    const auto on_action = [&](core::TrayAction action) {
        switch (action) {
            case core::TrayAction::lock: requests.lock(true); break;
            case core::TrayAction::unlock: requests.lock(false); break;
            case core::TrayAction::try_again: requests.try_again(); break;
            case core::TrayAction::ask_other_device: requests.ask_other_device(); break;
            case core::TrayAction::open_settings: open_settings(status, false); break;
            case core::TrayAction::show_problem: open_settings(status, true); break;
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
    ShownStatus status;
    LinkRequests requests;
    core::EngineInfo info{EDGECROSS_VERSION, {}, {}};
    if (!options.api_only) {  // there is no link then
        info.details = [&status] { return status.details(); };
        info.fix = [&requests](core::FixAction action) {
            if (action == core::FixAction::try_again) requests.try_again();
            if (action == core::FixAction::ask_other_device) requests.ask_other_device();
        };
    }
    const LocalApi api(options.endpoint, stop, std::move(info));
    // Tests wait for this exact line.
    print_line("EdgeCross engine " EDGECROSS_VERSION " listening on " + options.endpoint);
    if (options.api_only) {
        while (!stop.requested()) std::this_thread::sleep_for(50ms);
    } else {
        run_link_and_tray(options.link_file, stop, status, requests);
    }
    print_line("EdgeCross engine stopped");
    return api.failed() ? exit_code::error : exit_code::ok;
}

}  // namespace edgecross::app
