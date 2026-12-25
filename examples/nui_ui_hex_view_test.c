// Automated headless test: nui_ui_hex_view (caret, selection, editing, scroll).
#include "nui.h"
#include <stdio.h>
#include <string.h>

static int checks = 0, failures = 0;
#define CHECK(cond) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static uint8_t data[1000];
static size_t read_fn(int64_t at, uint8_t* out, size_t n, void* user) {
    (void)user;
    if (at < 0 || at >= (int64_t)sizeof(data)) return 0;
    if (n > sizeof(data) - (size_t)at) n = sizeof(data) - (size_t)at;
    memcpy(out, data + at, n);
    return n;
}
static void write_fn(int64_t at, uint8_t v, void* user) { (void)user; data[at] = v; }

static NuiUiContext* ui;
static NuiUiHexState st;
static int64_t hover;
static int editable = 1, reveal = 0, result = 0;

static void frame(void) {
    do {
        nui_ui_begin(ui);
        NuiUiHexViewOpts o;
        memset(&o, 0, sizeof(o));
        o.write_fn = editable ? write_fn : NULL;
        o.hover = &hover;
        o.reveal = reveal;
        reveal = 0;
        result |= nui_ui_hex_view(ui, "hex", (NuiUiRect){ 0, 0, 900, 200 }, sizeof(data), read_fn, NULL, &st, &o);
    } while (nui_ui_end(ui));
}
static void key(int k, int mod) {
    NuiEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = NUI_EVT_TYPE_KEY_DOWN;
    ev.key.keycode = k;
    ev.key.mod = mod;
    nui_ui_handle_event(ui, &ev);
    frame();
}
static void text(const char* s) {
    for (; *s; s++) {
        NuiEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = NUI_EVT_TYPE_TEXT_INPUT;
        ev.text.character = (wchar_t)*s;
        nui_ui_handle_event(ui, &ev);
        frame();
    }
}

int main(void) {
    NuiWindow* c = nui_gfx_create_canvas(900, 200);
    NuiFont* f = nui_gfx_load_font(NULL, 14.0f);
    CHECK(c && f);
    if (!c || !f) return 1;
    ui = nui_ui_create(c, f, NULL);
    for (size_t i = 0; i < sizeof(data); i++) data[i] = (uint8_t)i;
    nui_ui_focus_text(ui, "hex");
    frame();
    CHECK(st.caret == 0 && !st.selecting && st.scroll == 0);

    // Digits overwrite one after the other; other characters do nothing.
    text("aZ5");
    CHECK(data[0] == 0xA5 && st.caret == 1 && !st.low && (result & NUI_UI_HEX_CHANGED));
    text("7");
    CHECK(data[1] == 0x71 && st.caret == 1 && st.low);

    // Keyboard: a digit at a time, rows, both ends, selection.
    key(NUI_EVT_KEY_LEFT, 0);
    CHECK(st.caret == 1 && !st.low);
    key(NUI_EVT_KEY_LEFT, 0);
    CHECK(st.caret == 0 && st.low);
    key(NUI_EVT_KEY_DOWN, 0);
    CHECK(st.caret == 16);
    key(NUI_EVT_KEY_RIGHT, NUI_EVT_MOD_SHIFT);
    key(NUI_EVT_KEY_RIGHT, NUI_EVT_MOD_SHIFT);
    CHECK(st.selecting && st.anchor == 16 && st.caret == 18);
    key(NUI_EVT_KEY_ESCAPE, 0);
    CHECK(!st.selecting && st.anchor == 18);
    key(NUI_EVT_KEY_END, NUI_EVT_MOD_CTRL);
    CHECK(st.caret == 999 && st.scroll > 0);
    key(NUI_EVT_KEY_DOWN, 0);
    CHECK(st.caret == 999);
    key(NUI_EVT_KEY_HOME, NUI_EVT_MOD_CTRL);
    CHECK(st.caret == 0 && st.scroll == 0);
    key('A', NUI_EVT_MOD_CTRL);
    CHECK(st.selecting && st.anchor == 0 && st.caret == 999);

    // The text column.
    key(NUI_EVT_KEY_HOME, NUI_EVT_MOD_CTRL);
    key(NUI_EVT_KEY_TAB, 0);
    CHECK(st.in_text);
    text("Hi");
    CHECK(data[0] == 'H' && data[1] == 'i' && st.caret == 2);

    // Read-only: nothing is written.
    editable = 0;
    text("x");
    CHECK(data[2] == 2 && st.caret == 2);

    // The application moves the caret.
    st.caret = st.anchor = 640;
    reveal = 1;
    frame();
    CHECK(st.scroll > 0);

    printf("%d checks, %d failures\n", checks, failures);
    nui_ui_destroy(ui);
    nui_gfx_free_font(f);
    nui_gfx_free_canvas(c);
    return failures != 0;
}
