#ifndef NUI_INPUT_H
#define NUI_INPUT_H

/* nui_input: the input module of libnativeui (formerly libnativeueis,
 * ueis.h): keyboard and mouse events from windows or terminals, polled or
 * waited for (32-byte NuiInputEvent). Standalone: needs neither libnativegui
 * nor the other modules; the bridge to the event loop is nui_input_evt.h.
 * Not thread-safe: init, pump and read the events on one thread. */

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NUI_INPUT_SUBSYS_GUI = 0,
    NUI_INPUT_SUBSYS_TUI
} NuiInputSubsystem;

typedef enum {
    NUI_INPUT_EVENT_NONE = 0,
    NUI_INPUT_EVENT_QUIT,
    NUI_INPUT_EVENT_WINDOW_RESIZED,
    NUI_INPUT_EVENT_KEY_DOWN,
    NUI_INPUT_EVENT_KEY_UP,
    NUI_INPUT_EVENT_TEXT_INPUT,
    NUI_INPUT_EVENT_MOUSE_MOVE,
    NUI_INPUT_EVENT_MOUSE_DOWN,
    NUI_INPUT_EVENT_MOUSE_UP,
    NUI_INPUT_EVENT_MOUSE_WHEEL
} NuiInputEventType;

// Key codes (data.key.keycode): Win32 virtual-key codes, the same values as
// libnativegui's NUI_EVT_KEY_*. Letters are 'A'..'Z' and digits '0'..'9' whatever
// the case; the typed text comes as NUI_INPUT_EVENT_TEXT_INPUT.
#define NUI_INPUT_KEY_BACKSPACE 0x08
#define NUI_INPUT_KEY_TAB       0x09
#define NUI_INPUT_KEY_ENTER     0x0D
#define NUI_INPUT_KEY_ESCAPE    0x1B
#define NUI_INPUT_KEY_SPACE     0x20
#define NUI_INPUT_KEY_PAGEUP    0x21
#define NUI_INPUT_KEY_PAGEDOWN  0x22
#define NUI_INPUT_KEY_END       0x23
#define NUI_INPUT_KEY_HOME      0x24
#define NUI_INPUT_KEY_LEFT      0x25
#define NUI_INPUT_KEY_UP        0x26
#define NUI_INPUT_KEY_RIGHT     0x27
#define NUI_INPUT_KEY_DOWN      0x28
#define NUI_INPUT_KEY_INSERT    0x2D
#define NUI_INPUT_KEY_DELETE    0x2E
#define NUI_INPUT_KEY_F1        0x70   // F1..F12 = 0x70..0x7B

// Modifiers (data.key.mod, data.mouse_btn.mod): the same bits as NUI_EVT_MOD_*.
#define NUI_INPUT_MOD_SHIFT     (1 << 0)
#define NUI_INPUT_MOD_CTRL      (1 << 1)
#define NUI_INPUT_MOD_ALT       (1 << 2)

// Exactly 32 bytes!
typedef struct {
    uint32_t type;         // 4 bytes: NuiInputEventType
    uint32_t window_id;    // 4 bytes: Origin Window
    uint64_t timestamp;    // 8 bytes: milliseconds, monotonic clock (nui_input_get_ticks)
    union {                // 16 bytes payload max
        struct { uint16_t scancode; uint16_t keycode; uint32_t mod; } key;
        struct { int16_t x; int16_t y; int16_t dx; int16_t dy; } mouse_move;
        // button: 1 = left, 2 = middle, 3 = right; mod: NUI_INPUT_MOD_*
        struct { int16_t x; int16_t y; uint8_t button; uint8_t clicks; uint8_t mod; } mouse_btn;
        // In notches: dy > 0 = away from the user (scroll up), dx > 0 =
        // right. x, y: the pointer (TUI: the cell).
        struct { float dx; float dy; int16_t x; int16_t y; } wheel;
        struct { int16_t w; int16_t h; } window;
        char text[16];     // UTF-8 payload
    } data;
} NuiInputEvent;

// Fails to compile if NuiInputEvent is not 32 bytes.
typedef char nui__input_event_is_32_bytes[sizeof(NuiInputEvent) == 32 ? 1 : -1];

// Library Init / Quit
int nui_input_init(NuiInputSubsystem subsys);
void nui_input_quit(void);

// Event API
int nui_input_poll_event(NuiInputEvent* event);
int nui_input_wait_event(NuiInputEvent* event);
// Like nui_input_wait_event, but gives up after timeout_ms (< 0 = forever):
// returns 1 with an event, 0 on timeout.
int nui_input_wait_event_timeout(NuiInputEvent* event, int timeout_ms);

// Pumping - Backend specific
void nui_input_pump_events(void);
void nui_input_wait_for_events(void);
// Blocks until the OS has input or timeout_ms passes (< 0 = forever).
void nui_input_wait_for_events_timeout(int timeout_ms);

// An OS object that is signalled / readable while input is waiting, to wait
// on it next to other sources (e.g. NUI_EVT_BACKEND_WAKE_HANDLE):
// Win32 TUI: the console input HANDLE; POSIX TUI: the stdin descriptor;
// -1 when there is none (GUI mode, or stdin closed).
intptr_t nui_input_get_wait_handle(void);

// Mouse reporting in TUI mode (on by default). Off, the terminal keeps its
// own mouse handling (selecting text, its scrollback) and no mouse events
// come: POSIX stops the xterm mouse modes, Win32 drops ENABLE_MOUSE_INPUT
// (Quick Edit stays off in TUI mode either way). Can be called before or
// after nui_input_init; the setting outlives nui_input_quit.
void nui_input_set_mouse(int enable);

// Milliseconds from an arbitrary monotonic origin (the clock of timestamp).
uint64_t nui_input_get_ticks(void);

// Queue pushing (used by backends). Not thread-safe: push from the thread
// that reads the events.
void nui_input_push_event(const NuiInputEvent* event);

// Terminal input parser (the POSIX backend's; usable on any platform, e.g.
// for a pty or a socket): turns len bytes of VT/xterm input (UTF-8 text,
// control keys, CSI / SS3 key sequences, SGR mouse reports) into events
// pushed on the queue. Returns the bytes consumed: an incomplete sequence at
// the end is left for the next call, unless flush is set, in which case it
// is taken as typed (a lone ESC is the Escape key). Terminals report no key
// releases, so there are no NUI_INPUT_EVENT_KEY_UP.
int nui_input_parse_ansi(const char* data, int len, int flush);

#ifdef __cplusplus
}
#endif

#endif // NUI_INPUT_H
