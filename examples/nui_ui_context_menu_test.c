// Automated headless test for nui_ui_context_menu, nui_ui_right_clicked, the
// keyboard in popups and popups taller than the window.
#include "nui.h"
#include <stdio.h>
#include <string.h>

static int checks = 0, failures = 0;
#define CHECK(cond) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static NuiUiContext* ui;
static int chosen, focused_enter, picked = 3, button_clicks;
static const NuiUiRect kView = { 0, 60, 400, 240 };
static const char* kMany[40];

static void frame(void) {
    static const NuiUiMenuItem items[] = {
        { "Analyze", "Ctrl+R", 11, 0 },
        { "Not now", NULL, 12, NUI_UI_MENU_DISABLED },
        { NULL, NULL, 0, NUI_UI_MENU_SEPARATOR },
        { "Copy", "Ctrl+C", 13, 0 },
    };
    static char text[16];
    do {
        nui_ui_begin(ui);
        nui_ui_begin_panel(ui, (NuiUiRect){ 0, 0, 400, 60 }, 0);
        int cols[3] = { 120, 120, 0 };
        nui_ui_row(ui, 3, cols, 30);
        if (nui_ui_text_input(ui, "text", text, sizeof(text), "") & NUI_UI_TEXT_SUBMITTED) focused_enter++;
        nui_ui_select(ui, "many", kMany, 40, &picked);
        if (nui_ui_button(ui, "Button")) button_clicks++;
        nui_ui_end_panel(ui);
        int c = nui_ui_context_menu(ui, "ctx", nui_ui_right_clicked(ui, kView), items, 4);
        if (c) chosen = c;
    } while (nui_ui_end(ui));
}

static void mouse(int type, int x, int y, int button) {
    NuiEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = (NuiEventType)type;
    if (type == NUI_EVT_TYPE_MOUSE_MOTION) { ev.mouse_motion.x = x; ev.mouse_motion.y = y; }
    else { ev.mouse_button.x = x; ev.mouse_button.y = y; ev.mouse_button.button = button; ev.mouse_button.clicks = 1; }
    nui_ui_handle_event(ui, &ev);
    frame();
}
static void click(int x, int y, int button) {
    mouse(NUI_EVT_TYPE_MOUSE_MOTION, x, y, 0);
    mouse(NUI_EVT_TYPE_MOUSE_BUTTON_DOWN, x, y, button);
    mouse(NUI_EVT_TYPE_MOUSE_BUTTON_UP, x, y, button);
}
static void key(int k) {
    NuiEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = NUI_EVT_TYPE_KEY_DOWN;
    ev.key.keycode = k;
    nui_ui_handle_event(ui, &ev);
    frame();
}

int main(void) {
    for (int i = 0; i < 40; i++) kMany[i] = "item";
    NuiWindow* c = nui_gfx_create_canvas(400, 300);
    NuiFont* f = nui_gfx_load_font(NULL, 14.0f);
    CHECK(c && f);
    if (!c || !f) return 1;
    ui = nui_ui_create(c, f, NULL);
    int ih = nui_ui_get_theme(ui)->row_height - 4;
    frame();
    CHECK(!nui_ui_popup_open(ui));

    // Opens at the pointer; the first item is just below it.
    click(100, 100, 3);
    CHECK(nui_ui_popup_open(ui) && chosen == 0);
    click(130, 100 + 2 + 4 + ih / 2, 1);
    CHECK(chosen == 11 && !nui_ui_popup_open(ui));
    // A disabled item does nothing and the menu stays.
    chosen = 0;
    click(100, 100, 3);
    click(130, 100 + 2 + 4 + ih + ih / 2, 1);
    CHECK(chosen == 0 && nui_ui_popup_open(ui));
    // Another right click moves it; a press outside and Esc close it.
    click(20, 90, 3);
    CHECK(nui_ui_popup_open(ui));
    click(50, 90 + 2 + 4 + ih / 2, 1);
    CHECK(chosen == 11);
    click(100, 100, 3);
    click(20, 290, 1);
    CHECK(!nui_ui_popup_open(ui));
    click(100, 100, 3);
    key(NUI_EVT_KEY_ESCAPE);
    CHECK(!nui_ui_popup_open(ui));
    // Outside the view, nothing opens; over an open menu, the button below gets no click.
    click(390, 20, 3);
    CHECK(!nui_ui_popup_open(ui));

    // The keyboard: Down skips what cannot be chosen, and wraps around.
    chosen = 0;
    click(60, 20, 1); // the text field has the focus
    click(100, 100, 3);
    key(NUI_EVT_KEY_DOWN);
    key(NUI_EVT_KEY_DOWN);
    key(NUI_EVT_KEY_ENTER);
    CHECK(chosen == 13 && focused_enter == 0 && !nui_ui_popup_open(ui));
    click(100, 100, 3);
    key(NUI_EVT_KEY_UP);
    key(NUI_EVT_KEY_UP);
    key(NUI_EVT_KEY_UP);
    key(NUI_EVT_KEY_ENTER);
    CHECK(chosen == 13);

    // Near the bottom corner it stays inside the window.
    chosen = 0;
    click(395, 295, 3);
    key(NUI_EVT_KEY_DOWN);
    key(NUI_EVT_KEY_ENTER);
    CHECK(chosen == 11);

    // 40 items do not fit: the arrows and the wheel scroll them.
    click(180, 20, 1);
    CHECK(nui_ui_popup_open(ui));
    key(NUI_EVT_KEY_UP); // from the selected one
    key(NUI_EVT_KEY_ENTER);
    CHECK(picked == 2);
    click(180, 20, 1);
    for (int i = 0; i < 30; i++) key(NUI_EVT_KEY_DOWN);
    key(NUI_EVT_KEY_ENTER);
    CHECK(picked == 32);
    click(180, 20, 1);
    NuiEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = NUI_EVT_TYPE_MOUSE_WHEEL;
    ev.wheel.x = 180; ev.wheel.y = 200; ev.wheel.delta = -120 * 100;
    nui_ui_handle_event(ui, &ev);
    frame();
    click(180, 296 - ih / 2, 1); // the last one
    CHECK(picked >= 38);
    CHECK(button_clicks == 0);

    nui_ui_destroy(ui);
    nui_gfx_free_font(f);
    nui_wsi_destroy_window(c);
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
