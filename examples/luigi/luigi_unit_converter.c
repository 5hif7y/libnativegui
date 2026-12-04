// luigi_unit_converter: luigi's unit_converter_example.c on nui_ui
// (GWUI_*). Pick a category and the "from" / "to" units, type a value.
//
// Inspired by nakst/luigi (https://github.com/nakst/luigi), MIT or public
// domain (Unlicense); see README.md. The unit table (ratio + bias) follows
// luigi's example; the UI is nui_ui panels, selectable rows and a text field.
#include <string.h>
#include "luigi_common.h"

#define TIMER_CARET 1
#define MAX_UNITS 8

typedef struct { const char* name; double ratio, bias; } Unit;
typedef struct { const char* name; Unit units[MAX_UNITS]; int count; } Category;

// value in the base unit = (value - bias) * ratio
static const Category CATEGORIES[] = {
    { "Length", {
        { "Millimeters (mm)", 0.001, 0.0 },
        { "Meters (m)", 1.0, 0.0 },
        { "Kilometers (km)", 1000.0, 0.0 },
        { "Yards", 0.9144, 0.0 },
    }, 4 },
    { "Temperature", {
        { "Celsius", 1.0, 0.0 },
        { "Fahrenheit", 5.0 / 9.0, 32.0 },
    }, 2 },
};
#define NCAT ((int)(sizeof(CATEGORIES) / sizeof(CATEGORIES[0])))

typedef struct {
    int category, from, to;   // -1 = none selected
    char input[64];
    int focus_input;          // focus the text field on the first frame
} App;

static void convert(const App* a, char* out, int cap) {
    if (a->category < 0 || a->from < 0 || a->to < 0) { snprintf(out, (size_t)cap, "Select units to convert."); return; }
    if (!a->input[0]) { snprintf(out, (size_t)cap, "Enter value to convert."); return; }
    char* end;
    double x = strtod(a->input, &end);
    if (end == a->input) { snprintf(out, (size_t)cap, "Not a number."); return; }
    const Unit* f = &CATEGORIES[a->category].units[a->from];
    const Unit* t = &CATEGORIES[a->category].units[a->to];
    snprintf(out, (size_t)cap, "%f %s", (x - f->bias) * f->ratio / t->ratio + t->bias, t->name);
}

// A one-column table: a panel with a header and selectable rows. Returns 1
// when *sel changed.
static int table(NuiUiContext* ui, NuiUiRect r, const char* title, const char** items, int count, int* sel) {
    const NuiUiTheme* t = nui_ui_get_theme(ui);
    int changed = 0;
    nui_ui_begin_panel(ui, r, t->panel);
    nui_ui_label_ex(ui, title, NULL, t->text_dim, NUI_UI_ALIGN_LEFT);
    nui_ui_separator(ui);
    nui_ui_push_id(ui, title); // "From" and "To" show the same labels
    for (int i = 0; i < count; i++) {
        if (nui_ui_selectable(ui, items[i], *sel == i) && *sel != i) { *sel = i; changed = 1; }
    }
    nui_ui_pop_id(ui);
    nui_ui_end_panel(ui);
    return changed;
}

static void frame(NuiUiContext* ui, App* a) {
    const NuiUiTheme* t = nui_ui_get_theme(ui);
    const char* cat_names[NCAT];
    for (int i = 0; i < NCAT; i++) cat_names[i] = CATEGORIES[i].name;
    do {
        nui_ui_begin(ui);
        NuiUiRect body = nui_ui_content_rect(ui);
        int table_h = body.h - t->row_height - t->spacing;
        nui_ui_row(ui, 3, NULL, table_h);
        if (table(ui, nui_ui_next_rect(ui), "Category", cat_names, NCAT, &a->category)) {
            a->from = a->to = -1;
            nui_ui_request_frame(ui);
        }
        const char* units[MAX_UNITS];
        int nunits = a->category >= 0 ? CATEGORIES[a->category].count : 0;
        for (int i = 0; i < nunits; i++) units[i] = CATEGORIES[a->category].units[i].name;
        table(ui, nui_ui_next_rect(ui), "From", units, nunits, &a->from);
        table(ui, nui_ui_next_rect(ui), "To", units, nunits, &a->to);

        int widths[3] = { 180, 40, 0 };
        nui_ui_row(ui, 3, widths, 0);
        if (a->focus_input) { nui_ui_focus_text(ui, "input"); a->focus_input = 0; }
        nui_ui_text_input(ui, "input", a->input, (int)sizeof(a->input), "Value");
        nui_ui_label_ex(ui, "-->", NULL, t->text_dim, NUI_UI_ALIGN_CENTER);
        char out[128];
        convert(a, out, (int)sizeof(out));
        nui_ui_label(ui, out);
    } while (nui_ui_end(ui));
    nui_wsi_present(nui_ui_get_window(ui));
}

int main(void) {
    NuiWindow* win = nui_wsi_create_window("Converter (nui_ui)", 560, 320);
    if (!win) return 1;
    NuiFont* font = demo_load_font(15.0f);
    NuiUiContext* ui = font ? nui_ui_create(win, font, NULL) : NULL;
    if (!ui) {
        fprintf(stderr, "luigi_unit_converter: no font (set NUI_FONT to a .ttf file)\n");
        nui_wsi_destroy_window(win);
        return 1;
    }
    nui_wsi_set_min_window_size(win, 480, 300);

    App a;
    memset(&a, 0, sizeof(a));
    a.category = a.from = a.to = -1;
    a.focus_input = 1;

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
    nui_wsi_destroy_window(win);
    return 0;
}
