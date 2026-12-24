#ifndef NUI_EVT_BACKEND_H
#define NUI_EVT_BACKEND_H

/* ------------------------------------------------------------------------
 * Pluggable event backend (module evt, src/nui_evt_backend.c). An external
 * event source (nui_input, a test injector, a gamepad or replay layer...)
 * can feed the nui_evt_poll / nui_evt_wait / nui_evt_wait_timeout stream, or
 * replace the native one, without libnativegui depending on it. With no
 * backend set (the default) nothing changes.
 *
 * Events are NuiEvent and the loop calls nui_evt_poll / nui_evt_wait /
 * nui_evt_wait_timeout. nui.h includes this header, so including either
 * one is enough.
 *
 * NUI_EVT_BACKEND_MERGE (default): the backend is polled first, then the
 * native queue (window events, timers, nui_evt_post_user) as usual. While
 * waiting, libnativegui sleeps on the window system and, with
 * NUI_EVT_BACKEND_WAKE_HANDLE, also on wake_handle; without one it re-polls
 * the backend every NUI_EVT_BACKEND_POLL_MS.
 * NUI_EVT_BACKEND_REPLACE: the backend is the only source. The native queue
 * is not read or pumped (posted user events and timers wait there until the
 * backend is removed); if the program has windows the backend must pump the
 * OS queue itself or they stop responding. Waits use wait_event, or re-poll
 * poll_event every NUI_EVT_BACKEND_POLL_MS when it is NULL.
 *
 * Inside the callbacks nui_evt_poll / nui_evt_wait / nui_evt_wait_timeout read
 * the native source directly, so a backend can wrap it (filter, record,
 * translate). Modal loops inside libnativegui (dialogs, popup menus) always
 * read the native source. Not thread-safe: set it on the event-loop thread.
 * ---------------------------------------------------------------------- */

#include <stdint.h>
#include "nui.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NUI_EVT_BACKEND_MERGE       0
#define NUI_EVT_BACKEND_REPLACE     1
#define NUI_EVT_BACKEND_WAKE_HANDLE 2   // wake_handle is valid
#define NUI_EVT_BACKEND_POLL_MS     10

typedef struct NuiEventBackend {
    // Required. Non-blocking: returns 1 and fills *event (window may be
    // NULL or any NuiWindow) if the source has an event, else 0.
    int (*poll_event)(void* user_data, NuiEvent* event);
    // Optional, NUI_EVT_BACKEND_REPLACE only: blocks up to timeout_ms (< 0 =
    // no limit) for an event; 1 with one, 0 on timeout.
    int (*wait_event)(void* user_data, NuiEvent* event, int timeout_ms);
    void* user_data;
    // NUI_EVT_BACKEND_MERGE or NUI_EVT_BACKEND_REPLACE,
    // | NUI_EVT_BACKEND_WAKE_HANDLE
    int flags;
    // NUI_EVT_BACKEND_WAKE_HANDLE, merge mode: an OS object that is
    // signalled / readable while the source has input (Win32: a waitable
    // HANDLE such as an event or the console input; POSIX: a file descriptor
    // such as a pipe or stdin). poll_event must consume what signals it.
    intptr_t wake_handle;
} NuiEventBackend;

// Installs backend (the struct is copied); NULL, or a NULL poll_event,
// restores the native event source. Events already queued on either side
// are kept.
void nui_evt_set_backend(const NuiEventBackend* backend);
// Copies the current backend into *out (if not NULL); returns 1 if one is
// set, 0 for the native source.
int nui_evt_get_backend(NuiEventBackend* out);

// For poll_event / wait_event: attaches pen data (nui_evt_get_pointer) to
// the mouse event the callback is about to return; call it just before
// returning that event. Without it, a backend's mouse events are
// NUI_EVT_POINTER_MOUSE with no pressure, unless the callback took the event
// from nui_evt_poll / nui_evt_wait (wrapping the native source), in which
// case it keeps the native pen data. NULL forgets a previous call.
void nui_evt_backend_set_pointer(const NuiEvtPointer* pointer);

#ifdef __cplusplus
}
#endif

#endif // NUI_EVT_BACKEND_H
