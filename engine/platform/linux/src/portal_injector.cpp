// Input injection on GNOME/Wayland:
//   1. libportal opens an XDG RemoteDesktop portal session. GNOME asks the user
//      for permission unless the restore token from the last run is still valid.
//   2. The portal hands over an EIS socket; libei (as a "sender") binds the
//      seat's pointer, button, scroll and keyboard capabilities.
//   3. Every emitted event is followed by a frame, which makes GNOME apply it.
#include "edgecross/platform/portal_injector.hpp"

#include <libei.h>
#include <libportal/portal.h>
#include <poll.h>

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <stdexcept>
#include <thread>
#include <utility>

#include "edgecross/platform/evdev_keymap.hpp"
#include "edgecross/platform/restore_token_file.hpp"
#include "glib_helpers.hpp"

namespace edgecross::platform {

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using Kind = InjectionError::Kind;

// How long GNOME gets to create the session and its input devices.
constexpr auto portal_setup_timeout = 30s;
constexpr auto device_setup_timeout = 5s;

// Runs GLib's default main context (where libportal delivers its callbacks)
// until `finished()` or the deadline.
template <class Finished>
void run_glib_until(Finished finished, Clock::time_point deadline) {
    while (!finished() && Clock::now() < deadline) {
        if (!g_main_context_iteration(nullptr, FALSE)) std::this_thread::sleep_for(10ms);
    }
}

// One libportal async call. If we stop waiting (timeout or exception), the
// call is cancelled, but its callback still runs later: the part the callback
// writes to lives on the heap and the callback frees it once abandoned.
class PortalCall {
public:
    PortalCall() : pending_(new Pending), cancellable_(g_cancellable_new()) {}
    ~PortalCall() {
        g_cancellable_cancel(cancellable_);
        g_object_unref(cancellable_);
        if (pending_->result != nullptr) {
            g_object_unref(pending_->result);
            delete pending_;
        } else {
            pending_->abandoned = true;  // done() deletes it
        }
    }
    PortalCall(const PortalCall&) = delete;
    PortalCall& operator=(const PortalCall&) = delete;

    [[nodiscard]] GCancellable* cancellable() const noexcept { return cancellable_; }
    [[nodiscard]] static GAsyncReadyCallback callback() noexcept { return &done; }
    [[nodiscard]] gpointer callback_data() const noexcept { return pending_; }

    // Returns the result, or nullptr if the deadline passed or the caller
    // cancelled first.
    GAsyncResult* wait_until(Clock::time_point deadline, const std::function<bool()>& cancelled) {
        run_glib_until([&] { return pending_->result != nullptr || cancelled(); }, deadline);
        return pending_->result;
    }

private:
    struct Pending {
        GAsyncResult* result = nullptr;
        bool abandoned = false;
    };

    static void done(GObject*, GAsyncResult* result, gpointer data) {
        auto* pending = static_cast<Pending*>(data);
        if (pending->abandoned) {
            delete pending;
            return;
        }
        pending->result = G_ASYNC_RESULT(g_object_ref(result));
    }

    Pending* pending_;
    GCancellable* cancellable_;
};

const char* capability_name(ei_device_capability capability) {
    switch (capability) {
        case EI_DEVICE_CAP_POINTER: return "pointer";
        case EI_DEVICE_CAP_POINTER_ABSOLUTE: return "pointer-absolute";
        case EI_DEVICE_CAP_KEYBOARD: return "keyboard";
        case EI_DEVICE_CAP_TOUCH: return "touch";
        case EI_DEVICE_CAP_SCROLL: return "scroll";
        case EI_DEVICE_CAP_BUTTON: return "button";
    }
    return "other";
}

constexpr ei_device_capability all_capabilities[] = {
    EI_DEVICE_CAP_POINTER, EI_DEVICE_CAP_POINTER_ABSOLUTE, EI_DEVICE_CAP_BUTTON,
    EI_DEVICE_CAP_SCROLL,  EI_DEVICE_CAP_KEYBOARD,         EI_DEVICE_CAP_TOUCH};

}  // namespace

struct PortalInjector::Impl {
    struct Device {
        ei_device* device = nullptr;
        bool emulating = false;  // resumed by GNOME and start_emulating() sent
    };

    ~Impl() {
        for (Device& d : devices) {
            if (d.emulating) ei_device_stop_emulating(d.device);
            ei_device_unref(d.device);
        }
        if (context != nullptr) ei_unref(context);  // also closes the EIS socket
        if (session != nullptr) {
            if (closed_handler != 0) g_signal_handler_disconnect(session, closed_handler);
            xdp_session_close(session);
            g_object_unref(session);
        }
        if (portal != nullptr) g_object_unref(portal);
    }

    static void on_session_closed(XdpSession*, gpointer self) {
        static_cast<Impl*>(self)->session_closed = true;
    }

    [[nodiscard]] Device* find(ei_device* device) {
        const auto it = std::find_if(devices.begin(), devices.end(),
                                     [device](const Device& d) { return d.device == device; });
        return it != devices.end() ? &*it : nullptr;
    }

    // Reads and handles everything libei has received.
    void handle_ei_events() {
        ei_dispatch(context);
        while (ei_event* event = ei_get_event(context)) {
            switch (ei_event_get_type(event)) {
                case EI_EVENT_DISCONNECT:
                case EI_EVENT_SEAT_REMOVED:  // GNOME took the seat away: sharing stopped
                    session_closed = true;
                    break;
                case EI_EVENT_SEAT_ADDED:
                    ei_seat_bind_capabilities(ei_event_get_seat(event), EI_DEVICE_CAP_POINTER,
                                              EI_DEVICE_CAP_POINTER_ABSOLUTE, EI_DEVICE_CAP_BUTTON,
                                              EI_DEVICE_CAP_SCROLL, EI_DEVICE_CAP_KEYBOARD, nullptr);
                    break;
                case EI_EVENT_DEVICE_ADDED:
                    devices.push_back({ei_device_ref(ei_event_get_device(event)), false});
                    break;
                case EI_EVENT_DEVICE_REMOVED: {
                    ei_device* removed = ei_event_get_device(event);
                    std::erase_if(devices, [removed](Device& d) {
                        if (d.device != removed) return false;
                        ei_device_unref(d.device);
                        return true;
                    });
                    break;
                }
                case EI_EVENT_DEVICE_RESUMED:
                    if (Device* d = find(ei_event_get_device(event)); d != nullptr && !d->emulating) {
                        ei_device_start_emulating(d->device, ++sequence);
                        d->emulating = true;
                    }
                    break;
                case EI_EVENT_DEVICE_PAUSED:
                    if (Device* d = find(ei_event_get_device(event))) d->emulating = false;
                    break;
                default:
                    break;
            }
            ei_event_unref(event);
        }
    }

    // Waits up to `timeout` for libei or GLib activity and handles it.
    void process_events(std::chrono::milliseconds timeout) {
        pollfd fd{ei_get_fd(context), POLLIN, 0};
        if (::poll(&fd, 1, static_cast<int>(timeout.count())) > 0) handle_ei_events();
        while (g_main_context_iteration(nullptr, FALSE)) {
        }
    }

    void throw_if_closed() const {
        if (session_closed) {
            throw InjectionError(Kind::session_closed,
                                 "Remote control was stopped: sharing was turned off in GNOME, or "
                                 "the portal session ended.");
        }
    }

    // Whether GNOME has resumed `d` and it has `capability`.
    [[nodiscard]] static bool is_usable(const Device& d, ei_device_capability capability) {
        return d.emulating && ei_device_has_capability(d.device, capability);
    }

    // The first usable device with `capability`, or nullptr.
    [[nodiscard]] ei_device* usable(ei_device_capability capability) const {
        for (const Device& d : devices) {
            if (is_usable(d, capability)) return d.device;
        }
        return nullptr;
    }

    [[nodiscard]] bool has_all_devices() const {
        return usable(EI_DEVICE_CAP_KEYBOARD) && usable(EI_DEVICE_CAP_BUTTON) &&
               usable(EI_DEVICE_CAP_SCROLL) && usable(EI_DEVICE_CAP_POINTER);  // an absolute pointer is optional
    }

    ei_device* require(ei_device_capability capability) {
        throw_if_closed();
        if (ei_device* device = usable(capability)) return device;
        // GNOME pauses or removes the devices just before it ends a session, so
        // wait briefly for the disconnect to report the right reason.
        for (const auto deadline = Clock::now() + 500ms; Clock::now() < deadline;) {
            process_events(50ms);
            throw_if_closed();
            if (ei_device* device = usable(capability)) return device;
        }
        throw InjectionError(Kind::no_devices, std::string("GNOME provided no usable ") +
                                                   capability_name(capability) + " device");
    }

    void frame(ei_device* device) { ei_device_frame(device, ei_now(context)); }

    void fill_device_report() {
        report.devices.clear();
        for (const Device& d : devices) {
            InjectorDevice info;
            const char* name = ei_device_get_name(d.device);
            info.name = name != nullptr ? name : "(unnamed)";
            for (ei_device_capability capability : all_capabilities) {
                if (ei_device_has_capability(d.device, capability)) {
                    info.capabilities.emplace_back(capability_name(capability));
                }
            }
            for (std::size_t i = 0; ei_region* region = ei_device_get_region(d.device, i); ++i) {
                info.regions.push_back({static_cast<double>(ei_region_get_x(region)),
                                        static_cast<double>(ei_region_get_y(region)),
                                        static_cast<double>(ei_region_get_width(region)),
                                        static_cast<double>(ei_region_get_height(region)),
                                        ei_region_get_physical_scale(region)});
            }
            report.devices.push_back(std::move(info));
        }
        report.absolute_pointer = usable(EI_DEVICE_CAP_POINTER_ABSOLUTE) != nullptr;
    }

    XdpPortal* portal = nullptr;
    XdpSession* session = nullptr;
    gulong closed_handler = 0;
    bool session_closed = false;
    struct ei* context = nullptr;  // libei sender context
    std::uint32_t sequence = 0;
    std::vector<Device> devices;
    InjectorReport report;
};

std::unique_ptr<PortalInjector> PortalInjector::connect(const RestoreTokenFile& tokens,
                                                        const ConnectOptions& options) {
    auto impl = std::make_unique<Impl>();
    GError* error = nullptr;

    // 1. Portal and RemoteDesktop session.
    impl->portal = xdp_portal_initable_new(&error);
    if (impl->portal == nullptr) {
        throw InjectionError(Kind::portal_unavailable,
                             "Cannot reach the XDG desktop portal: " + take_error_message(error));
    }

    const std::optional<std::string> saved_token = tokens.load();
    impl->report.used_saved_token = saved_token.has_value();

    // Sharing monitors as well (a screen cast with no viewer) may be what makes
    // GNOME offer an absolute pointer with screen regions; --monitors tests it.
    PortalCall create;
    xdp_portal_create_remote_desktop_session_full(
        impl->portal, static_cast<XdpDeviceType>(XDP_DEVICE_KEYBOARD | XDP_DEVICE_POINTER),
        options.share_monitors ? XDP_OUTPUT_MONITOR : XDP_OUTPUT_NONE,
        options.share_monitors ? XDP_REMOTE_DESKTOP_FLAG_MULTIPLE : XDP_REMOTE_DESKTOP_FLAG_NONE,
        XDP_CURSOR_MODE_HIDDEN, XDP_PERSIST_MODE_PERSISTENT,
        saved_token ? saved_token->c_str() : nullptr, create.cancellable(), PortalCall::callback(),
        create.callback_data());
    GAsyncResult* created = create.wait_until(Clock::now() + portal_setup_timeout, options.cancelled);
    if (created == nullptr) {
        if (options.cancelled()) return nullptr;
        throw InjectionError(Kind::portal_unavailable, "The portal did not create a RemoteDesktop session");
    }
    impl->session = xdp_portal_create_remote_desktop_session_finish(impl->portal, created, &error);
    if (impl->session == nullptr) {
        throw InjectionError(Kind::portal_unavailable,
                             "Cannot create a RemoteDesktop session: " + take_error_message(error));
    }
    impl->closed_handler =
        g_signal_connect(impl->session, "closed", G_CALLBACK(&Impl::on_session_closed), impl.get());

    // 2. Start it: this is where GNOME may ask for permission.
    PortalCall start;
    xdp_session_start(impl->session, nullptr, start.cancellable(), PortalCall::callback(),
                      start.callback_data());
    GAsyncResult* started = start.wait_until(Clock::now() + options.permission_timeout, options.cancelled);
    if (started == nullptr) {
        if (options.cancelled()) return nullptr;
        throw InjectionError(Kind::permission_denied,
                             "Nobody answered the remote control permission prompt within " +
                                 std::to_string(options.permission_timeout.count()) + " seconds");
    }
    if (!xdp_session_start_finish(impl->session, started, &error)) {
        const bool declined = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
        const std::string detail = take_error_message(error);
        if (declined) {
            throw InjectionError(Kind::permission_denied,
                                 "Remote control was not allowed: the permission prompt was declined");
        }
        throw InjectionError(Kind::portal_unavailable, "GNOME could not start remote control: " + detail);
    }

    // 3. Keep the new restore token so the next run skips the prompt. The old
    // token is used up either way, so without a new one the file is cleared.
    char* token = xdp_session_get_restore_token(impl->session);
    tokens.save(token != nullptr ? token : "");
    impl->report.token_saved = token != nullptr;
    g_free(token);
    const XdpDeviceType granted = xdp_session_get_devices(impl->session);
    impl->report.granted_keyboard = (granted & XDP_DEVICE_KEYBOARD) != 0;
    impl->report.granted_pointer = (granted & XDP_DEVICE_POINTER) != 0;

    // 4. libei over the portal's EIS socket.
    const int fd = xdp_session_connect_to_eis(impl->session, &error);
    if (fd < 0) {
        throw InjectionError(Kind::portal_unavailable,
                             "The portal did not provide an EIS connection: " + take_error_message(error));
    }
    impl->context = ei_new_sender(impl.get());
    ei_configure_name(impl->context, "EdgeCross");
    if (const int result = ei_setup_backend_fd(impl->context, fd); result < 0) {
        throw InjectionError(Kind::portal_unavailable,
                             "libei could not use the EIS connection (error " + std::to_string(-result) + ")");
    }

    // 5. Wait for GNOME to add and resume the input devices.
    const auto deadline = Clock::now() + device_setup_timeout;
    while (!impl->has_all_devices() && Clock::now() < deadline) {
        if (options.cancelled()) return nullptr;
        impl->process_events(50ms);
        impl->throw_if_closed();
    }
    impl->fill_device_report();
    if (impl->report.devices.empty()) {
        throw InjectionError(Kind::no_devices, "Connected to GNOME, but it provided no input devices");
    }

    return std::unique_ptr<PortalInjector>(new PortalInjector(std::move(impl)));
}

PortalInjector::PortalInjector(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

PortalInjector::~PortalInjector() = default;

const InjectorReport& PortalInjector::report() const noexcept { return impl_->report; }

void PortalInjector::process_events_for(std::chrono::milliseconds duration) {
    const auto deadline = Clock::now() + duration;
    do {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
        impl_->process_events(std::clamp(left, 0ms, 50ms));
        impl_->throw_if_closed();
    } while (Clock::now() < deadline);
}

bool PortalInjector::exact_pointer() const {
    return impl_->usable(EI_DEVICE_CAP_POINTER_ABSOLUTE) != nullptr;
}

void PortalInjector::move_to(double x, double y) {
    Impl& s = *impl_;
    s.throw_if_closed();
    if (exact_pointer()) {
        // Usually one device covers all monitors, but GNOME may also make one for each.
        for (const Impl::Device& d : s.devices) {
            if (!Impl::is_usable(d, EI_DEVICE_CAP_POINTER_ABSOLUTE) ||
                ei_device_get_region_at(d.device, x, y) == nullptr) {
                continue;
            }
            ei_device_pointer_motion_absolute(d.device, x, y);
            s.frame(d.device);
            return;
        }
        throw std::out_of_range("(" + std::to_string(x) + ", " + std::to_string(y) +
                                ") is outside every screen region GNOME reported");
    }
    // No absolute pointer: push the pointer into the top-left corner, then move
    // by (x, y). Only exact if GNOME applies no pointer acceleration.
    ei_device* device = s.require(EI_DEVICE_CAP_POINTER);
    s.report.used_relative_fallback = true;
    ei_device_pointer_motion(device, -100000, -100000);
    s.frame(device);
    ei_device_pointer_motion(device, x, y);
    s.frame(device);
}

void PortalInjector::move_by(double dx, double dy) {
    ei_device* device = impl_->require(EI_DEVICE_CAP_POINTER);
    ei_device_pointer_motion(device, dx, dy);
    impl_->frame(device);
}

void PortalInjector::button(core::MouseButton button, bool pressed) {
    ei_device* device = impl_->require(EI_DEVICE_CAP_BUTTON);
    ei_device_button_button(device, evdev_button_code(button), pressed);
    impl_->frame(device);
}

void PortalInjector::scroll(int dx, int dy) {
    ei_device* device = impl_->require(EI_DEVICE_CAP_SCROLL);
    // Not ei_device_scroll_discrete(): GNOME rounds those down to whole clicks,
    // so smooth scrolling would do nothing. It converts continuous scrolling
    // back into 1/120ths of a click, at 10 units per click, and keeps fractions.
    constexpr double units_per_click = 10.0;
    ei_device_scroll_delta(device, dx * units_per_click / core::wheel_click,
                           dy * units_per_click / core::wheel_click);
    impl_->frame(device);
}

void PortalInjector::key(core::HidUsage usage, bool pressed) {
    const auto code = evdev_key_code(usage);
    if (!code) throw std::invalid_argument("key " + std::to_string(usage) + " has no Linux key code");
    ei_device* device = impl_->require(EI_DEVICE_CAP_KEYBOARD);
    ei_device_keyboard_key(device, *code, pressed);
    impl_->frame(device);
}

}  // namespace edgecross::platform
