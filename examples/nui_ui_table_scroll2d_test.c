// Automated headless test for scroll_into_view, table header clicks, key_pressed, and scroll_2d.
#include "nui.h"
#include <stdio.h>
#include <string.h>

static int checks = 0, failures = 0;
#define CHECK(cond, msg) do { checks++; if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); } } while (0)

static void send_click(NuiUiContext* ui, NuiWindow* w, int x, int y, void (*draw)(NuiUiContext*, void*), void* ctx) {
    NuiEvent ev; memset(&ev, 0, sizeof(ev));
    ev.type = NUI_EVT_TYPE_MOUSE_MOTION; ev.window = w; ev.mouse_motion.x = x; ev.mouse_motion.y = y;
    nui_ui_handle_event(ui, &ev);
    ev.type = NUI_EVT_TYPE_MOUSE_BUTTON_DOWN; ev.mouse_button.button = 1; ev.mouse_button.x = x; ev.mouse_button.y = y; ev.mouse_button.clicks = 1;
    nui_ui_handle_event(ui, &ev);
    draw(ui, ctx);
    ev.type = NUI_EVT_TYPE_MOUSE_BUTTON_UP;
    nui_ui_handle_event(ui, &ev);
    draw(ui, ctx);
}

typedef struct {
    int header_clicked;
    int sx, sy;
    int saw_f5;
    int first_row, end_row;
} St;

static void draw_fn(NuiUiContext* ui, void* p) {
    St* st = (St*)p;
    static NuiUiColumn cols[2] = {
        { "Function", 160, NUI_UI_ALIGN_LEFT },
        { "Samples", 100, NUI_UI_ALIGN_RIGHT },
    };
    do {
        nui_ui_begin(ui);
        if (nui_ui_key_pressed(ui, NUI_EVT_KEY_F5, 0)) st->saw_f5 = 1;
        nui_ui_begin_table(ui, "tbl", (NuiUiRect){ 10, 10, 280, 140 }, cols, 2, 50, 24, &st->first_row, &st->end_row);
        int hc = nui_ui_table_header_clicked(ui);
        if (hc >= 0) st->header_clicked = hc;
        for (int i = st->first_row; i < st->end_row; i++) {
            nui_ui_table_row(ui, i, 0);
            nui_ui_table_text(ui, 0, "fn", 0);
            nui_ui_table_text(ui, 1, "10", 0);
        }
        nui_ui_end_table(ui);

        NuiUiRect vp;
        nui_ui_begin_scroll_2d(ui, "cg", (NuiUiRect){ 10, 170, 280, 120 }, 1000, 800, &st->sx, &st->sy, &vp);
        nui_gfx_fill_rect(nui_ui_get_window(ui), vp.x, vp.y, 10, 10, 0xFFFF0000u);
        nui_ui_end_scroll_2d(ui);
    } while (nui_ui_end(ui));
}

int main(void) {
    NuiWindow* c = nui_gfx_create_canvas(320, 320);
    NuiFont* f = nui_gfx_load_font(NULL, 14.0f);
    NuiUiContext* ui = nui_ui_create(c, f, NULL);
    CHECK(c && f && ui, "setup");

    St st = { -1, 0, 0, 0, 0, 0 };
    draw_fn(ui, &st);

    // 1. Click header column 1 ("Samples"): x = 10 + 1 + 160 + 30 = 201, y = 20
    send_click(ui, c, 201, 20, draw_fn, &st);
    CHECK(st.header_clicked == 1, "table header click detected on col 1");

    // 2. Scroll row 40 into view
    nui_ui_scroll_into_view(ui, "tbl", 40 * 24, 24);
    draw_fn(ui, &st);
    CHECK(st.first_row <= 40 && st.end_row > 40, "scroll_into_view brings row 40 into visible range");

    // 3. 2D scroll wheel vertical & Shift+wheel horizontal
    NuiEvent ev; memset(&ev, 0, sizeof(ev));
    ev.type = NUI_EVT_TYPE_MOUSE_WHEEL; ev.window = c;
    ev.wheel.x = 100; ev.wheel.y = 220; ev.wheel.delta = -240;
    nui_ui_handle_event(ui, &ev);
    draw_fn(ui, &st);
    CHECK(st.sy > 0, "scroll_2d vertical wheel scrolls Y");

    ev.wheel.mod = NUI_EVT_MOD_SHIFT; ev.wheel.delta = -240;
    nui_ui_handle_event(ui, &ev);
    draw_fn(ui, &st);
    CHECK(st.sx > 0, "scroll_2d Shift+wheel scrolls X");

    // 4. nui_ui_key_pressed(F5)
    memset(&ev, 0, sizeof(ev));
    ev.type = NUI_EVT_TYPE_KEY_DOWN; ev.window = c; ev.key.keycode = NUI_EVT_KEY_F5;
    nui_ui_handle_event(ui, &ev);
    draw_fn(ui, &st);
    CHECK(st.saw_f5 == 1, "nui_ui_key_pressed detects F5");

    nui_ui_destroy(ui);
    nui_gfx_free_font(f);
    nui_gfx_free_canvas(c);

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
