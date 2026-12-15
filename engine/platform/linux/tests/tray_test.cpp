// The tray icon against a desktop that only exists in the test, on a private
// D-Bus. Needs dbus-daemon.
#include "edgecross/platform/tray.hpp"

#include <gio/gio.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "glib_helpers.hpp"

using namespace edgecross;
using namespace std::chrono_literals;
using core::TrayAction;
using platform::GLibPtr;
using Phase = core::LinkState::Phase;

namespace {

constexpr char watcher_xml[] = R"(<node><interface name="org.kde.StatusNotifierWatcher">
  <method name="RegisterStatusNotifierItem"><arg type="s" direction="in"/></method></interface></node>)";

core::TrayView connected_view(bool locked, const std::string& peer = "Ubuntu") {
    core::EngineStatus status;
    status.set_up = true;
    status.link = {Phase::connected, peer, locked};
    return core::tray_view(status);
}

// Plays the part of GNOME's AppIndicator extension.
class TrayTest : public ::testing::Test {
protected:
    void SetUp() override {
        bus_ = g_test_dbus_new(G_TEST_DBUS_NONE);
        g_test_dbus_up(bus_);
        desktop_ = g_dbus_connection_new_for_address_sync(
            g_test_dbus_get_bus_address(bus_),
            static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                              G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
            nullptr, nullptr, nullptr);
        ASSERT_NE(desktop_, nullptr);
        const GLibPtr<GDBusNodeInfo> info(g_dbus_node_info_new_for_xml(watcher_xml, nullptr));
        static constexpr GDBusInterfaceVTable methods{&on_register, nullptr, nullptr, {}};
        g_dbus_connection_register_object(desktop_, "/StatusNotifierWatcher", info->interfaces[0], &methods, this,
                                          nullptr, nullptr);
        for (const char* interface : {"org.kde.StatusNotifierItem", "com.canonical.dbusmenu"}) {
            subscriptions_.push_back(g_dbus_connection_signal_subscribe(desktop_, nullptr, interface, nullptr, nullptr,
                                                                        nullptr, G_DBUS_SIGNAL_FLAGS_NONE, &on_signal,
                                                                        this, nullptr));
        }
    }

    void TearDown() override {
        if (desktop_ != nullptr) {
            for (const guint subscription : subscriptions_) {
                g_dbus_connection_signal_unsubscribe(desktop_, subscription);
            }
            g_dbus_connection_close_sync(desktop_, nullptr, nullptr);
            g_object_unref(desktop_);
        }
        while (g_main_context_iteration(nullptr, FALSE)) {  // calls still under way to this test
        }
        g_test_dbus_down(bus_);
        g_object_unref(bus_);
    }

    void start_watcher() {
        own_ = g_bus_own_name_on_connection(desktop_, "org.kde.StatusNotifierWatcher", G_BUS_NAME_OWNER_FLAGS_NONE,
                                            nullptr, nullptr, nullptr, nullptr);
    }
    void stop_watcher() { g_bus_unown_name(own_); }
    GDBusConnection* desktop_for_test() { return desktop_; }

    template <class Condition>
    static bool wait_for(Condition condition) {
        const auto deadline = std::chrono::steady_clock::now() + 5s;
        while (!condition()) {
            if (std::chrono::steady_clock::now() > deadline) return false;
            if (!g_main_context_iteration(nullptr, FALSE)) std::this_thread::sleep_for(1ms);
        }
        return true;
    }

    // Calls the icon and returns its answer as text.
    std::string call(const char* path, const char* interface, const char* method, GVariant* arguments) {
        GError* error = nullptr;
        const GLibPtr<GVariant> answer(g_dbus_connection_call_sync(desktop_, item_owner.c_str(), path, interface,
                                                                   method, arguments, nullptr, G_DBUS_CALL_FLAGS_NONE,
                                                                   5000, nullptr, &error));
        if (answer == nullptr) return "error: " + platform::take_error_message(error);
        const GLibPtr<gchar> printed(g_variant_print(answer.get(), FALSE));
        return printed.get();
    }
    std::string menu_call(const char* method, GVariant* arguments) {
        return call("/StatusNotifierItem/Menu", "com.canonical.dbusmenu", method, arguments);
    }
    std::string layout(int id = 0) {
        return menu_call("GetLayout", g_variant_new_parsed("(%i, -1, @as [])", id));
    }
    std::string send_event(int id, const char* event) {
        return menu_call("Event", g_variant_new_parsed("(%i, %s, <0>, uint32 0)", id, event));
    }
    std::string item_property(const char* name) {
        return call("/StatusNotifierItem", "org.freedesktop.DBus.Properties", "Get",
                    g_variant_new("(ss)", "org.kde.StatusNotifierItem", name));
    }

    std::vector<std::string> registered;  // what the icon told the watcher
    std::string item_owner;               // the icon's D-Bus name
    std::vector<std::string> signals;

private:
    static void on_register(GDBusConnection*, const gchar* sender, const gchar*, const gchar*, const gchar*,
                            GVariant* arguments, GDBusMethodInvocation* call, gpointer data) {
        auto* self = static_cast<TrayTest*>(data);
        const gchar* item = nullptr;
        g_variant_get(arguments, "(&s)", &item);
        self->registered.emplace_back(item);
        self->item_owner = sender;
        g_dbus_method_invocation_return_value(call, nullptr);
    }
    static void on_signal(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar* signal, GVariant*,
                          gpointer data) {
        static_cast<TrayTest*>(data)->signals.emplace_back(signal);
    }

    GTestDBus* bus_ = nullptr;
    GDBusConnection* desktop_ = nullptr;
    guint own_ = 0;
    std::vector<guint> subscriptions_;
};

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

}  // namespace

TEST_F(TrayTest, AppearsWhenTheDesktopIsReadyAndAgainAfterItRestarts) {
    const auto tray = platform::make_tray([](TrayAction) {});
    start_watcher();
    ASSERT_TRUE(wait_for([&] { return registered.size() == 1; }));
    EXPECT_EQ(registered.front(), "/StatusNotifierItem");
    stop_watcher();
    start_watcher();
    EXPECT_TRUE(wait_for([&] { return registered.size() == 2; }));
}

TEST_F(TrayTest, ShowsTheStatus) {
    start_watcher();
    const auto tray = platform::make_tray([](TrayAction) {});
    tray->show(connected_view(false));
    ASSERT_TRUE(wait_for([&] { return !item_owner.empty(); }));
    EXPECT_TRUE(wait_for([&] { return has(item_property("ToolTip"), "'EdgeCross', 'Connected to Ubuntu'"); }));
    EXPECT_TRUE(has(item_property("IconPixmap"), "(22, 22, "));
    EXPECT_TRUE(has(item_property("Menu"), "'/StatusNotifierItem/Menu'"));
    EXPECT_TRUE(has(item_property("Status"), "'Active'"));
}

TEST_F(TrayTest, TellsTheDesktopAboutChanges) {
    start_watcher();
    const auto tray = platform::make_tray([](TrayAction) {});
    ASSERT_TRUE(wait_for([&] { return !item_owner.empty(); }));
    const auto got = [&](const char* signal) { return std::ranges::count(signals, signal) > 0; };
    tray->show(connected_view(false));
    EXPECT_TRUE(wait_for([&] { return got("NewIcon") && got("NewToolTip") && got("LayoutUpdated"); }));
    signals.clear();
    tray->show(connected_view(true));
    EXPECT_TRUE(wait_for([&] { return got("LayoutUpdated"); }));
    EXPECT_FALSE(got("NewIcon"));
}

TEST_F(TrayTest, TheMenuHasTheLockSettingsAndQuit) {
    start_watcher();
    const auto tray = platform::make_tray([](TrayAction) {});
    tray->show(connected_view(true, "my_pc"));
    ASSERT_TRUE(wait_for([&] { return !item_owner.empty(); }));
    ASSERT_TRUE(wait_for([&] { return has(layout(), "Connected to my__pc"); }));  // one "_" underlines
    const std::string menu = layout();
    EXPECT_TRUE(has(menu, "'Open settings'")) << menu;
    EXPECT_TRUE(has(menu, "'Quit EdgeCross'")) << menu;
    EXPECT_TRUE(has(menu, "'checkmark'")) << menu;
    EXPECT_TRUE(has(menu, "'separator'")) << menu;
    EXPECT_TRUE(has(menu_call("GetGroupProperties", g_variant_new_parsed("(@ai [], @as [])")), "'Quit EdgeCross'"));
    const auto get_property = [&](int id, const char* name) {
        return menu_call("GetProperty", g_variant_new("(is)", id, name));
    };
    EXPECT_EQ(get_property(2, "toggle-state"), "(<1>,)");  // unlock
    EXPECT_TRUE(has(get_property(2, "color"), "error: "));
    EXPECT_TRUE(has(get_property(77, "label"), "error: "));
    EXPECT_TRUE(has(layout(77), "error: "));
}

TEST_F(TrayTest, AClickDoesWhatTheItemSays) {
    start_watcher();
    std::atomic<int> last{-1};
    const auto tray = platform::make_tray([&](TrayAction action) { last = static_cast<int>(action); });
    tray->show(connected_view(false));
    ASSERT_TRUE(wait_for([&] { return !item_owner.empty(); }));
    ASSERT_TRUE(wait_for([&] { return has(layout(), "Connected to Ubuntu"); }));

    send_event(1, "clicked");
    EXPECT_EQ(last, static_cast<int>(TrayAction::lock));
    menu_call("EventGroup", g_variant_new_parsed("([(5, 'clicked', <0>, uint32 0)],)"));
    EXPECT_EQ(last, static_cast<int>(TrayAction::quit));
    call("/StatusNotifierItem", "org.kde.StatusNotifierItem", "Activate", g_variant_new("(ii)", 0, 0));
    EXPECT_TRUE(wait_for([&] { return last == static_cast<int>(TrayAction::open_settings); }));

    last = -1;
    send_event(1, "hovered");
    tray->show(connected_view(true));  // the menu that is open still says "lock"
    ASSERT_TRUE(wait_for([&] { return has(layout(2), "toggle-state"); }));
    send_event(1, "clicked");
    tray->show(core::tray_view({}));  // not connected: the lock is disabled
    ASSERT_TRUE(wait_for([&] { return has(layout(), "Not set up yet"); }));
    send_event(1, "clicked");
    EXPECT_EQ(last, -1);
}

// Plays the part of the desktop's notification server.
class Notifications {
public:
    explicit Notifications(GDBusConnection* desktop) : desktop_(desktop) {
        static constexpr char xml[] = R"(<node><interface name="org.freedesktop.Notifications">
          <method name="Notify">
            <arg type="s" direction="in"/><arg type="u" direction="in"/><arg type="s" direction="in"/>
            <arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="as" direction="in"/>
            <arg type="a{sv}" direction="in"/><arg type="i" direction="in"/><arg type="u" direction="out"/>
          </method></interface></node>)";
        const GLibPtr<GDBusNodeInfo> info(g_dbus_node_info_new_for_xml(xml, nullptr));
        static constexpr GDBusInterfaceVTable methods{&on_notify, nullptr, nullptr, {}};
        object_ = g_dbus_connection_register_object(desktop_, "/org/freedesktop/Notifications", info->interfaces[0],
                                                    &methods, this, nullptr, nullptr);
        name_ = g_bus_own_name_on_connection(desktop_, "org.freedesktop.Notifications", G_BUS_NAME_OWNER_FLAGS_NONE,
                                             nullptr, nullptr, nullptr, nullptr);
    }
    ~Notifications() {
        g_bus_unown_name(name_);
        g_dbus_connection_unregister_object(desktop_, object_);
    }

    void click(guint32 id) {
        g_dbus_connection_emit_signal(desktop_, nullptr, "/org/freedesktop/Notifications",
                                      "org.freedesktop.Notifications", "ActionInvoked",
                                      g_variant_new("(us)", id, "default"), nullptr);
    }

    std::vector<std::string> shown;  // "replaced id: summary | body"

private:
    static void on_notify(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
                          GVariant* arguments, GDBusMethodInvocation* call, gpointer data) {
        auto* self = static_cast<Notifications*>(data);
        guint32 replaces = 0;
        const gchar* summary = nullptr;
        const gchar* body = nullptr;
        g_variant_get(arguments, "(&su&s&s&s@as@a{sv}i)", nullptr, &replaces, nullptr, &summary, &body, nullptr,
                      nullptr, nullptr);
        self->shown.push_back(std::to_string(replaces) + ": " + summary + " | " + body);
        g_dbus_method_invocation_return_value(call, g_variant_new("(u)", 41 + self->shown.size()));
    }

    GDBusConnection* desktop_;
    guint object_ = 0;
    guint name_ = 0;
};

TEST_F(TrayTest, ShowsANotificationThatOpensTheDetails) {
    Notifications notifications(desktop_for_test());
    std::atomic<int> last{-1};
    const auto tray = platform::make_tray([&](TrayAction action) { last = static_cast<int>(action); });
    const core::Problem problem = core::problem_here(core::ProblemKind::connection_lost, "Ubuntu");
    tray->notify(problem);
    ASSERT_TRUE(wait_for([&] { return notifications.shown.size() == 1; }));
    EXPECT_EQ(notifications.shown[0], "0: " + problem.title + " | " + problem.details);

    notifications.click(99);  // somebody else's
    notifications.click(42);
    ASSERT_TRUE(wait_for([&] { return last == static_cast<int>(TrayAction::show_problem); }));

    tray->notify(core::problem_here(core::ProblemKind::remote_control_denied, "Windows"));
    ASSERT_TRUE(wait_for([&] { return notifications.shown.size() == 2; }));
    EXPECT_TRUE(notifications.shown[1].starts_with("42: Remote control was not allowed"));  // replaces the first
}

TEST_F(TrayTest, ANoticeHasItsOwnNotificationThatOpensTheLayout) {
    Notifications notifications(desktop_for_test());
    std::atomic<int> last{-1};
    const auto tray = platform::make_tray([&](TrayAction action) { last = static_cast<int>(action); });
    tray->notify(core::problem_here(core::ProblemKind::connection_lost, "Ubuntu"));
    ASSERT_TRUE(wait_for([&] { return notifications.shown.size() == 1; }));
    tray->inform({"The monitors changed", "HDMI-1 of Ubuntu was unplugged."});
    ASSERT_TRUE(wait_for([&] { return notifications.shown.size() == 2; }));
    EXPECT_EQ(notifications.shown[1], "0: The monitors changed | HDMI-1 of Ubuntu was unplugged.");  // not the problem's

    notifications.click(43);
    ASSERT_TRUE(wait_for([&] { return last == static_cast<int>(TrayAction::show_layout); }));
    notifications.click(42);
    ASSERT_TRUE(wait_for([&] { return last == static_cast<int>(TrayAction::show_problem); }));
    tray->inform({"The monitors changed", "HDMI-1 of Ubuntu is back in its place."});
    ASSERT_TRUE(wait_for([&] { return notifications.shown.size() == 3; }));
    EXPECT_TRUE(notifications.shown[2].starts_with("43: "));  // replaces the first notice
}

TEST_F(TrayTest, WorksWithoutANotificationServer) {
    std::atomic<int> last{-1};
    const auto tray = platform::make_tray([&](TrayAction action) { last = static_cast<int>(action); });
    tray->notify(core::problem_here(core::ProblemKind::connection_lost, "Ubuntu"));
    start_watcher();
    tray->show(connected_view(false));
    ASSERT_TRUE(wait_for([&] { return !item_owner.empty(); }));
}

TEST(Tray, NeedsASessionBus) {
    g_setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent/bus", TRUE);
    EXPECT_THROW((void)platform::make_tray([](TrayAction) {}), std::runtime_error);
}
