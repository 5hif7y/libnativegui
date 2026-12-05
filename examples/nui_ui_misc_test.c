// Automated checks for the nui_ui helpers no other test used: identity
// scopes (push_id / pop_id / get_id), custom widgets (interact, mouse_pos,
// last_click_was_double), request_frame, focus_text, text drawing
// (draw_text, draw_text_wrapped, label_ex, label_dim), layout (space,
// separator), badge, progress, icon and table_cell. Each widget is drawn
// alone in its frame and found by its color, so the checks do not depend on
// the theme's sizes. Synthetic events; never shows the window. Win32 and X11.
// Font: $NUI_TEST_FONT (or the old $GW_TEST_FONT) or the platform default.
//
// Build (Developer prompt, repo root, after building the library):
//   cl /nologo /MD /Iinclude examples\nui_ui_misc_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_ui_misc_test.exe
// Linux (X11):
//   cc -Iinclude examples/nui_ui_misc_test.c build/libnativegui.a -lX11 -lm -o build/nui_ui_misc_test
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* Test font: $NUI_TEST_FONT (or the old $GW_TEST_FONT), else a platform default. */
static const char* test_font(void) {
    const char* f = getenv("NUI_TEST_FONT");
    if (!f || !*f) f = getenv("GW_TEST_FONT"); // the name before nui_
    if (f && *f) return f;
#ifdef _WIN32
    return "C:\\Windows\\Fonts\\segoeui.ttf";
#else
    return "/usr/share/fonts/TTF/DejaVuSans.ttf";
#endif
}

static NuiWindow* W;
static NuiUiContext* UI;

enum { S_NONE, S_IDS, S_INTERACT, S_REQ, S_FOCUS, S_DRAW_TEXT, S_DRAW_RIGHT, S_WRAP, S_LABEL_EX, S_LABEL_DIM,
       S_LABEL_DIM_REF, S_SPACE, S_SEPARATOR, S_BADGE, S_PROGRESS, S_ICON, S_TABLE };
static int scene;

static NuiUiId ids[7];
static int hov, held, clicked, dbl, mx, my;
static int passes, requested, want_focus;
static char name_buf[32];
static int space_h;
static float prog;
static uint32_t icon_tint;
static NuiImage* icon_img;
static NuiUiRect content, cells[3], outside_cell;
static int got_cells;
#define WRAP_TEXT "one two three four five six seven eight nine ten"

static void body(void) {
    content = nui_ui_content_rect(UI);
    switch (scene) {
        case S_IDS:
            ids[0] = nui_ui_get_id(UI, "a");
            ids[1] = nui_ui_get_id(UI, "a");
            ids[2] = nui_ui_get_id(UI, "b");
            nui_ui_push_id(UI, "row"); ids[3] = nui_ui_get_id(UI, "a"); nui_ui_pop_id(UI);
            ids[4] = nui_ui_get_id(UI, "a");
            nui_ui_push_id(UI, "row"); ids[5] = nui_ui_get_id(UI, "a"); nui_ui_pop_id(UI);
            nui_ui_push_id(UI, "other"); ids[6] = nui_ui_get_id(UI, "a"); nui_ui_pop_id(UI);
            break;
        case S_INTERACT: {
            NuiUiRect r = { 50, 50, 60, 40 };
            int h = 0, d = 0;
            if (nui_ui_interact(UI, nui_ui_get_id(UI, "custom"), r, &h, &d)) { clicked++; dbl = nui_ui_last_click_was_double(UI); }
            hov = h;
            held = d;
            nui_ui_mouse_pos(UI, &mx, &my);
            break;
        }
        case S_REQ:
            passes++;
            if (!requested) { requested = 1; nui_ui_request_frame(UI); }
            break;
        case S_FOCUS:
            if (want_focus) { nui_ui_focus_text(UI, "name"); want_focus = 0; }
            nui_ui_text_input(UI, "name", name_buf, (int)sizeof(name_buf), "");
            break;
        case S_DRAW_TEXT: nui_ui_draw_text(UI, (NuiUiRect){ 20, 20, 60, 24 }, "HHHHHHHHHHHHHHHHHHHH", NULL, 0xFFFF0000u, NUI_UI_ALIGN_LEFT); break;
        case S_DRAW_RIGHT: nui_ui_draw_text(UI, (NuiUiRect){ 20, 20, 200, 24 }, "H", NULL, 0xFFFF0000u, NUI_UI_ALIGN_RIGHT); break;
        case S_WRAP: nui_ui_draw_text_wrapped(UI, (NuiUiRect){ 150, 20, 90, 200 }, WRAP_TEXT, NULL, 0xFF00FF00u); break;
        case S_LABEL_EX: nui_ui_label_ex(UI, "Right", NULL, 0xFF00FF00u, NUI_UI_ALIGN_RIGHT); break;
        case S_LABEL_DIM: nui_ui_label_dim(UI, "Dim text"); break;
        case S_LABEL_DIM_REF: nui_ui_label_ex(UI, "Dim text", NULL, nui_ui_get_theme(UI)->text_dim, NUI_UI_ALIGN_LEFT); break;
        case S_SPACE:
            nui_ui_label_ex(UI, "Top", NULL, 0xFFFF0000u, NUI_UI_ALIGN_LEFT);
            nui_ui_space(UI, space_h);
            nui_ui_label_ex(UI, "Bottom", NULL, 0xFF00FF00u, NUI_UI_ALIGN_LEFT);
            break;
        case S_SEPARATOR: nui_ui_space(UI, 40); nui_ui_separator(UI); break;
        case S_BADGE: nui_ui_badge(UI, "OK", 0xFFFF00FFu); break;
        case S_PROGRESS: nui_ui_progress(UI, prog, 0xFF0000FFu); break;
        case S_ICON: nui_ui_icon(UI, icon_img, 16, icon_tint); break;
        case S_TABLE: {
            static NuiUiColumn cols[3] = { { "A", 100, NUI_UI_ALIGN_LEFT }, { "B", 150, NUI_UI_ALIGN_LEFT }, { "C", 80, NUI_UI_ALIGN_LEFT } };
            int first = 0, end = 0;
            nui_ui_begin_table(UI, "tbl", (NuiUiRect){ 10, 10, 360, 200 }, cols, 3, 5, 0, &first, &end);
            got_cells = 0;
            if (first < end) {
                nui_ui_table_row(UI, first, 0);
                for (int c = 0; c < 3; c++) cells[c] = nui_ui_table_cell(UI, c);
                got_cells = 1;
            }
            nui_ui_end_table(UI);
            outside_cell = nui_ui_table_cell(UI, 0);
            break;
        }
    }
}

static void frame(void) {
    do {
        nui_ui_begin(UI);
        body();
    } while (nui_ui_end(UI));
}
static void show(int s) { scene = s; frame(); }

static void ev_move(int x, int y) {
    NuiEvent e; memset(&e, 0, sizeof(e));
    e.type = NUI_EVT_TYPE_MOUSE_MOTION; e.mouse_motion.x = x; e.mouse_motion.y = y;
    nui_ui_handle_event(UI, &e);
    frame();
}
static void ev_button(int down, int x, int y, int clicks) {
    NuiEvent e; memset(&e, 0, sizeof(e));
    e.type = down ? NUI_EVT_TYPE_MOUSE_BUTTON_DOWN : NUI_EVT_TYPE_MOUSE_BUTTON_UP;
    e.mouse_button.x = x; e.mouse_button.y = y; e.mouse_button.button = 1; e.mouse_button.clicks = clicks;
    nui_ui_handle_event(UI, &e);
    frame();
}
static void type_text(const wchar_t* s) {
    for (; *s; s++) {
        NuiEvent e; memset(&e, 0, sizeof(e));
        e.type = NUI_EVT_TYPE_TEXT_INPUT; e.text.character = *s;
        nui_ui_handle_event(UI, &e);
    }
    frame();
}

/* ---- pixels -------------------------------------------------------------- */

static int bw, bh;
static uint32_t px(int x, int y) {
    uint32_t* bb = nui_wsi_get_backbuffer(W, &bw, &bh);
    return bb[y * bw + x] & 0x00FFFFFF;
}
// Close to a saturated target (each channel 0x00 or 0xFF): its full channels
// high, its empty ones low. Anti-aliased text cores pass on any background.
static int like(uint32_t c, uint32_t target) {
    for (int s = 0; s < 24; s += 8) {
        int v = (int)((c >> s) & 0xFF), t = (int)((target >> s) & 0xFF);
        if (t == 0xFF ? v < 0x90 : v > 0x70) return 0;
    }
    return 1;
}
typedef struct { int n, x0, y0, x1, y1; } Box;
static Box find(uint32_t target, int exact) {
    Box b = { 0, 1 << 30, 1 << 30, -1, -1 };
    nui_wsi_get_backbuffer(W, &bw, &bh);
    for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++) {
            uint32_t c = px(x, y);
            if (exact ? c != target : !like(c, target)) continue;
            b.n++;
            if (x < b.x0) b.x0 = x;
            if (y < b.y0) b.y0 = y;
            if (x > b.x1) b.x1 = x;
            if (y > b.y1) b.y1 = y;
        }
    return b;
}
static uint32_t* snapshot(void) {
    uint32_t* bb = nui_wsi_get_backbuffer(W, &bw, &bh);
    uint32_t* s = (uint32_t*)malloc((size_t)bw * bh * sizeof(uint32_t));
    if (s) memcpy(s, bb, (size_t)bw * bh * sizeof(uint32_t));
    return s;
}

/* ---- checks -------------------------------------------------------------- */

static void test_ids(void) {
    show(S_IDS);
    CHECK(ids[0] == ids[1], "get_id: same string, same id");
    CHECK(ids[0] != ids[2], "get_id: another string, another id");
    CHECK(ids[3] != ids[0] && ids[3] == ids[5], "push_id: a scope changes the id, the same scope gives it again");
    CHECK(ids[4] == ids[0], "pop_id: back to the outer scope");
    CHECK(ids[6] != ids[3], "push_id: another scope, another id");
}

static void test_interact(void) {
    show(S_INTERACT);
    clicked = 0;
    ev_move(60, 60);
    CHECK(hov == 1 && held == 0 && clicked == 0, "interact: hovered (h %d d %d)", hov, held);
    CHECK(mx == 60 && my == 60, "mouse_pos: %d,%d", mx, my);
    ev_move(10, 10);
    CHECK(hov == 0 && mx == 10 && my == 10, "interact: not hovered outside; mouse_pos follows");
    ev_move(60, 60);
    ev_button(1, 60, 60, 1);
    CHECK(held == 1 && clicked == 0, "interact: held while pressed, no click yet");
    ev_button(0, 60, 60, 1);
    CHECK(clicked == 1 && held == 0 && dbl == 0, "interact: a click on release, single (dbl %d)", dbl);
    ev_button(1, 60, 60, 2);
    ev_button(0, 60, 60, 2);
    CHECK(clicked == 2 && dbl == 1, "last_click_was_double after a double click (dbl %d)", dbl);
    ev_button(1, 60, 60, 1);
    ev_move(10, 10);
    ev_button(0, 10, 10, 1);
    CHECK(clicked == 2, "interact: pressed inside, released outside: no click");
}

static void test_request_frame(void) {
    show(S_NONE);
    passes = 0;
    requested = 0;
    show(S_REQ);
    CHECK(passes == 2, "request_frame: one more pass (%d)", passes);
    show(S_REQ);
    CHECK(passes == 3, "without a request: one pass (%d)", passes);
}

static void test_focus(void) {
    name_buf[0] = '\0';
    show(S_FOCUS);
    CHECK(!nui_ui_text_focused(UI), "text field not focused at first");
    want_focus = 1;
    show(S_FOCUS);
    CHECK(nui_ui_text_focused(UI), "focus_text focused it");
    type_text(L"hi");
    CHECK(strcmp(name_buf, "hi") == 0, "typing goes to the focused field: '%s'", name_buf);
    strcpy(name_buf, "ab");
    want_focus = 1;
    show(S_FOCUS);
    type_text(L"c");
    CHECK(strcmp(name_buf, "abc") == 0, "focus_text puts the caret at the end: '%s'", name_buf);
}

static void test_text(void) {
    show(S_DRAW_TEXT);
    Box b = find(0xFF0000, 0);
    CHECK(b.n > 0 && b.x0 >= 20 && b.x1 < 80 && b.y0 >= 20 && b.y1 < 44, "draw_text: clipped to r (%d px in %d..%d x %d..%d)", b.n, b.x0, b.x1, b.y0, b.y1);
    show(S_DRAW_RIGHT);
    b = find(0xFF0000, 0);
    CHECK(b.n > 0 && b.x1 < 220 && b.x1 >= 205 && b.x0 > 190, "draw_text: right-aligned (%d..%d)", b.x0, b.x1);

    show(S_WRAP);
    b = find(0x00FF00, 0);
    int one = nui_ui_measure_wrapped(UI, WRAP_TEXT, NULL, 5000);
    int wrapped = nui_ui_measure_wrapped(UI, WRAP_TEXT, NULL, 90);
    CHECK(wrapped >= 3 * one, "measure_wrapped: several lines at 90 px (%d vs %d)", wrapped, one);
    CHECK(b.n > 0 && b.x0 >= 150 && b.x1 < 240 && b.y0 >= 20, "draw_text_wrapped: inside r horizontally (%d..%d)", b.x0, b.x1);
    CHECK(b.y1 - b.y0 + 1 >= wrapped - 2 * one && b.y1 < 20 + wrapped + 2, "draw_text_wrapped: as tall as measured (%d..%d, %d)", b.y0, b.y1, wrapped);

    show(S_LABEL_EX);
    b = find(0x00FF00, 0);
    CHECK(b.n > 0 && b.x0 > content.x + content.w / 2 && b.x1 < content.x + content.w, "label_ex: right-aligned in the content (%d..%d of %d+%d)", b.x0, b.x1, content.x, content.w);

    show(S_LABEL_DIM);
    uint32_t* a = snapshot();
    show(S_LABEL_DIM_REF);
    uint32_t* bb = nui_wsi_get_backbuffer(W, &bw, &bh);
    CHECK(a && memcmp(a, bb, (size_t)bw * bh * sizeof(uint32_t)) == 0, "label_dim = label_ex in the theme's text_dim");
    free(a);
}

static void test_layout(void) {
    space_h = 0;
    show(S_SPACE);
    Box top0 = find(0xFF0000, 0), bot0 = find(0x00FF00, 0);
    space_h = 50;
    show(S_SPACE);
    Box top50 = find(0xFF0000, 0), bot50 = find(0x00FF00, 0);
    CHECK(top0.n > 0 && bot0.n > 0 && top50.y0 == top0.y0, "space: the row above stays");
    CHECK(bot50.y0 - bot0.y0 == 50, "space(50): the next row 50 px lower (%d)", bot50.y0 - bot0.y0);

    show(S_SEPARATOR);
    uint32_t bg = px(bw - 1, bh - 1);
    int line_y = -1;
    for (int y = content.y; y < bh && line_y < 0; y++) {
        int n = 0;
        for (int x = content.x; x < content.x + content.w; x++) if (px(x, y) != bg) n++;
        if (n >= content.w * 9 / 10) line_y = y;
    }
    CHECK(line_y >= content.y + 40 && line_y < content.y + 60, "separator: a line across the content after space(40) (y %d, content y %d)", line_y, content.y);
    if (line_y >= 0) {
        int below = 0;
        for (int x = content.x; x < content.x + content.w; x++) if (px(x, line_y + 1) != bg) below++;
        CHECK(below == 0, "separator: one pixel high");
    }
}

static void test_badge_progress(void) {
    show(S_BADGE);
    Box b = find(0xFF00FF, 0);
    CHECK(b.n > 0 && b.x0 >= content.x && b.y0 >= content.y, "badge: text in its color");

    const float values[] = { 0.25f, 0.5f, 1.0f, 1.5f };
    const int want[] = { content.w / 4, content.w / 2, content.w, content.w };
    for (int i = 0; i < 4; i++) {
        prog = values[i];
        show(S_PROGRESS);
        b = find(0x0000FF, 1);
        int w = b.n ? b.x1 - b.x0 + 1 : 0;
        int exp = (int)(content.w * (values[i] > 1 ? 1 : values[i]) + 0.5f);
        (void)want;
        CHECK(b.n > 0 && w >= exp - 3 && w <= exp + 1 && b.x0 >= content.x, "progress %.2f: %d px filled of %d (want ~%d)", values[i], w, content.w, exp);
    }
    prog = -1.0f;
    show(S_PROGRESS);
    CHECK(find(0x0000FF, 1).n == 0, "progress < 0: empty");
    prog = NAN;
    show(S_PROGRESS);
    CHECK(find(0x0000FF, 1).n == 0, "progress NaN: empty");
}

static void test_icon(void) {
    uint32_t cyan[4] = { 0xFF00FFFFu, 0xFF00FFFFu, 0xFF00FFFFu, 0xFF00FFFFu };
    icon_img = nui_gfx_create_image(2, 2, cyan);
    CHECK(icon_img != NULL, "icon image");
    icon_tint = 0;
    show(S_ICON);
    Box b = find(0x00FFFF, 1);
    CHECK(b.n == 16 * 16 && b.x1 - b.x0 == 15 && b.y1 - b.y0 == 15, "icon: 16x16 as is (%d px)", b.n);
    icon_tint = 0xFFFF0000u;
    show(S_ICON);
    CHECK(find(0x00FFFF, 1).n == 0 && find(0xFF0000, 1).n == 16 * 16, "icon tinted red");
    NuiImage* img = icon_img;
    icon_img = NULL;
    show(S_ICON);   // NULL image: nothing, no crash
    icon_img = img;
    nui_gfx_free_image(icon_img);
    icon_img = NULL;
}

static void test_table_cell(void) {
    show(S_TABLE);
    CHECK(got_cells, "table: a visible row");
    if (got_cells) {
        CHECK(cells[1].x - cells[0].x == 100 && cells[2].x - cells[1].x == 150, "table_cell: columns at their widths (%d, %d, %d)", cells[0].x, cells[1].x, cells[2].x);
        CHECK(cells[0].w == 100 - 12 && cells[1].w == 150 - 12 && cells[2].w == 80 - 12, "table_cell: widths minus the padding (%d, %d, %d)", cells[0].w, cells[1].w, cells[2].w);
        CHECK(cells[0].y == cells[1].y && cells[0].h > 0 && cells[0].h == cells[2].h, "table_cell: one row");
    }
    CHECK(outside_cell.w == 0 && outside_cell.h == 0, "table_cell outside a table: empty");
}

int main(void) {
    W = nui_wsi_create_window("nui_ui_misc_test", 400, 300);
    NuiFont* font = nui_gfx_load_font(test_font(), 15.0f);
    UI = W && font ? nui_ui_create(W, font, NULL) : NULL;
    CHECK(W && font && UI, "setup (font %s)", test_font());
    if (!UI) { printf("%d checks, %d failures\n", checks, fails); return 1; }
    show(S_NONE);

    test_ids();
    test_interact();
    test_request_frame();
    test_focus();
    test_text();
    test_layout();
    test_badge_progress();
    test_icon();
    test_table_cell();

    CHECK(!nui_wsi_is_window_visible(W), "never shown");
    nui_ui_destroy(UI);
    nui_gfx_free_font(font);
    nui_wsi_destroy_window(W);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
