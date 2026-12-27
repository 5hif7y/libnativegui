// Automated checks for public functions that no other test named (GEN-04):
//   nui_gfx_draw_pixel, nui_gfx_fill_polygon_gradient, nui_ui_button_ex,
//   nui_ui_middle_clicked, nui_ui_mouse_over, nui_ui_set_fonts,
//   nui_ui_text_area_ex.
// Each is exercised on well-formed input in an offscreen window that is never
// shown (Win32 and X11). The four GUI-only functions listed in GEN-04
//   nui_wsi_set_dark_title, nui_wsi_set_taskbar_progress,
//   nui_wsi_show_message_box_utf8, nui_wsi_show_open_dir_dialog
// cannot run headless: the two non-dialog ones are smoke-called on the hidden
// window, and the two blocking dialogs are referenced for a compile/link check
// only (calling them would pop a window and wait for the user).
//
// NOTE: nui_gfx_fill_polygon_gradient is the function that fails in the open
// finding LNG-D-06 (translucent gradients come out with alpha squared). This
// test deliberately uses OPAQUE stop colors, where that bug does not show, so
// it documents the current correct behavior on well-formed input and is not a
// crash/bug assertion. Do not extend it to assert the LNG-D-06 behavior here.
//
// Font: $NUI_TEST_FONT (or the old $GW_TEST_FONT) or the platform default.
//
// Build (Developer prompt, repo root, after building the library):
//   cl /nologo /MD /Iinclude examples\nui_gen04_public_api_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_gen04_public_api_test.exe
// Linux (X11):
//   cc -Iinclude examples/nui_gen04_public_api_test.c build/libnativegui.a -lX11 -lm -o build/nui_gen04_public_api_test
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char* test_font(void) {
    const char* f = getenv("NUI_TEST_FONT");
    if (!f || !*f) f = getenv("GW_TEST_FONT");
    if (f && *f) return f;
#ifdef _WIN32
    return "C:\\Windows\\Fonts\\segoeui.ttf";
#else
    return "/usr/share/fonts/TTF/DejaVuSans.ttf";
#endif
}

static NuiWindow* W;
static NuiUiContext* UI;
static int bw, bh;

static uint32_t px(int x, int y) {
    uint32_t* bb = nui_wsi_get_backbuffer(W, &bw, &bh);
    return bb[y * bw + x] & 0x00FFFFFF;
}
static unsigned chan(uint32_t c, int shift) { return (c >> shift) & 0xFF; }

/* ---- nui_gfx_draw_pixel -------------------------------------------------- */

static void test_draw_pixel(void) {
    nui_gfx_clear(W, 0x000000);
    nui_gfx_draw_pixel(W, 10, 12, 0xFFFF0000u);
    nui_gfx_draw_pixel(W, 11, 12, 0xFF00FF00u);
    CHECK(px(10, 12) == 0xFF0000, "draw_pixel sets the pixel: %06x", px(10, 12));
    CHECK(px(11, 12) == 0x00FF00, "draw_pixel sets another pixel: %06x", px(11, 12));
    CHECK(px(10, 11) == 0x000000 && px(12, 12) == 0x000000, "draw_pixel touches only its pixel");
    // Out of bounds: clipped, no crash, backbuffer unchanged.
    nui_gfx_draw_pixel(W, -5, 12, 0xFFFFFFFFu);
    nui_gfx_draw_pixel(W, 10000, 12, 0xFFFFFFFFu);
    nui_gfx_draw_pixel(W, 10, -5, 0xFFFFFFFFu);
    nui_gfx_draw_pixel(W, 10, 10000, 0xFFFFFFFFu);
    CHECK(px(10, 12) == 0xFF0000, "draw_pixel out of bounds is clipped, no corruption");
}

/* ---- nui_gfx_fill_polygon_gradient --------------------------------------- */

static void test_fill_polygon_gradient(void) {
    nui_gfx_clear(W, 0xFFFFFF);
    // A well-formed triangle, opaque red -> blue along the horizontal axis.
    const float xy[6] = { 20, 20, 180, 20, 100, 120 };
    const float off[2] = { 0.0f, 1.0f };
    const uint32_t col[2] = { 0xFFFF0000u, 0xFF0000FFu };
    nui_gfx_fill_polygon_gradient(W, xy, 3, 20, 20, 180, 20, off, col, 2);
    // At y = 30 the triangle spans roughly x = 28..172.
    uint32_t left = px(40, 30), right = px(160, 30);
    CHECK(left != 0xFFFFFF && right != 0xFFFFFF, "gradient fills the interior (%06x %06x)", left, right);
    CHECK(chan(left, 16) > chan(left, 0), "left end is red-dominant: %06x", left);
    CHECK(chan(right, 0) > chan(right, 16), "right end is blue-dominant: %06x", right);
    CHECK(px(5, 30) == 0xFFFFFF && px(195, 30) == 0xFFFFFF, "nothing drawn outside the polygon");
    // Degenerate stop counts fall back per the contract (no crash).
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_fill_polygon_gradient(W, xy, 3, 20, 20, 180, 20, off, col, 0);
    nui_gfx_fill_polygon_gradient(W, xy, 3, 20, 20, 180, 20, off, col, 1);
    CHECK(1, "gradient with nstops 0/1 does not crash");
}

/* ---- nui_ui scenes ------------------------------------------------------- */

enum { S_NONE, S_BUTTON, S_MIDDLE, S_OVER, S_LABEL, S_TAREA };
static int scene;
static NuiUiRect content;
static int button_clicks, mid_hit, over_hit;
static NuiGapBuf* ta_buf;
static NuiUiTextAreaOpts ta_opts;
static int ta_ret;
static const NuiUiRect probe = { 50, 50, 60, 40 };

static void body(void) {
    content = nui_ui_content_rect(UI);
    switch (scene) {
        case S_BUTTON:
            if (nui_ui_button_ex(UI, "Go", NUI_UI_BUTTON_PRIMARY, NULL)) button_clicks++;
            break;
        case S_MIDDLE:
            mid_hit = nui_ui_middle_clicked(UI, probe);
            break;
        case S_OVER:
            over_hit = nui_ui_mouse_over(UI, probe);
            break;
        case S_LABEL:
            nui_ui_label_ex(UI, "Ag", NULL, 0xFF00FF00u, NUI_UI_ALIGN_LEFT);
            break;
        case S_TAREA:
            nui_ui_row(UI, 1, NULL, 120);
            ta_ret |= nui_ui_text_area_ex(UI, "ta", ta_buf, &ta_opts);
            break;
    }
}

static void frame(void) {
    do { nui_ui_begin(UI); body(); } while (nui_ui_end(UI));
}
static void show(int s) { scene = s; frame(); }
// One begin/body/end pass, ignoring the redraw request. Used for the
// opts.select frame, which sets "redraw again" every pass by design (the app
// is expected to clear select on the next frame), so a converging do-while on
// it would never settle.
static void frame_once(int s) { scene = s; nui_ui_begin(UI); body(); (void)nui_ui_end(UI); }

static void ev_move(int x, int y) {
    NuiEvent e; memset(&e, 0, sizeof(e));
    e.type = NUI_EVT_TYPE_MOUSE_MOTION; e.mouse_motion.x = x; e.mouse_motion.y = y;
    nui_ui_handle_event(UI, &e); frame();
}
static void ev_button(int down, int x, int y, int button) {
    NuiEvent e; memset(&e, 0, sizeof(e));
    e.type = down ? NUI_EVT_TYPE_MOUSE_BUTTON_DOWN : NUI_EVT_TYPE_MOUSE_BUTTON_UP;
    e.mouse_button.x = x; e.mouse_button.y = y; e.mouse_button.button = button; e.mouse_button.clicks = 1;
    nui_ui_handle_event(UI, &e); frame();
}
static void type_text(const wchar_t* s) {
    for (; *s; s++) {
        NuiEvent e; memset(&e, 0, sizeof(e));
        e.type = NUI_EVT_TYPE_TEXT_INPUT; e.text.character = *s;
        nui_ui_handle_event(UI, &e);
    }
    frame();
}

static void test_button_ex(void) {
    show(S_BUTTON);                       // first widget at the content top
    button_clicks = 0;
    int cx = content.x + 30, cy = content.y + 12;
    ev_move(cx, cy);
    ev_button(1, cx, cy, 1);
    ev_button(0, cx, cy, 1);
    CHECK(button_clicks == 1, "button_ex reports a click (%d)", button_clicks);
    // A press that releases outside the button is not a click.
    ev_button(1, cx, cy, 1);
    ev_button(0, content.x + 300, content.y + 300, 1);
    CHECK(button_clicks == 1, "button_ex: release outside is not a click (%d)", button_clicks);
}

static void test_middle_clicked(void) {
    show(S_MIDDLE);
    mid_hit = -1;
    ev_button(1, 60, 60, 2);              // middle button down inside the rect
    CHECK(mid_hit == 1, "middle_clicked over the rect this frame (%d)", mid_hit);
    ev_button(0, 60, 60, 2);
    show(S_MIDDLE);                       // next frame, no new press
    CHECK(mid_hit == 0, "middle_clicked clears next frame (%d)", mid_hit);
    ev_button(1, 5, 5, 2);                // middle button down outside the rect
    CHECK(mid_hit == 0, "middle_clicked ignores a press outside the rect (%d)", mid_hit);
    ev_button(0, 5, 5, 2);
}

static void test_mouse_over(void) {
    ev_move(60, 60); show(S_OVER);
    CHECK(over_hit == 1, "mouse_over inside the rect (%d)", over_hit);
    ev_move(5, 5); show(S_OVER);
    CHECK(over_hit == 0, "mouse_over outside the rect (%d)", over_hit);
}

static int green_pixels(void) {
    int n = 0;
    nui_wsi_get_backbuffer(W, &bw, &bh);
    for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++) {
            uint32_t c = px(x, y);
            if (chan(c, 8) > 0x80 && chan(c, 16) < 0x80 && chan(c, 0) < 0x80) n++;
        }
    return n;
}

static void test_set_fonts(NuiFont* regular, NuiFont* big) {
    nui_ui_set_fonts(UI, regular, NULL);
    show(S_LABEL);
    int small_n = green_pixels();
    CHECK(small_n > 0, "set_fonts(regular): label renders (%d px)", small_n);
    nui_ui_set_fonts(UI, big, NULL);
    show(S_LABEL);
    int big_n = green_pixels();
    CHECK(big_n > small_n, "set_fonts(big): a larger font draws more pixels (%d vs %d)", big_n, small_n);
    nui_ui_set_fonts(UI, regular, NULL);  // restore
}

static void test_text_area_ex(void) {
    ta_buf = nui_gapbuf_create(16);
    CHECK(ta_buf != NULL, "text_area_ex: gap buffer created");
    memset(&ta_opts, 0, sizeof(ta_opts));
    show(S_TAREA);
    // Click near the top of the area to focus it, then type.
    int cx = content.x + 40, cy = content.y + 20;
    ev_move(cx, cy); ev_button(1, cx, cy, 1); ev_button(0, cx, cy, 1);
    CHECK(nui_ui_text_focused(UI), "text_area_ex: focused by a click");
    ta_ret = 0;
    type_text(L"Hola");
    char* txt = nui_gapbuf_get_text(ta_buf);
    CHECK(txt && strcmp(txt, "Hola") == 0, "text_area_ex: typing inserts into the buffer ('%s')", txt ? txt : "(null)");
    nui_wsi_free(txt);
    CHECK(ta_ret & NUI_UI_TEXT_CHANGED, "text_area_ex: returns TEXT_CHANGED on edit");
    // opts.select: ask the widget to select bytes [0,4) for one frame
    // (exercises the selection path; must run without crashing or losing the
    // text). select forces a redraw request every pass, so use a single pass.
    ta_opts.select = 1; ta_opts.select_from = 0; ta_opts.select_to = 4;
    frame_once(S_TAREA);
    ta_opts.select = 0;
    txt = nui_gapbuf_get_text(ta_buf);
    CHECK(txt && strcmp(txt, "Hola") == 0, "text_area_ex: opts.select keeps the text ('%s')", txt ? txt : "(null)");
    nui_wsi_free(txt);
    nui_gapbuf_destroy(ta_buf);
    ta_buf = NULL;
}

/* ---- GUI-only functions: smoke / compile reference (GEN-04) -------------- */

static void test_gui_only(void) {
    // Non-dialog: safe to call on the hidden window (void, no user interaction).
    nui_wsi_set_dark_title(W, 1);
    nui_wsi_set_dark_title(W, 0);
    nui_wsi_set_taskbar_progress(W, 0.0f);
    nui_wsi_set_taskbar_progress(W, 0.5f);
    nui_wsi_set_taskbar_progress(W, 1.0f);
    CHECK(nui_wsi_get_backbuffer(W, &bw, &bh) != NULL, "set_dark_title / set_taskbar_progress: window still valid");
    // Blocking dialogs: reference only (calling would show a window and wait).
    void* refs[2];
    refs[0] = (void*)nui_wsi_show_message_box_utf8;
    refs[1] = (void*)nui_wsi_show_open_dir_dialog;
    CHECK(refs[0] != NULL && refs[1] != NULL, "show_message_box_utf8 / show_open_dir_dialog link (smoke only)");
}

int main(void) {
    W = nui_wsi_create_window("nui_gen04_public_api_test", 300, 200);
    NuiFont* font = W ? nui_gfx_load_font(test_font(), 15.0f) : NULL;
    NuiFont* big = W ? nui_gfx_load_font(test_font(), 30.0f) : NULL;
    UI = (W && font) ? nui_ui_create(W, font, NULL) : NULL;
    CHECK(W && font && big && UI, "setup (font %s)", test_font());
    if (!UI || !big) { printf("%d checks, %d failures\n", checks, fails); return 1; }
    show(S_NONE);

    test_draw_pixel();
    test_fill_polygon_gradient();
    test_button_ex();
    test_middle_clicked();
    test_mouse_over();
    test_set_fonts(font, big);
    test_text_area_ex();
    test_gui_only();

    CHECK(!nui_wsi_is_window_visible(W), "never shown");
    nui_ui_destroy(UI);
    nui_gfx_free_font(font);
    nui_gfx_free_font(big);
    nui_wsi_destroy_window(W);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
