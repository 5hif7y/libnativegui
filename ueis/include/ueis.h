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

// Exactly 32 bytes!
typedef struct {
    uint32_t type;         // 4 bytes: NG_EventType
    uint32_t window_id;    // 4 bytes: Origin Window
    uint64_t timestamp;    // 8 bytes: High-res time
    union {                // 16 bytes payload max
        struct { uint16_t scancode; uint16_t keycode; uint32_t mod; } key;
        struct { int16_t x; int16_t y; int16_t dx; int16_t dy; } mouse_move;
        struct { int16_t x; int16_t y; uint8_t button; uint8_t clicks; } mouse_btn;
        struct { float dx; float dy; } wheel;
        struct { int16_t w; int16_t h; } window;
        char text[16];     // UTF-8 payload
    } data;
} NG_Event;

// Library Init / Quit
int ue_init(UE_Subsystem subsys);
void ue_quit(void);

// Event API
int ue_poll_event(NG_Event* event);
int ue_wait_event(NG_Event* event);

// Pumping - Backend specific
void ue_pump_events(void);
void ue_wait_for_events(void);

// Queue pushing (used by backends)
void ue_push_event(const NG_Event* event);

#ifdef __cplusplus
}
#endif

#endif // LIBNATIVEUEIS_H
