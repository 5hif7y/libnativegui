// Automated checks for nui_ui (feat/portmaster-ui): feeds synthetic events
// to nui_ui_handle_event and checks what the widgets return. Never shows the
// window. Win32 and X11; font: $NUI_TEST_FONT or the platform default.
//
// Build (Developer prompt, repo root, after building the library):
//   cl /nologo /MD /Iinclude examples\nui_ui_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_ui_test.exe
// Linux (X11):
//   cc -Iinclude examples/nui_ui_test.c build/libnativegui.a -lX11 -lm -o build/nui_ui_test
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

/* The program's state and one frame of its UI. */
typedef struct {
    int clicks;
    int toggle;
    int check;
    char text[32];
    int text_result;
    int sel;
    int sel_changed;
    int tab;
    int row_clicked;
    NuiUiRect button_r, toggle_r, check_r, text_r, select_r, tabs_r, scroll_r, row0_r;
} App;

static const char* ITEMS[] = { "Allow", "Block", "Prompt" };
static const char* TABS[] = { "Monitor", "Apps", "Settings" };

static void frame(NuiUiContext* ui, App* a) {
    do {
        nui_ui_begin(ui);
        // Row 1: a fixed 120 px label and a cell that takes the rest.
        int w2[2] = { 120, 0 };
        nui_ui_row(ui, 2, w2, 30);
        nui_ui_label(ui, "Widgets:");
        NuiUiRect rest = nui_ui_next_rect(ui);
        a->button_r = rest;
        // Then one widget per row, full width.
        nui_ui_row(ui, 1, NULL, 30);
        if (nui_ui_button(ui, "Click me")) a->clicks++;
        nui_ui_toggle(ui, "Enable thing", &a->toggle);
        nui_ui_checkbox(ui, "Check thing", &a->check);
        int r = nui_ui_text_input(ui, "name", a->text, sizeof(a->text), "type here");
        if (r) a->text_result |= r;
        if (nui_ui_select(ui, "action", ITEMS, 3, &a->sel)) a->sel_changed++;
        nui_ui_tabs(ui, TABS, 3, &a->tab);
        nui_ui_begin_scroll(ui, "list", (NuiUiRect){ 10, 330, 300, 120 });
        for (int i = 0; i < 20; i++) {
            char label[32];
            sprintf(label, "Row %d", i);
            nui_ui_push_id_int(ui, i);
            if (nui_ui_selectable(ui, label, 0)) a->row_clicked = i;
            nui_ui_pop_id(ui);
        }
        nui_ui_end_scroll(ui);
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
static void click(NuiUiContext* ui, App* a, int x, int y) {
    ev_move(ui, x, y); frame(ui, a);
    ev_button(ui, 1, x, y, 1); frame(ui, a);
    ev_button(ui, 0, x, y, 1); frame(ui, a);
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

int main(void) {
    NuiWindow* win = nui_wsi_create_window("nui_ui_test", 400, 480);
    NuiFont* font = nui_gfx_load_font(test_font(), 15.0f);
    NuiUiContext* ui = nui_ui_create(win, font, NULL);
    CHECK(win && font && ui, "setup");
    App a;
    memset(&a, 0, sizeof(a));
    frame(ui, &a);

    // Layout: padding 10, row 30, spacing 6. Row 1 = label + cell (y 10..40),
    // then one item per row: button y 46, toggle 82, check 118, text 154,
    // select 190, tabs 226.
    int x = 200;
    click(ui, &a, x, 46 + 15);
    CHECK(a.clicks == 1, "button clicked once: %d", a.clicks);
    // Press on the button, release outside: no click.
    ev_move(ui, x, 61); frame(ui, &a);
    ev_button(ui, 1, x, 61, 1); frame(ui, &a);
    ev_move(ui, x, 300); ev_button(ui, 0, x, 300, 1); frame(ui, &a);
    CHECK(a.clicks == 1, "release outside does not click: %d", a.clicks);

    click(ui, &a, x, 82 + 15);
    CHECK(a.toggle == 1, "toggle on");
    click(ui, &a, x, 82 + 15);
    CHECK(a.toggle == 0, "toggle off");
    click(ui, &a, 20, 118 + 15);
    CHECK(a.check == 1, "checkbox");

    // Text field: focus, type (with a non-BMP char as a surrogate pair), edit.
    click(ui, &a, x, 154 + 15);
    CHECK(nui_ui_text_focused(ui), "text focused");
    type_text(ui, &a, L"hola \xD83D\xDE00");
    CHECK(strcmp(a.text, "hola \xf0\x9f\x98\x80") == 0, "typed utf-8: '%s'", a.text);
    CHECK(a.text_result & NUI_UI_TEXT_CHANGED, "changed flag");
    key(ui, &a, NUI_EVT_KEY_BACKSPACE, 0);
    CHECK(strcmp(a.text, "hola ") == 0, "backspace removes the whole emoji: '%s'", a.text);
    key(ui, &a, NUI_EVT_KEY_HOME, 0);
    type_text(ui, &a, L">");
    CHECK(strcmp(a.text, ">hola ") == 0, "home + insert: '%s'", a.text);
    key(ui, &a, 'A', NUI_EVT_MOD_CTRL);
    type_text(ui, &a, L"x");
    CHECK(strcmp(a.text, "x") == 0, "ctrl+a then type replaces: '%s'", a.text);
    a.text_result = 0;
    key(ui, &a, NUI_EVT_KEY_ENTER, 0);
    CHECK(a.text_result & NUI_UI_TEXT_SUBMITTED, "enter submits");
    type_text(ui, &a, L"0123456789012345678901234567890123456789");
    CHECK((int)strlen(a.text) == 31, "capacity respected: %d", (int)strlen(a.text));
    click(ui, &a, x, 46 + 15); // click elsewhere
    CHECK(!nui_ui_text_focused(ui), "click elsewhere unfocuses");
    CHECK(a.clicks == 2, "that click still hit the button: %d", a.clicks);

    // Select: open, pick the third item. Items open below: y = 190+30+4 = 224,
    // first item at 228, item height 26.
    click(ui, &a, x, 190 + 15);
    click(ui, &a, x, 228 + 2 * 26 + 13);
    CHECK(a.sel == 2 && a.sel_changed == 1, "select picked item 2: sel %d changed %d", a.sel, a.sel_changed);
    // The popup covered the tabs: they must not have changed.
    CHECK(a.tab == 0, "popup blocks widgets under it: tab %d", a.tab);
    // Open and click outside: closes without change.
    click(ui, &a, x, 190 + 15);
    click(ui, &a, 380, 470);
    CHECK(a.sel == 2 && a.sel_changed == 1, "outside click keeps the value");

    // Tabs: "Monitor" starts at x 10; the second tab follows it.
    int tw = nui_ui_text_width(ui, "Monitor", NULL) + 28;
    click(ui, &a, 10 + tw + 10, 226 + 15);
    CHECK(a.tab == 1, "second tab: %d", a.tab);

    // Scroll list: rows at y = 340 + i*36; row 1 = 376..406.
    a.row_clicked = -1;
    click(ui, &a, 100, 376 + 15);
    CHECK(a.row_clicked == 1, "row 1 clicked: %d", a.row_clicked);
    wheel(ui, &a, 100, 380, -120); // 3 rows of 30 = 90 px down
    CHECK(nui_ui_get_scroll(ui, "list") == 90, "scrolled by wheel: %d", nui_ui_get_scroll(ui, "list"));
    // Content y = 350 + 90 = 440 -> row 2 (412..442).
    a.row_clicked = -1;
    click(ui, &a, 100, 350);
    CHECK(a.row_clicked == 2, "row after scroll: %d", a.row_clicked);
    wheel(ui, &a, 100, 380, -120 * 50);
    int max_scroll = nui_ui_get_scroll(ui, "list");
    CHECK(max_scroll == 20 * 36 - 6 - 100, "scroll clamps at the end: %d", max_scroll);
    wheel(ui, &a, 100, 380, 120 * 50);
    CHECK(nui_ui_get_scroll(ui, "list") == 0, "scroll clamps at 0");
    wheel(ui, &a, 380, 100, -120); // wheel outside the list
    CHECK(nui_ui_get_scroll(ui, "list") == 0, "wheel outside does not scroll");

    // Word wrapping.
    {
        int a_, d_, lh;
        nui_gfx_get_font_metrics(font, &a_, &d_, &lh);
        const char* para = "The quick brown fox jumps over the lazy dog and keeps running far away";
        int one = nui_ui_measure_wrapped(ui, para, NULL, 2000);
        CHECK(one == lh, "fits in one line at 2000 px: %d (line %d)", one, lh);
        int narrow = nui_ui_measure_wrapped(ui, para, NULL, 120);
        CHECK(narrow >= 4 * lh, "wraps to several lines at 120 px: %d", narrow / lh);
        CHECK(nui_ui_measure_wrapped(ui, "a\nb\n\nc", NULL, 2000) == 4 * lh, "newlines break lines (empty line kept)");
        CHECK(nui_ui_measure_wrapped(ui, "", NULL, 100) == 0, "empty text takes no height");
        int long_word = nui_ui_measure_wrapped(ui, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", NULL, 60);
        CHECK(long_word >= 3 * lh, "a word wider than the width is cut: %d lines", long_word / lh);
        CHECK(nui_ui_measure_wrapped(ui, "x", NULL, 1) == lh, "a char wider than the width still advances");
        // Paragraph takes its height in the layout.
        nui_ui_begin(ui);
        NuiUiRect before = nui_ui_next_rect(ui);
        int ph = nui_ui_paragraph(ui, para, NULL, 0xFFFFFFFF);
        NuiUiRect after = nui_ui_next_rect(ui);
        nui_ui_end(ui);
        CHECK(ph > 0 && after.y >= before.y + before.h + ph, "paragraph moves the layout down: %d -> %d (h %d)", before.y, after.y, ph);
    }

    nui_ui_destroy(ui);
    nui_gfx_free_font(font);
    nui_wsi_destroy_window(win);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
