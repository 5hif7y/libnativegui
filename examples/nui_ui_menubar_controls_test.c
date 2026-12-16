// Automated headless test for menubar, tooltips, disabled scope, spinbox, and indeterminate progress.
#include "nui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks = 0, failures = 0;
#define CHECK(cond, msg) do { checks++; if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); } } while (0)

static void send_move(NuiUiContext* ui, NuiWindow* w, int x, int y) {
    NuiEvent ev; memset(&ev, 0, sizeof(ev));
    ev.type = NUI_EVT_TYPE_MOUSE_MOTION; ev.window = w;
    ev.mouse_motion.x = x; ev.mouse_motion.y = y;
    nui_ui_handle_event(ui, &ev);
}

static void send_btn(NuiUiContext* ui, NuiWindow* w, int down, int x, int y) {
    NuiEvent ev; memset(&ev, 0, sizeof(ev));
    ev.type = down ? NUI_EVT_TYPE_MOUSE_BUTTON_DOWN : NUI_EVT_TYPE_MOUSE_BUTTON_UP;
    ev.window = w; ev.mouse_button.button = 1;
    ev.mouse_button.x = x; ev.mouse_button.y = y; ev.mouse_button.clicks = 1;
    nui_ui_handle_event(ui, &ev);
}

typedef struct {
    int disabled;
    int btn_clicks;
    int spin_val;
    int menu_choice;
} State;

static void draw_frame(NuiUiContext* ui, State* st) {
    static const NuiUiMenuItem file_items[] = {
        { "Open", "Ctrl+O", 101, 0 },
        { NULL, NULL, 0, NUI_UI_MENU_SEPARATOR },
        { "Disabled", NULL, 102, NUI_UI_MENU_DISABLED },
        { "Checked", "Ctrl+K", 103, NUI_UI_MENU_CHECKED | NUI_UI_MENU_RADIO },
    };
    do {
        nui_ui_begin(ui);
        nui_ui_begin_menubar(ui, (NuiUiRect){ 0, 0, 500, 28 });
        int ch = nui_ui_menu_ex(ui, "File", file_items, 4);
        if (ch) st->menu_choice = ch;
        nui_ui_end_menubar(ui);

        nui_ui_begin_panel(ui, (NuiUiRect){ 10, 36, 480, 300 }, 0);
        nui_ui_begin_disabled(ui, st->disabled);
        if (nui_ui_button(ui, "Action")) st->btn_clicks++;
        nui_ui_end_disabled(ui);

        nui_ui_spinbox(ui, "depth", &st->spin_val, 0, 10, 2);
        nui_ui_progress_indeterminate(ui, 0.25f, 0);
        nui_ui_tooltip(ui, (NuiUiRect){ 20, 46, 100, 30 }, "Tooltip help text");
        nui_ui_end_panel(ui);
    } while (nui_ui_end(ui));
}

int main(void) {
    NuiWindow* c = nui_gfx_create_canvas(500, 360);
    NuiFont* f = nui_gfx_load_font(NULL, 14.0f);
    CHECK(c != NULL && f != NULL, "setup canvas and font");
    NuiUiContext* ui = nui_ui_create(c, f, NULL);
    CHECK(ui != NULL, "create ui context");

    State st = { 1, 0, 4, 0 };
    draw_frame(ui, &st);

    // Click disabled button at (60, 60) -> should NOT trigger
    send_move(ui, c, 60, 60);
    send_btn(ui, c, 1, 60, 60); draw_frame(ui, &st);
    send_btn(ui, c, 0, 60, 60); draw_frame(ui, &st);
    CHECK(st.btn_clicks == 0, "disabled button ignores clicks");

    // Enable button -> click triggers
    st.disabled = 0;
    send_btn(ui, c, 1, 60, 60); draw_frame(ui, &st);
    send_btn(ui, c, 0, 60, 60); draw_frame(ui, &st);
    CHECK(st.btn_clicks == 1, "enabled button registers click");

    // Spinbox '+' button is at right edge of row 2: x around 465, y around 96
    int sx_inc = 10 + 10 + 460 - 14;
    int sy_spin = 36 + 10 + 30 + 6 + 15;
    send_move(ui, c, sx_inc, sy_spin);
    send_btn(ui, c, 1, sx_inc, sy_spin); draw_frame(ui, &st);
    send_btn(ui, c, 0, sx_inc, sy_spin); draw_frame(ui, &st);
    CHECK(st.spin_val == 6, "spinbox + increments by step");

    // Open File menu at (20, 14)
    send_move(ui, c, 20, 14);
    send_btn(ui, c, 1, 20, 14); draw_frame(ui, &st);
    send_btn(ui, c, 0, 20, 14); draw_frame(ui, &st);
    // Click first item "Open" around (40, 44)
    send_move(ui, c, 40, 44);
    send_btn(ui, c, 1, 40, 44); draw_frame(ui, &st);
    send_btn(ui, c, 0, 40, 44); draw_frame(ui, &st);
    CHECK(st.menu_choice == 101, "menubar File -> Open returns item id 101");

    // Reopen File menu and click Disabled item (row 0 = 26px, sep = 9px, disabled = +26px -> y ~ 76)
    st.menu_choice = 0;
    send_move(ui, c, 20, 14);
    send_btn(ui, c, 1, 20, 14); draw_frame(ui, &st);
    send_btn(ui, c, 0, 20, 14); draw_frame(ui, &st);
    send_move(ui, c, 40, 78);
    send_btn(ui, c, 1, 40, 78); draw_frame(ui, &st);
    send_btn(ui, c, 0, 40, 78); draw_frame(ui, &st);
    CHECK(st.menu_choice == 0, "disabled menu item is not selectable");

    nui_ui_destroy(ui);
    nui_gfx_free_font(f);
    nui_gfx_free_canvas(c);

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
