// Pluggable event backend (module evt): nui_evt_set_backend and the public
// nui_evt_poll / nui_evt_wait / nui_evt_wait_timeout, which read the
// platform's native source (nui__evt_native_* in nui_wsi_win32.c / nui_wsi_x11.c) or
// the installed backend. See nui_evt_backend.h for the contract.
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
#include "nui_internal.h"
#include "nui_evt_backend.h"

static NuiEventBackend backend;
static int backend_set = 0;
// > 0 while a backend callback runs: nui_evt_* then read the native source,
// so a backend can wrap it.
static int in_backend = 0;

void nui_evt_set_backend(const NuiEventBackend* b) {
    if (b && b->poll_event) {
        backend = *b;
        backend_set = 1;
    } else {
        memset(&backend, 0, sizeof(backend));
        backend_set = 0;
    }
}

int nui_evt_get_backend(NuiEventBackend* out) {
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

/* ---- Pen data of the last event (nui_evt_get_pointer) ----------------------
 * The native queues keep a NuiEvtPointer next to each mouse event and hand
 * it over here when they pop it (nui__evt_set_pointer); events from a
 * backend get theirs from nui_evt_backend_set_pointer or the defaults. */
static NuiEvtPointer last_pointer;
static int last_pointer_valid = 0;
static unsigned pointer_seq = 0; // bumped on every set: did a callback set it?

static int is_pointer_event(int type) {
    return type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN || type == NUI_EVT_TYPE_MOUSE_BUTTON_UP ||
           type == NUI_EVT_TYPE_MOUSE_MOTION;
}

void nui__evt_pointer_mouse(NuiEvtPointer* p, int buttons_held) {
    memset(p, 0, sizeof(*p));
    p->kind = NUI_EVT_POINTER_MOUSE;
    p->pressure = buttons_held ? 0.5f : 0.0f;
}

void nui__evt_set_pointer(const NuiEvtPointer* p) {
    pointer_seq++;
    if (p) {
        last_pointer = *p;
        last_pointer_valid = 1;
    } else {
        nui__evt_pointer_mouse(&last_pointer, 0);
        last_pointer_valid = 0;
    }
}

void nui_evt_backend_set_pointer(const NuiEvtPointer* pointer) {
    nui__evt_set_pointer(pointer);
}

int nui_evt_get_pointer(NuiEvtPointer* out) {
    if (out) {
        if (last_pointer_valid) *out = last_pointer;
        else nui__evt_pointer_mouse(out, 0);
    }
    return last_pointer_valid;
}

// After a backend callback returned *event: unless the callback set the pen
// data (nui_evt_backend_set_pointer, or a native pop inside it), a mouse
// event is a plain mouse; DOWN holds a button, UP and MOTION are taken as
// not (the backend does not say).
static void backend_pointer(const NuiEvent* event, unsigned seq0) {
    if (pointer_seq != seq0) return;
    if (is_pointer_event(event->type)) {
        NuiEvtPointer p;
        nui__evt_pointer_mouse(&p, event->type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN);
        nui__evt_set_pointer(&p);
    } else {
        nui__evt_set_pointer(NULL);
    }
}

// The callbacks get a copy, so they may replace or remove the backend.
static int call_poll(const NuiEventBackend* b, NuiEvent* event) {
    unsigned seq0 = pointer_seq;
    in_backend++;
    int r = b->poll_event(b->user_data, event);
    in_backend--;
    if (r) backend_pointer(event, seq0);
    return r;
}

static int call_wait(const NuiEventBackend* b, NuiEvent* event, int timeout_ms) {
    unsigned seq0 = pointer_seq;
    in_backend++;
    int r = b->wait_event(b->user_data, event, timeout_ms);
    in_backend--;
    if (r) backend_pointer(event, seq0);
    return r;
}

static void set_none(NuiEvent* event) {
    memset(event, 0, sizeof(*event));
    event->type = NUI_EVT_TYPE_NONE;
}

// Waits up to timeout_ms (< 0 = no limit) on the backend (and, when
// merging, the native source). Returns 1 with an event, 0 on timeout
// (NUI_EVT_TYPE_NONE) or on a native quit (NUI_EVT_TYPE_QUIT).
static int backend_wait(NuiEvent* event, int timeout_ms) {
    NuiEventBackend b = backend;
    int replace = (b.flags & NUI_EVT_BACKEND_REPLACE) != 0;
    int has_wake = !replace && (b.flags & NUI_EVT_BACKEND_WAKE_HANDLE) != 0;
    uint64_t deadline = timeout_ms >= 0 ? nui_wsi_get_ticks() + (uint64_t)timeout_ms : 0;
    for (;;) {
        if (call_poll(&b, event)) return 1;

        int left = -1;
        if (timeout_ms >= 0) {
            uint64_t now = nui_wsi_get_ticks();
            if (now >= deadline) break;
            left = (int)(deadline - now);
        }
        int slice = (left < 0 || left > NUI_EVT_BACKEND_POLL_MS) ? NUI_EVT_BACKEND_POLL_MS : left;

        if (replace) {
            if (b.wait_event) {
                if (call_wait(&b, event, left)) return 1;
            } else {
                sleep_ms(slice);
            }
            continue;
        }

        // Merge: sleep on the window system (and the wake handle). Without a
        // wake handle, wake up every slice to re-poll the backend.
        int native_wait = has_wake ? left : slice;
        uint64_t t0 = nui_wsi_get_ticks();
        set_none(event);
        if (nui__evt_native_wait_event_timeout(event, native_wait, has_wake ? b.wake_handle : NUI__EVT_NO_WAKE)) return 1;
        if (event->type == NUI_EVT_TYPE_QUIT) return 0;
        if (!has_wake) {
            // The native wait can return early with nothing (X11 without
            // windows): sleep the rest of the slice instead of spinning.
            uint64_t spent = nui_wsi_get_ticks() - t0;
            if (spent < (uint64_t)native_wait) sleep_ms(native_wait - (int)spent);
        }
    }
    set_none(event);
    return 0;
}

static int backend_active(void) {
    return backend_set && in_backend == 0;
}

int nui_evt_poll(NuiEvent* event) {
    if (!event) return 0;
    if (!backend_active()) return nui__evt_native_poll_event(event);
    NuiEventBackend b = backend;
    if (call_poll(&b, event)) return 1;
    if (b.flags & NUI_EVT_BACKEND_REPLACE) return 0;
    return nui__evt_native_poll_event(event);
}

int nui_evt_wait(NuiEvent* event) {
    if (!event) return 0;
    if (!backend_active()) return nui__evt_native_wait_event(event);
    return backend_wait(event, -1);
}

int nui_evt_wait_timeout(NuiEvent* event, int timeout_ms) {
    if (!event) return 0;
    if (!backend_active()) return nui__evt_native_wait_event_timeout(event, timeout_ms, NUI__EVT_NO_WAKE);
    return backend_wait(event, timeout_ms);
}
