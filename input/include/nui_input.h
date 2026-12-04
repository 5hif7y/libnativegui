#ifndef LIBNATIVEUEIS_H
#define LIBNATIVEUEIS_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UE_SUBSYS_GUI = 0,
    UE_SUBSYS_TUI
} UE_Subsystem;

typedef enum {
    NG_EVENT_NONE = 0,
    NG_EVENT_QUIT,
    NG_EVENT_WINDOW_RESIZED,
    NG_EVENT_KEY_DOWN,
    NG_EVENT_KEY_UP,
    NG_EVENT_TEXT_INPUT,
    NG_EVENT_MOUSE_MOVE,
    NG_EVENT_MOUSE_DOWN,
    NG_EVENT_MOUSE_UP,
    NG_EVENT_MOUSE_WHEEL
} NG_EventType;

// Key codes (data.key.keycode): Win32 virtual-key codes, the same values as
// libnativegui's GW_KEY_*. Letters are 'A'..'Z' and digits '0'..'9' whatever
// the case; the typed text comes as NG_EVENT_TEXT_INPUT.
#define UE_KEY_BACKSPACE 0x08
#define UE_KEY_TAB       0x09
#define UE_KEY_ENTER     0x0D
#define UE_KEY_ESCAPE    0x1B
#define UE_KEY_SPACE     0x20
#define UE_KEY_PAGEUP    0x21
#define UE_KEY_PAGEDOWN  0x22
#define UE_KEY_END       0x23
#define UE_KEY_HOME      0x24
#define UE_KEY_LEFT      0x25
#define UE_KEY_UP        0x26
#define UE_KEY_RIGHT     0x27
#define UE_KEY_DOWN      0x28
#define UE_KEY_INSERT    0x2D
#define UE_KEY_DELETE    0x2E
#define UE_KEY_F1        0x70   // F1..F12 = 0x70..0x7B

// Modifiers (data.key.mod, data.mouse_btn.mod): the same bits as GW_MOD_*.
#define UE_MOD_SHIFT     (1 << 0)
#define UE_MOD_CTRL      (1 << 1)
#define UE_MOD_ALT       (1 << 2)

// Exactly 32 bytes!
typedef struct {
    uint32_t type;         // 4 bytes: NG_EventType
    uint32_t window_id;    // 4 bytes: Origin Window
    uint64_t timestamp;    // 8 bytes: milliseconds, monotonic clock (ue_get_ticks)
    union {                // 16 bytes payload max
        struct { uint16_t scancode; uint16_t keycode; uint32_t mod; } key;
        struct { int16_t x; int16_t y; int16_t dx; int16_t dy; } mouse_move;
        // button: 1 = left, 2 = middle, 3 = right; mod: UE_MOD_*
        struct { int16_t x; int16_t y; uint8_t button; uint8_t clicks; uint8_t mod; } mouse_btn;
        // In notches: dy > 0 = away from the user (scroll up), dx > 0 =
        // right. x, y: the pointer (TUI: the cell).
        struct { float dx; float dy; int16_t x; int16_t y; } wheel;
        struct { int16_t w; int16_t h; } window;
        char text[16];     // UTF-8 payload
    } data;
} NG_Event;

// Fails to compile if NG_Event is not 32 bytes.
typedef char ue_ng_event_is_32_bytes[sizeof(NG_Event) == 32 ? 1 : -1];

// Library Init / Quit
int ue_init(UE_Subsystem subsys);
void ue_quit(void);

// Event API
int ue_poll_event(NG_Event* event);
int ue_wait_event(NG_Event* event);
// Like ue_wait_event, but gives up after timeout_ms (< 0 = forever):
// returns 1 with an event, 0 on timeout.
int ue_wait_event_timeout(NG_Event* event, int timeout_ms);

// Pumping - Backend specific
void ue_pump_events(void);
void ue_wait_for_events(void);
// Blocks until the OS has input or timeout_ms passes (< 0 = forever).
void ue_wait_for_events_timeout(int timeout_ms);

// An OS object that is signalled / readable while input is waiting, to wait
// on it next to other sources (e.g. libnativegui's NUI_EVT_BACKEND_WAKE_HANDLE):
// Win32 TUI: the console input HANDLE; POSIX TUI: the stdin descriptor;
// -1 when there is none (GUI mode, or stdin closed).
intptr_t ue_get_wait_handle(void);

// Milliseconds from an arbitrary monotonic origin (the clock of timestamp).
uint64_t ue_get_ticks(void);

// Queue pushing (used by backends). Not thread-safe: push from the thread
// that reads the events.
void ue_push_event(const NG_Event* event);

// Terminal input parser (the POSIX backend's; usable on any platform, e.g.
// for a pty or a socket): turns len bytes of VT/xterm input (UTF-8 text,
// control keys, CSI / SS3 key sequences, SGR mouse reports) into events
// pushed on the queue. Returns the bytes consumed: an incomplete sequence at
// the end is left for the next call, unless flush is set, in which case it
// is taken as typed (a lone ESC is the Escape key). Terminals report no key
// releases, so there are no NG_EVENT_KEY_UP.
int ue_parse_ansi_input(const char* data, int len, int flush);

#ifdef __cplusplus
}
#endif

#endif // LIBNATIVEUEIS_H
