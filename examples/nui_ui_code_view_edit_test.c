// Headless test of the editor side of nui_ui_code_view: links, caret and
// keyboard, word / line / block selection, marks, reveal, long lines.
#include "nui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks = 0, failures = 0;
#define CHECK(cond, msg) do { checks++; if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); } } while (0)

#define LINES 300
static char long_line[10001];
static const char* line_text(int i) {
    switch (i) {
        case 0: return "class Foo : Base";
        case 1: return "{";
        case 2: return "    int value = Compute(a, b);";
        case 3: return "    n\xC3\xB1" "and\xC3\xBA();";
        case 4: return "}";
        case 5: return long_line;
        default: return "    line";
    }
}
static int marks_asked = 0;
static int get_line(int i, NuiUiCodeLine* out, void* u) { (void)u; out->text = line_text(i); return 1; }
static int link_at(int line, int col, int* start, int* len, void* u) { // "Base" in line 0
    (void)u;
    if (line != 0 || col < 12 || col >= 16) return 0;
    *start = 12; *len = 4;
    return 1;
}
static int marks(int line, NuiUiCodeMark* out, int max, void* u) {
    (void)u;
    marks_asked++;
    if (line != 2 || max < 1) return 0;
    out[0].start = 8; out[0].len = 5; out[0].color = 0xFFFF0000u;
    return 1;
}

static NuiWindow* c;
static NuiFont* f;
static NuiUiContext* ui;
static NuiUiCodeViewOpts o;
static NuiUiCodeViewState st;
static int sl = -1, sc, el = -1, ec, bl;
static int link_line, link_col;

static void frame(void) {
    link_line = -1;
    int guard = 0;
    do {
        nui_ui_begin(ui);
        nui_ui_code_view(ui, "src", (NuiUiRect){ 10, 10, 480, 200 }, LINES, get_line, NULL, &o);
        o.reveal_caret = 0;
        if (st.link_line >= 0) { link_line = st.link_line; link_col = st.link_col; }
    } while (nui_ui_end(ui) && ++guard < 50);
    CHECK(guard < 50, "the frame settles");
}
static int x_of(int line, int col) {
    char* t = (char*)malloc((size_t)col + 1);
    memcpy(t, line_text(line), (size_t)col); t[col] = 0;
    int w = 0, h;
    nui_gfx_measure_text_utf8(f, t, &w, &h);
    free(t);
    return st.origin_x + w;
}
// Block selections count cells (the width of a digit), not chars: with a
// proportional font (NUI_FONT also picks the MONO font, so a run with
// NUI_FONT=segoeui.ttf gets one) the two differ.
static float cell_w(void) {
    int w = 0, h;
    nui_gfx_measure_text_utf8(f, "0000000000", &w, &h);
    return w > 0 ? (float)w / 10.0f : 1.0f;
}
static int cell_x(int cell) { return st.origin_x + (int)((float)cell * cell_w() + 0.5f); }
static int is_mono(void) {
    int a = 0, b = 0, h;
    nui_gfx_measure_text_utf8(f, "iiiiiiiiii", &a, &h);
    nui_gfx_measure_text_utf8(f, "MMMMMMMMMM", &b, &h);
    return a == b;
}
static int y_of(int line) { return st.origin_y + line * st.line_height + st.line_height / 2; }
static void motion(int x, int y) {
    NuiEvent e; memset(&e, 0, sizeof(e));
    e.type = NUI_EVT_TYPE_MOUSE_MOTION; e.mouse_motion.x = x; e.mouse_motion.y = y;
    nui_ui_handle_event(ui, &e); frame();
}
static void button(int down, int x, int y, int mod, int clicks) {
    NuiEvent e; memset(&e, 0, sizeof(e));
    e.type = down ? NUI_EVT_TYPE_MOUSE_BUTTON_DOWN : NUI_EVT_TYPE_MOUSE_BUTTON_UP;
    e.mouse_button.button = 1; e.mouse_button.x = x; e.mouse_button.y = y; e.mouse_button.mod = mod; e.mouse_button.clicks = clicks;
    nui_ui_handle_event(ui, &e); frame();
}
static void click(int x, int y, int mod) { motion(x, y); button(1, x, y, mod, 1); button(0, x, y, mod, 1); }
static void drag(int x1, int y1, int x2, int y2, int mod) {
    motion(x1, y1); button(1, x1, y1, mod, 1); motion(x2, y2); button(0, x2, y2, mod, 1);
}
static void key(int k, int mod) {
    NuiEvent e; memset(&e, 0, sizeof(e));
    e.type = NUI_EVT_TYPE_KEY_DOWN; e.key.keycode = k; e.key.mod = mod;
    nui_ui_handle_event(ui, &e); frame();
}
static int sel_is(int a, int b, int c2, int d) {
    int ok = sl == a && sc == b && el == c2 && ec == d;
    if (!ok) fprintf(stderr, "  selection %d:%d - %d:%d, wanted %d:%d - %d:%d\n", sl, sc, el, ec, a, b, c2, d);
    return ok;
}
static int copied(const char* want) {
    static int works = -1; // on X11 a canvas has no window, so no clipboard
    if (works < 0) {
        nui_wsi_set_clipboard_text(c, "probe");
        char* p = nui_wsi_get_clipboard_text(c);
        works = p && !strcmp(p, "probe");
        nui_wsi_free(p);
        if (!works) printf("no clipboard here: copying is not checked\n");
    }
    if (!works) return 1;
    key('C', NUI_EVT_MOD_CTRL);
    char* t = nui_wsi_get_clipboard_text(c);
    int ok = t && !strcmp(t, want);
    if (!ok) fprintf(stderr, "  clipboard: \"%.80s\"\n", t ? t : "(none)");
    nui_wsi_free(t);
    return ok;
}

int main(void) {
    memset(long_line, 'x', 10000);
    c = nui_gfx_create_canvas(500, 240);
    char* mono = nui_gfx_find_system_font(NUI_GFX_FONT_MONO);
    f = nui_gfx_load_font(mono, 14.0f);
    nui_wsi_free(mono);
    ui = nui_ui_create(c, f, NULL);
    if (!c || !f || !ui) { fprintf(stderr, "no canvas or font\n"); return 1; }
    o.show_line_numbers = 1;
    o.highlight_line = o.scroll_to_line = -1;
    o.sel_start_line = &sl; o.sel_start_col = &sc; o.sel_end_line = &el; o.sel_end_col = &ec; o.sel_block = &bl;
    o.flags = NUI_UI_CODE_FLAT | NUI_UI_CODE_CARET;
    o.background = 0xFF101010u;
    o.line_spacing = 2;
    o.document = 1;
    o.marks_fn = marks; o.link_fn = link_at; o.state = &st;
    frame();
    CHECK(st.line_height > 0 && st.text.w > 0, "the view reports its geometry");

    // Links
    motion(x_of(0, 13), y_of(0));
    CHECK(st.hover_line == 0 && st.hover_col >= 12 && st.hover_col <= 13, "the char under the pointer");
    motion(x_of(0, 16) + 60, y_of(0));
    CHECK(st.hover_line == 0 && st.hover_col == -1, "nothing past the end of a line");
    motion(x_of(0, 13) + 1, y_of(0));
    button(1, x_of(0, 13) + 1, y_of(0), 0, 1);
    CHECK(link_line == -1, "a link waits for the release");
    button(0, x_of(0, 13) + 1, y_of(0), 0, 1);
    CHECK(link_line == 0 && link_col == 13, "click follows a link");
    CHECK(st.focused, "a click takes the focus");
    drag(x_of(0, 13), y_of(0), x_of(0, 16), y_of(0), 0);
    CHECK(link_line == -1 && sel_is(0, 13, 0, 16), "dragging over a link selects");

    // Mouse selection
    drag(x_of(2, 4), y_of(2), x_of(4, 1), y_of(4), 0);
    CHECK(sel_is(2, 4, 4, 1), "drag selects across lines");
    click(x_of(0, 5), y_of(0), NUI_EVT_MOD_SHIFT);
    CHECK(sel_is(2, 4, 0, 5), "Shift+click moves the caret end");
    int wx = x_of(2, 18), wy = y_of(2);
    button(1, wx, wy, 0, 1); button(0, wx, wy, 0, 1); button(1, wx, wy, 0, 2);
    CHECK(sel_is(2, 16, 2, 23), "double click selects the word");
    motion(wx + 2, wy);
    CHECK(sel_is(2, 16, 2, 23), "and it survives a small move");
    button(0, wx + 2, wy, 0, 2);

    // Line numbers select lines
    int nx = st.text.x - 10;
    click(nx, y_of(2), 0);
    CHECK(sel_is(2, 0, 3, 0), "a line number selects its line");
    drag(nx, y_of(3), nx, y_of(1), 0);
    CHECK(sel_is(4, 0, 1, 0), "dragging up keeps the first line");

    // Block selection
    char* before = nui_wsi_get_clipboard_text(c);
    drag(cell_x(6), y_of(0), cell_x(9), y_of(2), NUI_EVT_MOD_ALT);
    CHECK(bl == 1 && sel_is(0, 6, 2, 9), "Alt+drag makes a block");
    if (is_mono()) CHECK(copied("Foo\n\nt v"), "a block copies its columns");
    else printf("proportional font: the copied block is not checked\n");
    key(NUI_EVT_KEY_RIGHT, NUI_EVT_MOD_ALT | NUI_EVT_MOD_SHIFT);
    CHECK(bl == 1 && sel_is(0, 6, 2, 10), "Alt+Shift+Right widens it");
    key(NUI_EVT_KEY_LEFT, NUI_EVT_MOD_ALT);
    CHECK(sel_is(0, 6, 2, 10), "Alt+Left is left to the application");
    key(NUI_EVT_KEY_ESCAPE, 0);
    CHECK(bl == 0 && sl == el && sc == ec, "Escape drops it");
    drag(x_of(0, 6), y_of(0), x_of(1, 1), y_of(1), 0);
    CHECK(copied("Foo : Base\n{"), "a stream selection copies its lines");
    if (before) nui_wsi_set_clipboard_text(c, before);
    nui_wsi_free(before);

    // Keyboard
    click(x_of(2, 4), y_of(2), 0);
    key(NUI_EVT_KEY_RIGHT, NUI_EVT_MOD_CTRL);
    CHECK(sel_is(2, 8, 2, 8), "Ctrl+Right goes to the next word");
    key(NUI_EVT_KEY_END, NUI_EVT_MOD_SHIFT);
    CHECK(sel_is(2, 8, 2, 30), "Shift+End extends to the line's end");
    key(NUI_EVT_KEY_LEFT, 0);
    CHECK(sel_is(2, 8, 2, 8), "Left leaves the selection at its start");
    key(NUI_EVT_KEY_HOME, 0);
    CHECK(sel_is(2, 4, 2, 4), "Home goes to the first non-blank");
    key(NUI_EVT_KEY_HOME, 0);
    CHECK(sel_is(2, 0, 2, 0), "then to column 0");
    click(x_of(3, 5), y_of(3), 0);
    key(NUI_EVT_KEY_RIGHT, 0);
    CHECK(sel_is(3, 7, 3, 7), "Right steps over a whole UTF-8 char");
    click(x_of(2, 20), y_of(2), 0);
    key(NUI_EVT_KEY_DOWN, 0); key(NUI_EVT_KEY_DOWN, 0);
    CHECK(sel_is(4, 1, 4, 1), "Down stops at the end of short lines");
    key(NUI_EVT_KEY_UP, 0); key(NUI_EVT_KEY_UP, 0);
    CHECK(sel_is(2, 20, 2, 20), "and remembers the column");
    key(NUI_EVT_KEY_END, NUI_EVT_MOD_CTRL);
    CHECK(sel_is(LINES - 1, 8, LINES - 1, 8), "Ctrl+End");
    CHECK(y_of(LINES - 1) > st.text.y && y_of(LINES - 1) < st.text.y + st.text.h, "the caret stays in view");
    key(NUI_EVT_KEY_HOME, NUI_EVT_MOD_CTRL);
    CHECK(sel_is(0, 0, 0, 0) && st.origin_y == st.text.y, "Ctrl+Home");

    // Dragging past the bottom scrolls
    motion(x_of(1, 0), y_of(1)); button(1, x_of(1, 0), y_of(1), 0, 1);
    for (int i = 0; i < 10; i++) motion(st.text.x + 40 + i, st.text.y + st.text.h + 30);
    CHECK(st.origin_y < st.text.y - 10 * st.line_height && el > 15, "a drag past the edge scrolls");
    button(0, st.text.x, st.text.y + st.text.h + 30, 0, 1);

    // Long lines: hit testing and reveal past the first 4096 bytes
    sl = el = 5; sc = ec = 9000; o.reveal_caret = NUI_UI_CODE_REVEAL_CENTER;
    frame();
    int cx = x_of(5, 9000);
    CHECK(cx > st.text.x && cx < st.text.x + st.text.w, "reveal scrolls sideways in a long line");
    click(cx + 1, y_of(5), 0);
    CHECK(el == 5 && ec == 9000, "hit test past 4096 bytes");
    o.document = 2;
    frame();
    CHECK(st.origin_y == st.text.y && st.origin_x == st.text.x + 6, "another document starts at the top left");

    // Marks
    marks_asked = 0;
    sl = el = -1;
    motion(1, 1);
    CHECK(marks_asked > 0 && marks_asked < 100, "marks are asked for visible lines");
    int w, h, red = 0;
    const uint32_t* px = nui_wsi_get_backbuffer(c, &w, &h);
    // (the row with the least ink: glyphs may reach the first one, it depends on the font)
    for (int y = y_of(2) - st.line_height / 2, y1 = y + st.line_height; y < y1; y++) {
        int n = 0;
        for (int x = x_of(2, 8); x < x_of(2, 13); x++) n += (px[y * w + x] & 0xFFFFFFu) == 0xFF0000u;
        if (n > red) red = n;
    }
    CHECK(red >= x_of(2, 13) - x_of(2, 8) - 2, "a mark is painted under its text");

    nui_ui_destroy(ui);
    nui_gfx_free_font(f);
    nui_gfx_free_canvas(c);
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
