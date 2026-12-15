// The tray icon on Linux: a StatusNotifierItem, with its menu in the
// com.canonical.dbusmenu format. Both are D-Bus interfaces that the desktop
// reads:
//   https://www.freedesktop.org/wiki/Specifications/StatusNotifierItem/
//   https://github.com/AyatanaIndicators/libdbusmenu (dbus-menu.xml)
#include "edgecross/platform/tray.hpp"

#include <functional>
#include <future>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "glib_helpers.hpp"

namespace edgecross::platform {

namespace {

constexpr char item_path[] = "/StatusNotifierItem";
constexpr char item_interface[] = "org.kde.StatusNotifierItem";
constexpr char menu_path[] = "/StatusNotifierItem/Menu";
constexpr char menu_interface[] = "com.canonical.dbusmenu";
constexpr char watcher_name[] = "org.kde.StatusNotifierWatcher";
constexpr char watcher_path[] = "/StatusNotifierWatcher";
// The desktop's own notifications:
//   https://specifications.freedesktop.org/notification-spec/latest/
constexpr char notifications_name[] = "org.freedesktop.Notifications";
constexpr char notifications_path[] = "/org/freedesktop/Notifications";

constexpr char introspection[] = R"xml(
<node>
  <interface name="org.kde.StatusNotifierItem">
    <property name="Category" type="s" access="read"/>
    <property name="Id" type="s" access="read"/>
    <property name="Title" type="s" access="read"/>
    <property name="Status" type="s" access="read"/>
    <property name="IconName" type="s" access="read"/>
    <property name="IconPixmap" type="a(iiay)" access="read"/>
    <property name="ToolTip" type="(sa(iiay)ss)" access="read"/>
    <property name="ItemIsMenu" type="b" access="read"/>
    <property name="Menu" type="o" access="read"/>
    <method name="Activate"><arg type="i" direction="in"/><arg type="i" direction="in"/></method>
    <method name="SecondaryActivate"><arg type="i" direction="in"/><arg type="i" direction="in"/></method>
    <method name="ContextMenu"><arg type="i" direction="in"/><arg type="i" direction="in"/></method>
    <method name="Scroll"><arg type="i" direction="in"/><arg type="s" direction="in"/></method>
    <signal name="NewIcon"/>
    <signal name="NewToolTip"/>
  </interface>
  <interface name="com.canonical.dbusmenu">
    <property name="Version" type="u" access="read"/>
    <property name="TextDirection" type="s" access="read"/>
    <property name="Status" type="s" access="read"/>
    <property name="IconThemePath" type="as" access="read"/>
    <method name="GetLayout">
      <arg type="i" direction="in"/><arg type="i" direction="in"/><arg type="as" direction="in"/>
      <arg type="u" direction="out"/><arg type="(ia{sv}av)" direction="out"/>
    </method>
    <method name="GetGroupProperties">
      <arg type="ai" direction="in"/><arg type="as" direction="in"/><arg type="a(ia{sv})" direction="out"/>
    </method>
    <method name="GetProperty">
      <arg type="i" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="out"/>
    </method>
    <method name="Event">
      <arg type="i" direction="in"/><arg type="s" direction="in"/>
      <arg type="v" direction="in"/><arg type="u" direction="in"/>
    </method>
    <method name="EventGroup"><arg type="a(isvu)" direction="in"/><arg type="ai" direction="out"/></method>
    <method name="AboutToShow"><arg type="i" direction="in"/><arg type="b" direction="out"/></method>
    <method name="AboutToShowGroup">
      <arg type="ai" direction="in"/><arg type="ai" direction="out"/><arg type="ai" direction="out"/>
    </method>
    <signal name="LayoutUpdated"><arg type="u"/><arg type="i"/></signal>
  </interface>
</node>)xml";

GVariant* text(const std::string& value) { return g_variant_new_string(value.c_str()); }

// ---------- Icon ----------

void add_icon(GVariantBuilder& icons, const core::Image& image) {
    std::vector<guint8> bytes;
    bytes.reserve(image.pixels.size() * 4);
    for (const std::uint32_t pixel : image.pixels) {
        for (const int shift : {24, 16, 8, 0}) bytes.push_back(static_cast<guint8>(pixel >> shift & 0xFF));
    }
    g_variant_builder_add(&icons, "(ii@ay)", image.size, image.size,
                          g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, bytes.data(), bytes.size(), 1));
}

GVariant* icon_pixmaps(core::TrayIcon icon) {
    GVariantBuilder icons;
    g_variant_builder_init(&icons, G_VARIANT_TYPE("a(iiay)"));
    // The desktop picks the best one. GNOME's top bar is dark in both themes.
    for (const int size : {16, 22, 24, 32, 44, 64}) add_icon(icons, core::draw_tray_icon(icon, size, true));
    return g_variant_builder_end(&icons);
}

// ---------- Menu ----------

// The same item keeps its number when the menu changes while it is open, so
// that a click always does what the item says.
constexpr gint32 root_id = 0;

gint32 item_id(const core::TrayView& view, std::size_t index) {
    constexpr gint32 first_without_action = 100;
    const auto action = view.items[index].action;
    return action ? 1 + static_cast<gint32>(*action) : first_without_action + static_cast<gint32>(index);
}

std::optional<std::size_t> find_item(const core::TrayView& view, gint32 id) {
    for (std::size_t i = 0; i < view.items.size(); ++i) {
        if (item_id(view, i) == id) return i;
    }
    return std::nullopt;
}

// A single "_" would underline the next letter.
std::string label(const std::string& item_text) {
    std::string result;
    for (const char c : item_text) result += c == '_' ? "__" : std::string(1, c);
    return result;
}

// a{sv}. Always all of them: the list of wanted ones is only a hint.
GVariant* item_properties(const core::TrayView& view, std::optional<std::size_t> index) {
    GVariantBuilder properties;
    g_variant_builder_init(&properties, G_VARIANT_TYPE_VARDICT);
    const auto add = [&](const char* name, GVariant* value) {
        g_variant_builder_add(&properties, "{sv}", name, value);
    };
    if (!index) {
        add("children-display", text("submenu"));
    } else if (const core::TrayItem& item = view.items[*index]; item.text.empty()) {
        add("type", text("separator"));
    } else {
        add("label", text(label(item.text)));
        add("enabled", g_variant_new_boolean(item.enabled));
        if (item.checked) {
            add("toggle-type", text("checkmark"));
            add("toggle-state", g_variant_new_int32(*item.checked ? 1 : 0));
        }
    }
    return g_variant_builder_end(&properties);
}

// (ia{sv}av): an item, or without `index` the whole menu.
GVariant* menu_layout(const core::TrayView& view, std::optional<std::size_t> index) {
    GVariantBuilder children;
    g_variant_builder_init(&children, G_VARIANT_TYPE("av"));
    if (!index) {
        for (std::size_t i = 0; i < view.items.size(); ++i) {
            g_variant_builder_add(&children, "v", menu_layout(view, i));
        }
    }
    return g_variant_new("(i@a{sv}@av)", index ? item_id(view, *index) : root_id, item_properties(view, index),
                         g_variant_builder_end(&children));
}

GVariant* no_ids() { return g_variant_new_array(G_VARIANT_TYPE_INT32, nullptr, 0); }

bool contains(GVariant* ids, gint32 wanted) {
    gsize count = 0;
    const auto* values = static_cast<const gint32*>(g_variant_get_fixed_array(ids, &count, sizeof(gint32)));
    for (gsize i = 0; i < count; ++i) {
        if (values[i] == wanted) return true;
    }
    return false;
}

// ---------- The icon, on its own thread ----------

class LinuxTray final : public core::Tray {
public:
    explicit LinuxTray(ActionHandler on_action)
        : on_action_(std::move(on_action)), context_(g_main_context_new()), loop_(g_main_loop_new(context_, FALSE)) {
        std::promise<void> ready;
        std::future<void> result = ready.get_future();
        thread_ = std::thread([this, ready = std::move(ready)]() mutable { run(std::move(ready)); });
        try {
            result.get();
        } catch (...) {
            finish();
            throw;
        }
    }

    ~LinuxTray() override {
        post([this] { g_main_loop_quit(loop_); });
        finish();
    }

    void show(const core::TrayView& view) override {
        post([this, view] { update(view); });
    }

    void notify(const core::Problem& problem) override {
        post([this, problem] { send_notification(problem.title, problem.details, "Show details", "network.error", 1, notification_); });
    }

    void inform(const core::Notice& notice) override {
        post([this, notice] { send_notification(notice.title, notice.details, "Show the layout", "device", 0, notice_); });
    }

private:
    void finish() {
        thread_.join();
        g_main_loop_unref(loop_);
        g_main_context_unref(context_);
    }

    // Runs `task` on the icon's thread, soon and in order.
    void post(std::function<void()> task) {
        GSource* source = g_idle_source_new();
        g_source_set_priority(source, G_PRIORITY_DEFAULT);
        g_source_set_callback(
            source,
            [](gpointer data) -> gboolean {
                (*static_cast<std::function<void()>*>(data))();
                return G_SOURCE_REMOVE;
            },
            new std::function<void()>(std::move(task)),
            [](gpointer data) { delete static_cast<std::function<void()>*>(data); });
        g_source_attach(source, context_);
        g_source_unref(source);
    }

    void run(std::promise<void> ready) {
        // GDBus calls back on the thread-default context it was set up with.
        g_main_context_push_thread_default(context_);
        try {
            connect();
            const guint watch = g_bus_watch_name_on_connection(connection_.get(), watcher_name,
                                                               G_BUS_NAME_WATCHER_FLAGS_NONE, &on_watcher_appeared,
                                                               nullptr, nullptr, nullptr);
            const guint clicks = g_dbus_connection_signal_subscribe(
                connection_.get(), notifications_name, notifications_name, "ActionInvoked", notifications_path,
                nullptr, G_DBUS_SIGNAL_FLAGS_NONE, &on_notification_action, this, nullptr);
            ready.set_value();
            g_main_loop_run(loop_);
            g_dbus_connection_signal_unsubscribe(connection_.get(), clicks);
            g_bus_unwatch_name(watch);
        } catch (...) {
            ready.set_exception(std::current_exception());  // only connect() throws
        }
        if (connection_ != nullptr) g_dbus_connection_close_sync(connection_.get(), nullptr, nullptr);
        connection_.reset();
        g_main_context_pop_thread_default(context_);
    }

    // Uses its own connection, so that closing it takes the icon away.
    void connect() {
        GError* error = nullptr;
        const GLibPtr<gchar> address(g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, nullptr, &error));
        if (address == nullptr) throw std::runtime_error("no session bus: " + take_error_message(error));
        connection_.reset(g_dbus_connection_new_for_address_sync(
            address.get(),
            static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                              G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
            nullptr, nullptr, &error));
        if (connection_ == nullptr) throw std::runtime_error("no session bus: " + take_error_message(error));

        static constexpr GDBusInterfaceVTable item{&on_item_method, &get_item_property, nullptr, {}};
        static constexpr GDBusInterfaceVTable menu{&on_menu_method, &get_menu_property, nullptr, {}};
        const GLibPtr<GDBusNodeInfo> info(g_dbus_node_info_new_for_xml(introspection, nullptr));
        offer(item_path, g_dbus_node_info_lookup_interface(info.get(), item_interface), item);
        offer(menu_path, g_dbus_node_info_lookup_interface(info.get(), menu_interface), menu);
    }

    void offer(const char* path, GDBusInterfaceInfo* interface, const GDBusInterfaceVTable& methods) {
        GError* error = nullptr;
        if (g_dbus_connection_register_object(connection_.get(), path, interface, &methods, this, nullptr,
                                              &error) == 0) {
            throw std::runtime_error("cannot offer the tray icon: " + take_error_message(error));
        }
    }

    void emit(const char* path, const char* interface, const char* signal, GVariant* arguments = nullptr) {
        g_dbus_connection_emit_signal(connection_.get(), nullptr, path, interface, signal, arguments, nullptr);
    }

    void update(const core::TrayView& view) {
        const core::TrayView old = std::exchange(view_, view);
        if (view.icon != old.icon) emit(item_path, item_interface, "NewIcon");
        if (view.status != old.status) emit(item_path, item_interface, "NewToolTip");
        if (view.items != old.items) {
            emit(menu_path, menu_interface, "LayoutUpdated", g_variant_new("(ui)", ++revision_, root_id));
        }
    }

    // Replaces the notification of the same kind shown before, if it is still
    // there, and keeps its id in `id`.
    void send_notification(const std::string& title, const std::string& details, const char* button,
                           const char* category, guchar urgency, guint32& id) {
        GVariantBuilder actions;
        g_variant_builder_init(&actions, G_VARIANT_TYPE_STRING_ARRAY);
        // "default" is a click on the notification itself.
        for (const char* action : {"default", button}) g_variant_builder_add(&actions, "s", action);
        GVariantBuilder hints;
        g_variant_builder_init(&hints, G_VARIANT_TYPE_VARDICT);
        g_variant_builder_add(&hints, "{sv}", "urgency", g_variant_new_byte(urgency));  // 0 low, 1 normal
        g_variant_builder_add(&hints, "{sv}", "category", text(category));
        g_dbus_connection_call(connection_.get(), notifications_name, notifications_path, notifications_name,
                               "Notify",
                               g_variant_new("(susssasa{sv}i)", "EdgeCross", id, "", title.c_str(), details.c_str(),
                                             &actions, &hints, -1),
                               G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &on_notification_shown,
                               &id);
    }

    void on_menu_event(gint32 id, std::string_view event) {
        if (event != "clicked") return;
        const auto index = find_item(view_, id);
        if (!index || !view_.items[*index].enabled) return;
        if (const auto action = view_.items[*index].action) on_action_(*action);
    }

    // ---------- Called by GDBus ----------

    // `id` is the member that keeps the notification's id.
    static void on_notification_shown(GObject* connection, GAsyncResult* result, gpointer id) {
        // Without a notification server this fails; the tray still says it all.
        const GLibPtr<GVariant> reply(
            g_dbus_connection_call_finish(reinterpret_cast<GDBusConnection*>(connection), result, nullptr));
        if (reply != nullptr) g_variant_get(reply.get(), "(u)", static_cast<guint32*>(id));
    }

    static void on_notification_action(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
                                       GVariant* arguments, gpointer data) {
        auto* self = static_cast<LinuxTray*>(data);
        guint32 id = 0;
        const gchar* action = nullptr;
        g_variant_get(arguments, "(u&s)", &id, &action);
        if (id == 0) return;
        if (id == self->notification_) self->on_action_(core::TrayAction::show_problem);
        if (id == self->notice_) self->on_action_(core::TrayAction::show_layout);
    }

    // The watcher is the part of the desktop that shows the icons.
    static void on_watcher_appeared(GDBusConnection* connection, const gchar*, const gchar*, gpointer) {
        g_dbus_connection_call(connection, watcher_name, watcher_path, watcher_name, "RegisterStatusNotifierItem",
                               g_variant_new("(s)", item_path), nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr,
                               nullptr);
    }

    static void on_item_method(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar* method,
                               GVariant*, GDBusMethodInvocation* call, gpointer self) {
        const bool activate = std::string_view(method) == "Activate";
        g_dbus_method_invocation_return_value(call, nullptr);
        if (activate) static_cast<LinuxTray*>(self)->on_action_(core::TrayAction::open_settings);
    }

    static GVariant* get_item_property(GDBusConnection*, const gchar*, const gchar*, const gchar*,
                                       const gchar* property, GError**, gpointer self) {
        const core::TrayView& view = static_cast<LinuxTray*>(self)->view_;
        const std::string_view name = property;
        if (name == "Category") return text("ApplicationStatus");
        if (name == "Id") return text("edgecross");
        if (name == "Title") return text("EdgeCross");
        if (name == "Status") return text("Active");
        if (name == "IconName") return text("");
        if (name == "IconPixmap") return icon_pixmaps(view.icon);
        if (name == "ToolTip") {
            return g_variant_new("(s@a(iiay)ss)", "", g_variant_new_array(G_VARIANT_TYPE("(iiay)"), nullptr, 0),
                                 "EdgeCross", view.status.c_str());
        }
        if (name == "ItemIsMenu") return g_variant_new_boolean(FALSE);
        return g_variant_new_object_path(menu_path);  // Menu
    }

    static GVariant* get_menu_property(GDBusConnection*, const gchar*, const gchar*, const gchar*,
                                       const gchar* property, GError**, gpointer) {
        const std::string_view name = property;
        if (name == "Version") return g_variant_new_uint32(3);
        if (name == "TextDirection") return text("ltr");
        if (name == "Status") return text("normal");
        return g_variant_new_strv(nullptr, 0);  // IconThemePath
    }

    static void on_menu_method(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar* method,
                               GVariant* arguments, GDBusMethodInvocation* call, gpointer data) {
        auto* self = static_cast<LinuxTray*>(data);
        const std::string_view name = method;
        if (name == "GetLayout") {
            self->get_layout(arguments, call);
        } else if (name == "GetGroupProperties") {
            self->get_group_properties(arguments, call);
        } else if (name == "GetProperty") {
            self->get_property(arguments, call);
        } else if (name == "Event") {
            gint32 id = 0;
            const gchar* event = nullptr;
            g_variant_get(arguments, "(i&svu)", &id, &event, nullptr, nullptr);
            self->on_menu_event(id, event);
            g_dbus_method_invocation_return_value(call, nullptr);
        } else if (name == "EventGroup") {
            const GLibPtr<GVariant> events(g_variant_get_child_value(arguments, 0));
            for (gsize i = 0; i < g_variant_n_children(events.get()); ++i) {
                gint32 id = 0;
                const gchar* event = nullptr;
                g_variant_get_child(events.get(), i, "(i&svu)", &id, &event, nullptr, nullptr);
                self->on_menu_event(id, event);
            }
            g_dbus_method_invocation_return_value(call, g_variant_new("(@ai)", no_ids()));
        } else if (name == "AboutToShow") {  // LayoutUpdated already told about every change
            g_dbus_method_invocation_return_value(call, g_variant_new("(b)", FALSE));
        } else {  // AboutToShowGroup
            g_dbus_method_invocation_return_value(call, g_variant_new("(@ai@ai)", no_ids(), no_ids()));
        }
    }

    static void refuse(GDBusMethodInvocation* call) {
        g_dbus_method_invocation_return_error_literal(call, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                                                      "there is no such menu item or property");
    }

    void get_layout(GVariant* arguments, GDBusMethodInvocation* call) const {
        gint32 id = 0;
        g_variant_get_child(arguments, 0, "i", &id);
        const auto index = find_item(view_, id);
        if (id != root_id && !index) return refuse(call);
        g_dbus_method_invocation_return_value(
            call, g_variant_new("(u@(ia{sv}av))", revision_, menu_layout(view_, index)));
    }

    void get_group_properties(GVariant* arguments, GDBusMethodInvocation* call) const {
        const GLibPtr<GVariant> ids(g_variant_get_child_value(arguments, 0));
        GVariantBuilder items;
        g_variant_builder_init(&items, G_VARIANT_TYPE("a(ia{sv})"));
        for (std::size_t i = 0; i < view_.items.size(); ++i) {
            const gint32 id = item_id(view_, i);
            if (g_variant_n_children(ids.get()) == 0 || contains(ids.get(), id)) {  // no ids: all of them
                g_variant_builder_add(&items, "(i@a{sv})", id, item_properties(view_, i));
            }
        }
        g_dbus_method_invocation_return_value(call, g_variant_new("(a(ia{sv}))", &items));
    }

    void get_property(GVariant* arguments, GDBusMethodInvocation* call) const {
        gint32 id = 0;
        const gchar* property = nullptr;
        g_variant_get(arguments, "(i&s)", &id, &property);
        const auto index = find_item(view_, id);
        if (id != root_id && !index) return refuse(call);
        const GLibPtr<GVariant> properties(g_variant_ref_sink(item_properties(view_, index)));
        const GLibPtr<GVariant> value(g_variant_lookup_value(properties.get(), property, nullptr));
        if (value == nullptr) return refuse(call);
        g_dbus_method_invocation_return_value(call, g_variant_new("(v)", value.get()));
    }

    const ActionHandler on_action_;
    GMainContext* const context_;
    GMainLoop* const loop_;
    std::thread thread_;
    // Only used on the icon's thread:
    GLibPtr<GDBusConnection> connection_;
    core::TrayView view_;
    guint32 revision_ = 1;
    guint32 notification_ = 0;  // the problem shown last; 0 if none
    guint32 notice_ = 0;        // the notice shown last; 0 if none
};

}  // namespace

std::unique_ptr<core::Tray> make_tray(core::Tray::ActionHandler on_action) {
    return std::make_unique<LinuxTray>(std::move(on_action));
}

}  // namespace edgecross::platform
