// luigi_basic: the widget panel of luigi's luigi_example.c on nui_ui
// (GWUI_*): a push button, a button with a popup menu, an HSV color
// picker, a gauge driven by a slider, a label echoing a text box.
//
// Inspired by nakst/luigi (https://github.com/nakst/luigi), MIT or public
// domain (Unlicense); see README.md. Rewritten on nui_ui: only the color
// picker and the slider are custom (luigi_common.h).
#include <string.h>
#include "luigi_common.h"

#define TIMER_CARET 1

typedef struct {
    DemoHSV color;
    float value;          // slider / gauge
    char text[128];
    char status[64];
    int open_menu;        // the "Menu" button was clicked: show it after the frame
} App;

static void frame(NuiUiContext* ui, App* a) {
    const NuiUiTheme* t = nui_ui_get_theme(ui);
    int w, h;
    nui_wsi_get_window_size(nui_ui_get_window(ui), &w, &h);
    do {
        nui_ui_begin(ui);
        int pw = 320;
        NuiUiRect panel = { (w - pw) / 2, 16, pw, h - 32 };
        nui_ui_begin_panel(ui, panel, t->panel);

        nui_ui_row(ui, 2, NULL, 0);
        if (nui_ui_button_ex(ui, "Push", NUI_UI_BUTTON_PRIMARY, NULL)) {
            // As in luigi's port: reset the picker to white.
            a->color.h = 0.0f; a->color.s = 0.0f; a->color.v = 1.0f;
            strcpy(a->status, "Pushed: color reset to white");
        }
        if (nui_ui_button(ui, "Menu...")) a->open_menu = 1;

        nui_ui_row(ui, 1, NULL, 180);
        demo_color_picker(ui, "picker", nui_ui_next_rect(ui), &a->color);

        nui_ui_row(ui, 1, NULL, 0);
        nui_ui_progress(ui, a->value, demo_hsv_to_rgb(a->color.h, a->color.s, a->color.v));
        if (demo_slider(ui, "slider", &a->value)) nui_ui_request_frame(ui); // the gauge is above
        nui_ui_label_ex(ui, a->text, NULL, t->text, NUI_UI_ALIGN_CENTER);
        nui_ui_text_input(ui, "text", a->text, (int)sizeof(a->text), "Type something");
        nui_ui_label_ex(ui, a->status, NULL, t->text_dim, NUI_UI_ALIGN_CENTER);
        nui_ui_end_panel(ui);
    } while (nui_ui_end(ui));
    nui_wsi_present(nui_ui_get_window(ui));
}

int main(void) {
    NuiWindow* win = nui_wsi_create_window("luigi basic (nui_ui)", 640, 480);
    if (!win) return 1;
    NuiFont* font = demo_load_font(15.0f);
    NuiFont* small = demo_load_font(12.0f);
    NuiUiContext* ui = font ? nui_ui_create(win, font, small) : NULL;
    if (!ui) {
        fprintf(stderr, "luigi_basic: no font (set NUI_FONT to a .ttf file)\n");
        nui_wsi_destroy_window(win);
        return 1;
    }
    nui_wsi_set_min_window_size(win, 360, 440);

    App a;
    memset(&a, 0, sizeof(a));
    demo_rgb_to_hsv(0xFF44FF44, &a.color.h, &a.color.s, &a.color.v);
    a.value = 0.3f;
    strcpy(a.text, "hello, world!");
    strcpy(a.status, "Hello, I am a label!");

    nui_wsi_show_window(win, 1);
    nui_wsi_set_timer(win, TIMER_CARET, 530);
    frame(ui, &a);

    NuiEvent ev;
    int running = 1;
    while (running && nui_evt_wait(&ev)) {
        nui_ui_handle_event(ui, &ev);
        if (ev.type == NUI_EVT_TYPE_QUIT) { running = 0; continue; }
        if (ev.type == NUI_EVT_TYPE_TIMER && !nui_ui_text_focused(ui)) continue; // caret blink only
        frame(ui, &a);
        if (a.open_menu) {
            const char* items[] = { "Item 1", "Item 2" };
            int r = nui_wsi_show_popup_menu(win, items, 2);
            if (r >= 0) snprintf(a.status, sizeof(a.status), "%s clicked!", items[r]);
            a.open_menu = 0;
            frame(ui, &a);
        }
    }
    nui_wsi_kill_timer(win, TIMER_CARET);
    nui_ui_destroy(ui);
    nui_gfx_free_font(font);
    if (small) nui_gfx_free_font(small);
    nui_wsi_destroy_window(win);
    return 0;
}
