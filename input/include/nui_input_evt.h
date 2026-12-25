#ifndef NUI_INPUT_EVT_H
#define NUI_INPUT_EVT_H

/* Bridge from nui_input to libnativegui's pluggable event backend
 * (nui_evt_set_backend, nui_evt_backend.h). Built as its own library,
 * nui_input_evt_backend, so neither nui_input nor nativegui depends on the
 * other.
 *
 * Typical use: a program with GW windows that also reads the terminal.
 *
 *     nui_input_init(NUI_INPUT_SUBSYS_TUI);
 *     NuiInputEvtBridge bridge;
 *     NuiEventBackend backend;
 *     nui_input_evt_backend(&backend, &bridge, NULL, NUI_EVT_BACKEND_MERGE);
 *     nui_evt_set_backend(&backend);
 *     while (nui_evt_wait(&ev)) ...   // window and terminal events
 *
 * In merge mode use the TUI subsystem: in GUI mode on Win32 nui_input pumps
 * the same window messages libnativegui does, so they would come twice. The
 * GUI subsystem fits NUI_EVT_BACKEND_REPLACE (nui_input then pumps the
 * messages; GW's own events of those windows are not read). */

#include "nui.h"
#include "nui_evt_backend.h"
#include "nui_input.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NuiInputEvtBridge {
    NuiWindow* window;      // put in NuiEvent.window (may be NULL)
    NuiEvent pending;       // second half of a translated event
    int has_pending;
} NuiInputEvtBridge;

// Translates one NuiInputEvent into up to two NuiEvents (a character outside
// the BMP is two UTF-16 NUI_EVT_TYPE_TEXT_INPUT where wchar_t is 16 bits). Returns
// how many were written to out (0: no GW equivalent). Wheel notches become
// GW deltas of 120; key codes and modifiers carry over unchanged.
// NuiInputEvent has no pen data, so the bridge's mouse events read as
// NUI_EVT_POINTER_MOUSE in nui_evt_get_pointer (pressure 0.5 on a DOWN).
int nui_input_evt_translate(const NuiInputEvent* in, NuiEvent out[2], NuiWindow* window);

// Fills *backend with an event backend that reads nui_input (nui_input_init
// must have been called) through bridge, which must outlive it. flags:
// NUI_EVT_BACKEND_MERGE or NUI_EVT_BACKEND_REPLACE; in merge mode the
// nui_input wait handle (console input / stdin) is used as the wake handle
// when there is one.
void nui_input_evt_backend(NuiEventBackend* backend, NuiInputEvtBridge* bridge, NuiWindow* window, int flags);

#ifdef __cplusplus
}
#endif

#endif // NUI_INPUT_EVT_H
