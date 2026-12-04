#include "../include/nui_input.h"
#include <string.h>

#define MAX_EVENTS 1024

typedef struct {
    NuiInputEvent events[MAX_EVENTS];
    int head;
    int tail;
} EventQueue;

static EventQueue g_queue;

extern void nui__input_backend_init(NuiInputSubsystem subsys);
extern void nui__input_backend_quit(void);

// Basic init
int nui_input_init(NuiInputSubsystem subsys) {
    g_queue.head = 0;
    g_queue.tail = 0;
    nui__input_backend_init(subsys);
    return 1;
}

void nui_input_quit(void) {
    nui__input_backend_quit();
}

void nui_input_push_event(const NuiInputEvent* event) {
    int next_tail = (g_queue.tail + 1) % MAX_EVENTS;
    if (next_tail != g_queue.head) {
        g_queue.events[g_queue.tail] = *event;
        g_queue.tail = next_tail;
    }
}

int nui_input_poll_event(NuiInputEvent* event) {
    nui_input_pump_events(); // Flush OS queue to our queue
    if (g_queue.head != g_queue.tail) {
        *event = g_queue.events[g_queue.head];
        g_queue.head = (g_queue.head + 1) % MAX_EVENTS;
        return 1;
    }
    return 0;
}

int nui_input_wait_event(NuiInputEvent* event) {
    while (g_queue.head == g_queue.tail) {
        nui_input_wait_for_events(); // Blocks until OS event arrives
        nui_input_pump_events();
    }
    *event = g_queue.events[g_queue.head];
    g_queue.head = (g_queue.head + 1) % MAX_EVENTS;
    return 1;
}

int nui_input_wait_event_timeout(NuiInputEvent* event, int timeout_ms) {
    if (timeout_ms < 0) return nui_input_wait_event(event);
    uint64_t deadline = nui_input_get_ticks() + (uint64_t)timeout_ms;
    nui_input_pump_events();
    while (g_queue.head == g_queue.tail) {
        uint64_t now = nui_input_get_ticks();
        if (now >= deadline) return 0;
        nui_input_wait_for_events_timeout((int)(deadline - now));
        nui_input_pump_events();
    }
    *event = g_queue.events[g_queue.head];
    g_queue.head = (g_queue.head + 1) % MAX_EVENTS;
    return 1;
}

void nui_input_wait_for_events(void) {
    nui_input_wait_for_events_timeout(-1);
}
