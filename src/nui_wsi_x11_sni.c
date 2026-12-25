// X11 tray icon over D-Bus: a StatusNotifierItem (the freedesktop / KDE
// "StatusNotifierItem" spec, the tray of KDE Plasma, of GNOME with the
// AppIndicator extension, of waybar, xfce4-panel's status notifier...).
// nui_wsi_create_tray_icon (nui_wsi_x11_ext.c) tries this first and falls
// back to the XEmbed tray.
//
// libdbus-1 is opened at run time (nui_dbus_dl.h): no build or run
// dependency; without it, without a session bus or without an
// org.kde.StatusNotifierWatcher on it, create returns NULL. Each icon has its
// own private bus connection and well-known name
// org.kde.StatusNotifierItem-<pid>-<n>, with the item at /StatusNotifierItem,
// registered with RegisterStatusNotifierItem (again when the watcher is
// restarted). The connections are dispatched from the event loop
// (nui__wsi_x11_add_source): their fds join the select() of nui_evt_wait, so
// a call from the panel wakes the loop; no thread, no polling.
//
// Exported: the org.kde.StatusNotifierItem properties (Id, Category, Status,
// Title, WindowId, IconPixmap as ARGB32 in network byte order, ToolTip,
// ItemIsMenu = false, and the empty name / overlay / attention ones), the
// methods Activate (-> NUI_EVT_TRAY_CLICK, DOUBLE_CLICK when it is the second
// within 400 ms, as on XEmbed), ContextMenu (-> NUI_EVT_TRAY_RIGHT_CLICK),
// SecondaryActivate (middle click) and Scroll (accepted, no event: the API
// has no action for them), the signals NewIcon, NewToolTip and NewTitle, and
// org.freedesktop.DBus.Properties / Introspectable.
//
// With nui_wsi_set_tray_menu the item also has the property Menu =
// "/MenuBar", an object with com.canonical.dbusmenu that the panel reads and
// draws (a chosen item -> NUI_EVT_TRAY_MENU), and ContextMenu opens our own
// popup (nui__wsi_x11_tray_dispatch) instead of sending RIGHT_CLICK. Without
// a menu there is no Menu property and no such object.
#ifndef _WIN32

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "nui_internal.h"
#include "nui_dbus_dl.h"

#define SNI_IFACE      "org.kde.StatusNotifierItem"
#define SNI_PATH       "/StatusNotifierItem"
#define WATCHER_NAME   "org.kde.StatusNotifierWatcher"
#define WATCHER_PATH   "/StatusNotifierWatcher"
#define PROPS_IFACE    "org.freedesktop.DBus.Properties"
#define INTRO_IFACE    "org.freedesktop.DBus.Introspectable"
#define MENU_IFACE     "com.canonical.dbusmenu"
#define MENU_PATH      "/MenuBar"

struct NuiSniItem {
    NuiWindow* owner;
    int id;
    DBusConnection* conn;
    int connected;
    char name[96];          // our well-known bus name
    char app_id[64];        // Id property
    unsigned char* argb;    // icon, ARGB32 big-endian (A, R, G, B bytes)
    int icon_w, icon_h;
    char* tooltip;          // UTF-8, never NULL
    uint64_t last_activate;
    const NuiMenuItem* menu; // owned by the NuiTrayIcon
    int menu_n;
    int32_t* menu_ids;       // D-Bus id of each item (> 0)
    int32_t menu_next_id;    // last id given
    uint32_t menu_revision;
    int menu_exported;       // MENU_PATH is registered
    int context_menu;        // ContextMenu came: open the popup
    struct NuiSniItem* next;
};

static NuiDbusApi D;
static int api_state = 0; // 0 = not tried, 1 = loaded, -1 = unavailable
static struct NuiSniItem* items = NULL;
static int name_counter = 0;

static int load_api(void) {
    if (api_state == 0) api_state = nui__dbus_load(&D) ? 1 : -1;
    return api_state == 1;
}

/* ---- event loop source ---------------------------------------------------- */

static int sni_fds(int* fds, int max) {
    int n = 0;
    for (struct NuiSniItem* it = items; it && n < max; it = it->next) {
        int fd = -1;
        if (it->connected && D.dbus_connection_get_unix_fd(it->conn, &fd) && fd >= 0) fds[n++] = fd;
    }
    return n;
}

static void sni_dispatch(void) {
    for (struct NuiSniItem* it = items; it; it = it->next) {
        if (!it->connected) continue;
        // Non-blocking: read what the socket has, run every queued message,
        // send what the handlers queued.
        D.dbus_connection_read_write(it->conn, 0);
        while (D.dbus_connection_dispatch(it->conn) == NUI_DBUS_DISPATCH_DATA_REMAINS) {}
        D.dbus_connection_flush(it->conn);
        // A dead connection keeps its fd readable (EOF): leave it out of the
        // select() from now on, or the loop would spin.
        if (!D.dbus_connection_get_is_connected(it->conn)) it->connected = 0;
    }
}

/* ---- properties ----------------------------------------------------------- */

static const char* const prop_names[] = {
    "Category", "Id", "Title", "Status", "WindowId", "IconThemePath", "IconName", "IconPixmap",
    "OverlayIconName", "OverlayIconPixmap", "AttentionIconName", "AttentionIconPixmap",
    "AttentionMovieName", "ToolTip", "ItemIsMenu", "Menu"
};

static const char* item_title(struct NuiSniItem* it) {
    return it->tooltip[0] ? it->tooltip : it->app_id;
}

// Appends the (iiay) structs of the icon to an open a(iiay) array.
static void append_pixmaps(NuiDBusMessageIter* arr, const unsigned char* argb, int w, int h) {
    if (!argb || w <= 0 || h <= 0) return;
    NuiDBusMessageIter st, ay;
    D.dbus_message_iter_open_container(arr, NUI_DBUS_TYPE_STRUCT, NULL, &st);
    int32_t iw = w, ih = h;
    D.dbus_message_iter_append_basic(&st, NUI_DBUS_TYPE_INT32, &iw);
    D.dbus_message_iter_append_basic(&st, NUI_DBUS_TYPE_INT32, &ih);
    D.dbus_message_iter_open_container(&st, NUI_DBUS_TYPE_ARRAY, "y", &ay);
    const unsigned char* p = argb;
    D.dbus_message_iter_append_fixed_array(&ay, NUI_DBUS_TYPE_BYTE, &p, w * h * 4);
    D.dbus_message_iter_close_container(&st, &ay);
    D.dbus_message_iter_close_container(arr, &st);
}

static void append_variant_string(NuiDBusMessageIter* it, const char* s) {
    NuiDBusMessageIter v;
    D.dbus_message_iter_open_container(it, NUI_DBUS_TYPE_VARIANT, "s", &v);
    D.dbus_message_iter_append_basic(&v, NUI_DBUS_TYPE_STRING, &s);
    D.dbus_message_iter_close_container(it, &v);
}

// Appends property name as a variant. Returns 0 for an unknown name.
static int append_prop(NuiDBusMessageIter* it, struct NuiSniItem* item, const char* name) {
    NuiDBusMessageIter v, arr;
    if (!strcmp(name, "Category")) append_variant_string(it, "ApplicationStatus");
    else if (!strcmp(name, "Id")) append_variant_string(it, item->app_id);
    else if (!strcmp(name, "Title")) append_variant_string(it, item_title(item));
    else if (!strcmp(name, "Status")) append_variant_string(it, "Active");
    else if (!strcmp(name, "IconThemePath") || !strcmp(name, "IconName") || !strcmp(name, "OverlayIconName") ||
             !strcmp(name, "AttentionIconName") || !strcmp(name, "AttentionMovieName"))
        append_variant_string(it, "");
    else if (!strcmp(name, "WindowId")) {
        int32_t wid = (int32_t)item->owner->win;
        D.dbus_message_iter_open_container(it, NUI_DBUS_TYPE_VARIANT, "i", &v);
        D.dbus_message_iter_append_basic(&v, NUI_DBUS_TYPE_INT32, &wid);
        D.dbus_message_iter_close_container(it, &v);
    } else if (!strcmp(name, "ItemIsMenu")) {
        nui_dbus_bool_t no = 0;
        D.dbus_message_iter_open_container(it, NUI_DBUS_TYPE_VARIANT, "b", &v);
        D.dbus_message_iter_append_basic(&v, NUI_DBUS_TYPE_BOOLEAN, &no);
        D.dbus_message_iter_close_container(it, &v);
    } else if (!strcmp(name, "IconPixmap") || !strcmp(name, "OverlayIconPixmap") || !strcmp(name, "AttentionIconPixmap")) {
        D.dbus_message_iter_open_container(it, NUI_DBUS_TYPE_VARIANT, "a(iiay)", &v);
        D.dbus_message_iter_open_container(&v, NUI_DBUS_TYPE_ARRAY, "(iiay)", &arr);
        if (!strcmp(name, "IconPixmap")) append_pixmaps(&arr, item->argb, item->icon_w, item->icon_h);
        D.dbus_message_iter_close_container(&v, &arr);
        D.dbus_message_iter_close_container(it, &v);
    } else if (!strcmp(name, "ToolTip")) {
        // (icon name, icon pixmaps, title, description)
        NuiDBusMessageIter st;
        const char* empty = "";
        const char* title = item->tooltip;
        D.dbus_message_iter_open_container(it, NUI_DBUS_TYPE_VARIANT, "(sa(iiay)ss)", &v);
        D.dbus_message_iter_open_container(&v, NUI_DBUS_TYPE_STRUCT, NULL, &st);
        D.dbus_message_iter_append_basic(&st, NUI_DBUS_TYPE_STRING, &empty);
        D.dbus_message_iter_open_container(&st, NUI_DBUS_TYPE_ARRAY, "(iiay)", &arr);
        D.dbus_message_iter_close_container(&st, &arr);
        D.dbus_message_iter_append_basic(&st, NUI_DBUS_TYPE_STRING, &title);
        D.dbus_message_iter_append_basic(&st, NUI_DBUS_TYPE_STRING, &empty);
        D.dbus_message_iter_close_container(&v, &st);
        D.dbus_message_iter_close_container(it, &v);
    } else if (!strcmp(name, "Menu") && item->menu_n > 0) {
        const char* path = MENU_PATH;
        D.dbus_message_iter_open_container(it, NUI_DBUS_TYPE_VARIANT, "o", &v);
        D.dbus_message_iter_append_basic(&v, NUI_DBUS_TYPE_OBJECT_PATH, &path);
        D.dbus_message_iter_close_container(it, &v);
    } else {
        return 0;
    }
    return 1;
}

// %s: the Menu property, when there is one.
static const char introspect_xml[] =
    "<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\"\n"
    " \"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">\n"
    "<node>\n"
    " <interface name=\"" SNI_IFACE "\">\n"
    "  <property name=\"Category\" type=\"s\" access=\"read\"/>\n"
    "  <property name=\"Id\" type=\"s\" access=\"read\"/>\n"
    "  <property name=\"Title\" type=\"s\" access=\"read\"/>\n"
    "  <property name=\"Status\" type=\"s\" access=\"read\"/>\n"
    "  <property name=\"WindowId\" type=\"i\" access=\"read\"/>\n"
    "  <property name=\"IconThemePath\" type=\"s\" access=\"read\"/>\n"
    "  <property name=\"IconName\" type=\"s\" access=\"read\"/>\n"
    "  <property name=\"IconPixmap\" type=\"a(iiay)\" access=\"read\"/>\n"
    "  <property name=\"OverlayIconName\" type=\"s\" access=\"read\"/>\n"
    "  <property name=\"OverlayIconPixmap\" type=\"a(iiay)\" access=\"read\"/>\n"
    "  <property name=\"AttentionIconName\" type=\"s\" access=\"read\"/>\n"
    "  <property name=\"AttentionIconPixmap\" type=\"a(iiay)\" access=\"read\"/>\n"
    "  <property name=\"AttentionMovieName\" type=\"s\" access=\"read\"/>\n"
    "  <property name=\"ToolTip\" type=\"(sa(iiay)ss)\" access=\"read\"/>\n"
    "  <property name=\"ItemIsMenu\" type=\"b\" access=\"read\"/>\n%s"
    "  <method name=\"ContextMenu\"><arg name=\"x\" type=\"i\" direction=\"in\"/><arg name=\"y\" type=\"i\" direction=\"in\"/></method>\n"
    "  <method name=\"Activate\"><arg name=\"x\" type=\"i\" direction=\"in\"/><arg name=\"y\" type=\"i\" direction=\"in\"/></method>\n"
    "  <method name=\"SecondaryActivate\"><arg name=\"x\" type=\"i\" direction=\"in\"/><arg name=\"y\" type=\"i\" direction=\"in\"/></method>\n"
    "  <method name=\"Scroll\"><arg name=\"delta\" type=\"i\" direction=\"in\"/><arg name=\"orientation\" type=\"s\" direction=\"in\"/></method>\n"
    "  <signal name=\"NewTitle\"/>\n"
    "  <signal name=\"NewIcon\"/>\n"
    "  <signal name=\"NewAttentionIcon\"/>\n"
    "  <signal name=\"NewOverlayIcon\"/>\n"
    "  <signal name=\"NewToolTip\"/>\n"
    "  <signal name=\"NewStatus\"><arg name=\"status\" type=\"s\"/></signal>\n"
    " </interface>\n"
    " <interface name=\"" PROPS_IFACE "\">\n"
    "  <method name=\"Get\"><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"v\" direction=\"out\"/></method>\n"
    "  <method name=\"GetAll\"><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"out\"/></method>\n"
    "  <method name=\"Set\"><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"v\" direction=\"in\"/></method>\n"
    " </interface>\n"
    " <interface name=\"" INTRO_IFACE "\">\n"
    "  <method name=\"Introspect\"><arg type=\"s\" direction=\"out\"/></method>\n"
    " </interface>\n"
    "</node>\n";

/* ---- messages ------------------------------------------------------------- */

// Reads up to two leading string arguments (NULL when absent).
static void read_strings(DBusMessage* msg, const char** a, const char** b) {
    NuiDBusMessageIter it;
    *a = NULL;
    if (b) *b = NULL;
    if (!D.dbus_message_iter_init(msg, &it)) return;
    if (D.dbus_message_iter_get_arg_type(&it) != NUI_DBUS_TYPE_STRING) return;
    D.dbus_message_iter_get_basic(&it, (void*)a);
    if (!b || !D.dbus_message_iter_next(&it) || D.dbus_message_iter_get_arg_type(&it) != NUI_DBUS_TYPE_STRING) return;
    D.dbus_message_iter_get_basic(&it, (void*)b);
}

static void send_and_unref(DBusConnection* c, DBusMessage* m) {
    if (!m) return;
    D.dbus_connection_send(c, m, NULL);
    D.dbus_message_unref(m);
}

// Sends reply unless the caller asked for none.
static void send_reply(DBusConnection* c, DBusMessage* msg, DBusMessage* reply) {
    if (!D.dbus_message_get_no_reply(msg)) send_and_unref(c, reply);
    else if (reply) D.dbus_message_unref(reply);
}

static void push_tray_event(struct NuiSniItem* it, int action, int item) {
    NuiEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = NUI_EVT_TYPE_TRAY;
    ev.window = it->owner;
    ev.tray.id = it->id;
    ev.tray.action = action;
    ev.tray.item = item;
    nui__wsi_x11_push_event(ev);
}

static NuiDBusHandlerResult item_message(DBusConnection* c, DBusMessage* msg, void* data) {
    struct NuiSniItem* it = (struct NuiSniItem*)data;
    DBusMessage* reply = NULL;
    if (D.dbus_message_get_type(msg) != NUI_DBUS_MESSAGE_TYPE_METHOD_CALL) return NUI_DBUS_HANDLER_RESULT_NOT_YET_HANDLED;

    if (D.dbus_message_is_method_call(msg, SNI_IFACE, "Activate")) {
        uint64_t now = nui_wsi_get_ticks();
        int action = (it->last_activate && now - it->last_activate <= 400) ? NUI_EVT_TRAY_DOUBLE_CLICK : NUI_EVT_TRAY_CLICK;
        it->last_activate = action == NUI_EVT_TRAY_DOUBLE_CLICK ? 0 : now;
        push_tray_event(it, action, 0);
        reply = D.dbus_message_new_method_return(msg);
    } else if (D.dbus_message_is_method_call(msg, SNI_IFACE, "ContextMenu")) {
        if (it->menu_n > 0) it->context_menu = 1; // opened after the dispatch: the popup is modal
        else push_tray_event(it, NUI_EVT_TRAY_RIGHT_CLICK, 0);
        reply = D.dbus_message_new_method_return(msg);
    } else if (D.dbus_message_is_method_call(msg, SNI_IFACE, "SecondaryActivate") ||
               D.dbus_message_is_method_call(msg, SNI_IFACE, "Scroll")) {
        reply = D.dbus_message_new_method_return(msg);
    } else if (D.dbus_message_is_method_call(msg, PROPS_IFACE, "Get")) {
        const char *iface, *name;
        read_strings(msg, &iface, &name);
        if (!iface || !name) {
            reply = D.dbus_message_new_error(msg, "org.freedesktop.DBus.Error.InvalidArgs", "expected (ss)");
        } else if (strcmp(iface, SNI_IFACE) != 0 && iface[0]) {
            reply = D.dbus_message_new_error(msg, "org.freedesktop.DBus.Error.UnknownInterface", iface);
        } else {
            reply = D.dbus_message_new_method_return(msg);
            NuiDBusMessageIter out;
            D.dbus_message_iter_init_append(reply, &out);
            if (!append_prop(&out, it, name)) {
                D.dbus_message_unref(reply);
                reply = D.dbus_message_new_error(msg, "org.freedesktop.DBus.Error.UnknownProperty", name);
            }
        }
    } else if (D.dbus_message_is_method_call(msg, PROPS_IFACE, "GetAll")) {
        const char* iface;
        read_strings(msg, &iface, NULL);
        reply = D.dbus_message_new_method_return(msg);
        NuiDBusMessageIter out, dict, entry;
        D.dbus_message_iter_init_append(reply, &out);
        D.dbus_message_iter_open_container(&out, NUI_DBUS_TYPE_ARRAY, "{sv}", &dict);
        if (!iface || !iface[0] || !strcmp(iface, SNI_IFACE)) {
            for (size_t i = 0; i < sizeof(prop_names) / sizeof(prop_names[0]); i++) {
                const char* n = prop_names[i];
                if (!strcmp(n, "Menu") && it->menu_n <= 0) continue;
                D.dbus_message_iter_open_container(&dict, NUI_DBUS_TYPE_DICT_ENTRY, NULL, &entry);
                D.dbus_message_iter_append_basic(&entry, NUI_DBUS_TYPE_STRING, &n);
                append_prop(&entry, it, n);
                D.dbus_message_iter_close_container(&dict, &entry);
            }
        }
        D.dbus_message_iter_close_container(&out, &dict);
    } else if (D.dbus_message_is_method_call(msg, PROPS_IFACE, "Set")) {
        reply = D.dbus_message_new_error(msg, "org.freedesktop.DBus.Error.PropertyReadOnly", "read-only");
    } else if (D.dbus_message_is_method_call(msg, INTRO_IFACE, "Introspect")) {
        char buf[sizeof(introspect_xml) + 80];
        const char* xml = buf;
        snprintf(buf, sizeof(buf), introspect_xml, it->menu_n > 0 ? "  <property name=\"Menu\" type=\"o\" access=\"read\"/>\n" : "");
        reply = D.dbus_message_new_method_return(msg);
        NuiDBusMessageIter out;
        D.dbus_message_iter_init_append(reply, &out);
        D.dbus_message_iter_append_basic(&out, NUI_DBUS_TYPE_STRING, &xml);
    } else {
        return NUI_DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }
    send_reply(c, msg, reply);
    return NUI_DBUS_HANDLER_RESULT_HANDLED;
}

static DBusMessage* register_call(struct NuiSniItem* it) {
    DBusMessage* m = D.dbus_message_new_method_call(WATCHER_NAME, WATCHER_PATH, WATCHER_NAME, "RegisterStatusNotifierItem");
    if (!m) return NULL;
    NuiDBusMessageIter a;
    const char* name = it->name;
    D.dbus_message_iter_init_append(m, &a);
    D.dbus_message_iter_append_basic(&a, NUI_DBUS_TYPE_STRING, &name);
    return m;
}

// The watcher came back (panel restarted): register again, without waiting.
static NuiDBusHandlerResult item_filter(DBusConnection* c, DBusMessage* msg, void* data) {
    struct NuiSniItem* it = (struct NuiSniItem*)data;
    if (D.dbus_message_is_signal(msg, "org.freedesktop.DBus", "NameOwnerChanged")) {
        NuiDBusMessageIter i;
        const char *name = NULL, *old_owner = NULL, *new_owner = NULL;
        if (D.dbus_message_iter_init(msg, &i) && D.dbus_message_iter_get_arg_type(&i) == NUI_DBUS_TYPE_STRING) {
            D.dbus_message_iter_get_basic(&i, &name);
            if (D.dbus_message_iter_next(&i) && D.dbus_message_iter_get_arg_type(&i) == NUI_DBUS_TYPE_STRING) {
                D.dbus_message_iter_get_basic(&i, &old_owner);
                if (D.dbus_message_iter_next(&i) && D.dbus_message_iter_get_arg_type(&i) == NUI_DBUS_TYPE_STRING)
                    D.dbus_message_iter_get_basic(&i, &new_owner);
            }
        }
        if (name && new_owner && new_owner[0] && !strcmp(name, WATCHER_NAME)) send_and_unref(c, register_call(it));
    }
    return NUI_DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

static void emit_signal(struct NuiSniItem* it, const char* member) {
    if (!it->connected) return;
    send_and_unref(it->conn, D.dbus_message_new_signal(SNI_PATH, SNI_IFACE, member));
    D.dbus_connection_flush(it->conn);
}

/* ---- menu (com.canonical.dbusmenu) ------------------------------------------ *
 * The panel draws the menu: it reads the layout with GetLayout and sends
 * Event(id, "clicked"). The layout is flat: item 0 is the root and its
 * children are the items of nui_wsi_set_tray_menu.
 *
 * D-Bus ids are ours, not NuiMenuItem.id (which may repeat or be 0). An item
 * keeps its id over an update when position, application id, kind and check
 * mark are the same; otherwise it gets one never used before. So a click
 * that crosses an update on the bus is either for the same item or an error,
 * never for whatever took its place; and panels built on Qt, which do not
 * re-read toggle-type of an id they know, see check marks change. */

static const char* const menu_prop_names[] = {
    "type", "label", "enabled", "visible", "toggle-type", "toggle-state", "children-display"
};
#define MENU_PROPS ((int)(sizeof(menu_prop_names) / sizeof(menu_prop_names[0])))

static int menu_is_sep(const NuiMenuItem* m) { return !m->label || !m->label[0]; }

// Index of the item with D-Bus id id; -1 = the root, -2 = none.
static int menu_find(const struct NuiSniItem* it, int32_t id) {
    if (id == 0) return -1;
    for (int i = 0; i < it->menu_n; i++) if (it->menu_ids[i] == id) return i;
    return -2;
}

static void append_variant_bool(NuiDBusMessageIter* it, int on) {
    NuiDBusMessageIter v;
    nui_dbus_bool_t b = on ? 1 : 0;
    D.dbus_message_iter_open_container(it, NUI_DBUS_TYPE_VARIANT, "b", &v);
    D.dbus_message_iter_append_basic(&v, NUI_DBUS_TYPE_BOOLEAN, &b);
    D.dbus_message_iter_close_container(it, &v);
}

static void append_variant_int(NuiDBusMessageIter* it, int type, const char* sig, int32_t n) {
    NuiDBusMessageIter v;
    D.dbus_message_iter_open_container(it, NUI_DBUS_TYPE_VARIANT, sig, &v);
    D.dbus_message_iter_append_basic(&v, type, &n);
    D.dbus_message_iter_close_container(it, &v);
}

// Length of the valid UTF-8 sequence at s (as D-Bus wants it), 0 if invalid.
static int utf8_len(const unsigned char* s) {
    if (s[0] < 0x80) return 1;
    int n = s[0] >= 0xC2 && s[0] < 0xE0 ? 2 : (s[0] & 0xF0) == 0xE0 ? 3 : s[0] >= 0xF0 && s[0] <= 0xF4 ? 4 : 0;
    for (int i = 1; i < n; i++) if ((s[i] & 0xC0) != 0x80) return 0;
    if ((s[0] == 0xE0 && s[1] < 0xA0) || (s[0] == 0xED && s[1] > 0x9F) ||
        (s[0] == 0xF0 && s[1] < 0x90) || (s[0] == 0xF4 && s[1] > 0x8F)) return 0;
    return n;
}

// Label for the bus: "_" doubled (a single one marks the access key) and
// invalid UTF-8 as '?' (libdbus aborts the process on it).
static void append_label(NuiDBusMessageIter* it, const char* label) {
    char* out = (char*)malloc(strlen(label) * 2 + 1);
    char* o = out;
    if (!out) { append_variant_string(it, "?"); return; }
    for (const unsigned char* s = (const unsigned char*)label; *s;) {
        int n = utf8_len(s);
        if (!n) { *o++ = '?'; s++; continue; }
        if (*s == '_') *o++ = '_';
        while (n--) *o++ = (char)*s++;
    }
    *o = 0;
    append_variant_string(it, out);
    free(out);
}

// Property name of item i (-1 = root). Appends its value as a variant when
// out is not NULL. Returns 0 for an unknown name, 1 when the value is the
// protocol's default (left out of layouts), 2 otherwise.
static int menu_prop(const struct NuiSniItem* it, int i, const char* name, NuiDBusMessageIter* out) {
    const NuiMenuItem* m = i >= 0 ? &it->menu[i] : NULL;
    int sep = m && menu_is_sep(m);
    int checked = m && !sep && (m->flags & NUI_WSI_MENU_CHECKED);
    int off = m && !sep && (m->flags & NUI_WSI_MENU_DISABLED);
    if (!strcmp(name, "type")) {
        if (out) append_variant_string(out, sep ? "separator" : "standard");
        return sep ? 2 : 1;
    }
    if (!strcmp(name, "label")) {
        if (out) append_label(out, m && !sep ? m->label : "");
        return m && !sep ? 2 : 1;
    }
    if (!strcmp(name, "enabled")) {
        if (out) append_variant_bool(out, !off);
        return off ? 2 : 1;
    }
    if (!strcmp(name, "visible")) {
        if (out) append_variant_bool(out, 1);
        return 1;
    }
    if (!strcmp(name, "toggle-type")) {
        if (out) append_variant_string(out, checked ? "checkmark" : "");
        return checked ? 2 : 1;
    }
    if (!strcmp(name, "toggle-state")) {
        if (out) append_variant_int(out, NUI_DBUS_TYPE_INT32, "i", checked ? 1 : -1);
        return checked ? 2 : 1;
    }
    if (!strcmp(name, "children-display")) {
        int submenu = !m && it->menu_n > 0;
        if (out) append_variant_string(out, submenu ? "submenu" : "");
        return submenu ? 2 : 1;
    }
    return 0;
}

// Reads an array of strings at *names (a copy of the iterator); 1 if name is
// in it, or if it is empty (= all properties).
static int name_wanted(const NuiDBusMessageIter* names, const char* name) {
    NuiDBusMessageIter arr = *names, s;
    if (D.dbus_message_iter_get_arg_type(&arr) != NUI_DBUS_TYPE_ARRAY) return 1;
    D.dbus_message_iter_recurse(&arr, &s);
    if (D.dbus_message_iter_get_arg_type(&s) != NUI_DBUS_TYPE_STRING) return 1;
    do {
        const char* n = NULL;
        D.dbus_message_iter_get_basic(&s, &n);
        if (n && !strcmp(n, name)) return 1;
    } while (D.dbus_message_iter_next(&s) && D.dbus_message_iter_get_arg_type(&s) == NUI_DBUS_TYPE_STRING);
    return 0;
}

// Appends the a{sv} of the non-default properties of item i. names: the
// request's propertyNames iterator, or NULL for all.
static void append_menu_props(const struct NuiSniItem* it, int i, const NuiDBusMessageIter* names, NuiDBusMessageIter* out) {
    NuiDBusMessageIter dict, entry;
    D.dbus_message_iter_open_container(out, NUI_DBUS_TYPE_ARRAY, "{sv}", &dict);
    for (int p = 0; p < MENU_PROPS; p++) {
        const char* n = menu_prop_names[p];
        if (menu_prop(it, i, n, NULL) != 2 || (names && !name_wanted(names, n))) continue;
        D.dbus_message_iter_open_container(&dict, NUI_DBUS_TYPE_DICT_ENTRY, NULL, &entry);
        D.dbus_message_iter_append_basic(&entry, NUI_DBUS_TYPE_STRING, &n);
        menu_prop(it, i, n, &entry);
        D.dbus_message_iter_close_container(&dict, &entry);
    }
    D.dbus_message_iter_close_container(out, &dict);
}

// Appends the (ia{sv}) of item i.
static void append_menu_item(const struct NuiSniItem* it, int i, const NuiDBusMessageIter* names, NuiDBusMessageIter* arr) {
    NuiDBusMessageIter st;
    D.dbus_message_iter_open_container(arr, NUI_DBUS_TYPE_STRUCT, NULL, &st);
    D.dbus_message_iter_append_basic(&st, NUI_DBUS_TYPE_INT32, &it->menu_ids[i]);
    append_menu_props(it, i, names, &st);
    D.dbus_message_iter_close_container(arr, &st);
}

// Appends the (ia{sv}av) of item i (-1 = root), with children if deep.
static void append_layout(const struct NuiSniItem* it, int i, int deep, const NuiDBusMessageIter* names, NuiDBusMessageIter* out) {
    NuiDBusMessageIter st, kids, v;
    int32_t id = i < 0 ? 0 : it->menu_ids[i];
    D.dbus_message_iter_open_container(out, NUI_DBUS_TYPE_STRUCT, NULL, &st);
    D.dbus_message_iter_append_basic(&st, NUI_DBUS_TYPE_INT32, &id);
    append_menu_props(it, i, names, &st);
    D.dbus_message_iter_open_container(&st, NUI_DBUS_TYPE_ARRAY, "v", &kids);
    for (int k = 0; i < 0 && deep && k < it->menu_n; k++) {
        D.dbus_message_iter_open_container(&kids, NUI_DBUS_TYPE_VARIANT, "(ia{sv}av)", &v);
        append_layout(it, k, 0, names, &v);
        D.dbus_message_iter_close_container(&kids, &v);
    }
    D.dbus_message_iter_close_container(&st, &kids);
    D.dbus_message_iter_close_container(out, &st);
}

static const char* const menu_iface_props[] = { "Version", "Status", "TextDirection", "IconThemePath" };

static int append_menu_iface_prop(NuiDBusMessageIter* out, const char* name) {
    if (!strcmp(name, "Version")) append_variant_int(out, NUI_DBUS_TYPE_UINT32, "u", 3);
    else if (!strcmp(name, "Status")) append_variant_string(out, "normal");
    else if (!strcmp(name, "TextDirection")) append_variant_string(out, "ltr");
    else if (!strcmp(name, "IconThemePath")) {
        NuiDBusMessageIter v, arr;
        D.dbus_message_iter_open_container(out, NUI_DBUS_TYPE_VARIANT, "as", &v);
        D.dbus_message_iter_open_container(&v, NUI_DBUS_TYPE_ARRAY, "s", &arr);
        D.dbus_message_iter_close_container(&v, &arr);
        D.dbus_message_iter_close_container(out, &v);
    } else return 0;
    return 1;
}

// Reads the (is...) at *a: an Event's id and event name. "clicked" on an
// enabled item becomes a tray event; "opened", "closed" and "hovered" are
// accepted and ignored. Returns 0 if there is no such item (*id is set).
static int menu_event(struct NuiSniItem* it, NuiDBusMessageIter* a, int32_t* id) {
    const char* name = NULL;
    *id = -1;
    if (D.dbus_message_iter_get_arg_type(a) != NUI_DBUS_TYPE_INT32) return 0;
    D.dbus_message_iter_get_basic(a, id);
    if (D.dbus_message_iter_next(a) && D.dbus_message_iter_get_arg_type(a) == NUI_DBUS_TYPE_STRING)
        D.dbus_message_iter_get_basic(a, &name);
    int i = menu_find(it, *id);
    if (i == -2) return 0;
    if (i >= 0 && name && !strcmp(name, "clicked") && !menu_is_sep(&it->menu[i]) &&
        !(it->menu[i].flags & NUI_WSI_MENU_DISABLED))
        push_tray_event(it, NUI_EVT_TRAY_MENU, it->menu[i].id);
    return 1;
}

static const char menu_introspect_xml[] =
    "<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\"\n"
    " \"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">\n"
    "<node>\n"
    " <interface name=\"" MENU_IFACE "\">\n"
    "  <property name=\"Version\" type=\"u\" access=\"read\"/>\n"
    "  <property name=\"Status\" type=\"s\" access=\"read\"/>\n"
    "  <property name=\"TextDirection\" type=\"s\" access=\"read\"/>\n"
    "  <property name=\"IconThemePath\" type=\"as\" access=\"read\"/>\n"
    "  <method name=\"GetLayout\"><arg name=\"parentId\" type=\"i\" direction=\"in\"/><arg name=\"recursionDepth\" type=\"i\" direction=\"in\"/>"
    "<arg name=\"propertyNames\" type=\"as\" direction=\"in\"/><arg name=\"revision\" type=\"u\" direction=\"out\"/>"
    "<arg name=\"layout\" type=\"(ia{sv}av)\" direction=\"out\"/></method>\n"
    "  <method name=\"GetGroupProperties\"><arg name=\"ids\" type=\"ai\" direction=\"in\"/><arg name=\"propertyNames\" type=\"as\" direction=\"in\"/>"
    "<arg name=\"properties\" type=\"a(ia{sv})\" direction=\"out\"/></method>\n"
    "  <method name=\"GetProperty\"><arg name=\"id\" type=\"i\" direction=\"in\"/><arg name=\"name\" type=\"s\" direction=\"in\"/>"
    "<arg name=\"value\" type=\"v\" direction=\"out\"/></method>\n"
    "  <method name=\"Event\"><arg name=\"id\" type=\"i\" direction=\"in\"/><arg name=\"eventId\" type=\"s\" direction=\"in\"/>"
    "<arg name=\"data\" type=\"v\" direction=\"in\"/><arg name=\"timestamp\" type=\"u\" direction=\"in\"/></method>\n"
    "  <method name=\"EventGroup\"><arg name=\"events\" type=\"a(isvu)\" direction=\"in\"/><arg name=\"idErrors\" type=\"ai\" direction=\"out\"/></method>\n"
    "  <method name=\"AboutToShow\"><arg name=\"id\" type=\"i\" direction=\"in\"/><arg name=\"needUpdate\" type=\"b\" direction=\"out\"/></method>\n"
    "  <method name=\"AboutToShowGroup\"><arg name=\"ids\" type=\"ai\" direction=\"in\"/><arg name=\"updatesNeeded\" type=\"ai\" direction=\"out\"/>"
    "<arg name=\"idErrors\" type=\"ai\" direction=\"out\"/></method>\n"
    "  <signal name=\"ItemsPropertiesUpdated\"><arg name=\"updatedProps\" type=\"a(ia{sv})\"/><arg name=\"removedProps\" type=\"a(ias)\"/></signal>\n"
    "  <signal name=\"LayoutUpdated\"><arg name=\"revision\" type=\"u\"/><arg name=\"parent\" type=\"i\"/></signal>\n"
    "  <signal name=\"ItemActivationRequested\"><arg name=\"id\" type=\"i\"/><arg name=\"timestamp\" type=\"u\"/></signal>\n"
    " </interface>\n"
    " <interface name=\"" PROPS_IFACE "\">\n"
    "  <method name=\"Get\"><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"v\" direction=\"out\"/></method>\n"
    "  <method name=\"GetAll\"><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"out\"/></method>\n"
    "  <method name=\"Set\"><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"v\" direction=\"in\"/></method>\n"
    " </interface>\n"
    " <interface name=\"" INTRO_IFACE "\">\n"
    "  <method name=\"Introspect\"><arg type=\"s\" direction=\"out\"/></method>\n"
    " </interface>\n"
    "</node>\n";

#define ERR_ARGS "org.freedesktop.DBus.Error.InvalidArgs"
#define ERR_NO_ITEM "no menu item with that id"

static NuiDBusHandlerResult menu_message(DBusConnection* c, DBusMessage* msg, void* data) {
    struct NuiSniItem* it = (struct NuiSniItem*)data;
    DBusMessage* reply = NULL;
    NuiDBusMessageIter a, out, arr, sub;
    int32_t id = 0;
    if (D.dbus_message_get_type(msg) != NUI_DBUS_MESSAGE_TYPE_METHOD_CALL) return NUI_DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    int has_args = D.dbus_message_iter_init(msg, &a);
    int first = has_args ? D.dbus_message_iter_get_arg_type(&a) : NUI_DBUS_TYPE_INVALID;

    if (D.dbus_message_is_method_call(msg, MENU_IFACE, "GetLayout")) {
        int32_t depth = -1;
        int ok = first == NUI_DBUS_TYPE_INT32;
        if (ok) {
            D.dbus_message_iter_get_basic(&a, &id);
            ok = D.dbus_message_iter_next(&a) && D.dbus_message_iter_get_arg_type(&a) == NUI_DBUS_TYPE_INT32;
        }
        if (ok) {
            D.dbus_message_iter_get_basic(&a, &depth);
            ok = D.dbus_message_iter_next(&a) && D.dbus_message_iter_get_arg_type(&a) == NUI_DBUS_TYPE_ARRAY;
        }
        int i = menu_find(it, id);
        if (!ok) reply = D.dbus_message_new_error(msg, ERR_ARGS, "expected (iias)");
        else if (i == -2) reply = D.dbus_message_new_error(msg, ERR_ARGS, ERR_NO_ITEM);
        else {
            reply = D.dbus_message_new_method_return(msg);
            D.dbus_message_iter_init_append(reply, &out);
            D.dbus_message_iter_append_basic(&out, NUI_DBUS_TYPE_UINT32, &it->menu_revision);
            append_layout(it, i, depth != 0, &a, &out);
        }
    } else if (D.dbus_message_is_method_call(msg, MENU_IFACE, "GetGroupProperties")) {
        if (first != NUI_DBUS_TYPE_ARRAY) {
            reply = D.dbus_message_new_error(msg, ERR_ARGS, "expected (aias)");
        } else {
            D.dbus_message_iter_recurse(&a, &sub);
            NuiDBusMessageIter* names = D.dbus_message_iter_next(&a) ? &a : NULL;
            reply = D.dbus_message_new_method_return(msg);
            D.dbus_message_iter_init_append(reply, &out);
            D.dbus_message_iter_open_container(&out, NUI_DBUS_TYPE_ARRAY, "(ia{sv})", &arr);
            if (D.dbus_message_iter_get_arg_type(&sub) != NUI_DBUS_TYPE_INT32) { // empty: all
                for (int i = 0; i < it->menu_n; i++) append_menu_item(it, i, names, &arr);
            } else {
                do {
                    D.dbus_message_iter_get_basic(&sub, &id);
                    int i = menu_find(it, id);
                    if (i >= 0) append_menu_item(it, i, names, &arr);
                } while (D.dbus_message_iter_next(&sub));
            }
            D.dbus_message_iter_close_container(&out, &arr);
        }
    } else if (D.dbus_message_is_method_call(msg, MENU_IFACE, "GetProperty")) {
        const char* name = NULL;
        if (first == NUI_DBUS_TYPE_INT32) {
            D.dbus_message_iter_get_basic(&a, &id);
            if (D.dbus_message_iter_next(&a) && D.dbus_message_iter_get_arg_type(&a) == NUI_DBUS_TYPE_STRING)
                D.dbus_message_iter_get_basic(&a, &name);
        }
        int i = menu_find(it, id);
        if (!name) reply = D.dbus_message_new_error(msg, ERR_ARGS, "expected (is)");
        else if (i == -2) reply = D.dbus_message_new_error(msg, ERR_ARGS, ERR_NO_ITEM);
        else if (!menu_prop(it, i, name, NULL)) reply = D.dbus_message_new_error(msg, "org.freedesktop.DBus.Error.UnknownProperty", name);
        else {
            reply = D.dbus_message_new_method_return(msg);
            D.dbus_message_iter_init_append(reply, &out);
            menu_prop(it, i, name, &out);
        }
    } else if (D.dbus_message_is_method_call(msg, MENU_IFACE, "Event")) {
        if (menu_event(it, &a, &id)) reply = D.dbus_message_new_method_return(msg);
        else reply = D.dbus_message_new_error(msg, ERR_ARGS, ERR_NO_ITEM);
    } else if (D.dbus_message_is_method_call(msg, MENU_IFACE, "EventGroup")) {
        reply = D.dbus_message_new_method_return(msg);
        D.dbus_message_iter_init_append(reply, &out);
        D.dbus_message_iter_open_container(&out, NUI_DBUS_TYPE_ARRAY, "i", &arr);
        if (first == NUI_DBUS_TYPE_ARRAY) {
            D.dbus_message_iter_recurse(&a, &sub);
            while (D.dbus_message_iter_get_arg_type(&sub) == NUI_DBUS_TYPE_STRUCT) {
                NuiDBusMessageIter st;
                D.dbus_message_iter_recurse(&sub, &st);
                if (!menu_event(it, &st, &id)) D.dbus_message_iter_append_basic(&arr, NUI_DBUS_TYPE_INT32, &id);
                D.dbus_message_iter_next(&sub);
            }
        }
        D.dbus_message_iter_close_container(&out, &arr);
    } else if (D.dbus_message_is_method_call(msg, MENU_IFACE, "AboutToShow")) {
        // The layout is always up to date: nothing to refresh.
        if (first == NUI_DBUS_TYPE_INT32) D.dbus_message_iter_get_basic(&a, &id);
        if (menu_find(it, id) == -2) {
            reply = D.dbus_message_new_error(msg, ERR_ARGS, ERR_NO_ITEM);
        } else {
            nui_dbus_bool_t no = 0;
            reply = D.dbus_message_new_method_return(msg);
            D.dbus_message_iter_init_append(reply, &out);
            D.dbus_message_iter_append_basic(&out, NUI_DBUS_TYPE_BOOLEAN, &no);
        }
    } else if (D.dbus_message_is_method_call(msg, MENU_IFACE, "AboutToShowGroup")) {
        reply = D.dbus_message_new_method_return(msg);
        D.dbus_message_iter_init_append(reply, &out);
        D.dbus_message_iter_open_container(&out, NUI_DBUS_TYPE_ARRAY, "i", &arr);
        D.dbus_message_iter_close_container(&out, &arr);
        D.dbus_message_iter_open_container(&out, NUI_DBUS_TYPE_ARRAY, "i", &arr);
        if (first == NUI_DBUS_TYPE_ARRAY) {
            D.dbus_message_iter_recurse(&a, &sub);
            while (D.dbus_message_iter_get_arg_type(&sub) == NUI_DBUS_TYPE_INT32) {
                D.dbus_message_iter_get_basic(&sub, &id);
                if (menu_find(it, id) == -2) D.dbus_message_iter_append_basic(&arr, NUI_DBUS_TYPE_INT32, &id);
                D.dbus_message_iter_next(&sub);
            }
        }
        D.dbus_message_iter_close_container(&out, &arr);
    } else if (D.dbus_message_is_method_call(msg, PROPS_IFACE, "Get")) {
        const char *iface, *name;
        read_strings(msg, &iface, &name);
        if (!iface || !name) {
            reply = D.dbus_message_new_error(msg, ERR_ARGS, "expected (ss)");
        } else {
            reply = D.dbus_message_new_method_return(msg);
            D.dbus_message_iter_init_append(reply, &out);
            if (!append_menu_iface_prop(&out, name)) {
                D.dbus_message_unref(reply);
                reply = D.dbus_message_new_error(msg, "org.freedesktop.DBus.Error.UnknownProperty", name);
            }
        }
    } else if (D.dbus_message_is_method_call(msg, PROPS_IFACE, "GetAll")) {
        const char* iface;
        read_strings(msg, &iface, NULL);
        reply = D.dbus_message_new_method_return(msg);
        D.dbus_message_iter_init_append(reply, &out);
        D.dbus_message_iter_open_container(&out, NUI_DBUS_TYPE_ARRAY, "{sv}", &arr);
        for (size_t i = 0; (!iface || !iface[0] || !strcmp(iface, MENU_IFACE)) &&
                           i < sizeof(menu_iface_props) / sizeof(menu_iface_props[0]); i++) {
            D.dbus_message_iter_open_container(&arr, NUI_DBUS_TYPE_DICT_ENTRY, NULL, &sub);
            D.dbus_message_iter_append_basic(&sub, NUI_DBUS_TYPE_STRING, &menu_iface_props[i]);
            append_menu_iface_prop(&sub, menu_iface_props[i]);
            D.dbus_message_iter_close_container(&arr, &sub);
        }
        D.dbus_message_iter_close_container(&out, &arr);
    } else if (D.dbus_message_is_method_call(msg, PROPS_IFACE, "Set")) {
        reply = D.dbus_message_new_error(msg, "org.freedesktop.DBus.Error.PropertyReadOnly", "read-only");
    } else if (D.dbus_message_is_method_call(msg, INTRO_IFACE, "Introspect")) {
        const char* xml = menu_introspect_xml;
        reply = D.dbus_message_new_method_return(msg);
        D.dbus_message_iter_init_append(reply, &out);
        D.dbus_message_iter_append_basic(&out, NUI_DBUS_TYPE_STRING, &xml);
    } else {
        return NUI_DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }
    send_reply(c, msg, reply);
    return NUI_DBUS_HANDLER_RESULT_HANDLED;
}

// ItemsPropertiesUpdated for the items i with changed[i].
static void emit_props_updated(struct NuiSniItem* it, const unsigned char* changed) {
    DBusMessage* m = D.dbus_message_new_signal(MENU_PATH, MENU_IFACE, "ItemsPropertiesUpdated");
    if (!m) return;
    NuiDBusMessageIter out, arr, st, names;
    D.dbus_message_iter_init_append(m, &out);
    D.dbus_message_iter_open_container(&out, NUI_DBUS_TYPE_ARRAY, "(ia{sv})", &arr);
    for (int i = 0; i < it->menu_n; i++) if (changed[i]) append_menu_item(it, i, NULL, &arr);
    D.dbus_message_iter_close_container(&out, &arr);
    // Properties now at their default.
    D.dbus_message_iter_open_container(&out, NUI_DBUS_TYPE_ARRAY, "(ias)", &arr);
    for (int i = 0; i < it->menu_n; i++) {
        if (!changed[i]) continue;
        D.dbus_message_iter_open_container(&arr, NUI_DBUS_TYPE_STRUCT, NULL, &st);
        D.dbus_message_iter_append_basic(&st, NUI_DBUS_TYPE_INT32, &it->menu_ids[i]);
        D.dbus_message_iter_open_container(&st, NUI_DBUS_TYPE_ARRAY, "s", &names);
        for (int p = 0; p < MENU_PROPS; p++) {
            if (menu_prop(it, i, menu_prop_names[p], NULL) == 1)
                D.dbus_message_iter_append_basic(&names, NUI_DBUS_TYPE_STRING, &menu_prop_names[p]);
        }
        D.dbus_message_iter_close_container(&st, &names);
        D.dbus_message_iter_close_container(&arr, &st);
    }
    D.dbus_message_iter_close_container(&out, &arr);
    send_and_unref(it->conn, m);
}

static void emit_layout_updated(struct NuiSniItem* it) {
    DBusMessage* m = D.dbus_message_new_signal(MENU_PATH, MENU_IFACE, "LayoutUpdated");
    if (!m) return;
    NuiDBusMessageIter out;
    int32_t root = 0;
    D.dbus_message_iter_init_append(m, &out);
    D.dbus_message_iter_append_basic(&out, NUI_DBUS_TYPE_UINT32, &it->menu_revision);
    D.dbus_message_iter_append_basic(&out, NUI_DBUS_TYPE_INT32, &root);
    send_and_unref(it->conn, m);
}

int nui__wsi_x11_sni_set_menu(NuiSniItem* it, const NuiMenuItem* items, int count) {
    if (!it) return 0;
    if (!it->menu_exported) {
        if (count <= 0) return 1;
        static const NuiDBusObjectPathVTable vtable = { NULL, menu_message, NULL, NULL, NULL, NULL };
        if (!D.dbus_connection_register_object_path(it->conn, MENU_PATH, &vtable, it)) return 0;
        it->menu_exported = 1;
    }
    int32_t* ids = NULL;
    unsigned char* changed = NULL;
    if (count > 0) {
        ids = (int32_t*)malloc((size_t)count * sizeof(int32_t));
        changed = (unsigned char*)calloc((size_t)count, 1);
        if (!ids || !changed) { free(ids); free(changed); return 0; }
    }
    int layout = count != it->menu_n, props = 0;
    for (int i = 0; i < count; i++) {
        const NuiMenuItem* o = i < it->menu_n ? &it->menu[i] : NULL;
        const NuiMenuItem* n = &items[i];
        if (o && o->id == n->id && menu_is_sep(o) == menu_is_sep(n) &&
            !((o->flags ^ n->flags) & NUI_WSI_MENU_CHECKED)) {
            ids[i] = it->menu_ids[i];
            if (strcmp(o->label, n->label) != 0 || ((o->flags ^ n->flags) & NUI_WSI_MENU_DISABLED)) changed[i] = 1, props = 1;
        } else {
            if (it->menu_next_id == INT32_MAX) it->menu_next_id = 0;
            ids[i] = ++it->menu_next_id;
            layout = 1;
        }
    }
    int had = it->menu_n > 0;
    free(it->menu_ids);
    it->menu_ids = ids;
    it->menu = items;
    it->menu_n = count;
    if (count <= 0) it->context_menu = 0;
    if (layout || props) {
        it->menu_revision++;
        if (it->connected) {
            if (props) emit_props_updated(it, changed);
            emit_layout_updated(it);
        }
    }
    free(changed);
    // "Menu" appears or goes: not in the spec, but KDE's items send it and
    // panels listen.
    if (had != (count > 0)) emit_signal(it, "NewMenu");
    if (it->connected) D.dbus_connection_flush(it->conn);
    return 1;
}

int nui__wsi_x11_sni_take_context_menu(NuiSniItem* it) {
    int asked = it && it->context_menu;
    if (asked) it->context_menu = 0;
    return asked;
}

/* ---- item ----------------------------------------------------------------- */

static void set_icon(struct NuiSniItem* it, NuiImage* icon) {
    free(it->argb);
    it->argb = NULL;
    it->icon_w = it->icon_h = 0;
    if (!icon || !icon->pixels || icon->w <= 0 || icon->h <= 0) return;
    size_t n = (size_t)icon->w * (size_t)icon->h;
    it->argb = (unsigned char*)malloc(n * 4);
    if (!it->argb) return;
    for (size_t i = 0; i < n; i++) {
        uint32_t p = icon->pixels[i]; // 0xAARRGGBB
        it->argb[i * 4 + 0] = (unsigned char)(p >> 24);
        it->argb[i * 4 + 1] = (unsigned char)(p >> 16);
        it->argb[i * 4 + 2] = (unsigned char)(p >> 8);
        it->argb[i * 4 + 3] = (unsigned char)p;
    }
    it->icon_w = icon->w;
    it->icon_h = icon->h;
}

static int set_tooltip(struct NuiSniItem* it, const char* utf8) {
    char* copy = strdup(utf8 ? utf8 : "");
    if (!copy) return 0;
    free(it->tooltip);
    it->tooltip = copy;
    return 1;
}

static void fill_app_id(char* out, size_t cap) {
    char exe[512];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    const char* base = "libnativegui";
    if (n > 0) {
        exe[n] = 0;
        const char* slash = strrchr(exe, '/');
        if (slash && slash[1]) base = slash + 1;
    }
    snprintf(out, cap, "%s", base);
}

// libdbus would autolaunch a bus (dbus-launch, an X11 helper) when none is
// configured: only connect when there is an address or the systemd-style
// $XDG_RUNTIME_DIR/bus socket.
static int session_bus_configured(void) {
    const char* addr = getenv("DBUS_SESSION_BUS_ADDRESS");
    if (addr && *addr) return 1;
    const char* rt = getenv("XDG_RUNTIME_DIR");
    if (!rt || !*rt) return 0;
    char path[512];
    snprintf(path, sizeof(path), "%s/bus", rt);
    struct stat st;
    return stat(path, &st) == 0 && S_ISSOCK(st.st_mode);
}

// org.kde.StatusNotifierWatcher.IsStatusNotifierHostRegistered; 1 when the
// watcher does not answer it (older watchers lack the property).
static int watcher_has_host(DBusConnection* c) {
    DBusMessage* m = D.dbus_message_new_method_call(WATCHER_NAME, WATCHER_PATH, PROPS_IFACE, "Get");
    if (!m) return 1;
    const char* iface = WATCHER_NAME;
    const char* prop = "IsStatusNotifierHostRegistered";
    NuiDBusMessageIter a;
    D.dbus_message_iter_init_append(m, &a);
    D.dbus_message_iter_append_basic(&a, NUI_DBUS_TYPE_STRING, &iface);
    D.dbus_message_iter_append_basic(&a, NUI_DBUS_TYPE_STRING, &prop);
    NuiDBusError err;
    D.dbus_error_init(&err);
    DBusMessage* r = D.dbus_connection_send_with_reply_and_block(c, m, 1000, &err);
    D.dbus_message_unref(m);
    int has = 1;
    if (r) {
        NuiDBusMessageIter i, v;
        if (D.dbus_message_iter_init(r, &i) && D.dbus_message_iter_get_arg_type(&i) == NUI_DBUS_TYPE_VARIANT) {
            D.dbus_message_iter_recurse(&i, &v);
            if (D.dbus_message_iter_get_arg_type(&v) == NUI_DBUS_TYPE_BOOLEAN) {
                nui_dbus_bool_t b = 1;
                D.dbus_message_iter_get_basic(&v, &b);
                has = b != 0;
            }
        }
        D.dbus_message_unref(r);
    }
    D.dbus_error_free(&err);
    return has;
}

static void close_conn(DBusConnection* c) {
    D.dbus_connection_close(c);
    D.dbus_connection_unref(c);
}

NuiSniItem* nui__wsi_x11_sni_create(NuiWindow* owner, int id, NuiImage* icon, const char* tooltip_utf8, int need_host) {
    if (!owner || !session_bus_configured() || !load_api()) return NULL;
    NuiDBusError err;
    D.dbus_error_init(&err);
    DBusConnection* c = D.dbus_bus_get_private(NUI_DBUS_BUS_SESSION, &err);
    if (D.dbus_error_is_set(&err)) D.dbus_error_free(&err);
    if (!c) return NULL;
    D.dbus_connection_set_exit_on_disconnect(c, 0);
    if (!D.dbus_bus_name_has_owner(c, WATCHER_NAME, &err)) {
        if (D.dbus_error_is_set(&err)) D.dbus_error_free(&err);
        close_conn(c);
        return NULL;
    }
    if (need_host && !watcher_has_host(c)) { close_conn(c); return NULL; }

    struct NuiSniItem* it = (struct NuiSniItem*)calloc(1, sizeof(*it));
    if (!it || !set_tooltip(it, tooltip_utf8)) { free(it); close_conn(c); return NULL; }
    it->owner = owner;
    it->id = id;
    it->conn = c;
    it->connected = 1;
    fill_app_id(it->app_id, sizeof(it->app_id));
    set_icon(it, icon);
    snprintf(it->name, sizeof(it->name), "org.kde.StatusNotifierItem-%d-%d", (int)getpid(), ++name_counter);

    static const NuiDBusObjectPathVTable vtable = { NULL, item_message, NULL, NULL, NULL, NULL };
    int ok = D.dbus_bus_request_name(c, it->name, NUI_DBUS_NAME_FLAG_DO_NOT_QUEUE, &err) == NUI_DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER;
    if (D.dbus_error_is_set(&err)) D.dbus_error_free(&err);
    ok = ok && D.dbus_connection_register_object_path(c, SNI_PATH, &vtable, it);
    ok = ok && D.dbus_connection_add_filter(c, item_filter, it, NULL);
    if (ok) {
        D.dbus_bus_add_match(c, "type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',"
                                "member='NameOwnerChanged',arg0='" WATCHER_NAME "'", &err);
        if (D.dbus_error_is_set(&err)) D.dbus_error_free(&err);
        DBusMessage* m = register_call(it);
        DBusMessage* r = m ? D.dbus_connection_send_with_reply_and_block(c, m, 2000, &err) : NULL;
        if (m) D.dbus_message_unref(m);
        if (D.dbus_error_is_set(&err)) D.dbus_error_free(&err);
        if (r) D.dbus_message_unref(r);
        ok = r != NULL;
    }
    if (!ok) {
        close_conn(c);
        free(it->argb);
        free(it->tooltip);
        free(it);
        return NULL;
    }
    it->next = items;
    items = it;
    nui__wsi_x11_add_source(sni_fds, sni_dispatch);
    return it;
}

void nui__wsi_x11_sni_set_icon(NuiSniItem* it, NuiImage* icon) {
    if (!it) return;
    set_icon(it, icon);
    emit_signal(it, "NewIcon");
}

void nui__wsi_x11_sni_set_tooltip(NuiSniItem* it, const char* tooltip_utf8) {
    if (!it || !tooltip_utf8 || !set_tooltip(it, tooltip_utf8)) return;
    emit_signal(it, "NewToolTip");
    emit_signal(it, "NewTitle");
}

void nui__wsi_x11_sni_destroy(NuiSniItem* it) {
    if (!it) return;
    for (struct NuiSniItem** p = &items; *p; p = &(*p)->next) {
        if (*p == it) { *p = it->next; break; }
    }
    // Closing the connection drops our bus name: the watcher unregisters
    // the item when it sees the name go.
    close_conn(it->conn);
    free(it->menu_ids);
    free(it->argb);
    free(it->tooltip);
    free(it);
}

#endif // !_WIN32
