#ifndef LIBNATIVEUEIS_GW_H
#define LIBNATIVEUEIS_GW_H

/* Bridge from libnativeueis to libnativegui's pluggable event backend
 * (nui_evt_set_backend). Built as its own library, nativeueis_gw, so neither
 * nativeueis nor nativegui depends on the other.
 *
 * Typical use: a program with GW windows that also reads the terminal.
 *
 *     ue_init(UE_SUBSYS_TUI);
 *     UE_GWBridge bridge;
 *     NuiEventBackend backend;
 *     ue_gw_backend(&backend, &bridge, NULL, NUI_EVT_BACKEND_MERGE);
 *     nui_evt_set_backend(&backend);
 *     while (GW_WaitEvent(&ev)) ...   // window and terminal events
 *
 * In merge mode use the TUI subsystem: in GUI mode on Win32 ueis pumps the
 * same window messages libnativegui does, so they would come twice. The GUI
 * subsystem fits NUI_EVT_BACKEND_REPLACE (ueis then pumps the messages; GW's own
 * events of those windows are not read). */

#include "gw.h"
#include "nui_input.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct UE_GWBridge {
    GW_Window* window;      // put in GW_Event.window (may be NULL)
    GW_Event pending;       // second half of a translated event
    int has_pending;
} UE_GWBridge;

// Translates one NG_Event into up to two GW_Events (a character outside the
// BMP is two UTF-16 GW_EVENT_TEXT_INPUT where wchar_t is 16 bits). Returns
// how many were written to out (0: no GW equivalent). Wheel notches become
// GW deltas of 120; key codes and modifiers carry over unchanged.
int ue_gw_translate(const NG_Event* in, GW_Event out[2], GW_Window* window);

// Fills *backend with a GW event backend that reads libnativeueis
// (ue_init must have been called) through bridge, which must outlive it.
// flags: NUI_EVT_BACKEND_MERGE or NUI_EVT_BACKEND_REPLACE; in merge mode the ueis wait
// handle (console input / stdin) is used as the wake handle when there is
// one.
void ue_gw_backend(NuiEventBackend* backend, UE_GWBridge* bridge, GW_Window* window, int flags);

#ifdef __cplusplus
}
#endif

#endif // LIBNATIVEUEIS_GW_H
