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
#include "nui_gapbuf.h"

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
// Other fonts from now on (small_font may be NULL, as in nui_ui_create). The
// program owns them, and the old ones, which it can free after this.
void nui_ui_set_fonts(NuiUiContext* ui, NuiFont* regular, NuiFont* small_font);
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
// Requests that [y, y + h) be scrolled into view on the scroll area / table id
// once its current content height is known (safe even right after growth).
void nui_ui_scroll_into_view(NuiUiContext* ui, const char* id, int y, int h);

// 2D scrollable viewport (H+V scrollbars, wheel + Shift/H-wheel). Clips to
// the visible viewport (written to *viewport if non-NULL) and clamps scroll_x/y.
void nui_ui_begin_scroll_2d(NuiUiContext* ui, const char* id, NuiUiRect r,
                            int content_w, int content_h, int* scroll_x, int* scroll_y,
                            NuiUiRect* viewport);
void nui_ui_end_scroll_2d(NuiUiContext* ui);

// True if keycode was pressed this frame with at least mod_mask modifiers held
// (and no text input currently owns keyboard focus unless ignored by caller).
int  nui_ui_key_pressed(NuiUiContext* ui, int keycode, int mod_mask);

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
// Horizontal progress bar (0..1), and pulsing indeterminate variant (phase in [0, 1)).
void nui_ui_progress(NuiUiContext* ui, float value, uint32_t color);
void nui_ui_progress_indeterminate(NuiUiContext* ui, float phase, uint32_t color);

// Disabled scope: while depth > 0, interactive widgets ignore input and dim.
void nui_ui_begin_disabled(NuiUiContext* ui, int disabled);
void nui_ui_end_disabled(NuiUiContext* ui);

// Integer spinbox with -/+ buttons, wheel, and direct text editing.
// Returns 1 when *value changed.
int nui_ui_spinbox(NuiUiContext* ui, const char* id, int* value, int min_val, int max_val, int step);

// Deferred tooltip shown when the pointer is over r (rendered on top in
// nui_ui_end). Several lines with '\n'; long ones are wrapped at spaces.
void nui_ui_tooltip(NuiUiContext* ui, NuiUiRect r, const char* text);

// Menubar and rich dropdown menus (checked, radio, disabled, shortcut hint).
#define NUI_UI_MENU_SEPARATOR (1 << 0)
#define NUI_UI_MENU_DISABLED  (1 << 1)
#define NUI_UI_MENU_CHECKED   (1 << 2)
#define NUI_UI_MENU_RADIO     (1 << 3)
typedef struct {
    const char* label;
    const char* shortcut; // optional right-aligned hint, e.g. "Ctrl+S"
    int id;               // returned (> 0) when chosen
    int flags;            // NUI_UI_MENU_*
} NuiUiMenuItem;
void nui_ui_begin_menubar(NuiUiContext* ui, NuiUiRect r);
int  nui_ui_menu_ex(NuiUiContext* ui, const char* label, const NuiUiMenuItem* items, int count);
void nui_ui_end_menubar(NuiUiContext* ui);
// Context menu: opens at the pointer in the frame `open` is 1, usually
//     nui_ui_right_clicked(ui, rect_of_the_view)
// (call it with the right click before the program changes what is selected,
// or after: only the pointer counts). Call it every frame, with the items
// while it is open; returns the id chosen, 0 if none. As every popup, it
// closes with Esc or a press outside it and takes Up, Down and Enter.
int  nui_ui_context_menu(NuiUiContext* ui, const char* id, int open, const NuiUiMenuItem* items, int count);
int  nui_ui_popup_open(NuiUiContext* ui); // 1 while any popup is open

// Interaction on an arbitrary rect (custom widgets): 1 if clicked; hovered
// and held (may be NULL) report the state.
int nui_ui_interact(NuiUiContext* ui, NuiUiId id, NuiUiRect r, int* hovered, int* held);
// Mouse position and whether r contains it (and is not covered by a popup).
void nui_ui_mouse_pos(NuiUiContext* ui, int* x, int* y);
int  nui_ui_mouse_over(NuiUiContext* ui, NuiUiRect r);

/* ---- Extensions (feature/ui-widgets) ---------------------------------------
 * Ported from FTIRdex (gui_render.c / main.c), native-notes (gap buffer)
 * and the backport design docs, rebuilt on the NuiUiContext model above. */
// Rect helpers. RectContains is the plain hit test (x in [r.x, r.x + r.w));
// FitRect is the largest rect of aspect w:h centered in r (letterbox).
int       nui_ui_rect_contains(NuiUiRect r, int x, int y);
NuiUiRect nui_ui_fit_rect(NuiUiRect r, int w, int h);

// Theme as process-wide state. nui_ui_set_global_theme sets the theme every
// NuiUiContext starts with (nui_ui_create; also the built-in X11 dialogs) and applies
// it to every live NuiUiContext, asking their windows to redraw (NULL = back to
// nui_ui_default_theme). nui_ui_set_theme still overrides it for one NuiUiContext.
NuiUiTheme nui_ui_light_theme(void);
void       nui_ui_set_global_theme(const NuiUiTheme* theme);
NuiUiTheme nui_ui_get_global_theme(void);

// Images. DrawImageFit draws img as large as fits in r keeping its aspect
// ratio, scaled by zoom (1 = fit) around r's center and clipped to r.
// WheelZoom: while the pointer is over r, the wheel multiplies *zoom by 1.1
// per notch, clamped to [min_zoom, max_zoom]; returns 1 if it changed.
void nui_ui_draw_image_fit(NuiUiContext* ui, NuiUiRect r, NuiImage* img, float zoom);
int  nui_ui_wheel_zoom(NuiUiContext* ui, NuiUiRect r, float* zoom, float min_zoom, float max_zoom);

// Splitter: divides r into two panes with a draggable bar. *pos is the
// size of the first pane in pixels (left or top), clamped so the panes keep
// min_a and min_b. a and b (may be NULL) get the panes. Returns 1 when *pos
// changed (dragged, or clamped after r shrank).
#define NUI_UI_SPLIT_LEFT_RIGHT 0
#define NUI_UI_SPLIT_TOP_BOTTOM 1
int nui_ui_splitter(NuiUiContext* ui, const char* id, NuiUiRect r, int dir, int* pos,
                  int min_a, int min_b, NuiUiRect* a, NuiUiRect* b);

// Stand-alone scrollbar in r (vertical if vertical != 0) for content px
// of which view px are visible; *offset is the scroll position. Drag the
// thumb, or press on the track to move a page. Returns 1 when *offset
// changed. Draws nothing when everything is visible.
int nui_ui_scrollbar(NuiUiContext* ui, const char* id, NuiUiRect r, int vertical, int content, int view, int* offset);

// Drop-down menus (same popup as nui_ui_select). MenuButton is a button that
// opens a list of actions: it returns the index chosen this frame, else -1;
// an empty item "" is a separator. MultiSelect is a drop-down list with a
// checkbox per item that stays open while items are toggled (checked[i] is
// 0/1); it returns 1 when a flag changed.
int nui_ui_menu_button(NuiUiContext* ui, const char* label, const char** items, int count);
int nui_ui_multi_select(NuiUiContext* ui, const char* id, const char** items, int count, int* checked);

// Modal view: a w x h card (clamped to the window) centered over the
// dimmed window, with a title bar. Call it last in the frame (it draws on
// top); while it is open, widgets outside it get no mouse input. Returns 1
// if it is open: then lay out its content and call nui_ui_end_modal. With
// open != NULL it has a close button and also closes on Esc or a click
// outside it (*open = 0); with open == NULL only the program closes it.
int  nui_ui_begin_modal(NuiUiContext* ui, const char* title, int w, int h, int* open);
void nui_ui_end_modal(NuiUiContext* ui);

// Table view: header, zebra rows, vertical scrolling (wheel, scrollbar) and
// horizontal scrolling when the columns are wider than r. Only the visible
// rows [*first, *end) are drawn by the program:
//
//     nui_ui_begin_table(ui, "peaks", r, cols, 3, nrows, 0, &first, &end);
//     for (int i = first; i < end; i++) {
//         nui_ui_push_id_int(ui, i);
//         if (nui_ui_table_row(ui, i, i == sel)) sel = i;   // click selects
//         nui_ui_table_text(ui, 0, rows[i].name, 0);       // a text cell...
//         nui_ui_checkbox(ui, "##on", &rows[i].on);        // ...or a widget
//         nui_ui_pop_id(ui);                               // in column 1
//     }
//     nui_ui_end_table(ui);
//
// After nui_ui_table_row the layout cells are the row's columns, in order
// (nui_ui_table_text on the next one moves past it). A
// column of width 0 shares the free width; columns with a fixed width can
// be resized by dragging their header's right edge (cols[i].width changes).
// row_height 0 = theme row height. The scroll position is nui_ui_get_scroll /
// nui_ui_set_scroll with the table's id. Tables do not nest.
typedef struct {
    const char* title;
    int width;
    int align;            // NUI_UI_ALIGN_*
} NuiUiColumn;
void nui_ui_begin_table(NuiUiContext* ui, const char* id, NuiUiRect r, NuiUiColumn* cols, int ncols,
                     int nrows, int row_height, int* first, int* end);
// Starts a row: draws its background (selected / hover / zebra) and sets the
// layout to its cells. Returns 1 when the row was clicked outside any widget
// in it (nui_ui_last_click_was_double tells a double click).
int  nui_ui_table_row(NuiUiContext* ui, int row, int selected);
NuiUiRect nui_ui_table_cell(NuiUiContext* ui, int col);
// Text in a cell of the current row, aligned as its column; color 0 = theme text.
void nui_ui_table_text(NuiUiContext* ui, int col, const char* text, uint32_t color);
// Returns the column index whose header was clicked this frame, or -1.
int  nui_ui_table_header_clicked(NuiUiContext* ui);
void nui_ui_end_table(NuiUiContext* ui);

// Multi-line text editor in the next cell (set its height with nui_ui_row)
// editing buf (UTF-8; the program owns it). Click / drag / Shift+click to
// select, arrows, Home/End (Ctrl: whole text), PageUp/PageDown, Ctrl+A/C/X/V,
// Enter, Tab (4 spaces), wheel and scrollbar. No word wrap: long lines
// scroll horizontally with the caret. Returns NUI_UI_TEXT_CHANGED when edited.
int nui_ui_text_area(NuiUiContext* ui, const char* id, NuiGapBuf* buf);
// The same with its own font, and a selection made by the program this frame:
// it gets the keyboard and the caret is scrolled into view.
typedef struct {
    NuiFont* font;          // NULL = regular font
    int select;             // non-zero = select bytes [select_from, select_to)
    size_t select_from, select_to;
} NuiUiTextAreaOpts;
int nui_ui_text_area_ex(NuiUiContext* ui, const char* id, NuiGapBuf* buf, const NuiUiTextAreaOpts* opts);

// 1 if the middle button went down over r this frame (custom widgets).
int nui_ui_middle_clicked(NuiUiContext* ui, NuiUiRect r);
// The same for the right button (context menus).
int nui_ui_right_clicked(NuiUiContext* ui, NuiUiRect r);

// A strip of document tabs: close button (or middle click), drag to reorder,
// double click to pin, the wheel scrolls it when they do not fit. The
// application owns the list and applies what *out reports.
#define NUI_UI_TAB_PINNED (1 << 0) // shown with a dot
typedef struct {
    unsigned id;          // unique, kept when the tab moves
    const char* title;
    const char* tooltip;  // or NULL
    int flags;            // NUI_UI_TAB_*
} NuiUiDocumentTab;
typedef struct {          // indices, -1 = nothing
    int select;
    int close;
    int toggle_pin;
    int move_from, move_to; // swap these two neighbours
} NuiUiDocumentTabsResult;
void nui_ui_document_tabs(NuiUiContext* ui, const char* id, NuiUiRect r,
                          const NuiUiDocumentTab* tabs, int count, int active, NuiUiDocumentTabsResult* out);

// Virtualized read-only code viewer with per-line colored spans, line numbers,
// synchronized custom left gutter, line highlight, selection, and Ctrl+C copy.
typedef struct {
    int start;       // byte offset in line text
    int len;         // byte length
    uint32_t color;  // 0xAARRGGBB (0 = theme text)
} NuiUiCodeSpan;

typedef struct {
    const char* text;             // UTF-8 line (without trailing \n)
    const NuiUiCodeSpan* spans;   // optional sorted non-overlapping color runs
    int span_count;
} NuiUiCodeLine;

typedef int  (*NuiUiCodeGetLineFn)(int line_index, NuiUiCodeLine* out, void* user_data);
typedef void (*NuiUiCodeGutterFn)(NuiUiContext* ui, int line_index, NuiUiRect gutter_rect, void* user_data);

// Background marks of a line (search matches, references...), drawn under
// the text. Writes up to max marks and returns how many.
typedef struct {
    int start, len;  // bytes
    uint32_t color;  // 0xAARRGGBB, blended
} NuiUiCodeMark;
typedef int (*NuiUiCodeMarksFn)(int line_index, NuiUiCodeMark* out, int max, void* user_data);
// Hyperlinks: 1 if the char at byte col of the line belongs to a link, whose
// bytes go to *start / *len. Asked only for what is under the pointer.
typedef int (*NuiUiCodeLinkFn)(int line_index, int col, int* start, int* len, void* user_data);

// What the view reports each frame (NuiUiCodeViewOpts.state).
typedef struct {
    NuiUiRect text;             // the visible text area (without gutter and line numbers)
    int origin_x, origin_y;     // where line 0, column 0 is, scrolled
    int line_height;
    int focused;                // it has the keyboard focus
    int hover_line, hover_col;  // char under the pointer (0-based line, byte), -1 = none
    int link_line, link_col;    // link clicked this frame; link_line = -1 if none
} NuiUiCodeViewState;

// NuiUiCodeViewOpts.flags
#define NUI_UI_CODE_FLAT   (1 << 0) // fills its rect: no border, separators or rounding
#define NUI_UI_CODE_CARET  (1 << 1) // caret at the selection's end, moved with the keyboard
                                    // (Shift extends); the line numbers select lines
// NuiUiCodeViewOpts.reveal_caret
#define NUI_UI_CODE_REVEAL_NEAR   1 // scroll as little as possible
#define NUI_UI_CODE_REVEAL_CENTER 2 // if it is out of view, bring it a third down

typedef struct {
    NuiFont* font;                // NULL = regular font
    int show_line_numbers;        // non-zero = draw 1-based line number column
    int gutter_width;             // custom left gutter width in px (0 = none)
    NuiUiCodeGutterFn gutter_fn;  // called for each visible line
    void* gutter_user;
    int highlight_line;           // 0-based line to highlight (-1 = none)
    int scroll_to_line;           // 0-based line to scroll into view this frame (-1 = none)
    int* scroll_x;                // optional caller-owned horizontal scroll px
    int* scroll_y;                // optional caller-owned vertical scroll px
    int* sel_start_line;          // optional selection anchor (0-based line / byte col)
    int* sel_start_col;
    int* sel_end_line;            // optional selection caret (0-based line / byte col)
    int* sel_end_col;
    // The rest may stay zero.
    int flags;                    // NUI_UI_CODE_*
    uint32_t background;          // 0 = theme panel
    int line_spacing;             // extra px per line
    unsigned document;            // changes with the text: scrolls to the top, forgets the width
    int reveal_caret;             // scroll sel_end into view this frame (NUI_UI_CODE_REVEAL_*)
    int* sel_block;               // block selection (Alt+drag, Alt+Shift+arrows) allowed;
                                  // while 1 the columns are cells (digit widths), not bytes
    NuiUiCodeMarksFn marks_fn;
    NuiUiCodeLinkFn link_fn;
    // The number shown for a line (0 = none), for views whose lines are not
    // those of the document (folded or wrapped text); line_number_max sizes
    // the column (0 = the number of lines). NULL: 1, 2, 3...
    int (*line_number_fn)(int line_index, void* user_data);
    int line_number_max;
    NuiUiCodeViewState* state;
} NuiUiCodeViewOpts;

// Renders a virtualized code view inside r. Returns clicked 0-based line index, or -1.
// Click and drag select, Shift+click extends, a double click takes the word;
// a drag past an edge scrolls. Ctrl+C copies, Ctrl+A selects all.
// nui_ui_focus_text(ui, id) gives it the keyboard.
int nui_ui_code_view(NuiUiContext* ui, const char* id, NuiUiRect r,
                     int line_count, NuiUiCodeGetLineFn get_line, void* user_data,
                     const NuiUiCodeViewOpts* opts);

// Hexadecimal view of up to 2 GB of bytes, which the application keeps:
// offsets, digits in groups and text, one row per `columns` bytes. Digits
// typed in the first column, and characters in the text one, overwrite.
typedef struct {
    int64_t caret, anchor;  // offsets of bytes; both are part of the selection
    int selecting;          // 0: only a caret
    int low;                // the caret is on the second digit
    int in_text;            // it is in the text column
    int scroll;             // px
} NuiUiHexState;

typedef size_t (*NuiUiHexReadFn)(int64_t offset, uint8_t* out, size_t count, void* user_data);
typedef void (*NuiUiHexWriteFn)(int64_t offset, uint8_t value, void* user_data);
// Colors of a byte, 0xAARRGGBB; 0 = the usual one.
typedef void (*NuiUiHexColorFn)(int64_t offset, uint32_t* text, uint32_t* back, void* user_data);

typedef struct {
    NuiFont* font;             // NULL = regular font
    int columns;               // bytes per row (0 = 16)
    int group;                 // digits of this many bytes go together (0 = 1)
    int lower_case;            // digits
    uint32_t background;       // 0 = theme panel
    int flat;                  // fills its rect: no border
    int reveal;                // scroll the caret into view this frame
    NuiUiHexWriteFn write_fn;  // NULL = read-only
    NuiUiHexColorFn color_fn;
    int64_t* hover;            // the byte under the pointer, or -1
} NuiUiHexViewOpts;

#define NUI_UI_HEX_MOVED   (1 << 0) // caret or selection
#define NUI_UI_HEX_CHANGED (1 << 1) // bytes were written
#define NUI_UI_HEX_FOCUSED (1 << 2) // it has the keyboard (every frame)
int nui_ui_hex_view(NuiUiContext* ui, const char* id, NuiUiRect r, int64_t size, NuiUiHexReadFn read,
                    void* user_data, NuiUiHexState* state, const NuiUiHexViewOpts* opts);

#ifdef __cplusplus
}
#endif

#endif // NUI_UI_H
