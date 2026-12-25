// libdbus-1, opened at run time (dlopen "libdbus-1.so.3"): the few types,
// constants and functions the StatusNotifierItem tray icon uses
// (nui_wsi_x11_sni.c) and its test (examples/nui_wsi_tray_sni_test.c), so
// neither needs the dbus headers to build nor libdbus to run. The types
// follow the stable libdbus ABI; the iterator and error structs are opaque
// to us beyond their first fields, so they are given room to spare.
#ifndef NUI_DBUS_DL_H
#define NUI_DBUS_DL_H
#ifndef _WIN32

#include <dlfcn.h>
#include <stdint.h>

typedef uint32_t nui_dbus_bool_t;
typedef struct DBusConnection DBusConnection;
typedef struct DBusMessage DBusMessage;
// libdbus: name, message, 5 bit flags, padding pointer (32 bytes on LP64).
typedef struct { const char* name; const char* message; void* pad[6]; } NuiDBusError;
// libdbus: 2 pointers, 10 ints, 2 pointers (72 bytes on LP64).
typedef struct { void* pad[24]; } NuiDBusMessageIter;
typedef int NuiDBusHandlerResult;
typedef struct {
    void (*unregister_function)(DBusConnection*, void*);
    NuiDBusHandlerResult (*message_function)(DBusConnection*, DBusMessage*, void*);
    void (*pad1)(void*);
    void (*pad2)(void*);
    void (*pad3)(void*);
    void (*pad4)(void*);
} NuiDBusObjectPathVTable;
typedef NuiDBusHandlerResult (*NuiDBusFilter)(DBusConnection*, DBusMessage*, void*);

#define NUI_DBUS_BUS_SESSION                 0
#define NUI_DBUS_HANDLER_RESULT_HANDLED      0
#define NUI_DBUS_HANDLER_RESULT_NOT_YET_HANDLED 1
#define NUI_DBUS_DISPATCH_DATA_REMAINS       0
#define NUI_DBUS_NAME_FLAG_DO_NOT_QUEUE      4
#define NUI_DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER 1
#define NUI_DBUS_MESSAGE_TYPE_METHOD_CALL    1
#define NUI_DBUS_MESSAGE_TYPE_SIGNAL         4
#define NUI_DBUS_TYPE_INVALID   0
#define NUI_DBUS_TYPE_BYTE      'y'
#define NUI_DBUS_TYPE_BOOLEAN   'b'
#define NUI_DBUS_TYPE_INT32     'i'
#define NUI_DBUS_TYPE_UINT32    'u'
#define NUI_DBUS_TYPE_STRING    's'
#define NUI_DBUS_TYPE_OBJECT_PATH 'o'
#define NUI_DBUS_TYPE_ARRAY     'a'
#define NUI_DBUS_TYPE_VARIANT   'v'
#define NUI_DBUS_TYPE_STRUCT    'r'
#define NUI_DBUS_TYPE_DICT_ENTRY 'e'

#define NUI_DBUS_FUNCS(X) \
    X(void, dbus_error_init, (NuiDBusError*)) \
    X(void, dbus_error_free, (NuiDBusError*)) \
    X(nui_dbus_bool_t, dbus_error_is_set, (const NuiDBusError*)) \
    X(DBusConnection*, dbus_bus_get_private, (int, NuiDBusError*)) \
    X(int, dbus_bus_request_name, (DBusConnection*, const char*, unsigned int, NuiDBusError*)) \
    X(nui_dbus_bool_t, dbus_bus_name_has_owner, (DBusConnection*, const char*, NuiDBusError*)) \
    X(void, dbus_bus_add_match, (DBusConnection*, const char*, NuiDBusError*)) \
    X(const char*, dbus_bus_get_unique_name, (DBusConnection*)) \
    X(void, dbus_connection_set_exit_on_disconnect, (DBusConnection*, nui_dbus_bool_t)) \
    X(void, dbus_connection_close, (DBusConnection*)) \
    X(void, dbus_connection_unref, (DBusConnection*)) \
    X(nui_dbus_bool_t, dbus_connection_get_is_connected, (DBusConnection*)) \
    X(nui_dbus_bool_t, dbus_connection_register_object_path, (DBusConnection*, const char*, const NuiDBusObjectPathVTable*, void*)) \
    X(nui_dbus_bool_t, dbus_connection_add_filter, (DBusConnection*, NuiDBusFilter, void*, void (*)(void*))) \
    X(nui_dbus_bool_t, dbus_connection_send, (DBusConnection*, DBusMessage*, uint32_t*)) \
    X(void, dbus_connection_flush, (DBusConnection*)) \
    X(DBusMessage*, dbus_connection_send_with_reply_and_block, (DBusConnection*, DBusMessage*, int, NuiDBusError*)) \
    X(nui_dbus_bool_t, dbus_connection_read_write, (DBusConnection*, int)) \
    X(int, dbus_connection_dispatch, (DBusConnection*)) \
    X(nui_dbus_bool_t, dbus_connection_get_unix_fd, (DBusConnection*, int*)) \
    X(DBusMessage*, dbus_message_new_method_call, (const char*, const char*, const char*, const char*)) \
    X(DBusMessage*, dbus_message_new_method_return, (DBusMessage*)) \
    X(DBusMessage*, dbus_message_new_error, (DBusMessage*, const char*, const char*)) \
    X(DBusMessage*, dbus_message_new_signal, (const char*, const char*, const char*)) \
    X(void, dbus_message_unref, (DBusMessage*)) \
    X(int, dbus_message_get_type, (DBusMessage*)) \
    X(nui_dbus_bool_t, dbus_message_get_no_reply, (DBusMessage*)) \
    X(nui_dbus_bool_t, dbus_message_is_method_call, (DBusMessage*, const char*, const char*)) \
    X(nui_dbus_bool_t, dbus_message_is_signal, (DBusMessage*, const char*, const char*)) \
    X(const char*, dbus_message_get_sender, (DBusMessage*)) \
    X(const char*, dbus_message_get_path, (DBusMessage*)) \
    X(nui_dbus_bool_t, dbus_message_iter_init, (DBusMessage*, NuiDBusMessageIter*)) \
    X(void, dbus_message_iter_init_append, (DBusMessage*, NuiDBusMessageIter*)) \
    X(int, dbus_message_iter_get_arg_type, (NuiDBusMessageIter*)) \
    X(void, dbus_message_iter_get_basic, (NuiDBusMessageIter*, void*)) \
    X(void, dbus_message_iter_recurse, (NuiDBusMessageIter*, NuiDBusMessageIter*)) \
    X(nui_dbus_bool_t, dbus_message_iter_next, (NuiDBusMessageIter*)) \
    X(void, dbus_message_iter_get_fixed_array, (NuiDBusMessageIter*, void*, int*)) \
    X(nui_dbus_bool_t, dbus_message_iter_open_container, (NuiDBusMessageIter*, int, const char*, NuiDBusMessageIter*)) \
    X(nui_dbus_bool_t, dbus_message_iter_close_container, (NuiDBusMessageIter*, NuiDBusMessageIter*)) \
    X(nui_dbus_bool_t, dbus_message_iter_append_basic, (NuiDBusMessageIter*, int, const void*)) \
    X(nui_dbus_bool_t, dbus_message_iter_append_fixed_array, (NuiDBusMessageIter*, int, const void*, int))

typedef struct NuiDbusApi {
#define NUI__DBUS_MEMBER(ret, name, args) ret (*name) args;
    NUI_DBUS_FUNCS(NUI__DBUS_MEMBER)
#undef NUI__DBUS_MEMBER
    void* handle;
} NuiDbusApi;

// Fills api from libdbus-1.so.3. Returns 1, or 0 (api->handle NULL) when the
// library or one of the functions is missing.
static inline int nui__dbus_load(NuiDbusApi* api) {
    void* h = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
    if (!h) return 0;
    void* sym;
#define NUI__DBUS_LOAD(ret, name, args) \
    sym = dlsym(h, #name); \
    if (!sym) { dlclose(h); api->handle = NULL; return 0; } \
    *(void**)(&api->name) = sym;
    NUI_DBUS_FUNCS(NUI__DBUS_LOAD)
#undef NUI__DBUS_LOAD
    api->handle = h;
    return 1;
}

#endif // !_WIN32
#endif // NUI_DBUS_DL_H
