// Automated checks for pen / tablet input (no tablet needed). Never shows
// the window.
//   Both platforms: nui_evt_get_pointer (pen pressure and tilt) for events
//   of an event backend, with and without nui_evt_backend_set_pointer.
//   Win32: the window procedure is sent the messages Windows sends for a pen
//   and the answers and resulting events are checked:
//   - WM_TABLET_QUERYSYSTEMGESTURESTATUS (asked on each pen-down) gets the
//     flags that turn off press-and-hold, tap / barrel feedback and flicks,
//     and queues no event;
//   - a stroke (left button down, motion outside the window, up) keeps the
//     mouse capture until the last button is released;
//   - pen data: the samples WM_POINTER* would take from GetPointerPenInfo
//     are fed to nui__wsi_win32_pen_sample, and the mouse messages that
//     follow get the pen signature in GetMessageExtraInfo (overridden, as
//     SendMessage cannot set it); plain mouse messages stay a mouse.
//   X11: the XInput 2 valuator mapping (pressure, tilt), the pen device
//   classification, and core ButtonPress / MotionNotify / ButtonRelease
//   (XSendEvent to the unmapped window) picking up a pen raw sample with the
//   same timestamp. Reports whether XInput 2 is active on the display.
// What Windows Ink or the X server then do with a real pen needs the
// hardware; it is not checked here.
//
// Build (Developer prompt, from the repo root, after building the library):
//   cl /nologo /Iinclude examples\nui_wsi_tablet_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_wsi_tablet_test.exe
#ifdef _WIN32
#include <windows.h>
#else
#include <X11/Xlib.h>
#endif
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "nui.h"
#include "nui_internal.h" // the HWND / X window of a NuiWindow, pen internals

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define CLOSE_TO(a, b) (fabs((double)(a) - (double)(b)) < 0.01)

static NuiEvtPointer ptr(void) {
    NuiEvtPointer p;
    memset(&p, 0xAB, sizeof(p));
    nui_evt_get_pointer(&p);
    return p;
}

/* ---- Event backend: pen data attached by the backend, or not ------------ */

static int backend_step = 0;
static int test_poll(void* user, NuiEvent* ev) {
    (void)user;
    memset(ev, 0, sizeof(*ev));
    switch (backend_step++) {
        case 0: {
            ev->type = NUI_EVT_TYPE_MOUSE_BUTTON_DOWN;
            ev->mouse_button.button = 1;
            NuiEvtPointer p;
            memset(&p, 0, sizeof(p));
            p.kind = NUI_EVT_POINTER_PEN;
            p.flags = NUI_EVT_POINTER_HAS_PRESSURE | NUI_EVT_POINTER_HAS_TILT;
            p.pressure = 0.25f;
            p.tilt_x = 10;
            p.tilt_y = -5;
            nui_evt_backend_set_pointer(&p);
            return 1;
        }
        case 1:
            ev->type = NUI_EVT_TYPE_MOUSE_BUTTON_DOWN; // no pen data: a mouse
            ev->mouse_button.button = 1;
            return 1;
        case 2:
            ev->type = NUI_EVT_TYPE_MOUSE_MOTION;
            return 1;
        case 3:
            ev->type = NUI_EVT_TYPE_KEY_DOWN;
            ev->key.keycode = 'A';
            return 1;
    }
    return 0;
}

static void test_backend(void) {
    NuiEventBackend b;
    memset(&b, 0, sizeof(b));
    b.poll_event = test_poll;
    b.flags = NUI_EVT_BACKEND_REPLACE;
    nui_evt_set_backend(&b);
    NuiEvent ev;
    NuiEvtPointer p;
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN, "backend DOWN (%d)", ev.type);
    CHECK(nui_evt_get_pointer(&p) == 1, "pointer event -> 1");
    CHECK(p.kind == NUI_EVT_POINTER_PEN && p.flags == (NUI_EVT_POINTER_HAS_PRESSURE | NUI_EVT_POINTER_HAS_TILT) &&
          CLOSE_TO(p.pressure, 0.25) && CLOSE_TO(p.tilt_x, 10) && CLOSE_TO(p.tilt_y, -5),
          "backend pen data kept (kind %d flags %d p %.2f tilt %.1f,%.1f)", p.kind, p.flags, p.pressure, p.tilt_x, p.tilt_y);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN, "second DOWN");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_MOUSE && p.flags == 0 && CLOSE_TO(p.pressure, 0.5),
          "DOWN without pen data -> mouse, pressure 0.5 (kind %d flags %d p %.2f)", p.kind, p.flags, p.pressure);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_MOTION, "MOTION");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_MOUSE && CLOSE_TO(p.pressure, 0), "MOTION without pen data -> mouse, pressure 0 (%.2f)", p.pressure);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN, "KEY_DOWN");
    CHECK(nui_evt_get_pointer(&p) == 0 && p.kind == NUI_EVT_POINTER_MOUSE && CLOSE_TO(p.pressure, 0), "not a pointer event -> 0, mouse");
    CHECK(!nui_evt_poll(&ev), "backend empty");
    CHECK(nui_evt_get_pointer(NULL) == 0, "NULL out is fine");
    nui_evt_set_backend(NULL);
}

#ifdef _WIN32
/* ---- Win32 ---------------------------------------------------------------- */

// tpcshrd.h
#define WM_TABLET_QUERYSYSTEMGESTURESTATUS 0x02CC
#define TABLET_DISABLE_PRESSANDHOLD        0x00000001
#define TABLET_DISABLE_PENTAPFEEDBACK      0x00000008
#define TABLET_DISABLE_PENBARRELFEEDBACK   0x00000010
#define TABLET_DISABLE_TOUCHUIFORCEON      0x00000100
#define TABLET_DISABLE_FLICKS              0x00010000
// winuser.h (Windows 8)
#define T_WM_POINTERDOWN   0x0246
#define T_PT_TOUCH 2
#define T_PT_PEN   3
#define T_PEN_FLAG_ERASER   0x4
#define T_PEN_MASK_PRESSURE 0x1
#define T_PEN_MASK_TILT_X   0x4
#define T_PEN_MASK_TILT_Y   0x8
#define PEN_EXTRA   ((intptr_t)0xFF515700) // mouse message made from a pen
#define TOUCH_EXTRA ((intptr_t)0xFF515780) // ... from a touch

static void test_platform(NuiWindow* w) {
    HWND hwnd = (HWND)w->hwnd;
    NuiEvent ev;
    NuiEvtPointer p;
    nui__wsi_win32_test_extra_info(1, 0); // plain mouse messages first

    /* system gestures off for the pen */
    LRESULT r = SendMessageW(hwnd, WM_TABLET_QUERYSYSTEMGESTURESTATUS, 0, MAKELPARAM(20, 30));
    CHECK(r & TABLET_DISABLE_PRESSANDHOLD, "press-and-hold off (0x%lx)", (unsigned long)r);
    CHECK(r & TABLET_DISABLE_FLICKS, "flicks off (0x%lx)", (unsigned long)r);
    CHECK((r & TABLET_DISABLE_PENTAPFEEDBACK) && (r & TABLET_DISABLE_PENBARRELFEEDBACK), "tap / barrel feedback off (0x%lx)", (unsigned long)r);
    CHECK(!(r & TABLET_DISABLE_TOUCHUIFORCEON), "touch UI left alone (0x%lx)", (unsigned long)r);
    CHECK(!nui_evt_poll(&ev), "the query queues no event (%d)", ev.type);

    /* a stroke: down inside, motion outside the window, up (a mouse) */
    SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 30));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN && ev.mouse_button.button == 1 &&
          ev.mouse_button.x == 20 && ev.mouse_button.y == 30, "pen down -> left DOWN at 20,30 (%d)", ev.type);
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_MOUSE && p.flags == 0 && CLOSE_TO(p.pressure, 0.5), "mouse DOWN: kind mouse, pressure 0.5 (%d, %.2f)", p.kind, p.pressure);
    CHECK(GetCapture() == hwnd, "capture taken on DOWN");
    SendMessageW(hwnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM((WORD)(short)-15, 300));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_MOTION && ev.mouse_motion.x == -15 && ev.mouse_motion.y == 300,
          "motion outside the window keeps its coordinates (%d: %d,%d)", ev.type, ev.mouse_motion.x, ev.mouse_motion.y);
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_MOUSE && CLOSE_TO(p.pressure, 0.5), "mouse drag: pressure 0.5 (%.2f)", p.pressure);
    // The barrel button (right) pressed during the stroke, released first.
    SendMessageW(hwnd, WM_RBUTTONDOWN, MK_LBUTTON | MK_RBUTTON, MAKELPARAM(25, 30));
    SendMessageW(hwnd, WM_RBUTTONUP, MK_LBUTTON, MAKELPARAM(25, 30));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN && ev.mouse_button.button == 3, "right DOWN");
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_UP && ev.mouse_button.button == 3, "right UP");
    p = ptr();
    CHECK(CLOSE_TO(p.pressure, 0.5), "UP with the left still held: pressure 0.5 (%.2f)", p.pressure);
    CHECK(GetCapture() == hwnd, "capture kept while the left button is still down");
    SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM((WORD)(short)-15, 300));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_UP && ev.mouse_button.button == 1, "pen up -> left UP");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_MOUSE && CLOSE_TO(p.pressure, 0), "last UP: pressure 0 (%.2f)", p.pressure);
    CHECK(GetCapture() == NULL, "capture released with the last button");

    /* pen data: samples as WM_POINTER* takes them, then the mouse messages */
    nui__wsi_win32_test_extra_info(1, PEN_EXTRA);
    nui__wsi_win32_pen_sample(T_PT_PEN, 0, T_PEN_MASK_PRESSURE | T_PEN_MASK_TILT_X | T_PEN_MASK_TILT_Y, 512, 30, -20);
    SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(40, 50));
    // a second sample and motion before the program reads: each event keeps its own
    nui__wsi_win32_pen_sample(T_PT_PEN, 0, T_PEN_MASK_PRESSURE | T_PEN_MASK_TILT_X | T_PEN_MASK_TILT_Y, 2000, 120, -95);
    SendMessageW(hwnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(41, 51));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN && ev.mouse_button.button == 1, "pen DOWN is still left DOWN");
    CHECK(nui_evt_get_pointer(&p) == 1, "pen DOWN -> 1");
    CHECK(p.kind == NUI_EVT_POINTER_PEN && p.flags == (NUI_EVT_POINTER_HAS_PRESSURE | NUI_EVT_POINTER_HAS_TILT) &&
          CLOSE_TO(p.pressure, 0.5) && CLOSE_TO(p.tilt_x, 30) && CLOSE_TO(p.tilt_y, -20),
          "pen DOWN: pressure 512/1024, tilt 30,-20 (kind %d flags %d p %.3f tilt %.1f,%.1f)", p.kind, p.flags, p.pressure, p.tilt_x, p.tilt_y);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_MOTION, "pen MOTION");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_PEN && CLOSE_TO(p.pressure, 1) && CLOSE_TO(p.tilt_x, 90) && CLOSE_TO(p.tilt_y, -90),
          "out-of-range sample clamped: pressure 1, tilt 90,-90 (%.3f, %.1f,%.1f)", p.pressure, p.tilt_x, p.tilt_y);
    SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(41, 51));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_UP, "pen UP");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_PEN && CLOSE_TO(p.pressure, 0) && (p.flags & NUI_EVT_POINTER_HAS_PRESSURE), "pen UP: pressure 0 (%.3f)", p.pressure);
    // hover: no contact, the device reports 0
    nui__wsi_win32_pen_sample(T_PT_PEN, 0, T_PEN_MASK_PRESSURE, 0, 0, 0);
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(60, 60));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_MOTION, "hover MOTION");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_PEN && p.flags == NUI_EVT_POINTER_HAS_PRESSURE && CLOSE_TO(p.pressure, 0) && CLOSE_TO(p.tilt_x, 0),
          "hover: pen, pressure 0, no tilt (flags %d)", p.flags);
    // eraser end
    nui__wsi_win32_pen_sample(T_PT_PEN, T_PEN_FLAG_ERASER, T_PEN_MASK_PRESSURE, 256, 0, 0);
    SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(60, 60));
    SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(60, 60));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN, "eraser DOWN");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_ERASER && CLOSE_TO(p.pressure, 0.25), "eraser: kind eraser, pressure 0.25 (%d, %.3f)", p.kind, p.pressure);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_UP, "eraser UP");
    // touch: the touch signature does not take the pen sample
    nui__wsi_win32_test_extra_info(1, TOUCH_EXTRA);
    SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(70, 70));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN, "touch DOWN");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_TOUCH && p.flags == 0 && CLOSE_TO(p.pressure, 0.5), "touch without a sample: touch, pressure 0.5 (%d, %d)", p.kind, p.flags);
    nui__wsi_win32_pen_sample(T_PT_TOUCH, 0, T_PEN_MASK_PRESSURE, 768, 0, 0);
    SendMessageW(hwnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(71, 71));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_MOTION, "touch MOTION");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_TOUCH && CLOSE_TO(p.pressure, 0.75), "touch sample: pressure 0.75 (%d, %.3f)", p.kind, p.pressure);
    SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(71, 71));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_UP, "touch UP");
    // back to a mouse: the pen sample is not reused
    nui__wsi_win32_test_extra_info(1, 0);
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(80, 80));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_MOTION, "mouse MOTION");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_MOUSE && p.flags == 0 && CLOSE_TO(p.pressure, 0), "mouse after a pen: plain mouse (%d)", p.kind);
    // A pointer id Windows does not know (as if WM_POINTERDOWN came where
    // there is no pen info): nothing breaks, the last sample is unchanged.
    SendMessageW(hwnd, T_WM_POINTERDOWN, MAKEWPARAM(0x7FFE, 0), MAKELPARAM(10, 10));
    while (nui_evt_poll(&ev)) {}
    nui__wsi_win32_test_extra_info(1, TOUCH_EXTRA);
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(81, 81));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_MOTION, "MOTION after a bad pointer id");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_TOUCH && p.flags == NUI_EVT_POINTER_HAS_PRESSURE && CLOSE_TO(p.pressure, 0),
          "unknown pointer id left the last (touch) sample alone (%d, %d)", p.kind, p.flags);
    nui__wsi_win32_test_extra_info(0, 0);
}

#else
/* ---- X11 ------------------------------------------------------------------ */

static void send_core(NuiWindow* w, int type, unsigned button, unsigned state, Time time, int x, int y) {
    Display* d = (Display*)w->dpy;
    XEvent e;
    memset(&e, 0, sizeof(e));
    e.type = type;
    if (type == MotionNotify) {
        e.xmotion.display = d;
        e.xmotion.window = (Window)w->win;
        e.xmotion.root = DefaultRootWindow(d);
        e.xmotion.time = time;
        e.xmotion.x = x;
        e.xmotion.y = y;
        e.xmotion.state = state;
        e.xmotion.same_screen = True;
        XSendEvent(d, (Window)w->win, False, PointerMotionMask, &e);
    } else {
        e.xbutton.display = d;
        e.xbutton.window = (Window)w->win;
        e.xbutton.root = DefaultRootWindow(d);
        e.xbutton.time = time;
        e.xbutton.x = x;
        e.xbutton.y = y;
        e.xbutton.state = state;
        e.xbutton.button = button;
        e.xbutton.same_screen = True;
        XSendEvent(d, (Window)w->win, False, type == ButtonPress ? ButtonPressMask : ButtonReleaseMask, &e);
    }
    XFlush(d);
}

// Next mouse event (skips the rest), up to 2 s.
static int next_mouse(NuiEvent* ev) {
    for (int i = 0; i < 40; i++) {
        if (!nui_evt_wait_timeout(ev, 50)) continue;
        if (ev->type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN || ev->type == NUI_EVT_TYPE_MOUSE_BUTTON_UP ||
            ev->type == NUI_EVT_TYPE_MOUSE_MOTION) return 1;
    }
    ev->type = NUI_EVT_TYPE_NONE;
    return 0;
}

static void test_platform(NuiWindow* w) {
    /* valuator mapping */
    CHECK(CLOSE_TO(nui__wsi_x11_pen_pressure(0, 0, 2047), 0) && CLOSE_TO(nui__wsi_x11_pen_pressure(2047, 0, 2047), 1) &&
          CLOSE_TO(nui__wsi_x11_pen_pressure(1023.5, 0, 2047), 0.5), "pressure 0..2047 -> 0..1");
    CHECK(CLOSE_TO(nui__wsi_x11_pen_pressure(32767.5, 0, 65535), 0.5), "pressure 0..65535 (libinput)");
    CHECK(CLOSE_TO(nui__wsi_x11_pen_pressure(-5, 0, 100), 0) && CLOSE_TO(nui__wsi_x11_pen_pressure(200, 0, 100), 1), "pressure clamped");
    CHECK(CLOSE_TO(nui__wsi_x11_pen_pressure(5, 10, 10), 0), "pressure: empty range -> 0");
    CHECK(CLOSE_TO(nui__wsi_x11_pen_tilt(-64, -64, 63), -64) && CLOSE_TO(nui__wsi_x11_pen_tilt(40, -64, 63), 40), "tilt -64..63 is degrees (wacom)");
    CHECK(CLOSE_TO(nui__wsi_x11_pen_tilt(64, -64, 64), 64), "tilt -64..64 is degrees (libinput)");
    CHECK(CLOSE_TO(nui__wsi_x11_pen_tilt(0, 0, 127), -90) && CLOSE_TO(nui__wsi_x11_pen_tilt(127, 0, 127), 90) &&
          CLOSE_TO(nui__wsi_x11_pen_tilt(63.5, 0, 127), 0), "tilt 0..127 -> -90..90");
    CHECK(CLOSE_TO(nui__wsi_x11_pen_tilt(-200, -1000, 1000), -18), "tilt -1000..1000 -> -90..90 (%.2f)", nui__wsi_x11_pen_tilt(-200, -1000, 1000));
    CHECK(CLOSE_TO(nui__wsi_x11_pen_tilt(3, 0, 0), 0), "tilt: no axis -> 0");

    /* device classification */
    double mn[3] = { 0, -64, -64 }, mx[3] = { 2047, 63, 63 }, val[3] = { 0, 0, 0 };
    double none_mn[3] = { 0, 0, 0 }, none_mx[3] = { 0, 0, 0 };
    nui__wsi_x11_pen_clear_devices();
    CHECK(nui__wsi_x11_pen_add_device(101, "Wacom Intuos S Pen stylus", 0, mn, mx, val), "stylus with pressure: a pen");
    CHECK(nui__wsi_x11_pen_add_device(102, "Wacom Intuos S Pen eraser", 0, mn, mx, val), "eraser: added");
    CHECK(nui__wsi_x11_pen_add_device(103, "Some Tablet Pen (0x8)", 0, none_mn, none_mx, NULL), "\"pen\" in the name, no axes: a pen");
    CHECK(nui__wsi_x11_pen_add_device(104, "ELAN Touchscreen", 1, none_mn, none_mx, NULL), "direct touch: added");
    CHECK(!nui__wsi_x11_pen_add_device(105, "SynPS/2 Synaptics TouchPad", 0, mn, mx, val), "touchpad with pressure: not a pen");
    CHECK(!nui__wsi_x11_pen_add_device(106, "Logitech USB Optical Mouse", 0, none_mn, none_mx, NULL), "mouse: not a pen");
    CHECK(!nui__wsi_x11_pen_add_device(0, "pen", 0, mn, mx, val), "device id 0 rejected");

    /* core events + raw samples with the same timestamp */
    NuiEvent ev;
    NuiEvtPointer p;
    while (nui_evt_poll(&ev)) {}
    const Time t = 500000;
    double v1[3] = { 1023.5, 30, -20 };
    nui__wsi_x11_pen_raw(101, t, 7, v1);
    send_core(w, ButtonPress, 1, 0, t, 20, 30);
    CHECK(next_mouse(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN && ev.mouse_button.button == 1 &&
          ev.mouse_button.x == 20 && ev.mouse_button.y == 30, "pen ButtonPress -> left DOWN at 20,30 (%d)", ev.type);
    CHECK(nui_evt_get_pointer(&p) == 1, "pen DOWN -> 1");
    CHECK(p.kind == NUI_EVT_POINTER_PEN && p.flags == (NUI_EVT_POINTER_HAS_PRESSURE | NUI_EVT_POINTER_HAS_TILT) &&
          CLOSE_TO(p.pressure, 0.5) && CLOSE_TO(p.tilt_x, 30) && CLOSE_TO(p.tilt_y, -20),
          "pen DOWN: pressure 0.5, tilt 30,-20 (kind %d flags %d p %.3f tilt %.1f,%.1f)", p.kind, p.flags, p.pressure, p.tilt_x, p.tilt_y);
    double v2[3] = { 2047, 0, 0 };
    nui__wsi_x11_pen_raw(101, t + 1, 1, v2); // only pressure changes: tilt kept
    send_core(w, MotionNotify, 0, Button1Mask, t + 1, 22, 31);
    CHECK(next_mouse(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_MOTION, "pen motion (%d)", ev.type);
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_PEN && CLOSE_TO(p.pressure, 1) && CLOSE_TO(p.tilt_x, 30) && CLOSE_TO(p.tilt_y, -20),
          "pen motion: pressure 1, tilt kept (%.3f, %.1f,%.1f)", p.pressure, p.tilt_x, p.tilt_y);
    send_core(w, ButtonRelease, 1, Button1Mask, t + 1, 22, 31);
    CHECK(next_mouse(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_UP, "pen UP (%d)", ev.type);
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_PEN && CLOSE_TO(p.pressure, 0), "pen UP: pressure 0 (%d, %.3f)", p.kind, p.pressure);
    // a core event with another time: a mouse
    send_core(w, ButtonPress, 1, 0, t + 50, 5, 5);
    CHECK(next_mouse(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN, "mouse DOWN");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_MOUSE && p.flags == 0 && CLOSE_TO(p.pressure, 0.5), "mouse DOWN: mouse, 0.5 (%d, %.3f)", p.kind, p.pressure);
    send_core(w, MotionNotify, 0, Button1Mask, t + 51, 6, 6);
    CHECK(next_mouse(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_MOTION, "mouse drag");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_MOUSE && CLOSE_TO(p.pressure, 0.5), "mouse drag: 0.5 (%.3f)", p.pressure);
    send_core(w, ButtonRelease, 1, Button1Mask, t + 52, 6, 6);
    CHECK(next_mouse(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_UP, "mouse UP");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_MOUSE && CLOSE_TO(p.pressure, 0), "mouse UP: 0 (%.3f)", p.pressure);
    send_core(w, MotionNotify, 0, 0, t + 53, 7, 7);
    CHECK(next_mouse(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_MOTION, "mouse move");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_MOUSE && CLOSE_TO(p.pressure, 0), "mouse move: 0 (%.3f)", p.pressure);
    // eraser, then touch
    double v3[3] = { 511.75, 0, 0 };
    nui__wsi_x11_pen_raw(102, t + 60, 1, v3);
    send_core(w, ButtonPress, 1, 0, t + 60, 8, 8);
    CHECK(next_mouse(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN, "eraser DOWN");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_ERASER && CLOSE_TO(p.pressure, 0.25), "eraser: kind eraser, 0.25 (%d, %.3f)", p.kind, p.pressure);
    send_core(w, ButtonRelease, 1, Button1Mask, t + 61, 8, 8);
    next_mouse(&ev);
    nui__wsi_x11_pen_raw(104, t + 70, 0, NULL);
    send_core(w, ButtonPress, 1, 0, t + 70, 9, 9);
    CHECK(next_mouse(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN, "touch DOWN");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_TOUCH && p.flags == 0, "touch: kind touch, no pressure (%d, %d)", p.kind, p.flags);
    send_core(w, ButtonRelease, 1, Button1Mask, t + 71, 9, 9);
    next_mouse(&ev);
    // a raw event of a device that is not a pen changes nothing
    nui__wsi_x11_pen_raw(106, t + 80, 1, v1);
    send_core(w, ButtonPress, 3, 0, t + 80, 9, 9);
    CHECK(next_mouse(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN && ev.mouse_button.button == 3, "right DOWN");
    p = ptr();
    CHECK(p.kind == NUI_EVT_POINTER_MOUSE, "raw event of a non-pen device: mouse (%d)", p.kind);
    send_core(w, ButtonRelease, 3, Button3Mask, t + 81, 9, 9);
    next_mouse(&ev);
    nui__wsi_x11_pen_clear_devices();

    int st = nui__wsi_x11_pen_state();
    printf("XInput 2 pen input: %s\n", st < 0 ? "not built (no XInput2.h)" : st ? "active" : "not available (no libXi or extension)");
#ifdef NUI_WSI_X11_XI2
    CHECK(st >= 0, "built with XInput 2: state is 0 or 1 (%d)", st);
#else
    CHECK(st == -1, "built without XInput 2: state -1 (%d)", st);
#endif
}
#endif

int main(void) {
    NuiWindow* w = nui_wsi_create_window("nui_wsi_tablet_test", 200, 120);
    if (!w) { printf("FAIL: no window\n"); return 1; }
    NuiEvent ev;
    while (nui_evt_poll(&ev)) {}

    test_backend();
    test_platform(w);

    nui_wsi_destroy_window(w);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
