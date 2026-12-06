// ctest-label: visible  (maps a window (X11); read by CMakeLists.txt)
// Automated checks for window functions: titles (UTF-8, long, NULL; read back
// from the window system), DPI awareness, present, request_redraw, show and
// focus. Win32 and X11.
//
// The show / focus / expose part maps a window, so on X11 this test carries
// the CTest label "visible" (run it under Xvfb: repo-feedback's
// x11-headless-ctest.sh does). On Win32 that part is skipped, so nothing
// appears on the screen; there the test only checks what a hidden window can.
//
// Build (Developer prompt, repo root, after building the library):
//   cl /nologo /MD /Iinclude examples\nui_wsi_window_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_wsi_window_test.exe
// Linux (X11):
//   cc -Iinclude examples/nui_wsi_window_test.c build/libnativegui.a -lX11 -lm -o build/nui_wsi_window_test
#ifdef _WIN32
#include <windows.h>
#else
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "nui.h"
#include "nui_internal.h" // native handles, to read titles and pixels back

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// The title the window system has, as UTF-8 (malloc'd; NULL if none).
static char* native_title(NuiWindow* w) {
#ifdef _WIN32
    int n = GetWindowTextLengthW((HWND)w->hwnd);
    wchar_t* wt = (wchar_t*)calloc((size_t)n + 1, sizeof(wchar_t));
    if (!wt) return NULL;
    GetWindowTextW((HWND)w->hwnd, wt, n + 1);
    int len = WideCharToMultiByte(CP_UTF8, 0, wt, -1, NULL, 0, NULL, NULL);
    char* s = (char*)malloc((size_t)len);
    if (s) WideCharToMultiByte(CP_UTF8, 0, wt, -1, s, len, NULL, NULL);
    free(wt);
    return s;
#else
    // _NET_WM_NAME (UTF8_STRING) is what window managers show.
    Display* d = (Display*)w->dpy;
    Atom type;
    int fmt;
    unsigned long n = 0, after = 0;
    unsigned char* data = NULL;
    if (XGetWindowProperty(d, (Window)w->win, XInternAtom(d, "_NET_WM_NAME", False), 0, 65536, False,
                           XInternAtom(d, "UTF8_STRING", False), &type, &fmt, &n, &after, &data) != Success || !data)
        return NULL;
    char* s = (char*)malloc(n + 1);
    if (s) { memcpy(s, data, n); s[n] = '\0'; }
    XFree(data);
    return s;
#endif
}

static int title_is(NuiWindow* w, const char* want) {
    char* t = native_title(w);
    int ok = t && strcmp(t, want) == 0;
    if (!ok) printf("  title: \"%.60s\" (wanted \"%.60s\")\n", t ? t : "(none)", want);
    free(t);
    return ok;
}

#ifndef _WIN32
static int wait_visible(NuiWindow* w, int visible) {
    NuiEvent ev;
    for (int i = 0; i < 200; i++) {
        if (nui_wsi_is_window_visible(w) == visible) return 1;
        while (nui_evt_poll(&ev)) {}
        nui_evt_wait_timeout(&ev, 10);
    }
    return nui_wsi_is_window_visible(w) == visible;
}

static void visible_part(NuiWindow* w) {
    Display* d = (Display*)w->dpy;
    nui_wsi_show_window(w, 1);
    CHECK(wait_visible(w, 1), "show_window(1): visible");

    // present puts the backbuffer on the window.
    int bw = 0, bh = 0;
    uint32_t* bb = nui_wsi_get_backbuffer(w, &bw, &bh);
    for (int i = 0; i < bw * bh; i++) bb[i] = 0xFF123456u;
    nui_wsi_present(w);
    XSync(d, False);
    XImage* img = XGetImage(d, (Window)w->win, 5, 5, 1, 1, AllPlanes, ZPixmap);
    unsigned long pix = img ? XGetPixel(img, 0, 0) & 0xFFFFFF : 0;
    if (img) XDestroyImage(img);
    CHECK(pix == 0x123456, "present: the window shows the backbuffer (%06lX)", pix);

    // request_redraw: an expose event for this window soon.
    NuiEvent ev;
    while (nui_evt_poll(&ev)) {}
    nui_wsi_request_redraw(w);
    int exposed = 0;
    uint64_t t0 = nui_wsi_get_ticks();
    while (!exposed && nui_wsi_get_ticks() - t0 < 2000)
        if (nui_evt_wait_timeout(&ev, 100) && ev.type == NUI_EVT_TYPE_WINDOW_EXPOSE && ev.window == w) exposed = 1;
    CHECK(exposed, "request_redraw: an expose event");

    nui_wsi_show_window(w, 0);
    CHECK(wait_visible(w, 0), "show_window(0): hidden");
    nui_wsi_focus_window(w);
    CHECK(wait_visible(w, 1), "focus_window shows a hidden window");
    nui_wsi_show_window(w, 0);
    wait_visible(w, 0);
}
#endif

int main(void) {
    nui_wsi_enable_high_dpi();   // before the first window
    nui_wsi_enable_high_dpi();   // twice is harmless

    const char* utf8_title = "nui_wsi_window_test \xc3\xb1 \xe2\x82\xac \xe2\x9c\x93";
    NuiWindow* w = nui_wsi_create_window(utf8_title, 160, 100);
    CHECK(w != NULL, "window");
    if (!w) { printf("%d checks, %d failures\n", checks, fails); return 1; }
    CHECK(!nui_wsi_is_window_visible(w), "created hidden");
    float scale = nui_wsi_get_dpi_scale(w);
    CHECK(scale >= 0.5f && scale <= 8.0f, "dpi scale %.2f", scale);
    CHECK(title_is(w, utf8_title), "title from create_window, UTF-8");

    nui_wsi_set_window_title(w, "plain");
    CHECK(title_is(w, "plain"), "set_window_title: ASCII");
    nui_wsi_set_window_title(w, "A\xc3\xb1\xe2\x82\xac \xf0\x9f\x98\x80");
    CHECK(title_is(w, "A\xc3\xb1\xe2\x82\xac \xf0\x9f\x98\x80"), "set_window_title: UTF-8, outside the BMP too");
    char longt[301];
    for (int i = 0; i < 300; i++) longt[i] = (char)('a' + i % 26);
    longt[300] = '\0';
    nui_wsi_set_window_title(w, longt);
    CHECK(title_is(w, longt), "set_window_title: 300 characters");
    nui_wsi_set_window_title(w, NULL);
    char* t = native_title(w);
    CHECK(!t || t[0] == '\0', "set_window_title(NULL): empty");
    free(t);
    nui_wsi_set_window_title(NULL, "x");

    // A hidden window: present and request_redraw are harmless.
    nui_gfx_clear(w, 0x000000);
    nui_wsi_present(w);
    nui_wsi_request_redraw(w);
    nui_wsi_present(NULL);
    nui_wsi_request_redraw(NULL);
    nui_wsi_focus_window(NULL);
    nui_wsi_show_window(NULL, 1);
    CHECK(!nui_wsi_is_window_visible(w), "still hidden");

#ifdef _WIN32
    printf("Win32: show / focus / expose checks skipped (they would show a window)\n");
#else
    visible_part(w);
#endif
    nui_wsi_destroy_window(w);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
