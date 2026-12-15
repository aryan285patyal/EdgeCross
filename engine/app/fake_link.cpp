#include "fake_link.hpp"

#include <atomic>
#include <charconv>
#include <chrono>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include "edgecross/core/controlled.hpp"
#include "edgecross/net/quic_link.hpp"
#include "edgecross/platform/event_text.hpp"
#include "edgecross/platform/fake_capture.hpp"
#include "edgecross/platform/fake_desktop.hpp"
#include "edgecross/version.hpp"
#include "link_runner.hpp"

namespace edgecross::app {

namespace {

using namespace std::chrono_literals;

// Reads standard input on its own thread and sets `ended` after the last line.
// Reading cannot be interrupted, so destroying this waits for the end.
class InputReader {
public:
    InputReader(std::atomic<bool>& ended, std::function<void(const std::string&)> on_line)
        : thread_([&ended, on_line = std::move(on_line)] {
              for (std::string line; std::getline(std::cin, line);) on_line(line);
              ended.store(true);
          }) {}
    ~InputReader() { thread_.join(); }
    InputReader(const InputReader&) = delete;
    InputReader& operator=(const InputReader&) = delete;

private:
    std::thread thread_;
};

// A clipboard that "copy <text>" and "copy_large <bytes>" lines fill, and
// that prints what the other device puts on it.
class ScriptedClipboard final : public core::Clipboard {
public:
    explicit ScriptedClipboard(platform::EventPrinter& printer) : printer_(printer) {}

    // Returns whether the line was meant for the clipboard.
    bool perform(const std::string& line) {
        std::string text;
        if (line.starts_with("copy ")) {
            text = line.substr(5);
        } else if (line.starts_with("copy_large ")) {
            std::size_t size = 0;
            const std::string_view number = std::string_view(line).substr(11);
            if (std::from_chars(number.data(), number.data() + number.size(), size).ec != std::errc()) return true;
            text.assign(size, 'x');
        } else {
            return false;
        }
        const std::lock_guard lock(mutex_);
        content_ = {{{std::string(core::text_mime_type), std::move(text)}}};
        ++count_;
        return true;
    }

    std::uint64_t change_count() override {
        const std::lock_guard lock(mutex_);
        return count_;
    }
    core::ClipboardSnapshot read() override {
        const std::lock_guard lock(mutex_);
        if (content_.size() > core::max_clipboard_bytes) return {{}, false, true};
        return {content_};
    }
    void write(const core::ClipboardContent& content) override {
        const std::string& text = content.items.front().data;
        printer_.print("clipboard " + (text.size() <= 100 ? text : std::to_string(text.size()) + " bytes"));
        const std::lock_guard lock(mutex_);
        content_ = content;
    }

private:
    platform::EventPrinter& printer_;
    // The input thread copies, and the link thread reads and writes.
    std::mutex mutex_;
    core::ClipboardContent content_;  // under mutex_
    std::uint64_t count_ = 0;         // under mutex_
};

// A keyboard and mouse that do what the lines of standard input say.
class ScriptedCapture final : public core::RemoteModeControl {
public:
    ScriptedCapture(core::CaptureListener& listener, const core::SwitchOptions& options,
                    platform::EventPrinter& printer, ScriptedClipboard& clipboard, std::atomic<bool>& ended)
        : capture_(listener, options, printer), reader_(ended, [this, &printer, &clipboard](const std::string& line) {
              try {
                  if (clipboard.perform(line)) return;
                  capture_.perform(platform::parse_event(line));
              } catch (const std::invalid_argument& error) {
                  printer.print(std::string("error ") + error.what());
              }
          }) {}

    void allow_remote_mode(std::shared_ptr<const core::Layout> layout) override {
        capture_.allow_remote_mode(std::move(layout));
    }
    void disallow_remote_mode() override { capture_.disallow_remote_mode(); }
    void leave_remote_mode() override { capture_.leave_remote_mode(); }
    void set_locked(bool locked) override { capture_.set_locked(locked); }
    void set_options(const core::SwitchOptions& options) override { capture_.set_options(options); }

private:
    platform::FakeCapture capture_;
    InputReader reader_;  // last, so that its thread ends before the capture does
};

core::DeviceMonitors fake_device_monitors() { return {platform::fake_monitors(), true}; }

void control(const core::LinkConfig& config, const core::ConnectTo& peer) {
    platform::EventPrinter printer(std::cout);
    ScriptedClipboard clipboard(printer);
    std::atomic<bool> input_ended{false};
    const auto start_capture = [&](core::CaptureListener& listener) {
        return std::make_unique<ScriptedCapture>(listener, config.switching, printer, clipboard, input_ended);
    };
    ControllerPlatform platform{start_capture, fake_device_monitors};
    platform.clipboard = &clipboard;
    run_controller(config, peer, platform, {[&] { return input_ended.load(); }, status_printer()});
}

void be_controlled(const core::LinkConfig& config, const core::ListenOn& listen) {
    platform::EventPrinter printer(std::cout);
    platform::FakeDesktop desktop(printer);
    core::ControlledInbox inbox(core::controlled_inbox_capacity);
    net::QuicLink link(config, [&](core::LinkEvent event) { inbox.push(std::move(event)); });
    core::Controlled controlled({config.device_name, EDGECROSS_VERSION}, inbox, link, desktop, fake_device_monitors,
                                status_printer());
    ScriptedClipboard clipboard(printer);
    controlled.set_clipboard(&clipboard);
    controlled.set_clipboard_sharing(config.share_clipboard);
    print_line("Waiting for the other PC on UDP port " + std::to_string(listen.port) + ".");
    std::atomic<bool> input_ended{false};
    const InputReader reader(input_ended, [&clipboard](const std::string& line) { (void)clipboard.perform(line); });
    while (!input_ended.load()) controlled.run_once(10ms);
    controlled.stop(core::CloseReason::normal);
}

}  // namespace

void run_with_fake_input(const core::LinkConfig& config) {
    if (const auto* peer = std::get_if<core::ConnectTo>(&config.role)) return control(config, *peer);
    be_controlled(config, std::get<core::ListenOn>(config.role));
}

}  // namespace edgecross::app
