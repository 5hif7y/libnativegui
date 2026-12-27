// Automated checks for borderless OS fullscreen (feat/fullscreen):
// nui_wsi_set_fullscreen and nui_wsi_is_fullscreen. The state must toggle,
// repeated calls with the same state must be a no-op, and on Win32 the
// client area must grow to cover the monitor while fullscreen and return to
// the exact windowed size afterwards (SetWindowPlacement restore). The
// window stays hidden: SetWindowLong/SetWindowPos work regardless, so no
// window is mapped on screen. Skips without a display (X11). On X11 the
// geometry change is up to the window manager, so only the tracked state is
// checked there.
//
// Build: CMake (NATIVEGUI_BUILD_EXAMPLES), or
//   cl /nologo /Iinclude examples\nui_wsi_fullscreen_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_wsi_fullscreen_test.exe
#include <stdio.h>
#include "nui.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void) {
    const int W = 400, H = 300;
    NuiWindow* win = nui_wsi_create_window("fullscreen test", W, H);
    if (!win) { printf("SKIP: no display\n"); return 0; }

    CHECK(nui_wsi_is_fullscreen(win) == 0, "starts windowed");

    int ww = -1, wh = -1;
    nui_wsi_get_window_size(win, &ww, &wh);
    CHECK(ww == W && wh == H, "windowed size %dx%d", ww, wh);

    // Enter fullscreen.
    nui_wsi_set_fullscreen(win, 1);
    CHECK(nui_wsi_is_fullscreen(win) == 1, "entered fullscreen");
    // Idempotent: asking for the state it is already in changes nothing.
    nui_wsi_set_fullscreen(win, 1);
    CHECK(nui_wsi_is_fullscreen(win) == 1, "fullscreen stays on");

#ifdef _WIN32
    int fw = -1, fh = -1;
    nui_wsi_get_window_size(win, &fw, &fh);
    CHECK(fw >= W && fh >= H && (fw > W || fh > H),
          "fullscreen client grew to %dx%d", fw, fh);
#endif

    // Leave fullscreen; the windowed geometry must come back.
    nui_wsi_set_fullscreen(win, 0);
    CHECK(nui_wsi_is_fullscreen(win) == 0, "left fullscreen");
    nui_wsi_set_fullscreen(win, 0);
    CHECK(nui_wsi_is_fullscreen(win) == 0, "fullscreen stays off");

#ifdef _WIN32
    int rw = -1, rh = -1;
    nui_wsi_get_window_size(win, &rw, &rh);
    CHECK(rw == W && rh == H, "restored size %dx%d", rw, rh);
#endif

    // A NULL window must be safe.
    nui_wsi_set_fullscreen(NULL, 1);
    CHECK(nui_wsi_is_fullscreen(NULL) == 0, "NULL is windowed");

    nui_wsi_destroy_window(win);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
