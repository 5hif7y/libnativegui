#ifndef NUI_EVT_H
#define NUI_EVT_H

/* nui_evt: the event queue and loop. Event types, keys and modifiers,
 * poll / wait / wait with timeout, user events. Part of nui.h.
 */

#include "nui_wsi.h"

#ifdef __cplusplus
extern "C" {
#endif

// Keycodes for special keys
#define NUI_EVT_KEY_BACKSPACE 0x08
#define NUI_EVT_KEY_TAB       0x09
#define NUI_EVT_KEY_ENTER     0x0D
#define NUI_EVT_KEY_ESCAPE    0x1B
#define NUI_EVT_KEY_LEFT      0x25
#define NUI_EVT_KEY_UP        0x26
#define NUI_EVT_KEY_RIGHT     0x27
#define NUI_EVT_KEY_DOWN      0x28
#define NUI_EVT_KEY_DELETE    0x2E
#define NUI_EVT_KEY_HOME      0x24
#define NUI_EVT_KEY_END       0x23
#define NUI_EVT_KEY_PAGEUP    0x21
#define NUI_EVT_KEY_PAGEDOWN  0x22
#define NUI_EVT_KEY_F1        0x101
#define NUI_EVT_KEY_F2        0x102
#define NUI_EVT_KEY_F3        0x103
#define NUI_EVT_KEY_F4        0x104
#define NUI_EVT_KEY_F5        0x105
#define NUI_EVT_KEY_F6        0x106
#define NUI_EVT_KEY_F7        0x107
#define NUI_EVT_KEY_F8        0x108
#define NUI_EVT_KEY_F9        0x109
#define NUI_EVT_KEY_F10       0x10A
#define NUI_EVT_KEY_F11       0x10B
#define NUI_EVT_KEY_F12       0x10C

// Modifiers
#define NUI_EVT_MOD_SHIFT     (1 << 0)
#define NUI_EVT_MOD_CTRL      (1 << 1)
#define NUI_EVT_MOD_ALT       (1 << 2)

// Event Types
typedef enum {
    NUI_EVT_TYPE_NONE = 0,
    NUI_EVT_TYPE_QUIT,
    NUI_EVT_TYPE_WINDOW_RESIZE,
    NUI_EVT_TYPE_WINDOW_EXPOSE,
    NUI_EVT_TYPE_KEY_DOWN,
    NUI_EVT_TYPE_KEY_UP,
    NUI_EVT_TYPE_TEXT_INPUT,
    NUI_EVT_TYPE_MOUSE_BUTTON_DOWN,
    NUI_EVT_TYPE_MOUSE_BUTTON_UP,
    NUI_EVT_TYPE_MOUSE_MOTION,
    // Extensions (appended so the existing values keep their numbers)
    NUI_EVT_TYPE_MOUSE_WHEEL,   // only with nui_evt_set_wheel_mode(win, NUI_EVT_WHEEL_EVENTS)
    NUI_EVT_TYPE_USER,          // nui_evt_post_user (from any thread)
    NUI_EVT_TYPE_TIMER,         // nui_wsi_set_timer
    NUI_EVT_TYPE_FOCUS_GAINED,
    NUI_EVT_TYPE_FOCUS_LOST,
    NUI_EVT_TYPE_DPI_CHANGED,   // after nui_wsi_enable_high_dpi; window already resized
    NUI_EVT_TYPE_TRAY,          // nui_wsi_create_tray_icon
    NUI_EVT_TYPE_INSTANCE_MESSAGE, // nui_wsi_send_to_instance from another process
    NUI_EVT_TYPE_DROP_FILES     // files dropped on the window (nui_wsi_accept_files)
} NuiEventType;

// Tray icon actions (NuiEvent.tray.action)
#define NUI_EVT_TRAY_CLICK        1
#define NUI_EVT_TRAY_RIGHT_CLICK  2
#define NUI_EVT_TRAY_DOUBLE_CLICK 3

// Event Structure
typedef struct {
    NuiEventType type;
    NuiWindow* window;
    union {
        struct {
            int width;
            int height;
        } resize;
        struct {
            int keycode;
            int mod;
        } key;
        struct {
            wchar_t character;
        } text;
        struct {
            int x;
            int y;
            int button; // 1 = Left, 2 = Middle, 3 = Right
            int mod;    // NUI_EVT_MOD_* held during the click (extension)
            int clicks; // 1, or 2 for a double click (extension)
        } mouse_button;
        struct {
            int x;
            int y;
        } mouse_motion;
        // Extensions
        struct {
            int x;      // pointer position, client coordinates
            int y;
            int delta;  // 120 per notch; > 0 = away from the user (scroll up)
            int mod;
            int horizontal; // 1 for a horizontal wheel / tilt
        } wheel;
        struct {
            int code;
            void* data;
        } user;
        struct {
            int id;
        } timer;
        struct {
            float scale; // new scale, 1.0 = 96 DPI
        } dpi;
        struct {
            int action; // NUI_EVT_TRAY_*
            int id;     // the id given to nui_wsi_create_tray_icon
        } tray;
        struct {
            char* text; // UTF-8, NUL-terminated; the receiver frees it with nui_wsi_free
            int length; // bytes, without the NUL
        } instance;
        struct {
            char* paths; // count UTF-8 paths, each one with its NUL; the receiver
                         // frees them (all at once) with nui_wsi_free
            int count;
            int x;       // where they were dropped, client coordinates
            int y;
        } drop;
    };
} NuiEvent;

// Event Handling
int nui_evt_wait(NuiEvent* event);
int nui_evt_poll(NuiEvent* event);

// Mouse wheel. NUI_EVT_WHEEL_AS_KEYS (default, legacy) turns each notch into a
// '+' / '-' KEY_DOWN, as Wagner's plots expect; NUI_EVT_WHEEL_EVENTS delivers
// NUI_EVT_TYPE_MOUSE_WHEEL instead.
#define NUI_EVT_WHEEL_AS_KEYS 0
#define NUI_EVT_WHEEL_EVENTS  1
void nui_evt_set_wheel_mode(NuiWindow* win, int mode);

// Thread-safe: queues a NUI_EVT_TYPE_USER for win and wakes nui_evt_wait.
// Returns 1 if queued.
int nui_evt_post_user(NuiWindow* win, int code, void* data);

// Like nui_evt_wait, but gives up after timeout_ms (< 0 = forever). Returns
// 1 with an event, 0 on timeout (event->type = NUI_EVT_TYPE_NONE) and on quit.
int nui_evt_wait_timeout(NuiEvent* event, int timeout_ms);

// Thread-safe: wakes the thread blocked in nui_evt_wait / nui_evt_wait_timeout
// for win, e.g. from a reader thread that has new data for the UI. The wait
// returns a NUI_EVT_TYPE_USER for win with user.code = NUI_EVT_USER_WAKEUP and
// user.data = NULL: it is nui_evt_post_user with a reserved code, coalesced.
// While one wakeup is on its way (posted, not yet taken in by the event
// loop), further calls add nothing, so it can be called for every chunk of
// data without filling the queue or blocking. win must outlive the call.
#define NUI_EVT_USER_WAKEUP (-2147483647 - 1) // INT_MIN; reserved for nui_evt_wakeup
void nui_evt_wakeup(NuiWindow* win);


#ifdef __cplusplus
}
#endif

#endif // NUI_EVT_H
