// The portal session, its clipboard and PortalInjector's errors, against a fake
// XDG desktop portal on a private D-Bus. Needs dbus-daemon.
#include <gio/gio.h>
#include <gio/gunixfdlist.h>
#include <gtest/gtest.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "edgecross/platform/portal_injector.hpp"
#include "edgecross/platform/restore_token_file.hpp"
#include "glib_helpers.hpp"
#include "portal_session.hpp"

using namespace edgecross;
using namespace std::chrono_literals;
using namespace std::string_literals;
using platform::GLibPtr;
using platform::InjectionError;
using Kind = InjectionError::Kind;
using Clock = std::chrono::steady_clock;

namespace {

constexpr char portal_xml[] = R"(<node>
  <interface name="org.freedesktop.portal.RemoteDesktop">
    <method name="CreateSession">
      <arg type="a{sv}" direction="in"/><arg type="o" direction="out"/></method>
    <method name="SelectDevices">
      <arg type="o" direction="in"/><arg type="a{sv}" direction="in"/><arg type="o" direction="out"/></method>
    <method name="Start">
      <arg type="o" direction="in"/><arg type="s" direction="in"/><arg type="a{sv}" direction="in"/>
      <arg type="o" direction="out"/></method>
    <method name="ConnectToEIS">
      <arg type="o" direction="in"/><arg type="a{sv}" direction="in"/><arg type="h" direction="out"/></method>
  </interface>
  <interface name="org.freedesktop.portal.ScreenCast">
    <method name="SelectSources">
      <arg type="o" direction="in"/><arg type="a{sv}" direction="in"/><arg type="o" direction="out"/></method>
  </interface>
  <interface name="org.freedesktop.portal.Clipboard">
    <method name="RequestClipboard"><arg type="o" direction="in"/><arg type="a{sv}" direction="in"/></method>
    <method name="SetSelection"><arg type="o" direction="in"/><arg type="a{sv}" direction="in"/></method>
    <method name="SelectionWrite">
      <arg type="o" direction="in"/><arg type="u" direction="in"/><arg type="h" direction="out"/></method>
    <method name="SelectionWriteDone">
      <arg type="o" direction="in"/><arg type="u" direction="in"/><arg type="b" direction="in"/></method>
    <method name="SelectionRead">
      <arg type="o" direction="in"/><arg type="s" direction="in"/><arg type="h" direction="out"/></method>
  </interface>
  <interface name="org.freedesktop.portal.Session"><method name="Close"/></interface>
</node>)";

constexpr char portal_path[] = "/org/freedesktop/portal/desktop";

enum class StartAnswer { allow, decline, fail, none, close_session };

struct FakeSetup {
    StartAnswer start = StartAnswer::allow;
    bool clipboard = true;               // has RequestClipboard and enables the clipboard
    std::string new_token = "new-token";  // empty: none
    bool close_after_eis = false;        // ends the session right after ConnectToEIS
    bool stall_reads = false;            // SelectionRead hands out pipes that never deliver
};

// Plays the part of xdg-desktop-portal and GNOME, on its own thread.
class FakePortal {
public:
    FakePortal(const char* address, FakeSetup setup)
        : setup_(std::move(setup)), context_(g_main_context_new()), loop_(g_main_loop_new(context_, FALSE)) {
        std::promise<void> ready;
        std::future<void> result = ready.get_future();
        thread_ = std::thread([this, address = std::string(address), ready = std::move(ready)]() mutable {
            run(address, ready);
        });
        result.get();
    }

    ~FakePortal() {
        GSource* quit = g_idle_source_new();
        g_source_set_callback(
            quit,
            [](gpointer loop) -> gboolean {
                g_main_loop_quit(static_cast<GMainLoop*>(loop));
                return G_SOURCE_REMOVE;
            },
            loop_, nullptr);
        g_source_attach(quit, context_);
        g_source_unref(quit);
        thread_.join();
        for (const int fd : held_fds_) ::close(fd);
        for (std::thread& worker : workers_) worker.join();
        g_main_loop_unref(loop_);
        g_main_context_unref(context_);
    }
    FakePortal(const FakePortal&) = delete;
    FakePortal& operator=(const FakePortal&) = delete;

    std::vector<std::string> calls() {
        const std::lock_guard lock(mutex_);
        return calls_;
    }
    // The options of the last call of `method`, printed.
    std::string options_of(const std::string& method) {
        const std::lock_guard lock(mutex_);
        return options_[method];
    }
    std::vector<std::string> reads() {
        const std::lock_guard lock(mutex_);
        return reads_;
    }
    std::vector<std::string> selection_types() {
        const std::lock_guard lock(mutex_);
        return selection_types_;
    }

    // Another program copies `data` (MIME type to content). Mutter's own
    // spelling of the signal's options if `mutter_style`.
    void offer(std::map<std::string, std::string> data, bool mutter_style = false) {
        GVariantBuilder types;
        g_variant_builder_init(&types, G_VARIANT_TYPE_STRING_ARRAY);
        for (const auto& [type, content] : data) g_variant_builder_add(&types, "s", type.c_str());
        GVariantBuilder options;
        g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
        if (mutter_style) {
            g_variant_builder_add(&options, "{sv}", "mime-types", g_variant_new("(as)", &types));
            g_variant_builder_add(&options, "{sv}", "session-is-owner", g_variant_new_boolean(FALSE));
        } else {
            g_variant_builder_add(&options, "{sv}", "mime_types", g_variant_builder_end(&types));
            g_variant_builder_add(&options, "{sv}", "session_is_owner", g_variant_new_boolean(FALSE));
        }
        std::string session;
        {
            const std::lock_guard lock(mutex_);
            offered_ = std::move(data);
            session = session_;
        }
        emit(portal_path, "org.freedesktop.portal.Clipboard", "SelectionOwnerChanged",
             g_variant_new("(oa{sv})", session.c_str(), &options));
    }

    // Someone pastes in `mime_type`.
    void ask_for(const std::string& mime_type, guint32 serial) {
        emit(portal_path, "org.freedesktop.portal.Clipboard", "SelectionTransfer",
             g_variant_new("(osu)", session().c_str(), mime_type.c_str(), serial));
    }

    void close_session() {
        emit(session().c_str(), "org.freedesktop.portal.Session", "Closed",
             g_variant_new("(@a{sv})", g_variant_new_array(G_VARIANT_TYPE("{sv}"), nullptr, 0)));
    }

    // Once SelectionWriteDone came for `serial`: whether it succeeded, and what was written.
    std::optional<std::pair<bool, std::string>> transferred(guint32 serial) {
        const std::lock_guard lock(mutex_);
        const auto done = done_.find(serial);
        if (done == done_.end()) return std::nullopt;
        const auto data = written_.find(serial);
        if (writing_.contains(serial) && data == written_.end()) return std::nullopt;  // still reading
        return std::pair{done->second, data != written_.end() ? data->second : ""};
    }

    std::string session() {
        const std::lock_guard lock(mutex_);
        return session_;
    }

private:
    void run(const std::string& address, std::promise<void>& ready) {
        g_main_context_push_thread_default(context_);
        connection_ = g_dbus_connection_new_for_address_sync(
            address.c_str(),
            static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                              G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
            nullptr, nullptr, nullptr);
        info_ = g_dbus_node_info_new_for_xml(portal_xml, nullptr);
        for (const char* interface : {"org.freedesktop.portal.RemoteDesktop", "org.freedesktop.portal.ScreenCast",
                                      "org.freedesktop.portal.Clipboard"}) {
            offer_object(portal_path, interface);
        }
        // Owned before anybody calls, unlike with g_bus_own_name().
        const GLibPtr<GVariant> owned(g_dbus_connection_call_sync(
            connection_, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "RequestName",
            g_variant_new("(su)", platform::portal::name, 0U), nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr,
            nullptr));
        ready.set_value();
        g_main_loop_run(loop_);
        for (const guint object : objects_) g_dbus_connection_unregister_object(connection_, object);
        g_dbus_connection_close_sync(connection_, nullptr, nullptr);
        g_object_unref(connection_);
        g_dbus_node_info_unref(info_);
        g_main_context_pop_thread_default(context_);
    }

    void offer_object(const std::string& path, const char* interface) {
        static constexpr GDBusInterfaceVTable methods{&on_method, nullptr, nullptr, {}};
        objects_.push_back(g_dbus_connection_register_object(
            connection_, path.c_str(), g_dbus_node_info_lookup_interface(info_, interface), &methods, this, nullptr,
            nullptr));
    }

    void emit(const char* path, const char* interface, const char* signal, GVariant* arguments) {
        g_dbus_connection_emit_signal(connection_, nullptr, path, interface, signal, arguments, nullptr);
    }

    void record(const char* method, GVariant* options) {
        const std::lock_guard lock(mutex_);
        calls_.emplace_back(method);
        if (options != nullptr) {
            const GLibPtr<gchar> printed(g_variant_print(options, TRUE));
            options_[method] = printed.get();
        }
    }

    // Answers a Request: returns its path, then sends its Response.
    void respond(GDBusMethodInvocation* call, const char* sender, GVariant* options, guint32 response,
                 GVariant* results) {
        const gchar* token = "t";
        g_variant_lookup(options, "handle_token", "&s", &token);
        const std::string request = std::string(portal_path) + "/request/" + escaped(sender) + "/" + token;
        g_dbus_method_invocation_return_value(call, g_variant_new("(o)", request.c_str()));
        if (results == nullptr) results = g_variant_new_array(G_VARIANT_TYPE("{sv}"), nullptr, 0);
        emit(request.c_str(), "org.freedesktop.portal.Request", "Response",
             g_variant_new("(u@a{sv})", response, results));
    }

    static std::string escaped(const char* sender) {
        std::string name = sender + 1;
        std::ranges::replace(name, '.', '_');
        return name;
    }

    static void return_fd(GDBusMethodInvocation* call, int fd) {
        GUnixFDList* fds = g_unix_fd_list_new();
        const gint index = g_unix_fd_list_append(fds, fd, nullptr);
        ::close(fd);
        g_dbus_method_invocation_return_value_with_unix_fd_list(call, g_variant_new("(h)", index), fds);
        g_object_unref(fds);
    }

    static void on_method(GDBusConnection*, const gchar* sender, const gchar*, const gchar*, const gchar* method,
                          GVariant* arguments, GDBusMethodInvocation* call, gpointer data) {
        static_cast<FakePortal*>(data)->handle(sender, method, arguments, call);
    }

    void handle(const gchar* sender, const std::string& method, GVariant* arguments, GDBusMethodInvocation* call) {
        const auto child = [&](gsize index) { return GLibPtr<GVariant>(g_variant_get_child_value(arguments, index)); };
        if (method == "CreateSession") {
            const GLibPtr<GVariant> options = child(0);
            record("CreateSession", options.get());
            const gchar* token = "s";
            g_variant_lookup(options.get(), "session_handle_token", "&s", &token);
            const std::string session = std::string(portal_path) + "/session/" + escaped(sender) + "/" + token;
            {
                const std::lock_guard lock(mutex_);
                session_ = session;
            }
            offer_object(session, "org.freedesktop.portal.Session");
            GVariantBuilder results;
            g_variant_builder_init(&results, G_VARIANT_TYPE_VARDICT);
            g_variant_builder_add(&results, "{sv}", "session_handle", g_variant_new_string(session.c_str()));
            respond(call, sender, options.get(), 0, g_variant_builder_end(&results));
        } else if (method == "SelectDevices" || method == "SelectSources") {
            const GLibPtr<GVariant> options = child(1);
            record(method.c_str(), options.get());
            respond(call, sender, options.get(), 0, nullptr);
        } else if (method == "Start") {
            const GLibPtr<GVariant> options = child(2);
            record("Start", options.get());
            answer_start(call, sender, options.get());
        } else if (method == "RequestClipboard") {
            record("RequestClipboard", nullptr);
            if (!setup_.clipboard) {
                g_dbus_method_invocation_return_error_literal(call, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD,
                                                              "No such method");
                return;
            }
            clipboard_requested_ = true;
            g_dbus_method_invocation_return_value(call, nullptr);
        } else if (method == "ConnectToEIS") {
            record("ConnectToEIS", nullptr);
            int ends[2];
            ::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends);
            held_fds_.push_back(ends[1]);  // nobody answers libei
            return_fd(call, ends[0]);
            if (setup_.close_after_eis) close_session();
        } else if (method == "Close") {
            record("Close", nullptr);
            g_dbus_method_invocation_return_value(call, nullptr);
        } else if (method == "SetSelection") {
            const GLibPtr<GVariant> options = child(1);
            record("SetSelection", options.get());
            const gchar** types = nullptr;
            if (g_variant_lookup(options.get(), "mime_types", "^a&s", &types)) {
                const std::lock_guard lock(mutex_);
                selection_types_.assign(types, types + g_strv_length(const_cast<gchar**>(types)));
                g_free(types);
            }
            g_dbus_method_invocation_return_value(call, nullptr);
            // Like mutter: the session now owns the clipboard.
            const GLibPtr<GVariant> offered(
                g_variant_lookup_value(options.get(), "mime_types", G_VARIANT_TYPE_STRING_ARRAY));
            GVariantBuilder owner;
            g_variant_builder_init(&owner, G_VARIANT_TYPE_VARDICT);
            g_variant_builder_add(&owner, "{sv}", "mime_types", offered.get());
            g_variant_builder_add(&owner, "{sv}", "session_is_owner", g_variant_new_boolean(TRUE));
            emit(portal_path, "org.freedesktop.portal.Clipboard", "SelectionOwnerChanged",
                 g_variant_new("(oa{sv})", session().c_str(), &owner));
        } else if (method == "SelectionRead") {
            const gchar* type = nullptr;
            g_variant_get(arguments, "(&o&s)", nullptr, &type);
            record("SelectionRead", nullptr);
            std::optional<std::string> data;
            {
                const std::lock_guard lock(mutex_);
                reads_.emplace_back(type);
                if (const auto found = offered_.find(type); found != offered_.end()) data = found->second;
            }
            if (!data) {
                g_dbus_method_invocation_return_error_literal(call, G_DBUS_ERROR, G_DBUS_ERROR_FAILED,
                                                              "Not offered");
                return;
            }
            int ends[2];
            ::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends);
            if (setup_.stall_reads) {
                held_fds_.push_back(ends[1]);
            } else {
                workers_.emplace_back([fd = ends[1], data = std::move(*data)] { send_all(fd, data); });
            }
            return_fd(call, ends[0]);
        } else if (method == "SelectionWrite") {
            guint32 serial = 0;
            g_variant_get(arguments, "(&ou)", nullptr, &serial);
            record("SelectionWrite", nullptr);
            {
                const std::lock_guard lock(mutex_);
                writing_.insert(serial);
            }
            int ends[2];
            ::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends);
            workers_.emplace_back([this, fd = ends[1], serial] { receive_all(fd, serial); });
            return_fd(call, ends[0]);
        } else if (method == "SelectionWriteDone") {
            guint32 serial = 0;
            gboolean success = FALSE;
            g_variant_get(arguments, "(&oub)", nullptr, &serial, &success);
            record("SelectionWriteDone", nullptr);
            {
                const std::lock_guard lock(mutex_);
                done_[serial] = success != FALSE;
            }
            g_dbus_method_invocation_return_value(call, nullptr);
        }
    }

    void answer_start(GDBusMethodInvocation* call, const gchar* sender, GVariant* options) {
        GVariantBuilder results;
        g_variant_builder_init(&results, G_VARIANT_TYPE_VARDICT);
        switch (setup_.start) {
            case StartAnswer::allow:
                g_variant_builder_add(&results, "{sv}", "devices", g_variant_new_uint32(3));
                g_variant_builder_add(&results, "{sv}", "clipboard_enabled",
                                      g_variant_new_boolean(clipboard_requested_));
                if (!setup_.new_token.empty()) {
                    g_variant_builder_add(&results, "{sv}", "restore_token",
                                          g_variant_new_string(setup_.new_token.c_str()));
                }
                return respond(call, sender, options, 0, g_variant_builder_end(&results));
            case StartAnswer::decline:
                return respond(call, sender, options, 1, g_variant_builder_end(&results));
            case StartAnswer::fail:
                return respond(call, sender, options, 2, g_variant_builder_end(&results));
            case StartAnswer::none:
                break;
            case StartAnswer::close_session:
                close_session();
                break;
        }
        g_variant_builder_clear(&results);
        const gchar* token = "t";
        g_variant_lookup(options, "handle_token", "&s", &token);
        const std::string request = std::string(portal_path) + "/request/" + escaped(sender) + "/" + token;
        g_dbus_method_invocation_return_value(call, g_variant_new("(o)", request.c_str()));
    }

    static void send_all(int fd, std::string_view data) {
        while (!data.empty()) {
            const ssize_t sent = ::send(fd, data.data(), data.size(), MSG_NOSIGNAL);
            if (sent < 0 && errno == EINTR) continue;
            if (sent < 0) break;  // the reader gave up
            data.remove_prefix(static_cast<std::size_t>(sent));
        }
        ::close(fd);
    }

    void receive_all(int fd, guint32 serial) {
        std::string data;
        std::array<char, 65536> buffer{};
        for (;;) {
            const ssize_t got = ::read(fd, buffer.data(), buffer.size());
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) break;
            data.append(buffer.data(), static_cast<std::size_t>(got));
        }
        ::close(fd);
        const std::lock_guard lock(mutex_);
        written_[serial] = std::move(data);
    }

    const FakeSetup setup_;
    GMainContext* const context_;
    GMainLoop* const loop_;
    std::thread thread_;
    // Only used on the portal's thread (and then by the destructor):
    GDBusConnection* connection_ = nullptr;
    GDBusNodeInfo* info_ = nullptr;
    std::vector<guint> objects_;
    std::vector<int> held_fds_;
    std::vector<std::thread> workers_;
    bool clipboard_requested_ = false;

    std::mutex mutex_;
    std::vector<std::string> calls_;
    std::map<std::string, std::string> options_;
    std::string session_;
    std::map<std::string, std::string> offered_;
    std::vector<std::string> reads_;
    std::vector<std::string> selection_types_;
    std::set<guint32> writing_;
    std::map<guint32, std::string> written_;
    std::map<guint32, bool> done_;
};

// Waits for `condition`, letting `session` handle what arrives.
template <class Condition>
bool wait_for(platform::PortalSession& session, Condition condition) {
    const auto deadline = Clock::now() + 5s;
    while (!condition()) {
        if (Clock::now() > deadline) return false;
        session.dispatch(10ms);
    }
    return true;
}

// Waits for `condition` while only the fake portal works.
template <class Condition>
bool eventually(Condition condition) {
    const auto deadline = Clock::now() + 5s;
    while (!condition()) {
        if (Clock::now() > deadline) return false;
        std::this_thread::sleep_for(5ms);
    }
    return true;
}

template <class Call>
std::optional<Kind> error_kind(Call call) {
    try {
        call();
    } catch (const InjectionError& error) {
        return error.kind();
    }
    return std::nullopt;
}

const std::string png = "\x89PNG\r\n\x1a\n\0\0\0\rIHDR\x01\x02\xff"s;

class PortalTest : public ::testing::Test {
protected:
    PortalTest()
        : root_(std::filesystem::temp_directory_path() /
                ("edgecross-portal-test-" + std::to_string(::getpid()) + "-" +
                 ::testing::UnitTest::GetInstance()->current_test_info()->name())),
          tokens_(root_ / "remote-desktop.token") {}

    void SetUp() override {
        bus_ = g_test_dbus_new(G_TEST_DBUS_NONE);
        g_test_dbus_up(bus_);
    }

    void TearDown() override {
        session_.reset();
        portal_.reset();
        g_test_dbus_down(bus_);
        g_object_unref(bus_);
        std::error_code ignored;
        std::filesystem::remove_all(root_, ignored);
    }

    FakePortal& start_portal(FakeSetup setup = {}) {
        portal_ = std::make_unique<FakePortal>(g_test_dbus_get_bus_address(bus_), std::move(setup));
        return *portal_;
    }
    void stop_portal() { portal_.reset(); }

    std::unique_ptr<platform::PortalSession> open(const platform::ConnectOptions& options = {}) {
        return platform::PortalSession::open(tokens_, options, report_);
    }

    // A session whose clipboard is enabled.
    platform::PortalClipboard& open_clipboard() {
        start_portal();
        session_ = open();
        if (session_ == nullptr || session_->clipboard() == nullptr) throw std::runtime_error("no clipboard");
        return *session_->clipboard();
    }

    // Lets the session handle what the portal sent within `duration`.
    void settle(std::chrono::milliseconds duration = 100ms) {
        const auto deadline = Clock::now() + duration;
        while (Clock::now() < deadline) session_->dispatch(10ms);
    }

    std::filesystem::path root_;
    platform::RestoreTokenFile tokens_;
    platform::InjectorReport report_;
    std::unique_ptr<FakePortal> portal_;
    std::unique_ptr<platform::PortalSession> session_;

private:
    GTestDBus* bus_ = nullptr;
};

std::vector<core::ClipboardItem> just_text(const std::string& text) {
    return {{std::string(core::text_mime_type), text}};
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

FakeSetup answering(StartAnswer answer) {
    FakeSetup setup;
    setup.start = answer;
    return setup;
}

FakeSetup without_new_token() {
    FakeSetup setup;
    setup.new_token.clear();
    return setup;
}

FakeSetup without_clipboard() {
    FakeSetup setup;
    setup.clipboard = false;
    return setup;
}

const std::vector<std::string> start_order{"CreateSession", "SelectDevices", "RequestClipboard", "Start"};

}  // namespace

// ---------- The session ----------

TEST_F(PortalTest, AsksInOrderForAPersistentSessionWithTheSavedToken) {
    FakePortal& portal = start_portal();
    tokens_.save("old-token");
    const auto session = open();
    ASSERT_NE(session, nullptr);
    EXPECT_EQ(portal.calls(), start_order);
    const std::string devices = portal.options_of("SelectDevices");
    EXPECT_TRUE(has(devices, "'types': <uint32 3>")) << devices;  // keyboard and pointer
    EXPECT_TRUE(has(devices, "'persist_mode': <uint32 2>")) << devices;
    EXPECT_TRUE(has(devices, "'restore_token': <'old-token'>")) << devices;
    EXPECT_TRUE(has(portal.options_of("CreateSession"), "'session_handle_token'"));
    EXPECT_EQ(session->handle(), portal.session());

    EXPECT_EQ(tokens_.load(), "new-token");
    EXPECT_TRUE(report_.used_saved_token);
    EXPECT_TRUE(report_.token_saved);
    EXPECT_TRUE(report_.granted_keyboard);
    EXPECT_TRUE(report_.granted_pointer);
    EXPECT_NE(session->clipboard(), nullptr);
}

TEST_F(PortalTest, WithoutASavedTokenOffersNone) {
    FakePortal& portal = start_portal(without_new_token());
    ASSERT_NE(open(), nullptr);
    EXPECT_FALSE(has(portal.options_of("SelectDevices"), "restore_token"));
    EXPECT_TRUE(has(portal.options_of("SelectDevices"), "'persist_mode': <uint32 2>"));
    EXPECT_FALSE(report_.used_saved_token);
    EXPECT_FALSE(report_.token_saved);
    EXPECT_EQ(tokens_.load(), std::nullopt);
}

TEST_F(PortalTest, ATokenThatBroughtNoNewOneIsDeleted) {
    start_portal(without_new_token());
    tokens_.save("old-token");
    ASSERT_NE(open(), nullptr);
    EXPECT_EQ(tokens_.load(), std::nullopt);
}

TEST_F(PortalTest, SharesTheMonitorsOnlyWhenAsked) {
    FakePortal& portal = start_portal();
    platform::ConnectOptions options;
    options.share_monitors = true;
    const auto session = open(options);
    ASSERT_NE(session, nullptr);
    EXPECT_EQ(portal.calls(),
              (std::vector<std::string>{"CreateSession", "SelectDevices", "SelectSources", "RequestClipboard",
                                        "Start"}));
    const std::string sources = portal.options_of("SelectSources");
    EXPECT_TRUE(has(sources, "'types': <uint32 1>")) << sources;
    EXPECT_TRUE(has(sources, "'multiple': <true>")) << sources;
    EXPECT_FALSE(has(sources, "persist_mode")) << sources;
}

TEST_F(PortalTest, ClosesTheSessionWhenDone) {
    FakePortal& portal = start_portal();
    open().reset();
    EXPECT_TRUE(eventually([&] { return std::ranges::count(portal.calls(), "Close"s) == 1; }));
}

TEST_F(PortalTest, ADeclinedDialogIsPermissionDenied) {
    start_portal(answering(StartAnswer::decline));
    EXPECT_EQ(error_kind([&] { (void)open(); }), Kind::permission_denied);
}

TEST_F(PortalTest, AnUnansweredDialogIsPermissionDenied) {
    start_portal(answering(StartAnswer::none));
    platform::ConnectOptions options;
    options.permission_timeout = 1s;
    const auto started = Clock::now();
    EXPECT_EQ(error_kind([&] { (void)open(options); }), Kind::permission_denied);
    EXPECT_LT(Clock::now() - started, 3s);
}

TEST_F(PortalTest, CancellingStopsTheWait) {
    start_portal(answering(StartAnswer::none));
    const auto started = Clock::now();
    platform::ConnectOptions options;
    options.cancelled = [&] { return Clock::now() - started > 200ms; };
    EXPECT_EQ(open(options), nullptr);
    EXPECT_LT(Clock::now() - started, 3s);
}

TEST_F(PortalTest, AFailedStartIsPortalUnavailable) {
    start_portal(answering(StartAnswer::fail));
    EXPECT_EQ(error_kind([&] { (void)open(); }), Kind::portal_unavailable);
}

TEST_F(PortalTest, ASessionClosedDuringTheDialogIsSessionClosed) {
    start_portal(answering(StartAnswer::close_session));
    EXPECT_EQ(error_kind([&] { (void)open(); }), Kind::session_closed);
}

TEST_F(PortalTest, WithoutAPortalIsPortalUnavailable) {
    EXPECT_EQ(error_kind([&] { (void)open(); }), Kind::portal_unavailable);
}

TEST(PortalSession, WithoutASessionBusIsPortalUnavailable) {
    g_setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent/bus", TRUE);
    const platform::RestoreTokenFile tokens("/nonexistent/token");
    platform::InjectorReport report;
    EXPECT_EQ(error_kind([&] { (void)platform::PortalSession::open(tokens, {}, report); }), Kind::portal_unavailable);
}

TEST_F(PortalTest, NoticesWhenTheSessionEnds) {
    FakePortal& portal = start_portal();
    session_ = open();
    ASSERT_NE(session_, nullptr);
    EXPECT_FALSE(session_->closed());
    portal.close_session();
    EXPECT_TRUE(wait_for(*session_, [&] { return session_->closed(); }));
    EXPECT_EQ(error_kind([&] { (void)session_->connect_to_eis(); }), Kind::session_closed);
}

TEST_F(PortalTest, HandsOverTheEisSocket) {
    FakePortal& portal = start_portal();
    session_ = open();
    ASSERT_NE(session_, nullptr);
    const int fd = session_->connect_to_eis();
    EXPECT_GE(fd, 0);
    ::close(fd);
    EXPECT_EQ(portal.calls().back(), "ConnectToEIS");
}

// ---------- PortalInjector's errors ----------

TEST_F(PortalTest, InjectorWithoutInputDevicesIsNoDevices) {  // takes 5 s: GNOME's time to make them
    start_portal();
    EXPECT_EQ(error_kind([&] { (void)platform::PortalInjector::connect(tokens_, {}); }), Kind::no_devices);
}

TEST_F(PortalTest, InjectorWhoseSessionEndsIsSessionClosed) {
    FakeSetup setup;
    setup.close_after_eis = true;
    start_portal(setup);
    EXPECT_EQ(error_kind([&] { (void)platform::PortalInjector::connect(tokens_, {}); }), Kind::session_closed);
}

TEST_F(PortalTest, InjectorWithADeclinedDialogIsPermissionDenied) {
    start_portal(answering(StartAnswer::decline));
    EXPECT_EQ(error_kind([&] { (void)platform::PortalInjector::connect(tokens_, {}); }), Kind::permission_denied);
}

TEST_F(PortalTest, InjectorWithoutAPortalIsPortalUnavailable) {
    EXPECT_EQ(error_kind([&] { (void)platform::PortalInjector::connect(tokens_, {}); }), Kind::portal_unavailable);
}

// ---------- The clipboard ----------

TEST_F(PortalTest, NoClipboardWhenThePortalHasNone) {
    FakePortal& portal = start_portal(without_clipboard());
    const auto session = open();
    ASSERT_NE(session, nullptr);  // remote control still works
    EXPECT_EQ(session->clipboard(), nullptr);
    EXPECT_EQ(portal.calls(), start_order);
}

TEST_F(PortalTest, CountsOnlyWhatOtherProgramsCopy) {
    platform::PortalClipboard& clipboard = open_clipboard();
    const std::uint64_t first = clipboard.change_count();
    portal_->offer({{"text/plain;charset=utf-8", "one"}});
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == first + 1; }));

    clipboard.write({{{std::string(core::text_mime_type), "mine"}}});
    settle();
    EXPECT_EQ(clipboard.change_count(), first + 1);

    portal_->offer({{"text/plain;charset=utf-8", "two"}});
    EXPECT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == first + 2; }));
}

TEST_F(PortalTest, ReadsText) {
    platform::PortalClipboard& clipboard = open_clipboard();
    portal_->offer({{"text/plain;charset=utf-8", "Grüße"}, {"text/html", "<b>Grüße</b>"}, {"text/plain", "x"}});
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == 1; }));
    const core::ClipboardSnapshot snapshot = clipboard.read();
    EXPECT_EQ(snapshot.content.items, just_text("Grüße"));
    EXPECT_FALSE(snapshot.sensitive);
    EXPECT_FALSE(snapshot.too_big);
    EXPECT_EQ(portal_->reads(), std::vector<std::string>{"text/plain;charset=utf-8"});
}

TEST_F(PortalTest, ReadsTextOfOlderPrograms) {
    platform::PortalClipboard& clipboard = open_clipboard();
    portal_->offer({{"UTF8_STRING", "from X11\0"s}, {"STRING", "ignored"}});
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == 1; }));
    EXPECT_EQ(clipboard.read().content.items, just_text("from X11"));

    portal_->offer({{"text/plain", "plain"}}, true);  // as mutter words it
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == 2; }));
    EXPECT_EQ(clipboard.read().content.items, just_text("plain"));
}

TEST_F(PortalTest, ReadsAnImageAndItsText) {
    platform::PortalClipboard& clipboard = open_clipboard();
    portal_->offer({{"image/png", png}, {"image/jpeg", "jpeg"}, {"text/plain;charset=utf-8", "a picture"}});
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == 1; }));
    EXPECT_EQ(clipboard.read().content.items,
              (std::vector<core::ClipboardItem>{{"text/plain;charset=utf-8", "a picture"}, {"image/png", png}}));
}

TEST_F(PortalTest, ANewCopyWithNothingSharedReadsAsEmpty) {
    platform::PortalClipboard& clipboard = open_clipboard();
    portal_->offer({{"text/uri-list", "file:///home/me/a.txt"}});
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == 1; }));
    EXPECT_EQ(clipboard.read(), core::ClipboardSnapshot{});
    EXPECT_TRUE(portal_->reads().empty());
}

TEST_F(PortalTest, APasswordIsNeverRead) {
    platform::PortalClipboard& clipboard = open_clipboard();
    portal_->offer({{"text/plain;charset=utf-8", "hunter2"}, {"x-kde-passwordManagerHint", "secret"}});
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == 1; }));
    const core::ClipboardSnapshot snapshot = clipboard.read();
    EXPECT_TRUE(snapshot.sensitive);
    EXPECT_TRUE(snapshot.content.empty());
    EXPECT_EQ(portal_->reads(), std::vector<std::string>{"x-kde-passwordManagerHint"});

    portal_->offer({{"text/plain;charset=utf-8", "shared"}, {"x-kde-passwordManagerHint", "public"}});
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == 2; }));
    EXPECT_FALSE(clipboard.read().sensitive);
}

TEST_F(PortalTest, ContentOverTheLimitIsTooBig) {
    platform::PortalClipboard& clipboard = open_clipboard();
    portal_->offer({{"image/png", std::string(core::max_clipboard_bytes + 1, 'x')}});
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == 1; }));
    core::ClipboardSnapshot snapshot = clipboard.read();
    EXPECT_TRUE(snapshot.too_big);
    EXPECT_TRUE(snapshot.content.empty());

    // Together over the limit.
    const std::size_t half = core::max_clipboard_bytes / 2 + 1;
    portal_->offer({{"image/png", std::string(half, 'p')}, {"text/plain;charset=utf-8", std::string(half, 't')}});
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == 2; }));
    snapshot = clipboard.read();
    EXPECT_TRUE(snapshot.too_big);
    EXPECT_TRUE(snapshot.content.empty());

    portal_->offer({{"image/png", std::string(core::max_clipboard_bytes, 'p')}});
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == 3; }));
    snapshot = clipboard.read();
    EXPECT_FALSE(snapshot.too_big);
    EXPECT_EQ(snapshot.content.size(), core::max_clipboard_bytes);
}

TEST_F(PortalTest, GivesUpOnAProgramThatDoesNotDeliver) {
    FakeSetup setup;
    setup.stall_reads = true;
    start_portal(setup);
    session_ = open();
    ASSERT_NE(session_, nullptr);
    platform::PortalClipboard& clipboard = *session_->clipboard();
    portal_->offer({{"text/plain;charset=utf-8", "never"}});
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == 1; }));
    const auto started = Clock::now();
    EXPECT_TRUE(clipboard.read().content.empty());
    EXPECT_LT(Clock::now() - started, 1500ms);
}

TEST_F(PortalTest, WrittenContentIsHandedOutWhenSomeonePastes) {
    platform::PortalClipboard& clipboard = open_clipboard();
    const core::ClipboardContent content{{{"text/plain;charset=utf-8", "Grüße"}, {"image/png", png}}};
    clipboard.write(content);
    EXPECT_EQ(portal_->selection_types(), (std::vector<std::string>{"text/plain;charset=utf-8", "text/plain",
                                                                     "UTF8_STRING", "STRING", "TEXT", "image/png"}));

    portal_->ask_for("UTF8_STRING", 7);
    ASSERT_TRUE(wait_for(*session_, [&] { return portal_->transferred(7).has_value(); }));
    EXPECT_EQ(portal_->transferred(7), std::pair(true, "Grüße"s));
    portal_->ask_for("image/png", 8);
    ASSERT_TRUE(wait_for(*session_, [&] { return portal_->transferred(8).has_value(); }));
    EXPECT_EQ(portal_->transferred(8), std::pair(true, png));
    portal_->ask_for("text/html", 9);
    ASSERT_TRUE(wait_for(*session_, [&] { return portal_->transferred(9).has_value(); }));
    EXPECT_EQ(portal_->transferred(9), std::pair(false, ""s));

    // Its own content reads back without asking the portal, which would refuse.
    EXPECT_EQ(clipboard.read().content, content);
    EXPECT_TRUE(portal_->reads().empty());
}

TEST_F(PortalTest, ALargeWriteIsHandedOutWhole) {
    platform::PortalClipboard& clipboard = open_clipboard();
    const std::string image(core::max_clipboard_bytes, '\x7f');
    clipboard.write({{{"image/png", image}}});
    portal_->ask_for("image/png", 1);
    ASSERT_TRUE(wait_for(*session_, [&] { return portal_->transferred(1).has_value(); }));
    EXPECT_EQ(portal_->transferred(1), std::pair(true, image));
}

TEST_F(PortalTest, WritingNothingDoesNothing) {
    platform::PortalClipboard& clipboard = open_clipboard();
    clipboard.write({});
    clipboard.write({{{"text/html", "<b>not shared</b>"}}});
    settle();
    EXPECT_EQ(std::ranges::count(portal_->calls(), "SetSelection"s), 0);
}

TEST_F(PortalTest, AnotherCopyReplacesWhatWasWritten) {
    platform::PortalClipboard& clipboard = open_clipboard();
    clipboard.write({{{"text/plain;charset=utf-8", "mine"}}});
    settle();
    portal_->offer({{"text/plain;charset=utf-8", "theirs"}});
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == 1; }));
    EXPECT_EQ(clipboard.read().content.items, just_text("theirs"));
}

TEST_F(PortalTest, TheClipboardNeverThrowsOnceThePortalIsGone) {
    platform::PortalClipboard& clipboard = open_clipboard();
    portal_->offer({{"text/plain;charset=utf-8", "gone"}});
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == 1; }));
    stop_portal();
    EXPECT_NO_THROW(clipboard.write({{{"text/plain;charset=utf-8", "hello"}}}));
    core::ClipboardSnapshot snapshot;
    EXPECT_NO_THROW(snapshot = clipboard.read());
    EXPECT_TRUE(snapshot.content.empty());
}

TEST_F(PortalTest, AClosedSessionHasAnEmptyClipboard) {
    platform::PortalClipboard& clipboard = open_clipboard();
    portal_->offer({{"text/plain;charset=utf-8", "before"}});
    ASSERT_TRUE(wait_for(*session_, [&] { return clipboard.change_count() == 1; }));
    portal_->close_session();
    ASSERT_TRUE(wait_for(*session_, [&] { return session_->closed(); }));
    EXPECT_TRUE(clipboard.read().content.empty());
    clipboard.write({{{"text/plain;charset=utf-8", "after"}}});
    settle();
    EXPECT_EQ(std::ranges::count(portal_->calls(), "SetSelection"s), 0);
}
