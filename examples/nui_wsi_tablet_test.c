// Automated checks for pen / tablet input on Win32 (no tablet needed): the
// window procedure is sent the messages Windows sends for a pen, and the
// answers and resulting events are checked. Never shows the window.
//   - WM_TABLET_QUERYSYSTEMGESTURESTATUS (asked on each pen-down) gets the
//     flags that turn off press-and-hold, tap / barrel feedback and flicks,
//     and queues no event;
//   - a stroke (left button down, motion outside the window, up) keeps the
//     mouse capture until the last button is released.
// What Windows Ink then does with a real pen needs the hardware; it is not
// checked here. X11 has no pen gesture handling, so there is nothing to test.
//
// Build (Developer prompt, from the repo root, after building the library):
//   cl /nologo /Iinclude examples\nui_wsi_tablet_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_wsi_tablet_test.exe
#ifndef _WIN32
#include <stdio.h>
int main(void) { printf("Win32 only (X11 has no pen gesture handling)\n"); return 0; }
#else
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "nui.h"
#include "nui_internal.h" // the HWND of a NuiWindow

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// tpcshrd.h
#define WM_TABLET_QUERYSYSTEMGESTURESTATUS 0x02CC
#define TABLET_DISABLE_PRESSANDHOLD        0x00000001
#define TABLET_DISABLE_PENTAPFEEDBACK      0x00000008
#define TABLET_DISABLE_PENBARRELFEEDBACK   0x00000010
#define TABLET_DISABLE_TOUCHUIFORCEON      0x00000100
#define TABLET_DISABLE_FLICKS              0x00010000

int main(void) {
    NuiWindow* w = nui_wsi_create_window("nui_wsi_tablet_test", 200, 120);
    if (!w) { printf("FAIL: no window\n"); return 1; }
    HWND hwnd = (HWND)w->hwnd;
    NuiEvent ev;
    while (nui_evt_poll(&ev)) {}

    /* system gestures off for the pen */
    LRESULT r = SendMessageW(hwnd, WM_TABLET_QUERYSYSTEMGESTURESTATUS, 0, MAKELPARAM(20, 30));
    CHECK(r & TABLET_DISABLE_PRESSANDHOLD, "press-and-hold off (0x%lx)", (unsigned long)r);
    CHECK(r & TABLET_DISABLE_FLICKS, "flicks off (0x%lx)", (unsigned long)r);
    CHECK((r & TABLET_DISABLE_PENTAPFEEDBACK) && (r & TABLET_DISABLE_PENBARRELFEEDBACK), "tap / barrel feedback off (0x%lx)", (unsigned long)r);
    CHECK(!(r & TABLET_DISABLE_TOUCHUIFORCEON), "touch UI left alone (0x%lx)", (unsigned long)r);
    CHECK(!nui_evt_poll(&ev), "the query queues no event (%d)", ev.type);

    /* a stroke: down inside, motion outside the window, up */
    SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 30));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN && ev.mouse_button.button == 1 &&
          ev.mouse_button.x == 20 && ev.mouse_button.y == 30, "pen down -> left DOWN at 20,30 (%d)", ev.type);
    CHECK(GetCapture() == hwnd, "capture taken on DOWN");
    SendMessageW(hwnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM((WORD)(short)-15, 300));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_MOTION && ev.mouse_motion.x == -15 && ev.mouse_motion.y == 300,
          "motion outside the window keeps its coordinates (%d: %d,%d)", ev.type, ev.mouse_motion.x, ev.mouse_motion.y);
    // The barrel button (right) pressed during the stroke, released first.
    SendMessageW(hwnd, WM_RBUTTONDOWN, MK_LBUTTON | MK_RBUTTON, MAKELPARAM(25, 30));
    SendMessageW(hwnd, WM_RBUTTONUP, MK_LBUTTON, MAKELPARAM(25, 30));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN && ev.mouse_button.button == 3, "right DOWN");
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_UP && ev.mouse_button.button == 3, "right UP");
    CHECK(GetCapture() == hwnd, "capture kept while the left button is still down");
    SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM((WORD)(short)-15, 300));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_UP && ev.mouse_button.button == 1, "pen up -> left UP");
    CHECK(GetCapture() == NULL, "capture released with the last button");

    nui_wsi_destroy_window(w);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
#endif
