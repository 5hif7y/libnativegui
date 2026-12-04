#ifndef NUI_UI_H
#define NUI_UI_H

/* nui_ui: immediate-mode widgets and their theme, drawn with nui_gfx into a
 * nui_wsi window (from feat/portmaster-ui, where its prefix was GWUI_).
 *
 * The program keeps its own state; every frame it calls the widget
 * functions, which draw and return whether they were used:
 *
 *     NuiEvent ev;
 *     while (nui_evt_wait(&ev)) {
 *         nui_ui_handle_event(ui, &ev);           // feed every event
 *         if (ev.type == NUI_EVT_TYPE_QUIT) break;
 *         do {
 *             nui_ui_begin(ui);
 *             if (nui_ui_button(ui, "Save")) save();
 *             nui_ui_toggle(ui, "Enabled", &enabled);
 *         } while (nui_ui_end(ui));               // 1 = draw once more (state changed)
 *         nui_wsi_present(win);
 *     }
 *
 * Text is UTF-8. A label "Text##key" shows "Text" and uses the whole string
 * as identity, so equal labels can coexist; nui_ui_push_id / nui_ui_pop_id
 * scope identities (e.g. per list row). Colors are 0xAARRGGBB.
 *
 * Layout: each container (the window, a panel, a scroll area) places items
 * in rows. nui_ui_row(ui, n, widths, height) sets the columns of the next
 * rows; a width > 0 is pixels, 0 shares the remaining width equally. Without
 * a nui_ui_row, items are one per line, full width, theme row height.
 */

#include "nui.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { int x, y, w, h; } NuiUiRect;
typedef uint32_t NuiUiId;
typedef struct NuiUiContext NuiUiContext;

typedef struct {
    uint32_t bg;          // window background
    uint32_t panel;       // panels / cards
    uint32_t panel_alt;   // alternate rows, inputs
    uint32_t border;
    uint32_t text;
    uint32_t text_dim;
    uint32_t accent;      // primary buttons, toggles on, focus
    uint32_t accent_text;
    uint32_t hover;       // overlay on hovered items
    uint32_t pressed;     // overlay on pressed items
    uint32_t selection;   // selected rows / text selection
    uint32_t danger;
    uint32_t success;
    uint32_t warning;
    uint32_t scrollbar;
    int radius;
    int padding;          // inside containers and widgets
    int spacing;          // between items
    int row_height;
    int scrollbar_width;
} NuiUiTheme;

NuiUiTheme nui_ui_default_theme(void);   // dark

// small_font may be NULL (then regular is used for small text).
NuiUiContext* nui_ui_create(NuiWindow* win, NuiFont* regular, NuiFont* small_font);
void  nui_ui_destroy(NuiUiContext* ui);
void  nui_ui_set_theme(NuiUiContext* ui, const NuiUiTheme* theme);
const NuiUiTheme* nui_ui_get_theme(NuiUiContext* ui);
NuiWindow* nui_ui_get_window(NuiUiContext* ui);

// Feeds one event (input, resize, focus). Call it for every event.
void nui_ui_handle_event(NuiUiContext* ui, const NuiEvent* ev);

// Frame. nui_ui_end returns 1 if the frame changed state that only shows on
// the next frame (a click opened a popup, a text field got focus...): run
// the frame again before presenting. It also keeps the cursor shape.
void nui_ui_begin(NuiUiContext* ui);
int  nui_ui_end(NuiUiContext* ui);
// Ask for one more frame (e.g. the program changed its own data).
void nui_ui_request_frame(NuiUiContext* ui);
// True while a text field is focused (caret blinking: the program may run a
// timer, nui_wsi_set_timer, and redraw).
int  nui_ui_text_focused(NuiUiContext* ui);
// True if the last left-button press was a double click: check it when a
// widget reports a click (clicks fire on release) to tell "open" from "select".
int  nui_ui_last_click_was_double(NuiUiContext* ui);
// Focuses the text field id (same ID scope as its nui_ui_text_input), caret at
// the end: call it in the frame, before that field.
void nui_ui_focus_text(NuiUiContext* ui, const char* id);

// Identity scopes.
void nui_ui_push_id(NuiUiContext* ui, const char* str);
void nui_ui_push_id_int(NuiUiContext* ui, int n);
void nui_ui_pop_id(NuiUiContext* ui);
NuiUiId nui_ui_get_id(NuiUiContext* ui, const char* str);

// Layout.
void nui_ui_row(NuiUiContext* ui, int count, const int* widths, int height);
NuiUiRect nui_ui_next_rect(NuiUiContext* ui);          // the next cell, for custom drawing
NuiUiRect nui_ui_content_rect(NuiUiContext* ui);       // the current container's content area
void nui_ui_space(NuiUiContext* ui, int height);      // vertical gap, ends the current row
void nui_ui_separator(NuiUiContext* ui);

// Containers. Panels draw a background card (color 0 = none) and clip their
// content; scroll areas also scroll it (wheel, scrollbar drag).
void nui_ui_begin_panel(NuiUiContext* ui, NuiUiRect r, uint32_t color);
void nui_ui_end_panel(NuiUiContext* ui);
void nui_ui_begin_scroll(NuiUiContext* ui, const char* id, NuiUiRect r);
void nui_ui_end_scroll(NuiUiContext* ui);
// Scroll position of a scroll area, in pixels (set it to jump).
int  nui_ui_get_scroll(NuiUiContext* ui, const char* id);
void nui_ui_set_scroll(NuiUiContext* ui, const char* id, int y);

// Text.
#define NUI_UI_ALIGN_LEFT   0
#define NUI_UI_ALIGN_CENTER 1
#define NUI_UI_ALIGN_RIGHT  2
void nui_ui_label(NuiUiContext* ui, const char* text);
void nui_ui_label_dim(NuiUiContext* ui, const char* text);
void nui_ui_label_ex(NuiUiContext* ui, const char* text, NuiFont* font, uint32_t color, int align);
// Draws text in r (vertically centered, clipped to r). font NULL = regular.
void nui_ui_draw_text(NuiUiContext* ui, NuiUiRect r, const char* text, NuiFont* font, uint32_t color, int align);
int  nui_ui_text_width(NuiUiContext* ui, const char* text, NuiFont* font);
// Word-wrapped text: lines break at spaces (and at "\n"); a word wider than
// the width is cut by characters. MeasureWrapped returns the height the text
// takes at that width; DrawTextWrapped draws it from the top of r (clipped to
// r); Paragraph is a full-width wrapped block in the current container (it
// ends the current row and takes as much height as the text needs).
int  nui_ui_measure_wrapped(NuiUiContext* ui, const char* text, NuiFont* font, int width);
void nui_ui_draw_text_wrapped(NuiUiContext* ui, NuiUiRect r, const char* text, NuiFont* font, uint32_t color);
int  nui_ui_paragraph(NuiUiContext* ui, const char* text, NuiFont* font, uint32_t color);

// Widgets. They return 1 when used this frame.
#define NUI_UI_BUTTON_NORMAL  0
#define NUI_UI_BUTTON_PRIMARY 1
#define NUI_UI_BUTTON_DANGER  2
#define NUI_UI_BUTTON_FLAT    3
int nui_ui_button(NuiUiContext* ui, const char* label);
int nui_ui_button_ex(NuiUiContext* ui, const char* label, int style, NuiImage* icon);
int nui_ui_toggle(NuiUiContext* ui, const char* label, int* value);     // switch, label on the left
int nui_ui_checkbox(NuiUiContext* ui, const char* label, int* value);
// Single-line text field editing buf (NUL-terminated, capacity cap bytes).
#define NUI_UI_TEXT_CHANGED   1
#define NUI_UI_TEXT_SUBMITTED 2   // Enter pressed
int nui_ui_text_input(NuiUiContext* ui, const char* id, char* buf, int cap, const char* placeholder);
// Drop-down list; returns 1 when *selected changed.
int nui_ui_select(NuiUiContext* ui, const char* id, const char** items, int count, int* selected);
// Row of tabs; returns 1 when *active changed.
int nui_ui_tabs(NuiUiContext* ui, const char** labels, int count, int* active);
// Full-width clickable row (lists); returns 1 when clicked.
int nui_ui_selectable(NuiUiContext* ui, const char* label, int selected);
// Icon in the next cell, tinted (tint 0 = draw the image as is).
void nui_ui_icon(NuiUiContext* ui, NuiImage* img, int size, uint32_t tint);
// Small colored badge ("Allowed", "Blocked"...).
void nui_ui_badge(NuiUiContext* ui, const char* text, uint32_t color);
// Horizontal progress bar (0..1).
void nui_ui_progress(NuiUiContext* ui, float value, uint32_t color);

// Interaction on an arbitrary rect (custom widgets): 1 if clicked; hovered
// and held (may be NULL) report the state.
int nui_ui_interact(NuiUiContext* ui, NuiUiId id, NuiUiRect r, int* hovered, int* held);
// Mouse position and whether r contains it (and is not covered by a popup).
void nui_ui_mouse_pos(NuiUiContext* ui, int* x, int* y);
int  nui_ui_mouse_over(NuiUiContext* ui, NuiUiRect r);

#ifdef __cplusplus
}
#endif

#endif // NUI_UI_H
