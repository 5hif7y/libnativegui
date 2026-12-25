// StatusNotifierItem tray icon (X11, nui_wsi_x11_sni.c) against a private
// D-Bus session bus. Starts its own dbus-daemon (--session, address on a
// pipe), checks that nui_wsi_create_tray_icon is NULL without a watcher (and
// without an XEmbed tray, as under Xvfb), then forks a minimal
// org.kde.StatusNotifierWatcher that also plays the host: it takes the
// registration, reads Id, Category, IconPixmap, ToolTip, GetAll and
// Introspect, calls Activate twice and ContextMenu (CLICK, DOUBLE_CLICK,
// RIGHT_CLICK in the event loop, which must wake for them: the D-Bus fd is
// in its select()), waits for NewIcon / NewToolTip after the icon and
// tooltip change, and for the item's name to go when it is destroyed.
// Then the menu (nui_wsi_set_tray_menu): none of it exists before one is
// set; the watcher reads Menu, GetLayout and the properties, sends Event /
// EventGroup "clicked" (the item's id must reach the application, but not
// for a disabled item, a separator or an id that is gone), calls
// ContextMenu (our popup, replaced here by a hook: it never opens), and
// follows three updates and the removal through the signals.
// libdbus is opened at run time (src/nui_dbus_dl.h), as the library does.
// SKIP (exit 0) on Win32, without libdbus-1.so.3 or without dbus-daemon.
// Needs an X display (run it inside Xvfb); maps no window.
#ifdef _WIN32
#include <stdio.h>
int main(void) {
    printf("SKIP: StatusNotifierItem is the X11 tray backend\n");
    return 0;
}
#else
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include "nui.h"
#include "nui_internal.h"
#include "nui_dbus_dl.h"

static int fails = 0, checks = 0;
static const char* who = "parent";
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL [%s] ", who); printf(__VA_ARGS__); printf("\n"); } \
                              else { printf("ok   [%s] ", who); printf(__VA_ARGS__); printf("\n"); } fflush(stdout); } while (0)

static NuiDbusApi D;
#define MENU_IFACE "com.canonical.dbusmenu"

static uint64_t ticks(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
}

/* ---- private bus --------------------------------------------------------- */

static pid_t bus_pid = -1;

static int start_bus(const char* daemon) {
    int p[2];
    if (pipe(p) != 0) return 0;
    bus_pid = fork();
    if (bus_pid < 0) return 0;
    if (bus_pid == 0) {
        close(p[0]);
        char arg[64];
        snprintf(arg, sizeof(arg), "--print-address=%d", p[1]);
        int dn = open("/dev/null", O_RDWR);
        if (dn >= 0) { dup2(dn, 0); dup2(dn, 1); dup2(dn, 2); }
        execl(daemon, daemon, "--session", "--nofork", "--nopidfile", arg, (char*)NULL);
        _exit(127);
    }
    close(p[1]);
    char addr[512];
    size_t len = 0;
    uint64_t deadline = ticks() + 10000;
    while (len < sizeof(addr) - 1) {
        uint64_t now = ticks();
        if (now >= deadline) break;
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(p[0], &fds);
        struct timeval tv = { 0, 100000 };
        if (select(p[0] + 1, &fds, NULL, NULL, &tv) <= 0) continue;
        ssize_t n = read(p[0], addr + len, sizeof(addr) - 1 - len);
        if (n <= 0) break;
        len += (size_t)n;
        if (memchr(addr, '\n', len)) break;
    }
    close(p[0]);
    addr[len] = 0;
    char* nl = strchr(addr, '\n');
    if (!nl || nl == addr) return 0;
    *nl = 0;
    setenv("DBUS_SESSION_BUS_ADDRESS", addr, 1);
    printf("private bus: %s\n", addr);
    return 1;
}

static void stop_bus(void) {
    if (bus_pid > 0) {
        kill(bus_pid, SIGTERM);
        waitpid(bus_pid, NULL, 0);
        bus_pid = -1;
    }
}

/* ---- fake watcher + host (child process) ----------------------------------- */

static char registered[256];      // service passed to RegisterStatusNotifierItem
static char registered_sender[256];
static int got_new_icon = 0, got_new_tooltip = 0, name_gone = 0;
static int got_new_menu = 0, got_layout = 0, got_props = 0; // counts
static uint32_t signal_revision = 0;
static int32_t props_id = 0;          // first item of the last ItemsPropertiesUpdated

static NuiDBusHandlerResult watcher_message(DBusConnection* c, DBusMessage* msg, void* data) {
    (void)data;
    DBusMessage* reply = NULL;
    NuiDBusMessageIter it, v;
    if (D.dbus_message_is_method_call(msg, "org.kde.StatusNotifierWatcher", "RegisterStatusNotifierItem")) {
        const char* s = NULL;
        if (D.dbus_message_iter_init(msg, &it) && D.dbus_message_iter_get_arg_type(&it) == NUI_DBUS_TYPE_STRING)
            D.dbus_message_iter_get_basic(&it, &s);
        snprintf(registered, sizeof(registered), "%s", s ? s : "");
        const char* snd = D.dbus_message_get_sender(msg);
        snprintf(registered_sender, sizeof(registered_sender), "%s", snd ? snd : "");
        reply = D.dbus_message_new_method_return(msg);
    } else if (D.dbus_message_is_method_call(msg, "org.freedesktop.DBus.Properties", "Get")) {
        // IsStatusNotifierHostRegistered = true (we are the host too).
        reply = D.dbus_message_new_method_return(msg);
        nui_dbus_bool_t yes = 1;
        D.dbus_message_iter_init_append(reply, &it);
        D.dbus_message_iter_open_container(&it, NUI_DBUS_TYPE_VARIANT, "b", &v);
        D.dbus_message_iter_append_basic(&v, NUI_DBUS_TYPE_BOOLEAN, &yes);
        D.dbus_message_iter_close_container(&it, &v);
    } else {
        return NUI_DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }
    D.dbus_connection_send(c, reply, NULL);
    D.dbus_message_unref(reply);
    return NUI_DBUS_HANDLER_RESULT_HANDLED;
}

static NuiDBusHandlerResult watcher_filter(DBusConnection* c, DBusMessage* msg, void* data) {
    (void)c; (void)data;
    if (D.dbus_message_is_signal(msg, "org.kde.StatusNotifierItem", "NewIcon")) got_new_icon = 1;
    if (D.dbus_message_is_signal(msg, "org.kde.StatusNotifierItem", "NewToolTip")) got_new_tooltip = 1;
    if (D.dbus_message_is_signal(msg, "org.kde.StatusNotifierItem", "NewMenu")) got_new_menu++;
    if (D.dbus_message_is_signal(msg, MENU_IFACE, "LayoutUpdated")) {
        NuiDBusMessageIter it;
        if (D.dbus_message_iter_init(msg, &it) && D.dbus_message_iter_get_arg_type(&it) == NUI_DBUS_TYPE_UINT32)
            D.dbus_message_iter_get_basic(&it, &signal_revision);
        got_layout++;
    }
    if (D.dbus_message_is_signal(msg, MENU_IFACE, "ItemsPropertiesUpdated")) {
        NuiDBusMessageIter it, arr, st;
        props_id = 0;
        if (D.dbus_message_iter_init(msg, &it)) {
            D.dbus_message_iter_recurse(&it, &arr);
            if (D.dbus_message_iter_get_arg_type(&arr) == NUI_DBUS_TYPE_STRUCT) {
                D.dbus_message_iter_recurse(&arr, &st);
                D.dbus_message_iter_get_basic(&st, &props_id);
            }
        }
        got_props++;
    }
    if (D.dbus_message_is_signal(msg, "org.freedesktop.DBus", "NameOwnerChanged")) {
        NuiDBusMessageIter it;
        const char *name = NULL, *old_owner = NULL, *new_owner = NULL;
        if (D.dbus_message_iter_init(msg, &it)) {
            D.dbus_message_iter_get_basic(&it, &name);
            D.dbus_message_iter_next(&it);
            D.dbus_message_iter_get_basic(&it, &old_owner);
            D.dbus_message_iter_next(&it);
            D.dbus_message_iter_get_basic(&it, &new_owner);
        }
        if (name && registered[0] && !strcmp(name, registered) && new_owner && !new_owner[0]) name_gone = 1;
    }
    return NUI_DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

static int pump_until(DBusConnection* c, volatile int* flag, int timeout_ms) {
    uint64_t deadline = ticks() + (uint64_t)timeout_ms;
    while (!*flag && ticks() < deadline) {
        D.dbus_connection_read_write(c, 50);
        while (D.dbus_connection_dispatch(c) == NUI_DBUS_DISPATCH_DATA_REMAINS) {}
    }
    return *flag;
}

static DBusMessage* call(DBusConnection* c, const char* iface, const char* method, const char* s1, const char* s2, int ints) {
    DBusMessage* m = D.dbus_message_new_method_call(registered, "/StatusNotifierItem", iface, method);
    NuiDBusMessageIter a;
    D.dbus_message_iter_init_append(m, &a);
    if (s1) D.dbus_message_iter_append_basic(&a, NUI_DBUS_TYPE_STRING, &s1);
    if (s2) D.dbus_message_iter_append_basic(&a, NUI_DBUS_TYPE_STRING, &s2);
    for (int i = 0; i < ints; i++) { int32_t z = 0; D.dbus_message_iter_append_basic(&a, NUI_DBUS_TYPE_INT32, &z); }
    NuiDBusError err;
    D.dbus_error_init(&err);
    DBusMessage* r = D.dbus_connection_send_with_reply_and_block(c, m, 5000, &err);
    if (D.dbus_error_is_set(&err)) { printf("     [child] %s.%s: %s\n", iface, method, err.message ? err.message : "?"); D.dbus_error_free(&err); }
    D.dbus_message_unref(m);
    return r;
}

// Properties.Get of a string property ("" if not a string).
static void get_string(DBusConnection* c, const char* prop, char* out, size_t cap) {
    out[0] = 0;
    DBusMessage* r = call(c, "org.freedesktop.DBus.Properties", "Get", "org.kde.StatusNotifierItem", prop, 0);
    if (!r) return;
    NuiDBusMessageIter it, v;
    if (D.dbus_message_iter_init(r, &it) && D.dbus_message_iter_get_arg_type(&it) == NUI_DBUS_TYPE_VARIANT) {
        D.dbus_message_iter_recurse(&it, &v);
        if (D.dbus_message_iter_get_arg_type(&v) == NUI_DBUS_TYPE_STRING) {
            const char* s;
            D.dbus_message_iter_get_basic(&v, &s);
            snprintf(out, cap, "%s", s);
        }
    }
    D.dbus_message_unref(r);
}

// IconPixmap: number of pixmaps, first one's size, byte count and first 4 bytes.
static int get_pixmap(DBusConnection* c, int* w, int* h, int* nbytes, unsigned char first[4]) {
    *w = *h = *nbytes = 0;
    int count = 0;
    DBusMessage* r = call(c, "org.freedesktop.DBus.Properties", "Get", "org.kde.StatusNotifierItem", "IconPixmap", 0);
    if (!r) return -1;
    NuiDBusMessageIter it, v, arr, st, ay;
    if (D.dbus_message_iter_init(r, &it) && D.dbus_message_iter_get_arg_type(&it) == NUI_DBUS_TYPE_VARIANT) {
        D.dbus_message_iter_recurse(&it, &v);
        if (D.dbus_message_iter_get_arg_type(&v) == NUI_DBUS_TYPE_ARRAY) {
            D.dbus_message_iter_recurse(&v, &arr);
            while (D.dbus_message_iter_get_arg_type(&arr) == NUI_DBUS_TYPE_STRUCT) {
                if (count++ == 0) {
                    int32_t iw = 0, ih = 0;
                    D.dbus_message_iter_recurse(&arr, &st);
                    D.dbus_message_iter_get_basic(&st, &iw);
                    D.dbus_message_iter_next(&st);
                    D.dbus_message_iter_get_basic(&st, &ih);
                    D.dbus_message_iter_next(&st);
                    D.dbus_message_iter_recurse(&st, &ay);
                    const unsigned char* bytes = NULL;
                    int n = 0;
                    D.dbus_message_iter_get_fixed_array(&ay, &bytes, &n);
                    *w = iw; *h = ih; *nbytes = n;
                    if (bytes && n >= 4) memcpy(first, bytes, 4);
                }
                D.dbus_message_iter_next(&arr);
            }
        }
    }
    D.dbus_message_unref(r);
    return count;
}

// ToolTip title (third field of (sa(iiay)ss)).
static void get_tooltip_title(DBusConnection* c, char* out, size_t cap) {
    out[0] = 0;
    DBusMessage* r = call(c, "org.freedesktop.DBus.Properties", "Get", "org.kde.StatusNotifierItem", "ToolTip", 0);
    if (!r) return;
    NuiDBusMessageIter it, v, st;
    if (D.dbus_message_iter_init(r, &it) && D.dbus_message_iter_get_arg_type(&it) == NUI_DBUS_TYPE_VARIANT) {
        D.dbus_message_iter_recurse(&it, &v);
        if (D.dbus_message_iter_get_arg_type(&v) == NUI_DBUS_TYPE_STRUCT) {
            D.dbus_message_iter_recurse(&v, &st);
            D.dbus_message_iter_next(&st);
            D.dbus_message_iter_next(&st);
            if (D.dbus_message_iter_get_arg_type(&st) == NUI_DBUS_TYPE_STRING) {
                const char* s;
                D.dbus_message_iter_get_basic(&st, &s);
                snprintf(out, cap, "%s", s);
            }
        }
    }
    D.dbus_message_unref(r);
}

/* ---- the host's side of the menu ------------------------------------------- */

typedef struct { int32_t id; char type[16]; char label[64]; int enabled; char toggle[16]; int32_t state; } HostItem;
typedef struct { uint32_t revision; int32_t root; int submenu; int n; HostItem item[8]; } HostMenu;
static char menu_path[128];

// Sends m and waits for the answer; an error is returned as NULL.
static DBusMessage* send_wait(DBusConnection* c, DBusMessage* m) {
    NuiDBusError err;
    D.dbus_error_init(&err);
    DBusMessage* r = D.dbus_connection_send_with_reply_and_block(c, m, 5000, &err);
    if (D.dbus_error_is_set(&err)) { printf("     [child] error: %s\n", err.message ? err.message : "?"); D.dbus_error_free(&err); }
    D.dbus_message_unref(m);
    return r;
}

static DBusMessage* menu_call(const char* method, NuiDBusMessageIter* a) {
    DBusMessage* m = D.dbus_message_new_method_call(registered, menu_path, MENU_IFACE, method);
    D.dbus_message_iter_init_append(m, a);
    return m;
}

static void add_names(NuiDBusMessageIter* a, const char* name) {
    NuiDBusMessageIter arr;
    D.dbus_message_iter_open_container(a, NUI_DBUS_TYPE_ARRAY, "s", &arr);
    if (name) D.dbus_message_iter_append_basic(&arr, NUI_DBUS_TYPE_STRING, &name);
    D.dbus_message_iter_close_container(a, &arr);
}

static void add_ids(NuiDBusMessageIter* a, const int32_t* ids, int n) {
    NuiDBusMessageIter arr;
    D.dbus_message_iter_open_container(a, NUI_DBUS_TYPE_ARRAY, "i", &arr);
    for (int i = 0; i < n; i++) D.dbus_message_iter_append_basic(&arr, NUI_DBUS_TYPE_INT32, &ids[i]);
    D.dbus_message_iter_close_container(a, &arr);
}

// Item's Menu property as an object path, or "".
static void get_menu_path(DBusConnection* c) {
    menu_path[0] = 0;
    DBusMessage* r = call(c, "org.freedesktop.DBus.Properties", "Get", "org.kde.StatusNotifierItem", "Menu", 0);
    if (!r) return;
    NuiDBusMessageIter it, v;
    if (D.dbus_message_iter_init(r, &it) && D.dbus_message_iter_get_arg_type(&it) == NUI_DBUS_TYPE_VARIANT) {
        D.dbus_message_iter_recurse(&it, &v);
        if (D.dbus_message_iter_get_arg_type(&v) == NUI_DBUS_TYPE_OBJECT_PATH) {
            const char* s;
            D.dbus_message_iter_get_basic(&v, &s);
            snprintf(menu_path, sizeof(menu_path), "%s", s);
        }
    }
    D.dbus_message_unref(r);
}

// The (ia{sv}...) at *st into *h; returns the number of properties.
static int read_item(NuiDBusMessageIter* st, HostItem* h, int* submenu) {
    NuiDBusMessageIter dict, e, v;
    int count = 0;
    memset(h, 0, sizeof(*h));
    snprintf(h->type, sizeof(h->type), "standard");
    h->enabled = 1;
    h->state = -1;
    D.dbus_message_iter_get_basic(st, &h->id);
    D.dbus_message_iter_next(st);
    D.dbus_message_iter_recurse(st, &dict);
    while (D.dbus_message_iter_get_arg_type(&dict) == NUI_DBUS_TYPE_DICT_ENTRY) {
        const char *k = "", *s = "";
        D.dbus_message_iter_recurse(&dict, &e);
        D.dbus_message_iter_get_basic(&e, &k);
        D.dbus_message_iter_next(&e);
        D.dbus_message_iter_recurse(&e, &v);
        int t = D.dbus_message_iter_get_arg_type(&v);
        if (t == NUI_DBUS_TYPE_STRING) D.dbus_message_iter_get_basic(&v, &s);
        if (!strcmp(k, "type")) snprintf(h->type, sizeof(h->type), "%s", s);
        if (!strcmp(k, "label")) snprintf(h->label, sizeof(h->label), "%s", s);
        if (!strcmp(k, "toggle-type")) snprintf(h->toggle, sizeof(h->toggle), "%s", s);
        if (!strcmp(k, "children-display") && submenu) *submenu = !strcmp(s, "submenu");
        if (!strcmp(k, "toggle-state") && t == NUI_DBUS_TYPE_INT32) D.dbus_message_iter_get_basic(&v, &h->state);
        if (!strcmp(k, "enabled") && t == NUI_DBUS_TYPE_BOOLEAN) {
            nui_dbus_bool_t b;
            D.dbus_message_iter_get_basic(&v, &b);
            h->enabled = b != 0;
        }
        count++;
        D.dbus_message_iter_next(&dict);
    }
    return count;
}

static int get_layout(DBusConnection* c, int32_t parent, int32_t depth, const char* name, HostMenu* h) {
    NuiDBusMessageIter a, it, st, kids, v, kid;
    HostItem root;
    memset(h, 0, sizeof(*h));
    DBusMessage* m = menu_call("GetLayout", &a);
    D.dbus_message_iter_append_basic(&a, NUI_DBUS_TYPE_INT32, &parent);
    D.dbus_message_iter_append_basic(&a, NUI_DBUS_TYPE_INT32, &depth);
    add_names(&a, name);
    DBusMessage* r = send_wait(c, m);
    if (!r) return 0;
    int ok = D.dbus_message_iter_init(r, &it) && D.dbus_message_iter_get_arg_type(&it) == NUI_DBUS_TYPE_UINT32;
    if (ok) {
        D.dbus_message_iter_get_basic(&it, &h->revision);
        D.dbus_message_iter_next(&it);
        D.dbus_message_iter_recurse(&it, &st);
        read_item(&st, &root, &h->submenu);
        h->root = root.id;
        D.dbus_message_iter_next(&st);
        D.dbus_message_iter_recurse(&st, &kids);
        while (D.dbus_message_iter_get_arg_type(&kids) == NUI_DBUS_TYPE_VARIANT && h->n < 8) {
            D.dbus_message_iter_recurse(&kids, &v);
            D.dbus_message_iter_recurse(&v, &kid);
            read_item(&kid, &h->item[h->n++], NULL);
            D.dbus_message_iter_next(&kids);
        }
    }
    D.dbus_message_unref(r);
    return ok;
}

// Appends id, name, a string variant and a timestamp.
static void add_event(NuiDBusMessageIter* a, int32_t id, const char* name) {
    NuiDBusMessageIter v;
    const char* empty = "";
    uint32_t ts = 0;
    D.dbus_message_iter_append_basic(a, NUI_DBUS_TYPE_INT32, &id);
    D.dbus_message_iter_append_basic(a, NUI_DBUS_TYPE_STRING, &name);
    D.dbus_message_iter_open_container(a, NUI_DBUS_TYPE_VARIANT, "s", &v);
    D.dbus_message_iter_append_basic(&v, NUI_DBUS_TYPE_STRING, &empty);
    D.dbus_message_iter_close_container(a, &v);
    D.dbus_message_iter_append_basic(a, NUI_DBUS_TYPE_UINT32, &ts);
}

static int menu_event(DBusConnection* c, int32_t id, const char* name) {
    NuiDBusMessageIter a;
    DBusMessage* m = menu_call("Event", &a);
    add_event(&a, id, name);
    DBusMessage* r = send_wait(c, m);
    if (r) D.dbus_message_unref(r);
    return r != NULL;
}

// Ids in the array at *it.
static int read_ids(NuiDBusMessageIter* it, int32_t* ids, int max) {
    NuiDBusMessageIter arr;
    int n = 0;
    D.dbus_message_iter_recurse(it, &arr);
    while (D.dbus_message_iter_get_arg_type(&arr) == NUI_DBUS_TYPE_INT32 && n < max) {
        D.dbus_message_iter_get_basic(&arr, &ids[n++]);
        D.dbus_message_iter_next(&arr);
    }
    return n;
}

static int wait_count(DBusConnection* c, volatile int* count, int n) {
    uint64_t deadline = ticks() + 10000;
    while (*count < n && ticks() < deadline) {
        D.dbus_connection_read_write(c, 50);
        while (D.dbus_connection_dispatch(c) == NUI_DBUS_DISPATCH_DATA_REMAINS) {}
    }
    return *count >= n;
}

static int introspect_has(DBusConnection* c, const char* path, const char* text) {
    DBusMessage* m = D.dbus_message_new_method_call(registered, path, "org.freedesktop.DBus.Introspectable", "Introspect");
    DBusMessage* r = send_wait(c, m);
    NuiDBusMessageIter it;
    const char* xml = NULL;
    int has = 0;
    if (r && D.dbus_message_iter_init(r, &it) && D.dbus_message_iter_get_arg_type(&it) == NUI_DBUS_TYPE_STRING) {
        D.dbus_message_iter_get_basic(&it, &xml);
        has = xml && strstr(xml, text) != NULL;
    }
    if (r) D.dbus_message_unref(r);
    return has;
}

static int getall_has(DBusConnection* c, const char* prop) {
    DBusMessage* r = call(c, "org.freedesktop.DBus.Properties", "GetAll", "org.kde.StatusNotifierItem", NULL, 0);
    NuiDBusMessageIter it, dict, e;
    int has = 0;
    if (r && D.dbus_message_iter_init(r, &it)) {
        D.dbus_message_iter_recurse(&it, &dict);
        while (D.dbus_message_iter_get_arg_type(&dict) == NUI_DBUS_TYPE_DICT_ENTRY) {
            const char* k = "";
            D.dbus_message_iter_recurse(&dict, &e);
            D.dbus_message_iter_get_basic(&e, &k);
            if (!strcmp(k, prop)) has = 1;
            D.dbus_message_iter_next(&dict);
        }
    }
    if (r) D.dbus_message_unref(r);
    return has;
}

// The menu part. step_fd: one byte asks the parent for its next step
// ('m' = set the menu, then one 'u' per update: see menu_step).
static int menu_checks(DBusConnection* c, int step_fd) {
    HostMenu h, h2;
    NuiDBusMessageIter a, it, arr, st;
    DBusMessage *m, *r;
    int32_t ids[8];

    if (write(step_fd, "m", 1) != 1) return 0;
    CHECK(wait_count(c, &got_new_menu, 1), "NewMenu when the first menu is set");
    CHECK(wait_count(c, &got_layout, 1), "LayoutUpdated");
    get_menu_path(c);
    CHECK(menu_path[0] == '/', "Menu = \"%s\" (object path)", menu_path);
    if (!menu_path[0]) return 0;
    CHECK(getall_has(c, "Menu"), "GetAll has Menu");
    CHECK(introspect_has(c, "/StatusNotifierItem", "\"Menu\""), "Introspect of the item has Menu");
    CHECK(introspect_has(c, menu_path, "GetGroupProperties"), "Introspect of the menu");

    // Open_File (10), separator, Pause (20, checked), Update (30, disabled), Quit (0).
    CHECK(get_layout(c, 0, -1, NULL, &h), "GetLayout(0, -1)");
    CHECK(h.root == 0 && h.submenu && h.n == 5 && h.revision == signal_revision,
          "root %d, submenu %d, %d items, revision %u (signal %u)", h.root, h.submenu, h.n, h.revision, signal_revision);
    CHECK(!strcmp(h.item[0].label, "Open__File \xc3\xb1 & ?") && h.item[0].enabled && !h.item[0].toggle[0],
          "item 0: \"%s\" ('_' doubled, invalid UTF-8 replaced)", h.item[0].label);
    CHECK(!strcmp(h.item[1].type, "separator"), "item 1: %s", h.item[1].type);
    CHECK(!strcmp(h.item[2].label, "Pause") && !strcmp(h.item[2].toggle, "checkmark") && h.item[2].state == 1,
          "item 2: %s, %s, state %d", h.item[2].label, h.item[2].toggle, h.item[2].state);
    CHECK(!strcmp(h.item[3].label, "Update") && !h.item[3].enabled, "item 3: %s, enabled %d", h.item[3].label, h.item[3].enabled);
    CHECK(h.item[4].id > 0 && h.item[4].enabled, "item 4: %s (application id 0 has a D-Bus id > 0)", h.item[4].label);
    CHECK(get_layout(c, 0, 0, NULL, &h2) && h2.n == 0 && h2.submenu, "GetLayout depth 0: no children");
    CHECK(get_layout(c, h.item[2].id, -1, NULL, &h2) && h2.root == h.item[2].id && h2.n == 0, "GetLayout of one item");
    CHECK(get_layout(c, 0, 1, "label", &h2) && h2.n == 5 && !strcmp(h2.item[2].label, "Pause") && !h2.item[2].toggle[0],
          "GetLayout with propertyNames = [label]");
    CHECK(!get_layout(c, 9999, -1, NULL, &h2), "GetLayout of an unknown item is an error");

    m = menu_call("GetGroupProperties", &a);
    ids[0] = h.item[3].id; ids[1] = h.item[1].id; ids[2] = 9999;
    add_ids(&a, ids, 3);
    add_names(&a, NULL);
    r = send_wait(c, m);
    int n = 0;
    HostItem got[8];
    if (r && D.dbus_message_iter_init(r, &it)) {
        D.dbus_message_iter_recurse(&it, &arr);
        while (D.dbus_message_iter_get_arg_type(&arr) == NUI_DBUS_TYPE_STRUCT && n < 8) {
            D.dbus_message_iter_recurse(&arr, &st);
            read_item(&st, &got[n++], NULL);
            D.dbus_message_iter_next(&arr);
        }
    }
    if (r) D.dbus_message_unref(r);
    CHECK(n == 2 && got[0].id == h.item[3].id && !got[0].enabled && !strcmp(got[1].type, "separator"), "GetGroupProperties: %d items", n);

    static const char* const names[] = { "label", "enabled", "no-such-property" };
    for (int i = 0; i < 3; i++) {
        m = menu_call("GetProperty", &a);
        D.dbus_message_iter_append_basic(&a, NUI_DBUS_TYPE_INT32, &h.item[2].id);
        D.dbus_message_iter_append_basic(&a, NUI_DBUS_TYPE_STRING, &names[i]);
        r = send_wait(c, m);
        CHECK((r != NULL) == (i < 2), "GetProperty(\"%s\")%s", names[i], i < 2 ? "" : " is an error");
        if (r) D.dbus_message_unref(r);
    }

    static const char* const props[] = { "Version", "Status", "TextDirection", "IconThemePath", "Nope" };
    static const char types[] = { 'u', 's', 's', 'a', 0 };
    for (int i = 0; i < 5; i++) {
        const char* iface = MENU_IFACE;
        m = D.dbus_message_new_method_call(registered, menu_path, "org.freedesktop.DBus.Properties", "Get");
        D.dbus_message_iter_init_append(m, &a);
        D.dbus_message_iter_append_basic(&a, NUI_DBUS_TYPE_STRING, &iface);
        D.dbus_message_iter_append_basic(&a, NUI_DBUS_TYPE_STRING, &props[i]);
        r = send_wait(c, m);
        int type = 0;
        if (r && D.dbus_message_iter_init(r, &it)) {
            D.dbus_message_iter_recurse(&it, &st);
            type = D.dbus_message_iter_get_arg_type(&st);
        }
        if (r) D.dbus_message_unref(r);
        CHECK(type == types[i], "property %s: type '%c'", props[i], type ? type : '-');
    }

    m = menu_call("AboutToShow", &a);
    int32_t zero = 0;
    nui_dbus_bool_t need = 1;
    D.dbus_message_iter_append_basic(&a, NUI_DBUS_TYPE_INT32, &zero);
    r = send_wait(c, m);
    if (r && D.dbus_message_iter_init(r, &it) && D.dbus_message_iter_get_arg_type(&it) == NUI_DBUS_TYPE_BOOLEAN) D.dbus_message_iter_get_basic(&it, &need);
    if (r) D.dbus_message_unref(r);
    CHECK(!need, "AboutToShow(0): no update needed");
    m = menu_call("AboutToShowGroup", &a);
    ids[0] = 0; ids[1] = 9999;
    add_ids(&a, ids, 2);
    r = send_wait(c, m);
    int updates = -1, errors = -1;
    if (r && D.dbus_message_iter_init(r, &it)) {
        updates = read_ids(&it, ids, 8);
        D.dbus_message_iter_next(&it);
        errors = read_ids(&it, ids, 8);
    }
    if (r) D.dbus_message_unref(r);
    CHECK(updates == 0 && errors == 1 && ids[0] == 9999, "AboutToShowGroup: %d updates, %d errors", updates, errors);

    // Clicks. The parent checks that exactly 20, 0 (Quit) and 10 arrive.
    CHECK(menu_event(c, h.item[2].id, "opened"), "Event opened (ignored)");
    CHECK(menu_event(c, h.item[3].id, "clicked"), "Event clicked on the disabled item (ignored)");
    CHECK(menu_event(c, h.item[1].id, "clicked"), "Event clicked on the separator (ignored)");
    CHECK(!menu_event(c, 9999, "clicked"), "Event clicked on an unknown id is an error");
    CHECK(menu_event(c, h.item[2].id, "clicked"), "Event clicked on Pause");
    m = menu_call("EventGroup", &a);
    D.dbus_message_iter_open_container(&a, NUI_DBUS_TYPE_ARRAY, "(isvu)", &arr);
    int32_t targets[3] = { h.item[4].id, 9999, h.item[0].id };
    for (int i = 0; i < 3; i++) {
        D.dbus_message_iter_open_container(&arr, NUI_DBUS_TYPE_STRUCT, NULL, &st);
        add_event(&st, targets[i], "clicked");
        D.dbus_message_iter_close_container(&arr, &st);
    }
    D.dbus_message_iter_close_container(&a, &arr);
    r = send_wait(c, m);
    errors = -1;
    if (r && D.dbus_message_iter_init(r, &it)) errors = read_ids(&it, ids, 8);
    if (r) D.dbus_message_unref(r);
    CHECK(errors == 1 && ids[0] == 9999, "EventGroup clicked on Quit, an unknown id and Open: %d error", errors);

    // ContextMenu opens our popup; the parent's hook chooses index 4 (Quit).
    r = call(c, "org.kde.StatusNotifierItem", "ContextMenu", NULL, NULL, 2);
    CHECK(r != NULL, "ContextMenu with a menu");
    if (r) D.dbus_message_unref(r);

    // Update 1: only a label and an enabled state change: same ids.
    if (write(step_fd, "u", 1) != 1) return 0;
    CHECK(wait_count(c, &got_layout, 2) && got_props == 1 && props_id == h.item[0].id,
          "update 1: LayoutUpdated, ItemsPropertiesUpdated for id %d", props_id);
    CHECK(get_layout(c, 0, -1, NULL, &h2) && h2.revision > h.revision && h2.revision == signal_revision,
          "update 1: revision %u -> %u", h.revision, h2.revision);
    CHECK(h2.n == 5 && !strcmp(h2.item[0].label, "Open") && h2.item[3].enabled && h2.item[0].id == h.item[0].id &&
          h2.item[2].id == h.item[2].id && h2.item[4].id == h.item[4].id, "update 1: new label and enabled, ids kept");
    // Update 2: Pause loses its check mark (new id), Quit becomes the 4th.
    if (write(step_fd, "u", 1) != 1) return 0;
    CHECK(wait_count(c, &got_layout, 3), "update 2: LayoutUpdated");
    CHECK(get_layout(c, 0, -1, NULL, &h) && h.revision > h2.revision && h.n == 4 && h.item[0].id == h2.item[0].id &&
          h.item[2].id != h2.item[2].id && !h.item[2].toggle[0], "update 2: %d items, revision %u", h.n, h.revision);
    CHECK(!menu_event(c, h2.item[3].id, "clicked"), "a click on an item that is gone is an error, not another item");
    // Update 3: the same menu again: nothing to tell. Update 4: no menu.
    if (write(step_fd, "uu", 2) != 2) return 0;
    CHECK(wait_count(c, &got_new_menu, 2), "NewMenu when the menu is removed");
    CHECK(got_layout == 4 && got_props == 1, "an equal menu sends no signal (%d, %d)", got_layout, got_props);
    CHECK(get_layout(c, 0, -1, NULL, &h) && h.n == 0 && !h.submenu, "an empty layout after the removal");
    CHECK(!getall_has(c, "Menu"), "no Menu property after the removal");
    r = call(c, "org.kde.StatusNotifierItem", "ContextMenu", NULL, NULL, 2);
    CHECK(r != NULL, "ContextMenu without a menu again");
    if (r) D.dbus_message_unref(r);
    return 1;
}

static int watcher_main(int ready_fd, int step_fd, int go_fd) {
    who = "watcher";
    char b = 0;
    NuiDBusError err;
    D.dbus_error_init(&err);
    DBusConnection* c = D.dbus_bus_get_private(NUI_DBUS_BUS_SESSION, &err);
    if (!c) { printf("FAIL [watcher] no bus connection\n"); return 1; }
    D.dbus_connection_set_exit_on_disconnect(c, 0);
    int rq = D.dbus_bus_request_name(c, "org.kde.StatusNotifierWatcher", NUI_DBUS_NAME_FLAG_DO_NOT_QUEUE, &err);
    CHECK(rq == NUI_DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER, "own org.kde.StatusNotifierWatcher");
    static const NuiDBusObjectPathVTable vt = { NULL, watcher_message, NULL, NULL, NULL, NULL };
    D.dbus_connection_register_object_path(c, "/StatusNotifierWatcher", &vt, NULL);
    D.dbus_connection_add_filter(c, watcher_filter, NULL, NULL);
    D.dbus_bus_add_match(c, "type='signal',interface='org.kde.StatusNotifierItem'", &err);
    D.dbus_bus_add_match(c, "type='signal',interface='" MENU_IFACE "'", &err);
    D.dbus_bus_add_match(c, "type='signal',sender='org.freedesktop.DBus',member='NameOwnerChanged'", &err);
    if (D.dbus_error_is_set(&err)) D.dbus_error_free(&err);
    if (write(ready_fd, "r", 1) != 1) return 1;

    static int have_reg = 0;
    uint64_t deadline = ticks() + 10000;
    while (!registered[0] && ticks() < deadline) {
        D.dbus_connection_read_write(c, 50);
        while (D.dbus_connection_dispatch(c) == NUI_DBUS_DISPATCH_DATA_REMAINS) {}
    }
    have_reg = registered[0] != 0;
    CHECK(have_reg, "RegisterStatusNotifierItem(\"%s\")", registered);
    if (!have_reg) return 1;
    CHECK(!strncmp(registered, "org.kde.StatusNotifierItem-", 27), "service is a well-known SNI name");
    CHECK(D.dbus_bus_name_has_owner(c, registered, &err), "the service name has an owner");

    char s[256];
    get_string(c, "Id", s, sizeof(s));
    CHECK(s[0] != 0, "Id = \"%s\"", s);
    get_string(c, "Category", s, sizeof(s));
    CHECK(!strcmp(s, "ApplicationStatus"), "Category = \"%s\"", s);
    get_string(c, "Status", s, sizeof(s));
    CHECK(!strcmp(s, "Active"), "Status = \"%s\"", s);
    get_string(c, "Title", s, sizeof(s));
    CHECK(!strcmp(s, "sni tip"), "Title = \"%s\"", s);
    int w, h, n;
    unsigned char first[4] = { 0, 0, 0, 0 };
    int count = get_pixmap(c, &w, &h, &n, first);
    CHECK(count == 1 && w == 16 && h == 16 && n == 16 * 16 * 4, "IconPixmap: %d pixmap(s), %dx%d, %d bytes", count, w, h, n);
    CHECK(first[0] == 0xFF && first[1] == 0x10 && first[2] == 0x20 && first[3] == 0x30,
          "IconPixmap ARGB big-endian: %02X %02X %02X %02X", first[0], first[1], first[2], first[3]);
    get_tooltip_title(c, s, sizeof(s));
    CHECK(!strcmp(s, "sni tip"), "ToolTip title = \"%s\"", s);
    DBusMessage* r = call(c, "org.freedesktop.DBus.Properties", "GetAll", "org.kde.StatusNotifierItem", NULL, 0);
    CHECK(r != NULL, "GetAll");
    if (r) D.dbus_message_unref(r);
    r = call(c, "org.freedesktop.DBus.Properties", "Get", "org.kde.StatusNotifierItem", "NoSuchProperty", 0);
    CHECK(r == NULL, "Get of an unknown property is an error");
    if (r) D.dbus_message_unref(r);
    r = call(c, "org.freedesktop.DBus.Introspectable", "Introspect", NULL, NULL, 0);
    int intro_ok = 0;
    if (r) {
        NuiDBusMessageIter it;
        const char* xml = NULL;
        if (D.dbus_message_iter_init(r, &it) && D.dbus_message_iter_get_arg_type(&it) == NUI_DBUS_TYPE_STRING) {
            D.dbus_message_iter_get_basic(&it, &xml);
            intro_ok = xml && strstr(xml, "org.kde.StatusNotifierItem") && strstr(xml, "IconPixmap");
        }
        D.dbus_message_unref(r);
    }
    CHECK(intro_ok, "Introspect");
    get_menu_path(c);
    CHECK(!menu_path[0] && !getall_has(c, "Menu") && !introspect_has(c, "/StatusNotifierItem", "\"Menu\""),
          "no Menu property without a menu");
    CHECK(!introspect_has(c, "/MenuBar", MENU_IFACE), "no menu object without a menu");

    // Wait until the parent is in nui_evt_wait_timeout with a long timeout,
    // so the calls below must wake it.
    if (read(go_fd, &b, 1) != 1) return 1;
    usleep(300 * 1000);
    r = call(c, "org.kde.StatusNotifierItem", "Activate", NULL, NULL, 2);
    CHECK(r != NULL, "Activate");
    if (r) D.dbus_message_unref(r);
    r = call(c, "org.kde.StatusNotifierItem", "Activate", NULL, NULL, 2);
    CHECK(r != NULL, "Activate again (double click)");
    if (r) D.dbus_message_unref(r);
    r = call(c, "org.kde.StatusNotifierItem", "SecondaryActivate", NULL, NULL, 2);
    CHECK(r != NULL, "SecondaryActivate (no event)");
    if (r) D.dbus_message_unref(r);
    r = call(c, "org.kde.StatusNotifierItem", "ContextMenu", NULL, NULL, 2);
    CHECK(r != NULL, "ContextMenu");
    if (r) D.dbus_message_unref(r);

    // The parent changes icon and tooltip after the three events.
    CHECK(pump_until(c, &got_new_icon, 10000), "NewIcon signal");
    CHECK(pump_until(c, &got_new_tooltip, 10000), "NewToolTip signal");
    count = get_pixmap(c, &w, &h, &n, first);
    CHECK(count == 1 && w == 24 && h == 24 && n == 24 * 24 * 4, "new IconPixmap %dx%d", w, h);
    get_tooltip_title(c, s, sizeof(s));
    CHECK(!strcmp(s, "changed"), "new ToolTip title = \"%s\"", s);
    get_string(c, "Title", s, sizeof(s));
    CHECK(!strcmp(s, "changed"), "new Title = \"%s\"", s);

    CHECK(menu_checks(c, step_fd), "menu steps");
    if (write(step_fd, "d", 1) != 1) return 1; // parent: destroy the icon now
    CHECK(pump_until(c, &name_gone, 10000), "the service name goes with nui_wsi_destroy_tray_icon");
    D.dbus_connection_close(c);
    D.dbus_connection_unref(c);
    printf("watcher: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}

/* ---- parent ---------------------------------------------------------------- */

static NuiImage* solid_icon(int size, uint32_t argb) {
    uint32_t* px = (uint32_t*)malloc((size_t)size * size * sizeof(uint32_t));
    for (int i = 0; i < size * size; i++) px[i] = argb;
    NuiImage* img = nui_gfx_create_image(size, size, px);
    free(px);
    return img;
}

static int readable(int fd, int ms) {
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(fd, &fds);
    struct timeval tv = { ms / 1000, (ms % 1000) * 1000 };
    return select(fd + 1, &fds, NULL, NULL, &tv) > 0;
}

static int popup_calls = 0, popup_items = 0;

// Instead of the popup window: chooses "Quit".
static int choose_quit(void* native, const NuiMenuItem* items, int count) {
    (void)native;
    popup_calls++;
    popup_items = count;
    return count > 4 && !strcmp(items[4].label, "Quit") ? 4 : -1;
}

// The menu of step n (0: the first one; 1..4: the updates).
static void menu_step(NuiTrayIcon* tray, int n) {
    NuiMenuItem items[5] = {
        { 10, "Open_File \xc3\xb1 & \xff", 0 },
        { 0, NULL, 0 },
        { 20, "Pause", NUI_WSI_MENU_CHECKED },
        { 30, "Update", NUI_WSI_MENU_DISABLED },
        { 0, "Quit", 0 },
    };
    int count = 5;
    if (n >= 1) { items[0].label = "Open"; items[3].flags = 0; }
    if (n >= 2) { items[2].flags = 0; items[3] = items[4]; count = 4; }
    int ok = n < 4 ? nui_wsi_set_tray_menu(tray, items, count) : nui_wsi_set_tray_menu(tray, NULL, 0);
    CHECK(ok == 1, "nui_wsi_set_tray_menu, step %d", n);
}

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (!nui__dbus_load(&D)) { printf("SKIP: libdbus-1.so.3 not found\n"); return 0; }
    char* daemon = nui_wsi_search_path("dbus-daemon");
    if (!daemon) { printf("SKIP: dbus-daemon not on PATH\n"); return 0; }
    // Never touch the user's own session bus.
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    unsetenv("XDG_RUNTIME_DIR");
    unsetenv("NUI_X11_TRAY");
    if (!start_bus(daemon)) {
        nui_wsi_free(daemon);
        stop_bus();
        printf("SKIP: could not start a private dbus-daemon --session\n");
        return 0;
    }
    nui_wsi_free(daemon);

    NuiWindow* win = nui_wsi_create_window("nui_wsi_tray_sni_test", 64, 64);
    if (!win) { printf("FAIL: no window (needs an X display)\n"); stop_bus(); return 1; }
    NuiImage* icon16 = solid_icon(16, 0xFF102030u);
    NuiImage* icon24 = solid_icon(24, 0x80FFFFFFu);

    // No watcher yet: NULL, unless the display has an XEmbed tray.
    Display* dpy = (Display*)win->dpy;
    char sel[64];
    snprintf(sel, sizeof(sel), "_NET_SYSTEM_TRAY_S%d", DefaultScreen(dpy));
    if (XGetSelectionOwner(dpy, XInternAtom(dpy, sel, False)) == None) {
        NuiTrayIcon* none = nui_wsi_create_tray_icon(win, 1, icon16, "none");
        CHECK(none == NULL, "no StatusNotifierWatcher and no XEmbed tray: NULL");
        nui_wsi_destroy_tray_icon(none);
    } else {
        printf("note: the display has an XEmbed tray; NULL check skipped\n");
    }

    int ready[2], step[2], go[2];
    if (pipe(ready) || pipe(step) || pipe(go)) { printf("FAIL: pipe\n"); stop_bus(); return 1; }
    fflush(stdout);
    pid_t child = fork();
    if (child == 0) {
        close(ready[0]); close(step[0]); close(go[1]);
        _exit(watcher_main(ready[1], step[1], go[0]));
    }
    close(ready[1]); close(step[1]); close(go[0]);
    CHECK(readable(ready[0], 10000), "fake watcher is up");

    // $NUI_X11_TRAY=xembed turns SNI off: still NULL here.
    setenv("NUI_X11_TRAY", "xembed", 1);
    if (XGetSelectionOwner(dpy, XInternAtom(dpy, sel, False)) == None) {
        NuiTrayIcon* x = nui_wsi_create_tray_icon(win, 2, icon16, "x");
        CHECK(x == NULL, "NUI_X11_TRAY=xembed: no StatusNotifierItem");
        nui_wsi_destroy_tray_icon(x);
    }
    unsetenv("NUI_X11_TRAY");

    NuiTrayIcon* tray = nui_wsi_create_tray_icon(win, 7, icon16, "sni tip");
    CHECK(tray != NULL, "nui_wsi_create_tray_icon with a watcher");
    if (write(go[1], "g", 1) != 1) printf("note: go pipe\n");

    nui__wsi_set_popup_hook(choose_quit);
    CHECK(nui_wsi_set_tray_menu(NULL, NULL, 0) == 0, "nui_wsi_set_tray_menu(NULL) = 0");
    int actions[12], chosen[12], menu_n = 0;
    int nact = 0, changed = 0, destroyed = 0, child_done = 0, child_status = -1;
    int64_t first_wait_ms = -1;
    double first_wait_cpu_ms = -1;
    uint64_t deadline = ticks() + 60000;
    while (ticks() < deadline && !child_done) {
        NuiEvent ev;
        uint64_t t0 = ticks();
        clock_t c0 = clock();
        int got = nui_evt_wait_timeout(&ev, nact < 3 ? 4000 : 50); // then also watch the step pipe
        if (got && ev.type == NUI_EVT_TYPE_TRAY && ev.tray.id == 7) {
            if (nact == 0) {
                first_wait_ms = (int64_t)(ticks() - t0);
                first_wait_cpu_ms = (double)(clock() - c0) * 1000.0 / CLOCKS_PER_SEC;
            }
            if (nact < 12) { chosen[nact] = ev.tray.item; actions[nact++] = ev.tray.action; }
        }
        if (!changed && nact >= 3) {
            nui_wsi_set_tray_icon(tray, icon24);
            nui_wsi_set_tray_tooltip(tray, "changed");
            changed = 1;
        }
        if (!destroyed && readable(step[0], 0)) {
            char b;
            if (read(step[0], &b, 1) != 1) {
                destroyed = -1; // the watcher ended early
            } else if (b == 'm' || b == 'u') {
                menu_step(tray, menu_n++);
            } else {
                nui_wsi_destroy_tray_icon(tray);
                tray = NULL;
                destroyed = 1;
            }
        }
        int st;
        if (waitpid(child, &st, WNOHANG) == child) { child_done = 1; child_status = st; }
    }
    if (!child_done) {
        kill(child, SIGKILL);
        waitpid(child, &child_status, 0);
    }
    CHECK(nact == 8, "8 tray events (got %d)", nact);
    for (int i = 0; i < 3 && i < nact; i++) CHECK(chosen[i] == 0, "event %d: tray.item = 0", i);
    static const int want[4] = { 20, 0, 10, 0 }; // Event, EventGroup (2), ContextMenu
    for (int i = 0; i < 4 && nact >= 7; i++)
        CHECK(actions[3 + i] == NUI_EVT_TRAY_MENU && chosen[3 + i] == want[i], "menu event %d: action %d, item %d", i, actions[3 + i], chosen[3 + i]);
    CHECK(popup_calls == 1 && popup_items == 5, "ContextMenu opened our popup once (%d, %d items)", popup_calls, popup_items);
    CHECK(nact >= 8 && actions[7] == NUI_EVT_TRAY_RIGHT_CLICK, "ContextMenu -> RIGHT_CLICK again once the menu is removed");
    CHECK(nact >= 1 && actions[0] == NUI_EVT_TRAY_CLICK, "Activate -> CLICK");
    CHECK(nact >= 2 && actions[1] == NUI_EVT_TRAY_DOUBLE_CLICK, "second Activate -> DOUBLE_CLICK");
    CHECK(nact >= 3 && actions[2] == NUI_EVT_TRAY_RIGHT_CLICK, "ContextMenu -> RIGHT_CLICK");
    CHECK(first_wait_ms >= 0 && first_wait_ms < 3500, "the D-Bus call woke nui_evt_wait_timeout(4000) after %lld ms",
          (long long)first_wait_ms);
    // That wait includes the watcher's 300 ms pause: it must sleep, not spin.
    CHECK(first_wait_cpu_ms >= 0 && first_wait_cpu_ms < first_wait_ms / 2.0, "the wait slept: %.1f ms CPU in %lld ms",
          first_wait_cpu_ms, (long long)first_wait_ms);
    CHECK(destroyed == 1, "icon destroyed on the watcher's request");
    CHECK(child_done && WIFEXITED(child_status) && WEXITSTATUS(child_status) == 0, "watcher checks passed");

    if (tray) nui_wsi_destroy_tray_icon(tray);
    nui_gfx_free_image(icon16);
    nui_gfx_free_image(icon24);
    nui_wsi_destroy_window(win);
    stop_bus();
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
#endif
