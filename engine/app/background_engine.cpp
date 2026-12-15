#include "background_engine.hpp"

#include <algorithm>
#include <atomic>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>
#include <chrono>
#include <cstdlib>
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

#include "edgecross/core/diagnostics.hpp"
#include "edgecross/core/layout_api.hpp"
#include "edgecross/core/log.hpp"
#include "edgecross/core/pairing_api.hpp"
#include "edgecross/core/settings_api.hpp"
#include "edgecross/core/tray.hpp"
#include "edgecross/net/identity.hpp"
#include "edgecross/platform/autostart.hpp"
#include "edgecross/platform/monitors.hpp"
#include "edgecross/platform/paths.hpp"
#include "edgecross/platform/tray.hpp"
#include "edgecross/version.hpp"
#include "exit_codes.hpp"
#include "discovery_runner.hpp"
#include "layout_store.hpp"
#include "local_api.hpp"
#include "paired_store.hpp"
#include "pairing_runner.hpp"
#include "real_link.hpp"
#include "settings_app.hpp"
#include "settings_file.hpp"
#include "stop_request.hpp"

namespace edgecross::app {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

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
        const core::LinkState before = status_.link;
        change(status_);
        for (const core::LogEntry& entry : core::link_changes(before, status_.link)) core::log(entry.level, entry.text);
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
                {"problem", status_.problem ? core::to_json(*status_.problem) : nlohmann::json(nullptr)},
                {"pairing", to_json(pairing_)}};
    }
    // A notification that is no problem (issue #13).
    void inform(const core::Notice& notice) {
        const std::lock_guard lock(mutex_);
        if (tray_ != nullptr) tray_->inform(notice);
    }
    void set_pairing(const PairingState& state) {
        const std::lock_guard lock(mutex_);
        // Never the code: it is a secret while it is shown.
        if (state.phase == PairingState::Phase::paired && pairing_.phase != PairingState::Phase::paired) {
            core::log_info("Paired with " + state.device + ".");
        }
        if (state.phase == PairingState::Phase::failed && state.message != pairing_.message) {
            core::log_warning("Pairing failed: " + state.message);
        }
        pairing_ = state;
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
    PairingState pairing_;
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

// The settings in link.json, if it exists (docs/pairing.md).
core::LinkConfig load_settings(const fs::path& folder) {
    const fs::path file = folder / "link.json";
    const std::string device_name = platform::device_name();
    std::error_code ignored;
    if (!fs::exists(file, ignored)) return core::parse_link_settings("{}", device_name);
    std::ifstream in(file, std::ios::binary);
    const std::u8string utf8 = file.u8string();
    const std::string name(utf8.begin(), utf8.end());
    if (!in) throw std::runtime_error("cannot read " + name);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    try {
        return core::parse_link_settings(text, device_name);
    } catch (const std::invalid_argument& error) {
        throw std::runtime_error("cannot use " + name + ": " + error.what());
    }
}

// Which paired device the link is connected to, from its events. Thread-safe.
class ConnectedDevice {
public:
    void watch(const core::LinkEvent& event) {
        const std::lock_guard lock(mutex_);
        if (const auto* opened = std::get_if<core::LinkOpened>(&event.what)) {
            connection_ = event.connection;
            certificate_ = opened->peer_certificate;
        } else if (const auto* closed = std::get_if<core::LinkClosed>(&event.what)) {
            if (event.connection != connection_) return;
            if (closed->peer_code == static_cast<std::uint64_t>(core::CloseReason::unpaired)) {
                unpaired_by_peer_ = certificate_;
            }
            certificate_.reset();
        }
    }
    [[nodiscard]] std::optional<core::Bytes> certificate() const {
        const std::lock_guard lock(mutex_);
        return certificate_;
    }
    // The device that removed this one, once.
    std::optional<core::Bytes> take_unpaired_by_peer() {
        const std::lock_guard lock(mutex_);
        return std::exchange(unpaired_by_peer_, std::nullopt);
    }

    void set_sharing(bool sharing) {
        const std::lock_guard lock(mutex_);
        sharing_ = sharing;
        if (!sharing) round_trip_.reset();
    }
    void set_round_trip(std::optional<std::chrono::microseconds> time) {
        const std::lock_guard lock(mutex_);
        round_trip_ = time;
    }
    // The id of the paired device that the link shares with, for "devices.list".
    [[nodiscard]] std::optional<std::string> sharing_with() const {
        const std::lock_guard lock(mutex_);
        if (!sharing_ || !certificate_) return std::nullopt;
        return core::device_id(*certificate_);
    }
    [[nodiscard]] std::optional<std::chrono::microseconds> round_trip() const {
        const std::lock_guard lock(mutex_);
        return round_trip_;
    }

private:
    mutable std::mutex mutex_;
    std::uint64_t connection_ = 0;
    std::optional<core::Bytes> certificate_;
    std::optional<core::Bytes> unpaired_by_peer_;
    bool sharing_ = false;  // the devices said Hello to each other
    std::optional<std::chrono::microseconds> round_trip_;
};

class BackgroundLink {
public:
    BackgroundLink(fs::path folder, PairedStore& store, const StopRequest& stop, ShownStatus& status,
                   LinkRequests& requests, ConnectedDevice& connected, LayoutStore& layouts, SettingsFile& settings)
        : folder_(std::move(folder)),
          store_(store),
          layouts_(layouts),
          settings_(settings),
          stop_(stop),
          status_(status),
          requests_(requests),
          connected_(connected) {}

    // Keeps the link running until a stop is requested.
    void run() {
        while (!stop_.requested()) {
            const std::uint64_t generation = store_.generation();
            const std::vector<core::PairedDevice> devices = store_.devices();
            if (devices.empty()) {
                status_.update([](core::EngineStatus& status) {
                    status.set_up = false;
                    status.link = {};
                    status.problem.reset();
                });
                while (!stop_.requested() && store_.generation() == generation) std::this_thread::sleep_for(100ms);
                continue;
            }
            status_.update([](core::EngineStatus& status) { status.set_up = true; });
            run_once(devices, generation);
        }
    }

private:
    core::LinkConfig link_config(const std::vector<core::PairedDevice>& devices) const {
        const net::Identity identity = net::load_or_create_identity(folder_);
        core::LinkConfig config = load_settings(folder_);
        config.certificate = identity.certificate;
        config.private_key = identity.private_key;
        for (const core::PairedDevice& device : devices) config.peer_certificates.push_back(device.certificate);
        // The layout editor's layout replaces the one in link.json.
        if (const core::SharedLayout shared = layouts_.layout(); !shared.config.placements.empty()) {
            config.layout = shared.config;
        }
#ifdef _WIN32
        // This device connects, to the newest paired device it can reach.
        const auto newest = std::find_if(devices.rbegin(), devices.rend(),
                                         [](const core::PairedDevice& device) { return device.address.has_value(); });
        if (newest == devices.rend()) {
            throw std::runtime_error("EdgeCross does not know where " + devices.back().name +
                                     " is. Remove it, then pair again and enter the code on this PC");
        }
        config.role = *newest->address;
#endif
        return config;
    }

    // Runs the link. If it fails, waits until trying again makes sense.
    void run_once(const std::vector<core::PairedDevice>& devices, std::uint64_t generation) {
        // Pairing or unpairing changes what the link accepts: start it again.
        const auto devices_changed = [this, generation] {
            if (const auto peer = connected_.take_unpaired_by_peer()) {
                try {
                    if (store_.remove(core::device_id(*peer))) report_("The other device removed the pairing.");
                } catch (const std::exception& error) {
                    report_(error.what());
                }
            }
            return store_.generation() != generation;
        };
        core::Problem problem;
        try {
            LinkHost host{[this, devices_changed] { return stop_.requested() || devices_changed(); }, report_,
                          [this](const core::LinkState& state) {
                              connected_.set_sharing(state.phase != core::LinkState::Phase::disconnected);
                              status_.update([&](core::EngineStatus& status) {
                                  status.link = state;
                                  status.problem = state.problem;
                              });
                          },
                          [this] { return requests_.take_lock(); }};
            host.take_try_again = [this] { return requests_.take_try_again(); };
            host.take_ask_other_device = [this] { return requests_.take_ask_other_device(); };
            host.answer_problems = true;
            host.watch_link = [this](const core::LinkEvent& event) { connected_.watch(event); };
            host.round_trip = [this](std::optional<std::chrono::microseconds> time) {
                connected_.set_round_trip(time);
            };
            host.layout_events.peer_monitors = [this](const std::string& device, const core::DeviceMonitors& monitors) {
                layouts_.remember(device, monitors.monitors);
            };
            host.layout_events.received = [this](const core::SharedLayout& layout) {
                if (layouts_.adopt(layout)) report_("Using the monitor layout edited on " + layout.edited_by + ".");
            };
            host.take_layout = [this, shared = std::optional<std::uint64_t>()]() mutable {
                const std::uint64_t generation = layouts_.generation();
                if (shared == generation) return std::optional<core::SharedLayout>();
                shared = generation;
                core::SharedLayout layout = layouts_.layout();
                return layout.edited() ? std::optional(std::move(layout)) : std::nullopt;
            };
            host.notice = [this](const core::Notice& notice) { status_.inform(notice); };
            host.take_settings = [this, seen = settings_.generation()]() mutable {
                const std::uint64_t now = settings_.generation();
                if (now == seen) return std::optional<core::LinkConfig>();
                seen = now;
                try {
                    return std::optional(load_settings(folder_));
                } catch (const std::exception& error) {
                    report_(error.what());
                    return std::optional<core::LinkConfig>();
                }
            };
            // Tell the connected device when it was removed here, so it removes this one too.
            host.stop_reason = [this] {
                const auto peer = connected_.certificate();
                if (!peer) return core::CloseReason::normal;
                const auto now = store_.devices();
                const bool still_paired = std::any_of(now.begin(), now.end(), [&](const core::PairedDevice& device) {
                    return device.certificate == *peer;
                });
                return still_paired ? core::CloseReason::normal : core::CloseReason::unpaired;
            };
            run_link(link_config(devices), host);
            connected_.set_sharing(false);
            return;
        } catch (const std::exception& error) {
            connected_.set_sharing(false);
            report_(error.what());
            problem = describe_link_failure(error);
        }
        requests_.take_try_again();  // an old one
        status_.update([&](core::EngineStatus& status) {
            status.link = {};
            status.problem = problem;
        });
        wait(retry_interval, generation);
    }

    // Ends early when the user wants to try again or stop, or the paired devices change.
    void wait(std::chrono::steady_clock::duration duration, std::uint64_t generation) {
        const auto start = std::chrono::steady_clock::now();
        while (!stop_.requested() && store_.generation() == generation) {
            if (requests_.take_try_again()) {
                status_.update([](core::EngineStatus& status) { status.problem.reset(); });
                return;
            }
            if (std::chrono::steady_clock::now() - start >= duration) return;
            std::this_thread::sleep_for(100ms);
        }
    }

    const fs::path folder_;
    PairedStore& store_;
    LayoutStore& layouts_;
    SettingsFile& settings_;
    const StopRequest& stop_;
    ShownStatus& status_;
    LinkRequests& requests_;
    ConnectedDevice& connected_;
    const core::StatusReport report_ = status_printer();
};

void open_settings(ShownStatus& status, SettingsPage page) {
    std::string notice;
    try {
        open_settings_app(page);
    } catch (const std::exception& error) {
        notice = std::string("Cannot open the settings: ") + error.what();
    }
    status.update([&](core::EngineStatus& shown) { shown.notice = notice; });
}

void run_link_and_tray(const fs::path& folder, PairedStore& store, StopRequest& stop, ShownStatus& status,
                       LinkRequests& requests, ConnectedDevice& connected, LayoutStore& layouts,
                       SettingsFile& settings) {
    std::promise<void> link_stopped;

    const auto on_action = [&](core::TrayAction action) {
        switch (action) {
            case core::TrayAction::lock: requests.lock(true); break;
            case core::TrayAction::unlock: requests.lock(false); break;
            case core::TrayAction::try_again: requests.try_again(); break;
            case core::TrayAction::ask_other_device: requests.ask_other_device(); break;
            case core::TrayAction::open_settings: open_settings(status, SettingsPage::main); break;
            case core::TrayAction::show_problem: open_settings(status, SettingsPage::problem); break;
            case core::TrayAction::show_layout: open_settings(status, SettingsPage::layout); break;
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
    BackgroundLink(folder, store, stop, status, requests, connected, layouts, settings).run();
    link_stopped.set_value();
}

// Pairing needs this device's certificate, name and port.
PairingSetup pairing_setup(const fs::path& folder) {
    const core::LinkConfig settings = load_settings(folder);
    PairingSetup setup{{settings.device_name, EDGECROSS_VERSION}, net::load_or_create_identity(folder), {}};
    if (const auto* listen = std::get_if<core::ListenOn>(&settings.role)) setup.port = listen->port;
    return setup;
}

// On Windows, the first start of discovery makes the firewall ask whether
// EdgeCross may use the network. So it starts only once the settings app looks
// for devices, where the user can read why, and at every engine start after
// that (docs/discovery.md). This file remembers that it started once.
constexpr const char* discovery_marker = "discovery-started";

class EngineDiscovery {
public:
    EngineDiscovery(const fs::path& folder, PairedStore& store, ConnectedDevice& connected)
        : folder_(folder), store_(store), connected_(connected) {
        core::Announcement self{{}, platform::device_name(), core::default_link_port, core::link_protocol_version,
                                EDGECROSS_VERSION};
        try {
            const core::LinkConfig settings = load_settings(folder);
            self.name = settings.device_name;
            if (const auto* listen = std::get_if<core::ListenOn>(&settings.role)) self.port = listen->port;
        } catch (const std::exception&) {
            // The link reports the broken link.json; announce the defaults meanwhile.
        }
        try {
            self.id = core::device_id(net::load_or_create_identity(folder).certificate_der);
        } catch (const std::exception& error) {
            error_ = std::string("Cannot look for other devices: ") + error.what() + ".";
            return;
        }
        discovery_ = std::make_unique<Discovery>(std::move(self),
                                                 [this](const core::NearbyDevice& heard) { follow(heard); });
#ifdef _WIN32
        std::error_code ignored;
        if (fs::exists(folder_ / discovery_marker, ignored)) discovery_->start();
#else
        discovery_->start();  // Ubuntu asks nothing; others must find it to pair
#endif
    }

    void start() {
        if (!discovery_ || discovery_->started()) return;
        discovery_->start();
        std::error_code ignored;
        fs::create_directories(folder_, ignored);
        std::ofstream(folder_ / discovery_marker) << "EdgeCross looked for devices on the network once.\n";
    }

    core::NearbyList nearby() {
        if (!discovery_) return {{}, error_};
        start();
        return {discovery_->nearby(), discovery_->error()};
    }

private:
    // A paired device that moved to another address in the local network is
    // reached there from now on.
    void follow(const core::NearbyDevice& heard) {
        if (connected_.sharing_with() == heard.device.id) return;  // its address works
        for (const core::PairedDevice& device : store_.devices()) {
            if (core::device_id(device.certificate) != heard.device.id || !device.address) continue;
            const auto moved = core::followed_address(*device.address, heard.address, heard.device.port);
            if (!moved) return;
            try {
                if (store_.set_address(heard.device.id, *moved)) {
                    print_line("Found " + device.name + " at " + core::format_device_address(*moved) + ".");
                }
            } catch (const std::exception& error) {
                print_line(error.what());
            }
            return;
        }
    }

    const fs::path folder_;
    PairedStore& store_;
    ConnectedDevice& connected_;
    std::string error_;
    std::unique_ptr<Discovery> discovery_;  // last: its thread calls follow()
};

core::PairingApi pairing_api(Pairing& pairing, PairedStore& store, ConnectedDevice& connected,
                             EngineDiscovery& discovery) {
    core::PairingApi api;
    api.show_code = [&pairing, &discovery] {
        discovery.start();  // so that the other device finds this one
        pairing.show_code();
    };
    api.enter_code = [&pairing](const core::ConnectTo& address, std::uint32_t code) {
        pairing.enter_code(address, code);
    };
    api.cancel = [&pairing] { pairing.cancel(); };
    api.devices = [&store] { return store.devices(); };
    api.remove_device = [&store](const std::string& id) {
        try {
            return store.remove(id).has_value();
        } catch (const std::runtime_error& error) {
            throw core::JsonRpcError(core::rpc_error::internal_error, error.what());
        }
    };
    api.connected_device = [&connected] { return connected.sharing_with(); };
    api.round_trip = [&connected] { return connected.round_trip(); };
    api.nearby = [&discovery] { return discovery.nearby(); };
    return api;
}

// What the layout editor shows and saves (docs/layout.md).
core::LayoutApi layout_api(const fs::path& folder, PairedStore& store, ConnectedDevice& connected,
                           LayoutStore& layouts) {
    const auto own_name = [folder] {
        try {
            return load_settings(folder).device_name;
        } catch (const std::exception&) {
            return platform::device_name();
        }
    };
    core::LayoutApi api;
    api.view = [&store, &connected, &layouts, own_name] {
        const core::KnownMonitors known = layouts.known();
        core::LayoutView view;
        view.layout = layouts.layout();
        const std::string name = own_name();
        std::vector<core::Monitor> monitors = platform::read_monitors();
        if (monitors.empty() && known.contains(name)) monitors = known.at(name);
        view.devices.push_back({name, true, false, std::move(monitors)});
        const auto sharing = connected.sharing_with();
        for (const core::PairedDevice& device : store.devices()) {
            const auto found = known.find(device.name);
            view.devices.push_back({device.name, false, sharing == core::device_id(device.certificate),
                                    found == known.end() ? std::vector<core::Monitor>() : found->second});
        }
        return view;
    };
    api.edit = [&layouts, own_name](const core::LayoutConfig& config) {
        try {
            layouts.edit(config, own_name());
        } catch (const std::runtime_error& error) {
            throw core::JsonRpcError(core::rpc_error::internal_error, error.what());
        }
    };
    return api;
}

// What the Settings screen shows and saves (docs/settings.md).
core::SettingsApi settings_api(const fs::path& folder, PairedStore& store, SettingsFile& settings) {
    core::SettingsApi api;
    api.view = [folder, &store, &settings] {
        core::SettingsView view;
        try {
            view.file = settings.read();
        } catch (const std::runtime_error& error) {
            view.problem = error.what();  // shown with the defaults; saving refuses to replace it
        }
        try {
            view.this_device = load_settings(folder).device_name;
        } catch (const std::exception&) {
            view.this_device = platform::device_name();
        }
        for (const core::PairedDevice& device : store.devices()) view.other_devices.push_back(device.name);
        try {
            view.autostart = platform::Autostart().enabled();
        } catch (const std::exception&) {
            // unknown
        }
#ifdef _WIN32
        view.controls = true;  // only Windows has the keyboard and mouse for now
#endif
        return view;
    };
    api.save = [&settings](const nlohmann::json& file) {
        (void)settings.read();  // refuses to replace a file that is not JSON
        settings.write(file);
    };
    api.set_autostart = [](bool on) {
        try {
            const platform::Autostart autostart;
            if (on) {
                autostart.enable(platform::executable_path());
            } else {
                autostart.disable();
            }
        } catch (const std::exception& error) {
            throw std::runtime_error(std::string("Cannot change the autostart: ") + error.what());
        }
    };
    return api;
}

// The user's folder, to leave it out of the diagnostics.
std::string home_folder() {
#ifdef _WIN32
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, "USERPROFILE") != 0 || value == nullptr) return {};
    std::string home(value);
    std::free(value);
    return home;
#else
    const char* value = std::getenv("HOME");
    return value != nullptr ? value : "";
#endif
}

// Such as "Ubuntu 26.04 LTS".
std::string system_name() {
#ifdef _WIN32
    return "Windows";
#else
    std::ifstream release("/etc/os-release");
    std::string line;
    while (std::getline(release, line)) {
        if (!line.starts_with("PRETTY_NAME=")) continue;
        std::string name = line.substr(12);
        if (name.size() >= 2 && name.front() == '"' && name.back() == '"') name = name.substr(1, name.size() - 2);
        return name;
    }
    return "Linux";
#endif
}

std::string read_text(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Sends core::log() to a file while it exists.
class LogTo {
public:
    explicit LogTo(core::RotatingLog& log) {
        core::set_log_sink([&log](core::LogLevel level, std::string_view text) {
            log.write(core::format_log_line(std::chrono::system_clock::now(), level, text));
        });
    }
    ~LogTo() { core::set_log_sink({}); }
    LogTo(const LogTo&) = delete;
    LogTo& operator=(const LogTo&) = delete;
};

core::DiagnosticsInput gather_diagnostics(const fs::path& folder, const core::RotatingLog& log, PairedStore* store) {
    core::DiagnosticsInput input;
    input.version = EDGECROSS_VERSION;
    input.system = system_name();
    input.created_at = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::system_clock::now().time_since_epoch())
                           .count();
    input.home = home_folder();
    input.this_device = platform::device_name();
    try {
        input.this_device = load_settings(folder).device_name;
    } catch (const std::exception&) {
        // link.json is broken: it is in the diagnostics as it is
    }
    if (store != nullptr) {
        for (const core::PairedDevice& device : store->devices()) input.other_devices.push_back(device.name);
    }
    // Not paired.json, which holds the certificates, nor the local API key.
    for (const char* name : {"link.json", "layout.json"}) {
        if (fs::exists(folder / name)) input.files.emplace_back(name, read_text(folder / name));
    }
    for (const fs::path& file : log.files()) input.logs.emplace_back(file.filename().string(), read_text(file));
    return input;
}

}  // namespace

int run_background_engine(const BackgroundOptions& options) {
    StopRequest stop;  // destroyed last: Windows may end the process afterwards
    ShownStatus status;
    LinkRequests requests;
    core::EngineInfo info{EDGECROSS_VERSION};
    std::unique_ptr<PairedStore> store;
    std::unique_ptr<Pairing> pairing;
    ConnectedDevice connected;
    std::unique_ptr<EngineDiscovery> discovery;
    std::unique_ptr<LayoutStore> layouts;
    std::unique_ptr<SettingsFile> settings;
    // Kept as long as the engine runs (docs/diagnostics.md).
    core::RotatingLog log(options.settings_folder / "logs" / "engine.log");
    const LogTo log_to(log);
    std::function<void(core::JsonRpcDispatcher&)> more_methods = [&](core::JsonRpcDispatcher& dispatcher) {
        core::register_diagnostics_method(dispatcher, [&] {
            return gather_diagnostics(options.settings_folder, log, store.get());
        });
    };
    if (!options.api_only) {  // there is no link then
        store = std::make_unique<PairedStore>(options.settings_folder / "paired.json");
        discovery = std::make_unique<EngineDiscovery>(options.settings_folder, *store, connected);
        layouts = std::make_unique<LayoutStore>(options.settings_folder / "layout.json");
        if (!layouts->problem().empty()) print_line(layouts->problem());
        settings = std::make_unique<SettingsFile>(options.settings_folder / "link.json");
        pairing = std::make_unique<Pairing>([folder = options.settings_folder] { return pairing_setup(folder); },
                                            *store,
                                            [&status](const PairingState& state) { status.set_pairing(state); });
        info.details = [&status] { return status.details(); };
        info.fix = [&requests](core::FixAction action) {
            if (action == core::FixAction::try_again) requests.try_again();
            if (action == core::FixAction::ask_other_device) requests.ask_other_device();
        };
        more_methods = [&, diagnostics = more_methods](core::JsonRpcDispatcher& dispatcher) {
            diagnostics(dispatcher);
            core::register_pairing_methods(dispatcher, pairing_api(*pairing, *store, connected, *discovery));
            core::register_layout_methods(dispatcher, layout_api(options.settings_folder, *store, connected, *layouts));
            core::register_settings_methods(dispatcher, settings_api(options.settings_folder, *store, *settings));
        };
    }
    const LocalApi api(options.endpoint, stop, std::move(info), more_methods);
    // Tests wait for this exact line.
    print_line("EdgeCross engine " EDGECROSS_VERSION " listening on " + options.endpoint);
    if (options.api_only) {
        while (!stop.requested()) std::this_thread::sleep_for(50ms);
    } else {
        run_link_and_tray(options.settings_folder, *store, stop, status, requests, connected, *layouts, *settings);
        pairing->cancel();
    }
    print_line("EdgeCross engine stopped");
    return api.failed() ? exit_code::error : exit_code::ok;
}

}  // namespace edgecross::app
