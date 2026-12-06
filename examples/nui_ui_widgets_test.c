// Automated checks for the nui_ui extensions (feature/ui-widgets): rect
// helpers, global theme, image fit + wheel zoom, splitter,
// scrollbar, menu button, multi-select, modal, table and text area. Feeds
// synthetic events to nui_ui_handle_event like nui_ui_test.c and checks what
// the widgets return (and a few pixels). Never shows the window. The
// user's clipboard text is saved and restored. Win32 and X11; font:
// $NUI_TEST_FONT or the platform default.
//
// Build (Developer prompt, repo root, after building the library):
//   cl /nologo /MD /Iinclude examples\nui_ui_widgets_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_ui_widgets_test.exe
// Linux (X11):
//   cc -Iinclude examples/nui_ui_widgets_test.c build/libnativegui.a -lX11 -lm -o build/nui_ui_widgets_test
// Or configure with CMake (NATIVEGUI_BUILD_EXAMPLES, on by default at top level).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui.h"
#include "nui_ui.h"

static int fails = 0, checks = 0;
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
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

enum { M_NONE, M_IMAGE, M_SPLIT, M_SCROLLBAR, M_MENU, M_MODAL, M_TABLE, M_TEXT };

static const char* MENU[] = { "Open", "Save", "", "Quit" };
static const char* MULTI[] = { "A", "B", "C" };

/* The program's state and one frame of its UI (what is drawn depends on mode). */
typedef struct {
    int mode;
    // image
    NuiImage* img;
    float zoom;
    // splitter
    int split, split_w, split_changed;
    NuiUiRect pa, pb;
    // scrollbar
    int sb_off;
    // menus
    int menu_choice, menu_hits, multi[3], multi_changed, below_clicks;
    // modal
    int modal_open, modal_fixed, behind_clicks, inside_clicks, modal_shown;
    // table
    NuiUiColumn cols[3];
    int sel, on[100], first, end;
    // text area
    NuiGapBuf* gb;
    int ta_result;
} App;

static void frame(NuiUiContext* ui, App* a) {
    do {
        nui_ui_begin(ui);
        switch (a->mode) {
            case M_IMAGE: {
                NuiUiRect r = { 10, 10, 100, 100 };
                nui_ui_draw_image_fit(ui, r, a->img, a->zoom);
                nui_ui_wheel_zoom(ui, r, &a->zoom, 0.5f, 4.0f);
                break;
            }
            case M_SPLIT: {
                NuiUiRect r = { 0, 0, a->split_w, 300 };
                if (nui_ui_splitter(ui, "split", r, NUI_UI_SPLIT_LEFT_RIGHT, &a->split, 100, 100, &a->pa, &a->pb)) a->split_changed++;
                break;
            }
            case M_SCROLLBAR: {
                NuiUiRect r = { 460, 0, 10, 300 };
                nui_ui_scrollbar(ui, "sb", r, 1, 1000, 300, &a->sb_off);
                break;
            }
            case M_MENU: {
                int c = nui_ui_menu_button(ui, "File", MENU, 4);
                if (c >= 0) { a->menu_choice = c; a->menu_hits++; }
                if (nui_ui_multi_select(ui, "multi", MULTI, 3, a->multi)) a->multi_changed++;
                if (nui_ui_button(ui, "Below")) a->below_clicks++;
                break;
            }
            case M_MODAL: {
                if (nui_ui_button(ui, "Behind")) a->behind_clicks++;
                if (a->modal_fixed) {
                    if (nui_ui_begin_modal(ui, "Fixed", 300, 200, NULL)) { a->modal_shown++; nui_ui_end_modal(ui); }
                } else if (nui_ui_begin_modal(ui, "Dialog", 300, 200, &a->modal_open)) {
                    if (nui_ui_button(ui, "Inside")) a->inside_clicks++;
                    nui_ui_end_modal(ui);
                }
                break;
            }
            case M_TABLE: {
                nui_ui_begin_table(ui, "tbl", (NuiUiRect){ 10, 10, 400, 200 }, a->cols, 3, 100, 0, &a->first, &a->end);
                for (int i = a->first; i < a->end; i++) {
                    char name[32], value[32];
                    sprintf(name, "Item %d", i);
                    sprintf(value, "%d", i * 7);
                    nui_ui_push_id_int(ui, i);
                    if (nui_ui_table_row(ui, i, i == a->sel)) a->sel = i;
                    nui_ui_table_text(ui, 0, name, 0);
                    nui_ui_table_text(ui, 1, value, 0);
                    nui_ui_checkbox(ui, "##on", &a->on[i]); // column 2
                    nui_ui_pop_id(ui);
                }
                nui_ui_end_table(ui);
                break;
            }
            case M_TEXT: {
                nui_ui_row(ui, 1, NULL, 200);
                a->ta_result |= nui_ui_text_area(ui, "ta", a->gb);
                break;
            }
        }
    } while (nui_ui_end(ui));
}

static void ev_move(NuiUiContext* ui, int x, int y) {
    NuiEvent e; memset(&e, 0, sizeof(e));
    e.type = NUI_EVT_TYPE_MOUSE_MOTION; e.mouse_motion.x = x; e.mouse_motion.y = y;
    nui_ui_handle_event(ui, &e);
}
static void ev_button(NuiUiContext* ui, int down, int x, int y, int clicks) {
    NuiEvent e; memset(&e, 0, sizeof(e));
    e.type = down ? NUI_EVT_TYPE_MOUSE_BUTTON_DOWN : NUI_EVT_TYPE_MOUSE_BUTTON_UP;
    e.mouse_button.x = x; e.mouse_button.y = y; e.mouse_button.button = 1; e.mouse_button.clicks = clicks;
    nui_ui_handle_event(ui, &e);
}
static void click_n(NuiUiContext* ui, App* a, int x, int y, int clicks) {
    ev_move(ui, x, y); frame(ui, a);
    ev_button(ui, 1, x, y, clicks); frame(ui, a);
    ev_button(ui, 0, x, y, clicks); frame(ui, a);
}
static void click(NuiUiContext* ui, App* a, int x, int y) { click_n(ui, a, x, y, 1); }
static void drag(NuiUiContext* ui, App* a, int x0, int y0, int x1, int y1) {
    ev_move(ui, x0, y0); frame(ui, a);
    ev_button(ui, 1, x0, y0, 1); frame(ui, a);
    ev_move(ui, x1, y1); frame(ui, a);
    ev_button(ui, 0, x1, y1, 1); frame(ui, a);
}
static void type_text(NuiUiContext* ui, App* a, const wchar_t* s) {
    for (; *s; s++) {
        NuiEvent e; memset(&e, 0, sizeof(e));
        e.type = NUI_EVT_TYPE_TEXT_INPUT; e.text.character = *s;
        nui_ui_handle_event(ui, &e);
    }
    frame(ui, a);
}
static void key(NuiUiContext* ui, App* a, int code, int mod) {
    NuiEvent e; memset(&e, 0, sizeof(e));
    e.type = NUI_EVT_TYPE_KEY_DOWN; e.key.keycode = code; e.key.mod = mod;
    nui_ui_handle_event(ui, &e);
    frame(ui, a);
}
static void wheel(NuiUiContext* ui, App* a, int x, int y, int delta) {
    NuiEvent e; memset(&e, 0, sizeof(e));
    e.type = NUI_EVT_TYPE_MOUSE_WHEEL; e.wheel.x = x; e.wheel.y = y; e.wheel.delta = delta;
    nui_ui_handle_event(ui, &e);
    frame(ui, a);
}

static NuiWindow* W;
static uint32_t px(int x, int y) {
    int bw, bh;
    uint32_t* bb = nui_wsi_get_backbuffer(W, &bw, &bh);
    return bb[y * bw + x] & 0x00FFFFFF;
}

/* The text area's text (a static copy). */
static const char* ta_text(App* a) {
    static char buf[4096];
    char* t = nui_gapbuf_get_text(a->gb);
    snprintf(buf, sizeof(buf), "%s", t ? t : "(null)");
    nui_wsi_free(t);
    return buf;
}

static void test_rects(void) {
    NuiUiRect r = { 10, 20, 30, 40 };
    CHECK(nui_ui_rect_contains(r, 10, 20) && nui_ui_rect_contains(r, 39, 59), "contains corners");
    CHECK(!nui_ui_rect_contains(r, 40, 30) && !nui_ui_rect_contains(r, 20, 60) && !nui_ui_rect_contains(r, 9, 30), "exclusive at x+w / y+h");
    NuiUiRect f = nui_ui_fit_rect((NuiUiRect){ 0, 0, 100, 100 }, 4, 2);
    CHECK(f.x == 0 && f.y == 25 && f.w == 100 && f.h == 50, "fit wide: %d,%d %dx%d", f.x, f.y, f.w, f.h);
    f = nui_ui_fit_rect((NuiUiRect){ 0, 0, 100, 50 }, 1, 1);
    CHECK(f.x == 25 && f.y == 0 && f.w == 50 && f.h == 50, "fit tall: %d,%d %dx%d", f.x, f.y, f.w, f.h);
    f = nui_ui_fit_rect((NuiUiRect){ 0, 0, 100, 50 }, 0, 10);
    CHECK(f.w == 0 && f.h == 0, "fit of an empty image is empty");
}

int main(void) {
    W = nui_wsi_create_window("nui_ui_widgets_test", 480, 400);
    NuiFont* font = nui_gfx_load_font(test_font(), 15.0f);
    NuiUiContext* ui = nui_ui_create(W, font, NULL);
    CHECK(W && font && ui, "setup");
    if (!W || !font || !ui) { printf("%d checks, %d failures\n", checks, fails); return 1; }
    App a;
    memset(&a, 0, sizeof(a));
    frame(ui, &a);

    test_rects();

    /* Global theme: applied to live NuiUiContexts and to new ones; per-ui override. */
    {
        NuiUiTheme light = nui_ui_light_theme();
        nui_ui_set_global_theme(&light);
        CHECK(nui_ui_get_theme(ui)->bg == light.bg, "global theme reaches a live NuiUiContext");
        frame(ui, &a);
        CHECK(px(470, 390) == (light.bg & 0xFFFFFF), "frame drawn with it: %06x", px(470, 390));
        NuiUiContext* ui2 = nui_ui_create(W, font, NULL);
        CHECK(ui2 && nui_ui_get_theme(ui2)->bg == light.bg, "new NuiUiContext starts with the global theme");
        NuiUiTheme dark = nui_ui_default_theme();
        nui_ui_set_theme(ui2, &dark);
        CHECK(nui_ui_get_theme(ui2)->bg == dark.bg && nui_ui_get_theme(ui)->bg == light.bg, "nui_ui_set_theme overrides one NuiUiContext");
        nui_ui_destroy(ui2); // unregistered: the next global change must not touch it
        nui_ui_set_global_theme(NULL);
        CHECK(nui_ui_get_theme(ui)->bg == dark.bg && nui_ui_get_global_theme().bg == dark.bg, "NULL restores the default");
    }

    /* Image fit and wheel zoom: a 4x2 red image in a 100x100 rect. */
    {
        uint32_t red[8];
        for (int i = 0; i < 8; i++) red[i] = 0xFFFF0000;
        a.img = nui_gfx_create_image(4, 2, red);
        a.zoom = 1.0f;
        a.mode = M_IMAGE;
        frame(ui, &a);
        uint32_t bg = nui_ui_get_theme(ui)->bg & 0xFFFFFF;
        CHECK(px(60, 60) == 0xFF0000 && px(60, 20) == bg && px(60, 86) == bg, "letterboxed: %06x %06x %06x", px(60, 60), px(60, 20), px(60, 86));
        wheel(ui, &a, 60, 60, 120);
        CHECK(a.zoom > 1.09f && a.zoom < 1.11f, "one notch: x1.1 (%f)", a.zoom);
        wheel(ui, &a, 300, 300, 120);
        CHECK(a.zoom > 1.09f && a.zoom < 1.11f, "wheel outside: no zoom (%f)", a.zoom);
        wheel(ui, &a, 60, 60, 120 * 30);
        CHECK(a.zoom == 4.0f, "clamped to the max: %f", a.zoom);
        CHECK(px(12, 12) == 0xFF0000 && px(5, 60) != 0xFF0000 && px(115, 60) != 0xFF0000, "zoomed image clipped to the rect");
        wheel(ui, &a, 60, 60, -120 * 60);
        CHECK(a.zoom == 0.5f, "clamped to the min: %f", a.zoom);
        nui_gfx_free_image(a.img);
    }

    /* Splitter in (0, 0, 480, 300): bar 6 px at x = pos. */
    {
        a.mode = M_SPLIT;
        a.split = 200;
        a.split_w = 480;
        frame(ui, &a);
        CHECK(a.pa.w == 200 && a.pb.x == 206 && a.pb.w == 274, "panes: %d | %d,%d", a.pa.w, a.pb.x, a.pb.w);
        drag(ui, &a, 203, 100, 253, 100);
        CHECK(a.split == 250 && a.pa.w == 250 && a.pb.x == 256 && a.split_changed, "dragged to 250: %d", a.split);
        drag(ui, &a, 253, 100, 470, 100);
        CHECK(a.split == 374, "kept min_b = 100: %d", a.split);
        drag(ui, &a, 377, 100, 0, 100);
        CHECK(a.split == 100, "kept min_a = 100: %d", a.split);
        drag(ui, &a, 150, 100, 300, 100); // not on the bar
        CHECK(a.split == 100, "drag elsewhere does nothing: %d", a.split);
        a.split = 300;
        a.split_w = 300; // the area shrank
        a.split_changed = 0;
        frame(ui, &a);
        CHECK(a.split == 194 && a.split_changed, "clamped when the area shrinks: %d", a.split);
    }

    /* Scrollbar (460, 0, 10, 300), content 1000, view 300: thumb 90 px. */
    {
        a.mode = M_SCROLLBAR;
        a.sb_off = 0;
        frame(ui, &a);
        click(ui, &a, 465, 250);
        CHECK(a.sb_off == 300, "press on the track: a page: %d", a.sb_off);
        click(ui, &a, 465, 10);
        CHECK(a.sb_off == 0, "and back: %d", a.sb_off);
        drag(ui, &a, 465, 40, 465, 110); // thumb 0..90; 70 px of 210 = 1/3 of 700
        CHECK(a.sb_off == 233, "thumb drag: %d", a.sb_off);
        wheel(ui, &a, 465, 150, -120);
        CHECK(a.sb_off == 323, "wheel over the bar: %d", a.sb_off);
        a.sb_off = 5000;
        frame(ui, &a);
        CHECK(a.sb_off == 700, "clamped: %d", a.sb_off);
    }

    /* Menu button (10, 10), multi-select (10, 46), button (10, 82); 460 x 30.
       Popup items are 26 px from y + 30 + 8; separators 9 px. */
    {
        a.mode = M_MENU;
        frame(ui, &a);
        click(ui, &a, 200, 25);
        click(ui, &a, 200, 48 + 13); // "Open" (over the multi-select field)
        CHECK(a.menu_choice == 0 && a.menu_hits == 1, "menu: Open: %d (%d)", a.menu_choice, a.menu_hits);
        CHECK(a.multi_changed == 0 && a.multi[0] == 0, "the popup covered the multi-select");
        click(ui, &a, 200, 25);
        click(ui, &a, 200, 104); // the separator: nothing, the menu stays open
        CHECK(a.menu_hits == 1, "separator is not an item: %d", a.menu_hits);
        click(ui, &a, 200, 100 + 9 + 13); // "Quit"
        CHECK(a.menu_choice == 3 && a.menu_hits == 2, "menu: Quit after the separator: %d (%d)", a.menu_choice, a.menu_hits);
        frame(ui, &a);
        CHECK(a.menu_hits == 2, "a choice is reported once");

        click(ui, &a, 200, 61); // open the multi-select; items from y 84
        click(ui, &a, 200, 84 + 13);
        click(ui, &a, 200, 84 + 2 * 26 + 13);
        CHECK(a.multi[0] == 1 && a.multi[1] == 0 && a.multi[2] == 1 && a.multi_changed == 2, "multi: A and C: %d %d %d (%d)", a.multi[0], a.multi[1], a.multi[2], a.multi_changed);
        click(ui, &a, 200, 84 + 13);
        CHECK(a.multi[0] == 0 && a.multi_changed == 3, "multi: A again unchecks it");
        CHECK(a.below_clicks == 0, "the open list covered the button below: %d", a.below_clicks);
        click(ui, &a, 470, 390); // outside: closes
        click(ui, &a, 200, 97);
        CHECK(a.below_clicks == 1 && a.multi_changed == 3, "closed by a click outside: %d", a.below_clicks);
    }

    /* Modal 300x200 centered in 480x400: card (90, 100); title bar 38 px;
       body from (100, 148). The button behind is at (10, 10, 460, 30). */
    {
        a.mode = M_MODAL;
        a.modal_open = 1;
        frame(ui, &a);
        click(ui, &a, 200, 163);
        CHECK(a.inside_clicks == 1 && a.modal_open, "button inside the modal: %d", a.inside_clicks);
        click(ui, &a, 200, 25);
        CHECK(a.behind_clicks == 0 && !a.modal_open, "click outside: closes, does not reach the button behind: %d %d", a.behind_clicks, a.modal_open);
        click(ui, &a, 200, 25);
        CHECK(a.behind_clicks == 1, "closed: the button behind works again: %d", a.behind_clicks);
        a.modal_open = 1;
        frame(ui, &a);
        key(ui, &a, NUI_EVT_KEY_ESCAPE, 0);
        CHECK(!a.modal_open, "Esc closes it");
        a.modal_open = 1;
        frame(ui, &a);
        click(ui, &a, 90 + 300 - 38 + 6 + 13, 106 + 13);
        CHECK(!a.modal_open, "close button");
        a.modal_fixed = 1;
        frame(ui, &a);
        click(ui, &a, 200, 25);
        key(ui, &a, NUI_EVT_KEY_ESCAPE, 0);
        int shown = a.modal_shown;
        frame(ui, &a);
        CHECK(a.modal_shown > shown && a.behind_clicks == 1, "open == NULL: stays, still blocks: %d", a.behind_clicks);
        a.modal_fixed = 0;
        frame(ui, &a);
    }

    /* Table (10, 10, 400, 200): header 30, rows 30 from y 40, 169 px of
       rows; columns Name 120 (11..131), Value shares (131..337), On 60. */
    {
        a.mode = M_TABLE;
        a.sel = -1;
        a.cols[0] = (NuiUiColumn){ "Name", 120, NUI_UI_ALIGN_LEFT };
        a.cols[1] = (NuiUiColumn){ "Value", 0, NUI_UI_ALIGN_RIGHT };
        a.cols[2] = (NuiUiColumn){ "On", 60, NUI_UI_ALIGN_CENTER };
        frame(ui, &a);
        CHECK(a.first == 0 && a.end == 6, "visible rows: %d..%d", a.first, a.end);
        click(ui, &a, 60, 85);
        CHECK(a.sel == 1, "click selects row 1: %d", a.sel);
        click(ui, &a, 360, 55);
        CHECK(a.on[0] == 1 && a.sel == 1, "checkbox in a cell toggles without selecting: %d sel %d", a.on[0], a.sel);
        wheel(ui, &a, 100, 100, -120);
        CHECK(nui_ui_get_scroll(ui, "tbl") == 90 && a.first == 3, "wheel: 3 rows: %d first %d", nui_ui_get_scroll(ui, "tbl"), a.first);
        click(ui, &a, 60, 85);
        CHECK(a.sel == 4, "click after scrolling: row 4: %d", a.sel);
        drag(ui, &a, 131, 25, 161, 25);
        CHECK(a.cols[0].width == 150 && a.cols[1].width == 0, "column resized by its header edge: %d", a.cols[0].width);
        nui_ui_set_scroll(ui, "tbl", 100000);
        frame(ui, &a);
        CHECK(nui_ui_get_scroll(ui, "tbl") == 3000 - 169 && a.end == 100, "scroll to the end: %d, end %d", nui_ui_get_scroll(ui, "tbl"), a.end);
        click(ui, &a, 60, 205); // the last row, at the bottom
        CHECK(a.sel == 99, "last row: %d", a.sel);
    }

    /* Text area (10, 10, 460, 200). */
    {
        a.mode = M_TEXT;
        a.gb = nui_gapbuf_create(16);
        char* saved_clip = nui_wsi_get_clipboard_text(W);
        frame(ui, &a);
        click(ui, &a, 200, 30);
        CHECK(nui_ui_text_focused(ui), "text area focused");
        type_text(ui, &a, L"hello");
        key(ui, &a, NUI_EVT_KEY_ENTER, 0);
        type_text(ui, &a, L"w\xF6rld");
        CHECK(strcmp(ta_text(&a), "hello\nw\xC3\xB6rld") == 0, "typed two lines: '%s'", ta_text(&a));
        CHECK(a.ta_result & NUI_UI_TEXT_CHANGED, "changed flag");
        key(ui, &a, NUI_EVT_KEY_UP, 0);
        key(ui, &a, NUI_EVT_KEY_HOME, 0);
        type_text(ui, &a, L">");
        CHECK(strcmp(ta_text(&a), ">hello\nw\xC3\xB6rld") == 0, "up + home + insert: '%s'", ta_text(&a));
        key(ui, &a, NUI_EVT_KEY_END, 0);
        key(ui, &a, NUI_EVT_KEY_HOME, NUI_EVT_MOD_SHIFT);
        type_text(ui, &a, L"X");
        CHECK(strcmp(ta_text(&a), "X\nw\xC3\xB6rld") == 0, "shift+home selects the line, typing replaces it: '%s'", ta_text(&a));
        key(ui, &a, NUI_EVT_KEY_END, NUI_EVT_MOD_CTRL);
        key(ui, &a, NUI_EVT_KEY_LEFT, 0);
        key(ui, &a, NUI_EVT_KEY_LEFT, 0);
        key(ui, &a, NUI_EVT_KEY_LEFT, 0);
        key(ui, &a, NUI_EVT_KEY_BACKSPACE, 0);
        CHECK(strcmp(ta_text(&a), "X\nwrld") == 0, "backspace removes the whole 2-byte char: '%s'", ta_text(&a));
        key(ui, &a, 'A', NUI_EVT_MOD_CTRL);
        key(ui, &a, 'C', NUI_EVT_MOD_CTRL);
        key(ui, &a, NUI_EVT_KEY_END, NUI_EVT_MOD_CTRL);
        key(ui, &a, 'V', NUI_EVT_MOD_CTRL);
        CHECK(strcmp(ta_text(&a), "X\nwrldX\nwrld") == 0, "copy all + paste at the end: '%s'", ta_text(&a));
        // Click at the right end of the second line.
        int lh = 0, as, ds;
        nui_gfx_get_font_metrics(font, &as, &ds, &lh);
        click(ui, &a, 400, 16 + lh + lh / 2);
        type_text(ui, &a, L"!");
        CHECK(strcmp(ta_text(&a), "X\nwrldX!\nwrld") == 0, "click places the caret: '%s'", ta_text(&a));
        // Double click on "wrld" (third line, left): selects the word.
        click_n(ui, &a, 30, 16 + 2 * lh + lh / 2, 2);
        type_text(ui, &a, L"Z");
        CHECK(strcmp(ta_text(&a), "X\nwrldX!\nZ") == 0, "double click selects a word: '%s'", ta_text(&a));
        // Shift+click extends; Delete removes the selection.
        click(ui, &a, 20, 16 + lh / 2);
        ev_move(ui, 400, 16 + lh + lh / 2); frame(ui, &a);
        { NuiEvent e; memset(&e, 0, sizeof(e)); e.type = NUI_EVT_TYPE_MOUSE_BUTTON_DOWN; e.mouse_button.x = 400; e.mouse_button.y = 16 + lh + lh / 2;
          e.mouse_button.button = 1; e.mouse_button.clicks = 1; e.mouse_button.mod = NUI_EVT_MOD_SHIFT; nui_ui_handle_event(ui, &e); frame(ui, &a); }
        ev_button(ui, 0, 400, 16 + lh + lh / 2, 1); frame(ui, &a);
        key(ui, &a, NUI_EVT_KEY_DELETE, 0);
        CHECK(strcmp(ta_text(&a), "\nZ") == 0, "shift+click selection deleted: '%s'", ta_text(&a));
        // Many lines: the caret's line stays in view.
        for (int i = 0; i < 40; i++) key(ui, &a, NUI_EVT_KEY_ENTER, 0);
        CHECK(nui_ui_get_scroll(ui, "ta") > 0, "scrolled to the caret: %d", nui_ui_get_scroll(ui, "ta"));
        key(ui, &a, NUI_EVT_KEY_HOME, NUI_EVT_MOD_CTRL);
        CHECK(nui_ui_get_scroll(ui, "ta") == 0, "ctrl+home: back to the top: %d", nui_ui_get_scroll(ui, "ta"));
        key(ui, &a, NUI_EVT_KEY_PAGEDOWN, 0);
        type_text(ui, &a, L"p");
        {
            int line = 0;
            const char* t = ta_text(&a);
            const char* p = strchr(t, 'p');
            for (const char* q = t; p && q < p; q++) line += *q == '\n';
            CHECK(p && line >= 5 && line <= 20, "page down moves by a page: line %d", line);
        }
        key(ui, &a, NUI_EVT_KEY_ESCAPE, 0);
        CHECK(!nui_ui_text_focused(ui), "Esc leaves the text area");
        a.ta_result = 0;
        type_text(ui, &a, L"q");
        CHECK(!strchr(ta_text(&a), 'q') && a.ta_result == 0, "no typing while unfocused");
        if (saved_clip) { nui_wsi_set_clipboard_text(W, saved_clip); nui_wsi_free(saved_clip); }
        nui_gapbuf_destroy(a.gb);
    }

    nui_ui_destroy(ui);
    nui_gfx_free_font(font);
    nui_wsi_destroy_window(W);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
