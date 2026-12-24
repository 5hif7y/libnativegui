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
// org.freedesktop.DBus.Properties / Introspectable. There is no "Menu"
// (com.canonical.dbusmenu): the tray API has no menus; the application
// answers RIGHT_CLICK with nui_wsi_show_popup_menu, as on the other backends.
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
    "AttentionMovieName", "ToolTip", "ItemIsMenu"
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
    } else {
        return 0;
    }
    return 1;
}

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
    "  <property name=\"ItemIsMenu\" type=\"b\" access=\"read\"/>\n"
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

static void push_tray_event(struct NuiSniItem* it, int action) {
    NuiEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = NUI_EVT_TYPE_TRAY;
    ev.window = it->owner;
    ev.tray.id = it->id;
    ev.tray.action = action;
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
        push_tray_event(it, action);
        reply = D.dbus_message_new_method_return(msg);
    } else if (D.dbus_message_is_method_call(msg, SNI_IFACE, "ContextMenu")) {
        push_tray_event(it, NUI_EVT_TRAY_RIGHT_CLICK);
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
        const char* xml = introspect_xml;
        reply = D.dbus_message_new_method_return(msg);
        NuiDBusMessageIter out;
        D.dbus_message_iter_init_append(reply, &out);
        D.dbus_message_iter_append_basic(&out, NUI_DBUS_TYPE_STRING, &xml);
    } else {
        return NUI_DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }
    if (D.dbus_message_get_no_reply(msg)) {
        if (reply) D.dbus_message_unref(reply);
    } else {
        send_and_unref(c, reply);
    }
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
    free(it->argb);
    free(it->tooltip);
    free(it);
}

#endif // !_WIN32
