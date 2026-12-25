// Automated checks for the libnativegui extensions (feat/portmaster-ui), Win32
// and X11. It synthesizes window messages (Win32) or puts X events back on
// the queue (X11) to test the event paths. Never shows the window. The
// user's clipboard text is saved and restored. --tray also adds a tray icon
// for a moment. Font: $NUI_TEST_FONT or the platform default (test_font).
//
// Build (Developer prompt, from the repo root, after building the library):
//   cl /nologo /Iinclude examples\nui_ext_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_ext_test.exe
// Linux (X11):
//   cc -Iinclude -Isrc examples/nui_ext_test.c build/libnativegui.a -lX11 -lm -lpthread -o build/nui_ext_test
#ifdef _WIN32
#include <windows.h>
#else
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <pthread.h>
#include <unistd.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "nui.h"
#include "nui_internal.h"

static int fails = 0, checks = 0;
/* Test font: $NUI_TEST_FONT (or the old $GW_TEST_FONT), else a platform default. */
static const char* test_font(void) {
    static char cached[1024];
    const char* f = getenv("NUI_TEST_FONT");
    if (!f || !*f) f = getenv("GW_TEST_FONT"); // the name before nui_
    if (f && *f) return f;
    if (!cached[0]) {
        char* found = nui_gfx_find_system_font(NUI_GFX_FONT_UI);
        if (found) {
            snprintf(cached, sizeof(cached), "%s", found);
            nui_wsi_free(found);
        }
    }
    if (cached[0]) return cached;
#ifdef _WIN32
    return "C:\\Windows\\Fonts\\segoeui.ttf";
#else
    return "/usr/share/fonts/TTF/DejaVuSans.ttf";
#endif
}
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t px(NuiWindow* w, int x, int y) {
    int bw, bh;
    uint32_t* bb = nui_wsi_get_backbuffer(w, &bw, &bh);
    return bb[y * bw + x] & 0x00FFFFFF;
}

static int wait_for(NuiEvent* ev, NuiEventType type, int timeout_ms) {
    uint64_t end = nui_wsi_get_ticks() + timeout_ms;
    while (nui_wsi_get_ticks() < end) {
        int left = (int)(end - nui_wsi_get_ticks());
        if (nui_evt_wait_timeout(ev, left > 0 ? left : 0) && ev->type == type) return 1;
    }
    return 0;
}

#ifdef _WIN32
static DWORD WINAPI poster(LPVOID p) {
    Sleep(30);
    nui_evt_post_user((NuiWindow*)p, 42, (void*)(intptr_t)0x1234);
    return 0;
}
#else
static void* poster(void* p) {
    usleep(30 * 1000);
    nui_evt_post_user((NuiWindow*)p, 42, (void*)(intptr_t)0x1234);
    return NULL;
}

/* Puts a synthetic button event at the head of the window's X queue. */
static void put_button(NuiWindow* w, int type, unsigned button, int x, int y, unsigned state, Time t) {
    XEvent xe;
    memset(&xe, 0, sizeof(xe));
    xe.xbutton.type = type;
    xe.xbutton.display = (Display*)w->dpy;
    xe.xbutton.window = (Window)w->win;
    xe.xbutton.button = button;
    xe.xbutton.x = x;
    xe.xbutton.y = y;
    xe.xbutton.state = state;
    xe.xbutton.time = t;
    XPutBackEvent((Display*)w->dpy, &xe);
}

/* Same for a key press of the key that types keysym (0 if not in the keymap). */
static int put_key(NuiWindow* w, KeySym keysym, unsigned state) {
    Display* d = (Display*)w->dpy;
    KeyCode kc = XKeysymToKeycode(d, keysym);
    if (!kc) return 0;
    XEvent xe;
    memset(&xe, 0, sizeof(xe));
    xe.xkey.type = KeyPress;
    xe.xkey.display = d;
    xe.xkey.window = (Window)w->win;
    xe.xkey.keycode = kc;
    xe.xkey.state = state;
    XPutBackEvent(d, &xe);
    return 1;
}
#endif

#ifdef _WIN32
static int notify_calls, track_calls, track_count, track_choice;
static UINT track_state[8];
static wchar_t track_text[64];

static int fake_notify(unsigned long message, void* data) {
    (void)message; (void)data;
    notify_calls++;
    return 1;
}

// Records the HMENU that TrackPopupMenu would show.
static int fake_track(void* native, const NuiMenuItem* items, int count) {
    HMENU menu = (HMENU)native;
    (void)items; (void)count;
    track_calls++;
    track_count = GetMenuItemCount(menu);
    for (int i = 0; i < track_count && i < 8; i++) track_state[i] = GetMenuState(menu, (UINT)i, MF_BYPOSITION);
    track_text[0] = 0;
    GetMenuStringW(menu, 0, track_text, 64, MF_BYPOSITION);
    return track_choice;
}
#endif

int main(int argc, char** argv) {
    int with_tray = argc > 1 && strcmp(argv[1], "--tray") == 0;
    NuiWindow* w = nui_wsi_create_window("nui_ext_test", 200, 120);
    if (!w) { printf("FAIL: no window\n"); return 1; }
#ifdef _WIN32
    HWND hwnd = (HWND)w->hwnd;
#endif
    int bw, bh;
    nui_wsi_get_backbuffer(w, &bw, &bh);
    CHECK(bw == 200 && bh == 120, "backbuffer %dx%d", bw, bh);

    /* clip rect */
    nui_gfx_clear(w, 0x000000);
    nui_gfx_set_clip_rect(w, 10, 10, 20, 20);
    int cx, cy, cw, ch;
    nui_gfx_get_clip_rect(w, &cx, &cy, &cw, &ch);
    CHECK(cx == 10 && cy == 10 && cw == 20 && ch == 20, "clip %d,%d %dx%d", cx, cy, cw, ch);
    nui_gfx_fill_rect(w, 0, 0, 100, 100, 0xFF0000);
    CHECK(px(w, 5, 5) == 0, "outside clip drawn: %06x", px(w, 5, 5));
    CHECK(px(w, 15, 15) == 0xFF0000, "inside clip: %06x", px(w, 15, 15));
    CHECK(px(w, 30, 30) == 0, "clip is exclusive at x+w: %06x", px(w, 30, 30));
    nui_gfx_draw_line(w, 0, 20, 199, 20, 0x00FF00);
    CHECK(px(w, 5, 20) == 0 && px(w, 12, 20) == 0x00FF00, "line clipped: %06x %06x", px(w, 5, 20), px(w, 12, 20));
    nui_gfx_set_clip_rect(w, 190, 110, 50, 50); // partly outside the window
    nui_gfx_get_clip_rect(w, &cx, &cy, &cw, &ch);
    CHECK(cx == 190 && cy == 110 && cw == 10 && ch == 10, "clip intersected: %d,%d %dx%d", cx, cy, cw, ch);
    nui_gfx_reset_clip_rect(w);
    nui_gfx_get_clip_rect(w, &cx, &cy, &cw, &ch);
    CHECK(cx == 0 && cy == 0 && cw == 200 && ch == 120, "reset clip");

    /* blending and shapes */
    nui_gfx_clear(w, 0x000000);
    nui_gfx_fill_rect_blend(w, 0, 0, 10, 10, 0x80FFFFFF);
    uint32_t g = px(w, 5, 5);
    CHECK((g & 0xFF) >= 0x7F && (g & 0xFF) <= 0x81 && (g >> 16) == (g & 0xFF), "50%% white over black: %06x", g);
    nui_gfx_fill_rect_blend(w, 0, 0, 10, 10, 0x00FFFFFF);
    CHECK(px(w, 5, 5) == g, "alpha 0 is a no-op");
    nui_gfx_clear(w, 0x000000);
    nui_gfx_fill_round_rect(w, 20, 20, 60, 40, 12, 0xFF3366CC);
    CHECK(px(w, 50, 40) == 0x3366CC, "round rect center: %06x", px(w, 50, 40));
    CHECK(px(w, 20, 20) == 0, "round rect corner is empty: %06x", px(w, 20, 20));
    CHECK(px(w, 20, 40) == 0x3366CC, "round rect straight edge is exact: %06x", px(w, 20, 40));
    uint32_t edge = px(w, 23, 23); // center (23.5, 23.5) is 12.02 px from the arc center (32, 32): on the edge
    CHECK(edge != 0 && edge != 0x3366CC, "corner is anti-aliased: %06x", edge);
    nui_gfx_clear(w, 0x000000);
    nui_gfx_draw_round_rect(w, 20, 20, 60, 40, 8, 2, 0xFFFFFFFF);
    CHECK(px(w, 50, 40) == 0, "stroke keeps the middle empty: %06x", px(w, 50, 40));
    CHECK(px(w, 50, 20) == 0xFFFFFF, "stroke top edge: %06x", px(w, 50, 20));
    nui_gfx_clear(w, 0x000000);
    nui_gfx_fill_circle(w, 50, 50, 10, 0xFF00FF00);
    CHECK(px(w, 50, 50) == 0x00FF00 && px(w, 50, 38) == 0, "circle: %06x %06x", px(w, 50, 50), px(w, 50, 38));
    nui_gfx_clear(w, 0x000000);
    nui_gfx_draw_line_aa(w, 10.5f, 10.5f, 90.5f, 10.5f, 2.0f, 0xFFFFFFFF);
    CHECK(px(w, 50, 10) == 0xFFFFFF && px(w, 50, 14) == 0, "AA line: %06x %06x", px(w, 50, 10), px(w, 50, 14));

    /* polygons: even-odd, anti-aliased edges, clip */
    nui_gfx_clear(w, 0x000000);
    const float tri[] = { 10, 10, 90, 10, 10, 90 };
    nui_gfx_fill_polygon(w, tri, 3, 0xFF00FF00);
    CHECK(px(w, 20, 20) == 0x00FF00, "polygon inside: %06x", px(w, 20, 20));
    CHECK(px(w, 80, 80) == 0, "polygon outside: %06x", px(w, 80, 80));
    uint32_t diag = px(w, 50, 49); // on the hypotenuse
    CHECK(diag != 0 && diag != 0x00FF00, "polygon edge is anti-aliased: %06x", diag);
    nui_gfx_clear(w, 0x000000);
    // A square with a square hole drawn as one path (outer then inner ring
    // joined): even-odd leaves the hole empty.
    const float ring[] = { 10, 10, 70, 10, 70, 70, 10, 70, 10, 10, 30, 30, 30, 50, 50, 50, 50, 30, 30, 30 };
    nui_gfx_fill_polygon(w, ring, 10, 0xFFFFFFFF);
    CHECK(px(w, 15, 40) == 0xFFFFFF && px(w, 40, 40) == 0, "even-odd hole: %06x %06x", px(w, 15, 40), px(w, 40, 40));
    nui_gfx_clear(w, 0x000000);
    nui_gfx_set_clip_rect(w, 0, 0, 30, 120);
    nui_gfx_fill_polygon(w, tri, 3, 0xFFFF0000);
    CHECK(px(w, 20, 20) == 0xFF0000 && px(w, 40, 20) == 0, "polygon respects the clip: %06x %06x", px(w, 20, 20), px(w, 40, 20));
    nui_gfx_reset_clip_rect(w);

    /* images */
    const char svg[] = "<svg xmlns='http://www.w3.org/2000/svg' width='10' height='10'><rect x='0' y='0' width='10' height='10' fill='#ff0000'/></svg>";
    NuiImage* si = nui_gfx_load_svg_from_memory(svg, (int)strlen(svg), 20, 20);
    CHECK(si && si->w == 20 && si->h == 20, "svg from memory");
    if (si) {
        CHECK((si->pixels[10 * 20 + 10] & 0xFFFFFFFF) == 0xFFFF0000, "svg pixel: %08x", si->pixels[10 * 20 + 10]);
        nui_gfx_clear(w, 0x000000);
        nui_gfx_draw_image_tinted(w, si, 0, 0, 20, 20, 0xFF00FF00);
        CHECK(px(w, 10, 10) == 0x00FF00, "tinted: %06x", px(w, 10, 10));
        nui_gfx_free_image(si);
    }
    uint32_t raw[4] = { 0xFF112233, 0xFF445566, 0x00000000, 0x80FFFFFF };
    NuiImage* ci = nui_gfx_create_image(2, 2, raw);
    CHECK(ci && ci->pixels[1] == 0xFF445566, "create image");
    nui_wsi_set_window_icon(w, ci);
    nui_gfx_free_image(ci);
    CHECK(nui_gfx_load_image_from_memory((const unsigned char*)"not an image", 12) == NULL, "bad image -> NULL, silently");

    /* fonts and text */
    FILE* f = fopen(test_font(), "rb");
    NuiFont* font = NULL;
    if (f) {
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        unsigned char* data = (unsigned char*)malloc(n);
        fread(data, 1, n, f);
        fclose(f);
        font = nui_gfx_load_font_from_memory(data, (int)n, 16.0f);
        free(data); // the font keeps its own copy
    }
    CHECK(font != NULL, "font from memory (%s)", test_font());
    if (font) {
        int a, d, lh, w1, h1, w2, h2;
        nui_gfx_get_font_metrics(font, &a, &d, &lh);
        CHECK(a > 0 && d < 0 && lh >= a - d, "metrics %d %d %d", a, d, lh);
        nui_gfx_measure_text_utf8(font, "Hola \xc3\xb1" "and\xc3\xba", &w1, &h1);
        nui_gfx_measure_text(font, L"Hola \x00f1" L"and\x00fa", &w2, &h2);
        CHECK(w1 == w2 && w1 > 0 && h1 == h2, "utf8 vs wide: %d %d", w1, w2);
        int we, he;
        nui_gfx_measure_text_utf8(font, "\xf0\x9f\x98\x80", &we, &he);   // U+1F600 as UTF-8
        int we2, he2;
#ifdef _WIN32
        nui_gfx_measure_text(font, L"\xD83D\xDE00", &we2, &he2);          // same as a surrogate pair
        CHECK(we == we2, "surrogate pair = one codepoint: %d %d", we, we2);
#else
        nui_gfx_measure_text(font, L"\U0001F600", &we2, &he2);            // wchar_t is UTF-32 here
        CHECK(we == we2, "utf-8 emoji = one wide codepoint: %d %d", we, we2);
#endif
        {
            wchar_t wb[16];
            char ub[32];
            int nw = nui_wsi_utf8_to_wide("\xc3\xb1" "a\xf0\x9f\x98\x80", wb, 16);
            int nu = nui_wsi_wide_to_utf8(wb, ub, 32);
            CHECK(strcmp(ub, "\xc3\xb1" "a\xf0\x9f\x98\x80") == 0 && nu == 8, "utf-8 -> wide -> utf-8 round trip (%d, %d)", nw, nu);
            nui_wsi_utf8_to_wide("abcdef", wb, 4);
            CHECK(wcscmp(wb, L"abc") == 0, "utf8->wide truncates and terminates");
        }
        nui_gfx_measure_text_utf8(font, "\xff\xfe", &we, &he);             // invalid UTF-8: no crash
        nui_gfx_clear(w, 0x000000);
        nui_gfx_set_clip_rect(w, 0, 0, 30, 120);
        nui_gfx_draw_text_utf8(w, font, 2, 2, "WWWWWWWWWWWW", 0xFFFFFF);
        int lit_in = 0, lit_out = 0;
        for (int y = 0; y < 30; y++) for (int x = 0; x < 200; x++) {
            if (px(w, x, y)) { if (x < 30) lit_in++; else lit_out++; }
        }
        CHECK(lit_in > 0 && lit_out == 0, "text respects clip: in %d out %d", lit_in, lit_out);
        nui_gfx_reset_clip_rect(w);
        nui_gfx_free_font(font);
    }

    /* events: user event from another thread, timeout, timer */
    NuiEvent ev;
    uint64_t t0 = nui_wsi_get_ticks();
    CHECK(nui_evt_wait_timeout(&ev, 80) == 0 && ev.type == NUI_EVT_TYPE_NONE, "idle wait -> NONE (%d)", ev.type);
    uint64_t dt = nui_wsi_get_ticks() - t0;
    CHECK(dt >= 70 && dt < 1000, "timeout took %llu ms", (unsigned long long)dt);
#ifdef _WIN32
    HANDLE th = CreateThread(NULL, 0, poster, w, 0, NULL);
#else
    pthread_t th;
    pthread_create(&th, NULL, poster, w);
#endif
    CHECK(wait_for(&ev, NUI_EVT_TYPE_USER, 2000) && ev.user.code == 42 && ev.user.data == (void*)(intptr_t)0x1234 && ev.window == w,
          "user event from a thread");
#ifdef _WIN32
    WaitForSingleObject(th, INFINITE);
    CloseHandle(th);
#else
    pthread_join(th, NULL);
#endif
    CHECK(nui_wsi_set_timer(w, 7, 40), "set timer");
    int ticks = 0;
    for (int i = 0; i < 3; i++) if (wait_for(&ev, NUI_EVT_TYPE_TIMER, 1000) && ev.timer.id == 7) ticks++;
    CHECK(ticks == 3, "3 timer ticks, got %d", ticks);
    nui_wsi_kill_timer(w, 7);

#ifdef _WIN32
    /* wheel: legacy keys by default, real events when asked */
    while (nui_evt_poll(&ev)) {}
    SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, 120), MAKELPARAM(0, 0));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == '+', "legacy wheel -> '+' (%d)", ev.type);
    nui_evt_set_wheel_mode(w, NUI_EVT_WHEEL_EVENTS);
    POINT sp = { 15, 25 };
    ClientToScreen(hwnd, &sp);
    SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(MK_SHIFT, (WORD)(short)-240), MAKELPARAM(sp.x, sp.y));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_WHEEL && ev.wheel.delta == -240 && ev.wheel.x == 15 && ev.wheel.y == 25 && !ev.wheel.horizontal,
          "wheel event: type %d delta %d at %d,%d", ev.type, ev.wheel.delta, ev.wheel.x, ev.wheel.y);

    /* double click and button details */
    // F10 and the keys with Alt are system keys, but come as the others
    SendMessageW(hwnd, WM_SYSKEYDOWN, VK_F10, 0);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == NUI_EVT_KEY_F10, "F10 comes as a key");
    SendMessageW(hwnd, WM_SYSKEYDOWN, VK_LEFT, 1 << 29);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == NUI_EVT_KEY_LEFT, "Alt+Left comes as a key");
    CHECK(SendMessageW(hwnd, WM_SYSCHAR, 'z', 1 << 29) == 0 && !nui_evt_poll(&ev), "and gives no text");

    SendMessageW(hwnd, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(3, 4));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN && ev.mouse_button.clicks == 2 && ev.mouse_button.button == 1,
          "double click -> DOWN clicks=2");
    SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(3, 4));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_UP && ev.mouse_button.clicks == 1, "button up");

    /* clipboard round trip (restoring the user's text) */
    char* saved = nui_wsi_get_clipboard_text(w);
    CHECK(nui_wsi_set_clipboard_text(w, "h\xc3\xa9llo \xe2\x9c\x93"), "set clipboard");
    char* got = nui_wsi_get_clipboard_text(w);
    CHECK(got && strcmp(got, "h\xc3\xa9llo \xe2\x9c\x93") == 0, "clipboard round trip: %s", got ? got : "(null)");
    nui_wsi_free(got);
    CHECK(nui_wsi_set_clipboard_html(w, "<b>h\xc3\xa9</b>", "h\xc3\xa9"), "set HTML");
    got = nui_wsi_get_clipboard_text(w);
    CHECK(got && strcmp(got, "h\xc3\xa9") == 0, "its plain text: %s", got ? got : "(null)");
    nui_wsi_free(got);
    if (OpenClipboard(NULL)) {
        HANDLE hh = GetClipboardData(RegisterClipboardFormatA("HTML Format"));
        const char* p = hh ? (const char*)GlobalLock(hh) : NULL;
        const char* a = p ? strstr(p, "StartFragment:") : NULL;
        const char* b = p ? strstr(p, "EndFragment:") : NULL;
        CHECK(a && b, "HTML Format header");
        if (a && b) {
            int from = atoi(a + 14), to = atoi(b + 12);
            CHECK(to - from == 10 && memcmp(p + from, "<b>h\xc3\xa9</b>", 10) == 0, "fragment %d-%d", from, to);
        }
        if (p) GlobalUnlock(hh);
        CloseClipboard();
    }
    if (saved) { nui_wsi_set_clipboard_text(w, saved); nui_wsi_free(saved); }

#else
    /* wheel: legacy buttons 4/5 by default, real events when asked */
    while (nui_evt_poll(&ev)) {}
    put_button(w, ButtonPress, 4, 0, 0, 0, 1000);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN && ev.mouse_button.button == 4, "legacy wheel -> button 4 (%d)", ev.type);
    nui_evt_set_wheel_mode(w, NUI_EVT_WHEEL_EVENTS);
    put_button(w, ButtonPress, 5, 15, 25, ShiftMask, 2000);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_WHEEL && ev.wheel.delta == -120 && ev.wheel.x == 15 && ev.wheel.y == 25 && !ev.wheel.horizontal && (ev.wheel.mod & NUI_EVT_MOD_SHIFT),
          "wheel event: type %d delta %d at %d,%d", ev.type, ev.wheel.delta, ev.wheel.x, ev.wheel.y);
    put_button(w, ButtonRelease, 5, 15, 25, 0, 2001);
    CHECK(!nui_evt_poll(&ev), "wheel release is dropped (%d)", ev.type);
    put_button(w, ButtonPress, 6, 15, 25, 0, 2100);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_WHEEL && ev.wheel.horizontal, "button 6 -> horizontal wheel");

    /* double click and button details */
    put_button(w, ButtonPress, 1, 3, 4, ControlMask, 5000);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN && ev.mouse_button.clicks == 1 && (ev.mouse_button.mod & NUI_EVT_MOD_CTRL),
          "first click: clicks=1 with ctrl");
    put_button(w, ButtonPress, 1, 4, 5, 0, 5200);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN && ev.mouse_button.clicks == 2 && ev.mouse_button.button == 1,
          "second click within 400 ms -> DOWN clicks=2");
    put_button(w, ButtonRelease, 1, 4, 5, 0, 5250);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_UP && ev.mouse_button.clicks == 1, "button up");
    put_button(w, ButtonPress, 1, 4, 5, 0, 7000);
    CHECK(nui_evt_poll(&ev) && ev.mouse_button.clicks == 1, "late click starts over");

    /* keys: letters are 'A'..'Z' like Win32 virtual keys; text comes from
       the input method (or the keysym), not the C locale; Ctrl+key is not text */
    while (nui_evt_poll(&ev)) {}
    printf("input method: %s\n", w->xic ? "XIM" : "none (keysyms)");
    if (put_key(w, XK_a, 0)) {
        int down = nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == 'A';
        CHECK(down && nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_TEXT_INPUT && ev.text.character == L'a', "key 'a' -> KEY_DOWN 'A' + text 'a'");
        put_key(w, XK_a, ShiftMask);
        down = nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == 'A' && (ev.key.mod & NUI_EVT_MOD_SHIFT);
        CHECK(down && nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_TEXT_INPUT && ev.text.character == L'A', "shift+a -> text 'A'");
        put_key(w, XK_a, ControlMask);
        CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == 'A' && (ev.key.mod & NUI_EVT_MOD_CTRL), "ctrl+a -> KEY_DOWN 'A' with ctrl (nui_ui select all)");
        CHECK(!nui_evt_poll(&ev), "ctrl+a types no text (%d)", ev.type);
    } else {
        CHECK(0, "keymap has no 'a'");
    }
    // Dead keys compose through the input method, if the keymap has one.
    if (w->xic && XKeysymToKeycode((Display*)w->dpy, XK_dead_acute) && XKeysymToKeycode((Display*)w->dpy, XK_e)) {
        put_key(w, XK_e, 0);           // queued in reverse: XPutBackEvent puts at the head
        put_key(w, XK_dead_acute, 0);
        wchar_t got_ch = 0;
        while (nui_evt_poll(&ev)) if (ev.type == NUI_EVT_TYPE_TEXT_INPUT) got_ch = ev.text.character;
        CHECK(got_ch == 0x00E9, "dead acute + e -> U+00E9 (got U+%04X)", (unsigned)got_ch);
    } else {
        printf("skip: no dead keys in this keymap (or no input method)\n");
    }
    put_key(w, XK_Return, 0);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == NUI_EVT_KEY_ENTER && !nui_evt_poll(&ev), "enter is a key, not text");
    // Keypad: with Num Lock off its keys are the navigation keys; with it on
    // (Mod2) they type digits.
    {
        static const struct { KeySym sym; int key; const char* name; } kp[] = {
            { XK_KP_Home, NUI_EVT_KEY_HOME, "Home" }, { XK_KP_End, NUI_EVT_KEY_END, "End" },
            { XK_KP_Left, NUI_EVT_KEY_LEFT, "Left" }, { XK_KP_Right, NUI_EVT_KEY_RIGHT, "Right" },
            { XK_KP_Up, NUI_EVT_KEY_UP, "Up" }, { XK_KP_Down, NUI_EVT_KEY_DOWN, "Down" },
            { XK_KP_Page_Up, NUI_EVT_KEY_PAGEUP, "Page_Up" }, { XK_KP_Page_Down, NUI_EVT_KEY_PAGEDOWN, "Page_Down" },
            { XK_KP_Delete, NUI_EVT_KEY_DELETE, "Delete" }
        };
        for (int i = 0; i < (int)(sizeof(kp) / sizeof(kp[0])); i++) {
            if (!put_key(w, kp[i].sym, 0)) { printf("skip: no KP_%s in this keymap\n", kp[i].name); continue; }
            int ok = nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == kp[i].key;
            CHECK(ok, "KP_%s -> navigation key (got type %d, 0x%X)", kp[i].name, ev.type, ev.key.keycode);
            CHECK(!nui_evt_poll(&ev), "KP_%s types no text", kp[i].name);
        }
        if (put_key(w, XK_KP_Home, Mod2Mask)) {
            wchar_t digit = 0;
            while (nui_evt_poll(&ev)) if (ev.type == NUI_EVT_TYPE_TEXT_INPUT) digit = ev.text.character;
            CHECK(digit == L'7', "keypad 7 with Num Lock types '7' (U+%04X)", (unsigned)digit);
        }
    }

    /* clipboard round trip (CLIPBOARD selection; other apps: nui_wsi_dialog_test) */
    {
        CHECK(nui_wsi_set_clipboard_text(w, "h\xc3\xa9llo \xe2\x9c\x93"), "set clipboard");
        char* got_clip = nui_wsi_get_clipboard_text(w);
        CHECK(got_clip && strcmp(got_clip, "h\xc3\xa9llo \xe2\x9c\x93") == 0, "clipboard round trip: %s", got_clip ? got_clip : "(null)");
        nui_wsi_free(got_clip);
    }

    /* mouse position (screen and client) */
    {
        int sx = -1, sy = -1, cx2 = -1, cy2 = -1;
        nui_wsi_get_mouse_position(w, &sx, &sy, &cx2, &cy2);
        CHECK(sx >= 0 && sy >= 0, "mouse position %d,%d (client %d,%d)", sx, sy, cx2, cy2);
        nui_wsi_get_mouse_position(NULL, &sx, &sy, NULL, NULL);
        CHECK(sx >= 0 && sy >= 0, "mouse position without a window %d,%d", sx, sy);
    }

#endif

    /* several windows: each event carries its own window */
    {
        while (nui_evt_poll(&ev)) {}
        NuiWindow* w2 = nui_wsi_create_window("nui_ext_test 2", 120, 80);
        CHECK(w2 != NULL && w2 != w, "second window");
        if (w2) {
            int bw2, bh2;
            nui_wsi_get_backbuffer(w2, &bw2, &bh2);
            CHECK(bw2 == 120 && bh2 == 80, "second backbuffer %dx%d", bw2, bh2);
            while (nui_evt_poll(&ev)) {}
            nui_evt_post_user(w2, 7, NULL);
            nui_evt_post_user(w, 8, NULL);
            int got7 = 0, got8 = 0;
            for (int i = 0; i < 4 && (!got7 || !got8); i++) {
                if (!wait_for(&ev, NUI_EVT_TYPE_USER, 1000)) break;
                if (ev.user.code == 7) got7 = ev.window == w2;
                if (ev.user.code == 8) got8 = ev.window == w;
            }
            CHECK(got7 && got8, "user events keep their window (%d %d)", got7, got8);
            CHECK(nui_wsi_set_timer(w2, 9, 30), "timer on the second window");
            CHECK(wait_for(&ev, NUI_EVT_TYPE_TIMER, 1000) && ev.timer.id == 9 && ev.window == w2, "timer event carries its window");
            nui_wsi_kill_timer(w2, 9);
#ifndef _WIN32
            put_button(w2, ButtonPress, 1, 5, 6, 0, 9000);
            CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN && ev.window == w2, "X event routed to the second window");
            put_button(w, ButtonPress, 1, 5, 6, 0, 9600);
            CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN && ev.window == w, "and to the first one");
            nui_wsi_set_timer(w2, 10, 10);
#endif
            nui_wsi_destroy_window(w2);
            uint64_t end = nui_wsi_get_ticks() + 100;
            int stale = 0;
            while (nui_wsi_get_ticks() < end) if (nui_evt_wait_timeout(&ev, 20) && ev.window == w2) stale = 1;
            CHECK(!stale, "no events for a destroyed window");
            nui_evt_post_user(w, 11, NULL);
            CHECK(wait_for(&ev, NUI_EVT_TYPE_USER, 1000) && ev.user.code == 11 && ev.window == w, "first window still works after the second is gone");
        }
    }

    /* misc */
    nui_wsi_set_cursor(w, NUI_WSI_CURSOR_HAND);
    float scale = nui_wsi_get_dpi_scale(w);
    CHECK(scale >= 1.0f && scale <= 4.0f, "dpi scale %.2f", scale);
    nui_wsi_set_min_window_size(w, 300, 200);
#ifdef _WIN32
    SetWindowPos(hwnd, NULL, 0, 0, 50, 50, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    nui_wsi_get_backbuffer(w, &bw, &bh);
    CHECK(bw >= 300 && bh >= 200, "min size enforced on SetWindowPos: %dx%d", bw, bh);
#else
    {
        // X11: the window manager enforces it; check WM_NORMAL_HINTS.
        XSizeHints hints;
        long supplied = 0;
        Status ok = XGetWMNormalHints((Display*)w->dpy, (Window)w->win, &hints, &supplied);
        CHECK(ok && (hints.flags & PMinSize) && hints.min_width == 300 && hints.min_height == 200,
              "min size hint: %d %dx%d", (int)ok, hints.min_width, hints.min_height);
    }
#endif
    CHECK(!nui_wsi_is_window_visible(w), "never shown");

#ifdef _WIN32
    /* tray menu (nui_wsi_set_tray_menu), without an icon in the notification
     * area or a menu on screen: hooks take Shell_NotifyIconW's and
     * TrackPopupMenu's place */
    {
        nui__wsi_win32_set_notify_hook(fake_notify);
        nui__wsi_set_popup_hook(fake_track);
        NuiTrayIcon* a = nui_wsi_create_tray_icon(w, 8, NULL, "a");
        NuiTrayIcon* b = nui_wsi_create_tray_icon(w, 9, NULL, "b");
        CHECK(a && b && notify_calls == 2, "tray icons through the hook (%d)", notify_calls);
        while (nui_evt_poll(&ev)) {}
        // No menu: as always.
        SendMessageW(hwnd, NUI__WSI_WM_TRAY, 8, WM_RBUTTONUP);
        CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_TRAY && ev.tray.id == 8 && ev.tray.action == NUI_EVT_TRAY_RIGHT_CLICK &&
              ev.tray.item == 0 && track_calls == 0, "no menu: RIGHT_CLICK");
        char open_label[] = "Open & \xc3\xb1"; // the library copies it
        NuiMenuItem items[] = { { 10, open_label, 0 }, { 0, NULL, 0 }, { 20, "Pause", NUI_WSI_MENU_CHECKED },
                                { 30, "Update", NUI_WSI_MENU_DISABLED }, { -7, "Quit", 0 } };
        CHECK(nui_wsi_set_tray_menu(a, items, 5) == 1 && nui_wsi_set_tray_menu(NULL, items, 5) == 0, "nui_wsi_set_tray_menu");
        memset(open_label, 'x', 4);
        items[4].id = 99;
        track_choice = 4;
        SendMessageW(hwnd, NUI__WSI_WM_TRAY, 8, WM_RBUTTONUP);
        CHECK(track_calls == 1 && track_count == 5, "right click opens the menu (%d calls, %d items)", track_calls, track_count);
        CHECK(wcscmp(track_text, L"Open && \x00f1") == 0, "label 0: '&' is escaped, copied before the change");
        CHECK((track_state[1] & MF_SEPARATOR) && (track_state[2] & MF_CHECKED) && !(track_state[2] & MF_GRAYED) &&
              (track_state[3] & MF_GRAYED) && !(track_state[4] & (MF_GRAYED | MF_CHECKED)),
              "item states: %x %x %x %x", track_state[1], track_state[2], track_state[3], track_state[4]);
        CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_TRAY && ev.window == w && ev.tray.id == 8 &&
              ev.tray.action == NUI_EVT_TRAY_MENU && ev.tray.item == -7, "the chosen id arrives: action %d item %d", ev.tray.action, ev.tray.item);
        CHECK(!nui_evt_poll(&ev), "and no RIGHT_CLICK");
        track_choice = -1;
        SendMessageW(hwnd, NUI__WSI_WM_TRAY, 8, WM_RBUTTONUP);
        CHECK(track_calls == 2 && !nui_evt_poll(&ev), "closed without choosing: no event");
        SendMessageW(hwnd, NUI__WSI_WM_TRAY, 8, WM_LBUTTONUP);
        CHECK(track_calls == 2 && nui_evt_poll(&ev) && ev.tray.action == NUI_EVT_TRAY_CLICK, "left click unchanged");
        SendMessageW(hwnd, NUI__WSI_WM_TRAY, 9, WM_RBUTTONUP);
        CHECK(track_calls == 2 && nui_evt_poll(&ev) && ev.tray.id == 9 && ev.tray.action == NUI_EVT_TRAY_RIGHT_CLICK, "the other icon has no menu");
        CHECK(nui_wsi_set_tray_menu(a, NULL, 0) == 1, "remove the menu");
        SendMessageW(hwnd, NUI__WSI_WM_TRAY, 8, WM_RBUTTONUP);
        CHECK(track_calls == 2 && nui_evt_poll(&ev) && ev.tray.action == NUI_EVT_TRAY_RIGHT_CLICK, "RIGHT_CLICK again");
        // nui_wsi_show_popup_menu keeps '&' as a mnemonic, as it always did.
        const char* old_items[] = { "&Open" };
        track_choice = 0;
        CHECK(nui_wsi_show_popup_menu(w, old_items, 1) == 0 && wcscmp(track_text, L"&Open") == 0, "show_popup_menu: mnemonics unchanged");
        nui_wsi_set_tray_menu(b, items, 5); // freed with the icon
        nui_wsi_destroy_tray_icon(a);
        nui_wsi_destroy_tray_icon(b);
        CHECK(notify_calls == 4, "both icons deleted (%d)", notify_calls);
        nui__wsi_win32_set_notify_hook(NULL);
        nui__wsi_set_popup_hook(NULL);
    }
#endif

    if (with_tray) {
        NuiImage* ti = nui_gfx_create_image(2, 2, raw);
        NuiTrayIcon* t = nui_wsi_create_tray_icon(w, 5, ti, "nui_ext_test");
#ifdef _WIN32
        CHECK(t != NULL, "tray icon");
        nui_wsi_set_tray_tooltip(t, "nui_ext_test \xe2\x9c\x93");
        while (nui_evt_poll(&ev)) {} // drop the resize events of the min-size check
        SendMessageW(hwnd, NUI__WSI_WM_TRAY, 5, WM_RBUTTONUP);
        CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_TRAY && ev.tray.id == 5 && ev.tray.action == NUI_EVT_TRAY_RIGHT_CLICK, "tray event");
        Sleep(500);
#else
        // NULL without a tray manager (WSLg); docking: nui_wsi_dialog_test.
        printf("tray icon: %s\n", t ? "docked request sent" : "no tray manager");
#endif
        nui_wsi_destroy_tray_icon(t);
        nui_gfx_free_image(ti);
    }

    nui_wsi_destroy_window(w);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
