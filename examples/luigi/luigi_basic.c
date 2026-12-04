// luigi_basic: the widget panel of luigi's luigi_example.c on gw_ui
// (GWUI_*): a push button, a button with a popup menu, an HSV color
// picker, a gauge driven by a slider, a label echoing a text box.
//
// Inspired by nakst/luigi (https://github.com/nakst/luigi), MIT or public
// domain (Unlicense); see README.md. Rewritten on gw_ui: only the color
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

static void frame(GWUI* ui, App* a) {
    const GWUI_Theme* t = GWUI_GetTheme(ui);
    int w, h;
    GW_GetWindowSize(GWUI_GetWindow(ui), &w, &h);
    do {
        GWUI_Begin(ui);
        int pw = 320;
        GWUI_Rect panel = { (w - pw) / 2, 16, pw, h - 32 };
        GWUI_BeginPanel(ui, panel, t->panel);

        GWUI_Row(ui, 2, NULL, 0);
        if (GWUI_ButtonEx(ui, "Push", GWUI_BUTTON_PRIMARY, NULL)) {
            // As in luigi's port: reset the picker to white.
            a->color.h = 0.0f; a->color.s = 0.0f; a->color.v = 1.0f;
            strcpy(a->status, "Pushed: color reset to white");
        }
        if (GWUI_Button(ui, "Menu...")) a->open_menu = 1;

        GWUI_Row(ui, 1, NULL, 180);
        demo_color_picker(ui, "picker", GWUI_NextRect(ui), &a->color);

        GWUI_Row(ui, 1, NULL, 0);
        GWUI_Progress(ui, a->value, demo_hsv_to_rgb(a->color.h, a->color.s, a->color.v));
        if (demo_slider(ui, "slider", &a->value)) GWUI_RequestFrame(ui); // the gauge is above
        GWUI_LabelEx(ui, a->text, NULL, t->text, GWUI_ALIGN_CENTER);
        GWUI_TextInput(ui, "text", a->text, (int)sizeof(a->text), "Type something");
        GWUI_LabelEx(ui, a->status, NULL, t->text_dim, GWUI_ALIGN_CENTER);
        GWUI_EndPanel(ui);
    } while (GWUI_End(ui));
    GW_Present(GWUI_GetWindow(ui));
}

int main(void) {
    GW_Window* win = GW_CreateWindow("luigi basic (gw_ui)", 640, 480);
    if (!win) return 1;
    GW_Font* font = demo_load_font(15.0f);
    GW_Font* small = demo_load_font(12.0f);
    GWUI* ui = font ? GWUI_Create(win, font, small) : NULL;
    if (!ui) {
        fprintf(stderr, "luigi_basic: no font (set NUI_FONT to a .ttf file)\n");
        GW_DestroyWindow(win);
        return 1;
    }
    GW_SetMinWindowSize(win, 360, 440);

    App a;
    memset(&a, 0, sizeof(a));
    demo_rgb_to_hsv(0xFF44FF44, &a.color.h, &a.color.s, &a.color.v);
    a.value = 0.3f;
    strcpy(a.text, "hello, world!");
    strcpy(a.status, "Hello, I am a label!");

    GW_ShowWindow(win, 1);
    GW_SetTimer(win, TIMER_CARET, 530);
    frame(ui, &a);

    GW_Event ev;
    int running = 1;
    while (running && GW_WaitEvent(&ev)) {
        GWUI_HandleEvent(ui, &ev);
        if (ev.type == GW_EVENT_QUIT) { running = 0; continue; }
        if (ev.type == GW_EVENT_TIMER && !GWUI_TextFocused(ui)) continue; // caret blink only
        frame(ui, &a);
        if (a.open_menu) {
            const char* items[] = { "Item 1", "Item 2" };
            int r = GW_ShowPopupMenu(win, items, 2);
            if (r >= 0) snprintf(a.status, sizeof(a.status), "%s clicked!", items[r]);
            a.open_menu = 0;
            frame(ui, &a);
        }
    }
    GW_KillTimer(win, TIMER_CARET);
    GWUI_Destroy(ui);
    GW_FreeFont(font);
    if (small) GW_FreeFont(small);
    GW_DestroyWindow(win);
    return 0;
}
