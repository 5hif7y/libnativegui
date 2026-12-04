// luigi_theme_demo: luigi's theme editor (the "Theme Editor" window of
// luigi_example.c) on gw_ui (GWUI_*). Pick a color of the GWUI_Theme in the
// list, change it with the color picker, and the preview (in fact the whole
// window) follows. A color's alpha byte is kept.
//
// Inspired by nakst/luigi (https://github.com/nakst/luigi), MIT or public
// domain (Unlicense); see README.md. Rewritten on gw_ui: only the color
// picker is custom (luigi_common.h).
#include <stddef.h>
#include <string.h>
#include "luigi_common.h"

#define TIMER_CARET 1

typedef struct { const char* name; size_t offset; } ThemeColor;
#define TC(field) { #field, offsetof(GWUI_Theme, field) }
static const ThemeColor COLORS[] = {
    TC(bg), TC(panel), TC(panel_alt), TC(border), TC(text), TC(text_dim),
    TC(accent), TC(accent_text), TC(hover), TC(pressed), TC(selection),
    TC(danger), TC(success), TC(warning), TC(scrollbar),
};
#define NCOLORS ((int)(sizeof(COLORS) / sizeof(COLORS[0])))

typedef struct {
    GWUI_Theme theme;     // the edited theme (applied with GWUI_SetTheme)
    int selected;         // index in COLORS, -1 = none
    DemoHSV hsv;
    // preview widgets' state
    int toggle, check, select, tab;
    char text[64];
} App;

static uint32_t* color_ref(GWUI_Theme* t, int i) { return (uint32_t*)((char*)t + COLORS[i].offset); }

static void select_color(App* a, int i) {
    a->selected = i;
    demo_rgb_to_hsv(*color_ref(&a->theme, i), &a->hsv.h, &a->hsv.s, &a->hsv.v);
}

static void color_list(GWUI* ui, App* a, GWUI_Rect r) {
    const GWUI_Theme* t = GWUI_GetTheme(ui);
    GW_Window* win = GWUI_GetWindow(ui);
    GW_FillRoundRect(win, r.x, r.y, r.w, r.h, t->radius, t->panel);
    GWUI_BeginScroll(ui, "colors", r);
    int widths[3] = { 24, 0, 92 };
    GWUI_Row(ui, 3, widths, 26);
    for (int i = 0; i < NCOLORS; i++) {
        uint32_t c = *color_ref(&a->theme, i);
        GWUI_Rect sw = GWUI_NextRect(ui);
        GW_FillRoundRect(win, sw.x + 2, sw.y + 4, sw.w - 4, sw.h - 8, 4, c | 0xFF000000u);
        GW_DrawRoundRect(win, sw.x + 2, sw.y + 4, sw.w - 4, sw.h - 8, 4, 1, t->border);
        if (GWUI_Selectable(ui, COLORS[i].name, a->selected == i)) { select_color(a, i); GWUI_RequestFrame(ui); }
        char hex[16];
        if ((c >> 24) == 0xFF) snprintf(hex, sizeof(hex), "#%06X", (unsigned)(c & 0xFFFFFF));
        else snprintf(hex, sizeof(hex), "#%08X", (unsigned)c);
        GWUI_LabelEx(ui, hex, NULL, t->text_dim, GWUI_ALIGN_RIGHT);
    }
    GWUI_EndScroll(ui);
}

static void preview(GWUI* ui, App* a, GWUI_Rect r) {
    static const char* items[] = { "Allow", "Block", "Prompt" };
    static const char* tabs[] = { "Tab 1", "Middle Tab", "Tab 3" };
    const GWUI_Theme* t = GWUI_GetTheme(ui);
    GWUI_BeginPanel(ui, r, t->panel);
    GWUI_Tabs(ui, tabs, 3, &a->tab);
    GWUI_Row(ui, 3, NULL, 0);
    GWUI_Button(ui, "Button");
    GWUI_ButtonEx(ui, "Primary", GWUI_BUTTON_PRIMARY, NULL);
    GWUI_ButtonEx(ui, "Danger", GWUI_BUTTON_DANGER, NULL);
    GWUI_Row(ui, 2, NULL, 0);
    GWUI_Toggle(ui, "Toggle", &a->toggle);
    GWUI_Checkbox(ui, "Checkbox", &a->check);
    GWUI_TextInput(ui, "preview_text", a->text, (int)sizeof(a->text), "Text field");
    GWUI_Select(ui, "preview_select", items, 3, &a->select);
    GWUI_Row(ui, 3, NULL, 0);
    GWUI_Badge(ui, "Success", t->success);
    GWUI_Badge(ui, "Warning", t->warning);
    GWUI_Badge(ui, "Danger", t->danger);
    GWUI_Row(ui, 1, NULL, 0);
    GWUI_Progress(ui, 0.6f, 0);
    GWUI_LabelDim(ui, "Dim text, like hints and secondary values.");
    GWUI_EndPanel(ui);
}

static void frame(GWUI* ui, App* a) {
    const GWUI_Theme* t = GWUI_GetTheme(ui);
    do {
        GWUI_Begin(ui);
        GWUI_Rect body = GWUI_ContentRect(ui);
        int list_w = 300, gap = t->spacing * 2;
        int footer = t->row_height + t->spacing;
        color_list(ui, a, (GWUI_Rect){ body.x, body.y, list_w, body.h - footer });

        // Right column: picker, preview.
        int rx = body.x + list_w + gap, rw = body.w - list_w - gap;
        int picker_h = 170;
        GWUI_Rect pick = { rx, body.y, rw, picker_h };
        if (a->selected >= 0 && demo_color_picker(ui, "picker", pick, &a->hsv)) {
            uint32_t* c = color_ref(&a->theme, a->selected);
            *c = (*c & 0xFF000000u) | (demo_hsv_to_rgb(a->hsv.h, a->hsv.s, a->hsv.v) & 0x00FFFFFFu);
            GWUI_SetTheme(ui, &a->theme); // the next pass draws everything with it
        }
        if (a->selected < 0)
            GWUI_DrawText(ui, pick, "Select a color in the list.", NULL, t->text_dim, GWUI_ALIGN_CENTER);
        preview(ui, a, (GWUI_Rect){ rx, body.y + picker_h + gap, rw, body.h - picker_h - gap - footer });

        // Footer row (the root container's layout starts below the list).
        GWUI_Space(ui, body.h - footer + t->spacing);
        int widths[3] = { 160, 160, 0 };
        GWUI_Row(ui, 3, widths, 0);
        if (GWUI_Button(ui, "Reset to default")) {
            a->theme = GWUI_DefaultTheme();
            GWUI_SetTheme(ui, &a->theme);
            if (a->selected >= 0) select_color(a, a->selected);
            GWUI_RequestFrame(ui);
        }
        if (GWUI_Button(ui, "Print theme")) {
            for (int i = 0; i < NCOLORS; i++)
                printf("t.%s = 0x%08X;\n", COLORS[i].name, (unsigned)*color_ref(&a->theme, i));
            fflush(stdout);
        }
    } while (GWUI_End(ui));
    GW_Present(GWUI_GetWindow(ui));
}

int main(void) {
    GW_Window* win = GW_CreateWindow("Theme Editor (gw_ui)", 860, 560);
    if (!win) return 1;
    GW_Font* font = demo_load_font(15.0f);
    GW_Font* small = demo_load_font(12.0f);
    GWUI* ui = font ? GWUI_Create(win, font, small) : NULL;
    if (!ui) {
        fprintf(stderr, "luigi_theme_demo: no font (set NUI_FONT to a .ttf file)\n");
        GW_DestroyWindow(win);
        return 1;
    }
    GW_SetMinWindowSize(win, 760, 520);

    App a;
    memset(&a, 0, sizeof(a));
    a.theme = GWUI_DefaultTheme();
    a.toggle = 1;
    select_color(&a, 6); // accent

    GW_ShowWindow(win, 1);
    GW_SetTimer(win, TIMER_CARET, 530);
    frame(ui, &a);

    GW_Event ev;
    int running = 1;
    while (running && GW_WaitEvent(&ev)) {
        GWUI_HandleEvent(ui, &ev);
        if (ev.type == GW_EVENT_QUIT) { running = 0; continue; }
        if (ev.type == GW_EVENT_TIMER && !GWUI_TextFocused(ui)) continue;
        frame(ui, &a);
    }
    GW_KillTimer(win, TIMER_CARET);
    GWUI_Destroy(ui);
    GW_FreeFont(font);
    if (small) GW_FreeFont(small);
    GW_DestroyWindow(win);
    return 0;
}
