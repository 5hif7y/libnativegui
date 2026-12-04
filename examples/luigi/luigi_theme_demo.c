// luigi_theme_demo: luigi's theme editor (the "Theme Editor" window of
// luigi_example.c) on nui_ui (GWUI_*). Pick a color of the NuiUiTheme in the
// list, change it with the color picker, and the preview (in fact the whole
// window) follows. A color's alpha byte is kept.
//
// Inspired by nakst/luigi (https://github.com/nakst/luigi), MIT or public
// domain (Unlicense); see README.md. Rewritten on nui_ui: only the color
// picker is custom (luigi_common.h).
#include <stddef.h>
#include <string.h>
#include "luigi_common.h"

#define TIMER_CARET 1

typedef struct { const char* name; size_t offset; } ThemeColor;
#define TC(field) { #field, offsetof(NuiUiTheme, field) }
static const ThemeColor COLORS[] = {
    TC(bg), TC(panel), TC(panel_alt), TC(border), TC(text), TC(text_dim),
    TC(accent), TC(accent_text), TC(hover), TC(pressed), TC(selection),
    TC(danger), TC(success), TC(warning), TC(scrollbar),
};
#define NCOLORS ((int)(sizeof(COLORS) / sizeof(COLORS[0])))

typedef struct {
    NuiUiTheme theme;     // the edited theme (applied with nui_ui_set_theme)
    int selected;         // index in COLORS, -1 = none
    DemoHSV hsv;
    // preview widgets' state
    int toggle, check, select, tab;
    char text[64];
} App;

static uint32_t* color_ref(NuiUiTheme* t, int i) { return (uint32_t*)((char*)t + COLORS[i].offset); }

static void select_color(App* a, int i) {
    a->selected = i;
    demo_rgb_to_hsv(*color_ref(&a->theme, i), &a->hsv.h, &a->hsv.s, &a->hsv.v);
}

static void color_list(NuiUiContext* ui, App* a, NuiUiRect r) {
    const NuiUiTheme* t = nui_ui_get_theme(ui);
    NuiWindow* win = nui_ui_get_window(ui);
    nui_gfx_fill_round_rect(win, r.x, r.y, r.w, r.h, t->radius, t->panel);
    nui_ui_begin_scroll(ui, "colors", r);
    int widths[3] = { 24, 0, 92 };
    nui_ui_row(ui, 3, widths, 26);
    for (int i = 0; i < NCOLORS; i++) {
        uint32_t c = *color_ref(&a->theme, i);
        NuiUiRect sw = nui_ui_next_rect(ui);
        nui_gfx_fill_round_rect(win, sw.x + 2, sw.y + 4, sw.w - 4, sw.h - 8, 4, c | 0xFF000000u);
        nui_gfx_draw_round_rect(win, sw.x + 2, sw.y + 4, sw.w - 4, sw.h - 8, 4, 1, t->border);
        if (nui_ui_selectable(ui, COLORS[i].name, a->selected == i)) { select_color(a, i); nui_ui_request_frame(ui); }
        char hex[16];
        if ((c >> 24) == 0xFF) snprintf(hex, sizeof(hex), "#%06X", (unsigned)(c & 0xFFFFFF));
        else snprintf(hex, sizeof(hex), "#%08X", (unsigned)c);
        nui_ui_label_ex(ui, hex, NULL, t->text_dim, NUI_UI_ALIGN_RIGHT);
    }
    nui_ui_end_scroll(ui);
}

static void preview(NuiUiContext* ui, App* a, NuiUiRect r) {
    static const char* items[] = { "Allow", "Block", "Prompt" };
    static const char* tabs[] = { "Tab 1", "Middle Tab", "Tab 3" };
    const NuiUiTheme* t = nui_ui_get_theme(ui);
    nui_ui_begin_panel(ui, r, t->panel);
    nui_ui_tabs(ui, tabs, 3, &a->tab);
    nui_ui_row(ui, 3, NULL, 0);
    nui_ui_button(ui, "Button");
    nui_ui_button_ex(ui, "Primary", NUI_UI_BUTTON_PRIMARY, NULL);
    nui_ui_button_ex(ui, "Danger", NUI_UI_BUTTON_DANGER, NULL);
    nui_ui_row(ui, 2, NULL, 0);
    nui_ui_toggle(ui, "Toggle", &a->toggle);
    nui_ui_checkbox(ui, "Checkbox", &a->check);
    nui_ui_text_input(ui, "preview_text", a->text, (int)sizeof(a->text), "Text field");
    nui_ui_select(ui, "preview_select", items, 3, &a->select);
    nui_ui_row(ui, 3, NULL, 0);
    nui_ui_badge(ui, "Success", t->success);
    nui_ui_badge(ui, "Warning", t->warning);
    nui_ui_badge(ui, "Danger", t->danger);
    nui_ui_row(ui, 1, NULL, 0);
    nui_ui_progress(ui, 0.6f, 0);
    nui_ui_label_dim(ui, "Dim text, like hints and secondary values.");
    nui_ui_end_panel(ui);
}

static void frame(NuiUiContext* ui, App* a) {
    const NuiUiTheme* t = nui_ui_get_theme(ui);
    do {
        nui_ui_begin(ui);
        NuiUiRect body = nui_ui_content_rect(ui);
        int list_w = 300, gap = t->spacing * 2;
        int footer = t->row_height + t->spacing;
        color_list(ui, a, (NuiUiRect){ body.x, body.y, list_w, body.h - footer });

        // Right column: picker, preview.
        int rx = body.x + list_w + gap, rw = body.w - list_w - gap;
        int picker_h = 170;
        NuiUiRect pick = { rx, body.y, rw, picker_h };
        if (a->selected >= 0 && demo_color_picker(ui, "picker", pick, &a->hsv)) {
            uint32_t* c = color_ref(&a->theme, a->selected);
            *c = (*c & 0xFF000000u) | (demo_hsv_to_rgb(a->hsv.h, a->hsv.s, a->hsv.v) & 0x00FFFFFFu);
            nui_ui_set_theme(ui, &a->theme); // the next pass draws everything with it
        }
        if (a->selected < 0)
            nui_ui_draw_text(ui, pick, "Select a color in the list.", NULL, t->text_dim, NUI_UI_ALIGN_CENTER);
        preview(ui, a, (NuiUiRect){ rx, body.y + picker_h + gap, rw, body.h - picker_h - gap - footer });

        // Footer row (the root container's layout starts below the list).
        nui_ui_space(ui, body.h - footer + t->spacing);
        int widths[3] = { 160, 160, 0 };
        nui_ui_row(ui, 3, widths, 0);
        if (nui_ui_button(ui, "Reset to default")) {
            a->theme = nui_ui_default_theme();
            nui_ui_set_theme(ui, &a->theme);
            if (a->selected >= 0) select_color(a, a->selected);
            nui_ui_request_frame(ui);
        }
        if (nui_ui_button(ui, "Print theme")) {
            for (int i = 0; i < NCOLORS; i++)
                printf("t.%s = 0x%08X;\n", COLORS[i].name, (unsigned)*color_ref(&a->theme, i));
            fflush(stdout);
        }
    } while (nui_ui_end(ui));
    nui_wsi_present(nui_ui_get_window(ui));
}

int main(void) {
    NuiWindow* win = nui_wsi_create_window("Theme Editor (nui_ui)", 860, 560);
    if (!win) return 1;
    NuiFont* font = demo_load_font(15.0f);
    NuiFont* small = demo_load_font(12.0f);
    NuiUiContext* ui = font ? nui_ui_create(win, font, small) : NULL;
    if (!ui) {
        fprintf(stderr, "luigi_theme_demo: no font (set NUI_FONT to a .ttf file)\n");
        nui_wsi_destroy_window(win);
        return 1;
    }
    nui_wsi_set_min_window_size(win, 760, 520);

    App a;
    memset(&a, 0, sizeof(a));
    a.theme = nui_ui_default_theme();
    a.toggle = 1;
    select_color(&a, 6); // accent

    nui_wsi_show_window(win, 1);
    nui_wsi_set_timer(win, TIMER_CARET, 530);
    frame(ui, &a);

    NuiEvent ev;
    int running = 1;
    while (running && nui_evt_wait(&ev)) {
        nui_ui_handle_event(ui, &ev);
        if (ev.type == NUI_EVT_TYPE_QUIT) { running = 0; continue; }
        if (ev.type == NUI_EVT_TYPE_TIMER && !nui_ui_text_focused(ui)) continue;
        frame(ui, &a);
    }
    nui_wsi_kill_timer(win, TIMER_CARET);
    nui_ui_destroy(ui);
    nui_gfx_free_font(font);
    if (small) nui_gfx_free_font(small);
    nui_wsi_destroy_window(win);
    return 0;
}
