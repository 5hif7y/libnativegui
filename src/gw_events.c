// Pluggable event backend (feature/event-backend): GW_SetEventBackend and
// the public GW_PollEvent / GW_WaitEvent / GW_WaitEventTimeout, which read
// the platform's native source (gw_native_* in gw_win32.c / gw_x11.c) or
// the installed backend. See gw.h for the contract.
#include <string.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <time.h>
#include <errno.h>
#endif
#include "gw_internal.h"

static GW_EventBackend backend;
static int backend_set = 0;
// > 0 while a backend callback runs: GW_*Event then read the native source,
// so a backend can wrap it.
static int in_backend = 0;

void GW_SetEventBackend(const GW_EventBackend* b) {
    if (b && b->PollEvent) {
        backend = *b;
        backend_set = 1;
    } else {
        memset(&backend, 0, sizeof(backend));
        backend_set = 0;
    }
}

int GW_GetEventBackend(GW_EventBackend* out) {
    if (out) {
        if (backend_set) *out = backend;
        else memset(out, 0, sizeof(*out));
    }
    return backend_set;
}

static void sleep_ms(int ms) {
    if (ms <= 0) return;
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {}
#endif
}

// The callbacks get a copy, so they may replace or remove the backend.
static int call_poll(const GW_EventBackend* b, GW_Event* event) {
    in_backend++;
    int r = b->PollEvent(b->user_data, event);
    in_backend--;
    return r;
}

static int call_wait(const GW_EventBackend* b, GW_Event* event, int timeout_ms) {
    in_backend++;
    int r = b->WaitEvent(b->user_data, event, timeout_ms);
    in_backend--;
    return r;
}

static void set_none(GW_Event* event) {
    memset(event, 0, sizeof(*event));
    event->type = GW_EVENT_NONE;
}

// Waits up to timeout_ms (< 0 = no limit) on the backend (and, when
// merging, the native source). Returns 1 with an event, 0 on timeout
// (GW_EVENT_NONE) or on a native quit (GW_EVENT_QUIT).
static int backend_wait(GW_Event* event, int timeout_ms) {
    GW_EventBackend b = backend;
    int replace = (b.flags & GW_EVENTS_REPLACE) != 0;
    int has_wake = !replace && (b.flags & GW_EVENTS_WAKE_HANDLE) != 0;
    uint64_t deadline = timeout_ms >= 0 ? GW_GetTicks() + (uint64_t)timeout_ms : 0;
    for (;;) {
        if (call_poll(&b, event)) return 1;

        int left = -1;
        if (timeout_ms >= 0) {
            uint64_t now = GW_GetTicks();
            if (now >= deadline) break;
            left = (int)(deadline - now);
        }
        int slice = (left < 0 || left > GW_EVENTS_POLL_MS) ? GW_EVENTS_POLL_MS : left;

        if (replace) {
            if (b.WaitEvent) {
                if (call_wait(&b, event, left)) return 1;
            } else {
                sleep_ms(slice);
            }
            continue;
        }

        // Merge: sleep on the window system (and the wake handle). Without a
        // wake handle, wake up every slice to re-poll the backend.
        int native_wait = has_wake ? left : slice;
        uint64_t t0 = GW_GetTicks();
        set_none(event);
        if (gw_native_wait_event_timeout(event, native_wait, has_wake ? b.wake_handle : GW_NO_WAKE)) return 1;
        if (event->type == GW_EVENT_QUIT) return 0;
        if (!has_wake) {
            // The native wait can return early with nothing (X11 without
            // windows): sleep the rest of the slice instead of spinning.
            uint64_t spent = GW_GetTicks() - t0;
            if (spent < (uint64_t)native_wait) sleep_ms(native_wait - (int)spent);
        }
    }
    set_none(event);
    return 0;
}

static int backend_active(void) {
    return backend_set && in_backend == 0;
}

int GW_PollEvent(GW_Event* event) {
    if (!event) return 0;
    if (!backend_active()) return gw_native_poll_event(event);
    GW_EventBackend b = backend;
    if (call_poll(&b, event)) return 1;
    if (b.flags & GW_EVENTS_REPLACE) return 0;
    return gw_native_poll_event(event);
}

int GW_WaitEvent(GW_Event* event) {
    if (!event) return 0;
    if (!backend_active()) return gw_native_wait_event(event);
    return backend_wait(event, -1);
}

int GW_WaitEventTimeout(GW_Event* event, int timeout_ms) {
    if (!event) return 0;
    if (!backend_active()) return gw_native_wait_event_timeout(event, timeout_ms, GW_NO_WAKE);
    return backend_wait(event, timeout_ms);
}
