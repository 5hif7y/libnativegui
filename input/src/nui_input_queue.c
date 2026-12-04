#include "../include/nui_input.h"
#include <string.h>

#define MAX_EVENTS 1024

typedef struct {
    NG_Event events[MAX_EVENTS];
    int head;
    int tail;
} EventQueue;

static EventQueue g_queue;

extern void ue_backend_init(UE_Subsystem subsys);
extern void ue_backend_quit(void);

// Basic init
int ue_init(UE_Subsystem subsys) {
    g_queue.head = 0;
    g_queue.tail = 0;
    ue_backend_init(subsys);
    return 1;
}

void ue_quit(void) {
    ue_backend_quit();
}

void ue_push_event(const NG_Event* event) {
    int next_tail = (g_queue.tail + 1) % MAX_EVENTS;
    if (next_tail != g_queue.head) {
        g_queue.events[g_queue.tail] = *event;
        g_queue.tail = next_tail;
    }
}

int ue_poll_event(NG_Event* event) {
    ue_pump_events(); // Flush OS queue to our queue
    if (g_queue.head != g_queue.tail) {
        *event = g_queue.events[g_queue.head];
        g_queue.head = (g_queue.head + 1) % MAX_EVENTS;
        return 1;
    }
    return 0;
}

int ue_wait_event(NG_Event* event) {
    while (g_queue.head == g_queue.tail) {
        ue_wait_for_events(); // Blocks until OS event arrives
        ue_pump_events();
    }
    *event = g_queue.events[g_queue.head];
    g_queue.head = (g_queue.head + 1) % MAX_EVENTS;
    return 1;
}

int ue_wait_event_timeout(NG_Event* event, int timeout_ms) {
    if (timeout_ms < 0) return ue_wait_event(event);
    uint64_t deadline = ue_get_ticks() + (uint64_t)timeout_ms;
    ue_pump_events();
    while (g_queue.head == g_queue.tail) {
        uint64_t now = ue_get_ticks();
        if (now >= deadline) return 0;
        ue_wait_for_events_timeout((int)(deadline - now));
        ue_pump_events();
    }
    *event = g_queue.events[g_queue.head];
    g_queue.head = (g_queue.head + 1) % MAX_EVENTS;
    return 1;
}

void ue_wait_for_events(void) {
    ue_wait_for_events_timeout(-1);
}
