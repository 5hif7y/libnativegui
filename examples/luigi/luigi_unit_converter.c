// luigi_unit_converter: luigi's unit_converter_example.c on gw_ui
// (GWUI_*). Pick a category and the "from" / "to" units, type a value.
//
// Inspired by nakst/luigi (https://github.com/nakst/luigi), MIT or public
// domain (Unlicense); see README.md. The unit table (ratio + bias) follows
// luigi's example; the UI is gw_ui panels, selectable rows and a text field.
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
static int table(GWUI* ui, GWUI_Rect r, const char* title, const char** items, int count, int* sel) {
    const GWUI_Theme* t = GWUI_GetTheme(ui);
    int changed = 0;
    GWUI_BeginPanel(ui, r, t->panel);
    GWUI_LabelEx(ui, title, NULL, t->text_dim, GWUI_ALIGN_LEFT);
    GWUI_Separator(ui);
    GWUI_PushID(ui, title); // "From" and "To" show the same labels
    for (int i = 0; i < count; i++) {
        if (GWUI_Selectable(ui, items[i], *sel == i) && *sel != i) { *sel = i; changed = 1; }
    }
    GWUI_PopID(ui);
    GWUI_EndPanel(ui);
    return changed;
}

static void frame(GWUI* ui, App* a) {
    const GWUI_Theme* t = GWUI_GetTheme(ui);
    const char* cat_names[NCAT];
    for (int i = 0; i < NCAT; i++) cat_names[i] = CATEGORIES[i].name;
    do {
        GWUI_Begin(ui);
        GWUI_Rect body = GWUI_ContentRect(ui);
        int table_h = body.h - t->row_height - t->spacing;
        GWUI_Row(ui, 3, NULL, table_h);
        if (table(ui, GWUI_NextRect(ui), "Category", cat_names, NCAT, &a->category)) {
            a->from = a->to = -1;
            GWUI_RequestFrame(ui);
        }
        const char* units[MAX_UNITS];
        int nunits = a->category >= 0 ? CATEGORIES[a->category].count : 0;
        for (int i = 0; i < nunits; i++) units[i] = CATEGORIES[a->category].units[i].name;
        table(ui, GWUI_NextRect(ui), "From", units, nunits, &a->from);
        table(ui, GWUI_NextRect(ui), "To", units, nunits, &a->to);

        int widths[3] = { 180, 40, 0 };
        GWUI_Row(ui, 3, widths, 0);
        if (a->focus_input) { GWUI_FocusText(ui, "input"); a->focus_input = 0; }
        GWUI_TextInput(ui, "input", a->input, (int)sizeof(a->input), "Value");
        GWUI_LabelEx(ui, "-->", NULL, t->text_dim, GWUI_ALIGN_CENTER);
        char out[128];
        convert(a, out, (int)sizeof(out));
        GWUI_Label(ui, out);
    } while (GWUI_End(ui));
    GW_Present(GWUI_GetWindow(ui));
}

int main(void) {
    GW_Window* win = GW_CreateWindow("Converter (gw_ui)", 560, 320);
    if (!win) return 1;
    GW_Font* font = demo_load_font(15.0f);
    GWUI* ui = font ? GWUI_Create(win, font, NULL) : NULL;
    if (!ui) {
        fprintf(stderr, "luigi_unit_converter: no font (set NUI_FONT to a .ttf file)\n");
        GW_DestroyWindow(win);
        return 1;
    }
    GW_SetMinWindowSize(win, 480, 300);

    App a;
    memset(&a, 0, sizeof(a));
    a.category = a.from = a.to = -1;
    a.focus_input = 1;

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
    GW_DestroyWindow(win);
    return 0;
}
