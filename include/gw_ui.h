#ifndef GW_UI_H
#define GW_UI_H

/* gw_ui: immediate-mode widgets on top of LibGW (feat/portmaster-ui).
 *
 * The program keeps its own state; every frame it calls the widget
 * functions, which draw and return whether they were used:
 *
 *     GW_Event ev;
 *     while (GW_WaitEvent(&ev)) {
 *         GWUI_HandleEvent(ui, &ev);           // feed every event
 *         if (ev.type == GW_EVENT_QUIT) break;
 *         do {
 *             GWUI_Begin(ui);
 *             if (GWUI_Button(ui, "Save")) save();
 *             GWUI_Toggle(ui, "Enabled", &enabled);
 *         } while (GWUI_End(ui));               // 1 = draw once more (state changed)
 *         GW_Present(win);
 *     }
 *
 * Text is UTF-8. A label "Text##key" shows "Text" and uses the whole string
 * as identity, so equal labels can coexist; GWUI_PushID / GWUI_PopID scope
 * identities (e.g. per list row). Colors are 0xAARRGGBB.
 *
 * Layout: each container (the window, a panel, a scroll area) places items
 * in rows. GWUI_Row(ui, n, widths, height) sets the columns of the next
 * rows; a width > 0 is pixels, 0 shares the remaining width equally. Without
 * a GWUI_Row, items are one per line, full width, theme row height.
 */

#include "gw.h"
#include "gw_gapbuffer.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { int x, y, w, h; } GWUI_Rect;
typedef uint32_t GWUI_Id;
typedef struct GWUI GWUI;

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
} GWUI_Theme;

GWUI_Theme GWUI_DefaultTheme(void);   // dark

// small may be NULL (then regular is used for small text).
GWUI* GWUI_Create(GW_Window* win, GW_Font* regular, GW_Font* small);
void  GWUI_Destroy(GWUI* ui);
void  GWUI_SetTheme(GWUI* ui, const GWUI_Theme* theme);
const GWUI_Theme* GWUI_GetTheme(GWUI* ui);
GW_Window* GWUI_GetWindow(GWUI* ui);

// Feeds one event (input, resize, focus). Call it for every event.
void GWUI_HandleEvent(GWUI* ui, const GW_Event* ev);

// Frame. GWUI_End returns 1 if the frame changed state that only shows on
// the next frame (a click opened a popup, a text field got focus...): run
// the frame again before presenting. It also keeps the cursor shape.
void GWUI_Begin(GWUI* ui);
int  GWUI_End(GWUI* ui);
// Ask for one more frame (e.g. the program changed its own data).
void GWUI_RequestFrame(GWUI* ui);
// True while a text field is focused (caret blinking: the program may run a
// GW timer and redraw).
int  GWUI_TextFocused(GWUI* ui);
// True if the last left-button press was a double click: check it when a
// widget reports a click (clicks fire on release) to tell "open" from "select".
int  GWUI_LastClickWasDouble(GWUI* ui);
// Focuses the text field id (same ID scope as its GWUI_TextInput), caret at
// the end: call it in the frame, before that field.
void GWUI_FocusText(GWUI* ui, const char* id);

// Identity scopes.
void GWUI_PushID(GWUI* ui, const char* str);
void GWUI_PushIDInt(GWUI* ui, int n);
void GWUI_PopID(GWUI* ui);
GWUI_Id GWUI_GetID(GWUI* ui, const char* str);

// Layout.
void GWUI_Row(GWUI* ui, int count, const int* widths, int height);
GWUI_Rect GWUI_NextRect(GWUI* ui);          // the next cell, for custom drawing
GWUI_Rect GWUI_ContentRect(GWUI* ui);       // the current container's content area
void GWUI_Space(GWUI* ui, int height);      // vertical gap, ends the current row
void GWUI_Separator(GWUI* ui);

// Containers. Panels draw a background card (color 0 = none) and clip their
// content; scroll areas also scroll it (wheel, scrollbar drag).
void GWUI_BeginPanel(GWUI* ui, GWUI_Rect r, uint32_t color);
void GWUI_EndPanel(GWUI* ui);
void GWUI_BeginScroll(GWUI* ui, const char* id, GWUI_Rect r);
void GWUI_EndScroll(GWUI* ui);
// Scroll position of a scroll area, in pixels (set it to jump).
int  GWUI_GetScroll(GWUI* ui, const char* id);
void GWUI_SetScroll(GWUI* ui, const char* id, int y);

// Text.
#define GWUI_ALIGN_LEFT   0
#define GWUI_ALIGN_CENTER 1
#define GWUI_ALIGN_RIGHT  2
void GWUI_Label(GWUI* ui, const char* text);
void GWUI_LabelDim(GWUI* ui, const char* text);
void GWUI_LabelEx(GWUI* ui, const char* text, GW_Font* font, uint32_t color, int align);
// Draws text in r (vertically centered, clipped to r). font NULL = regular.
void GWUI_DrawText(GWUI* ui, GWUI_Rect r, const char* text, GW_Font* font, uint32_t color, int align);
int  GWUI_TextWidth(GWUI* ui, const char* text, GW_Font* font);
// Word-wrapped text: lines break at spaces (and at "\n"); a word wider than
// the width is cut by characters. MeasureWrapped returns the height the text
// takes at that width; DrawTextWrapped draws it from the top of r (clipped to
// r); Paragraph is a full-width wrapped block in the current container (it
// ends the current row and takes as much height as the text needs).
int  GWUI_MeasureWrapped(GWUI* ui, const char* text, GW_Font* font, int width);
void GWUI_DrawTextWrapped(GWUI* ui, GWUI_Rect r, const char* text, GW_Font* font, uint32_t color);
int  GWUI_Paragraph(GWUI* ui, const char* text, GW_Font* font, uint32_t color);

// Widgets. They return 1 when used this frame.
#define GWUI_BUTTON_NORMAL  0
#define GWUI_BUTTON_PRIMARY 1
#define GWUI_BUTTON_DANGER  2
#define GWUI_BUTTON_FLAT    3
int GWUI_Button(GWUI* ui, const char* label);
int GWUI_ButtonEx(GWUI* ui, const char* label, int style, GW_Image* icon);
int GWUI_Toggle(GWUI* ui, const char* label, int* value);     // switch, label on the left
int GWUI_Checkbox(GWUI* ui, const char* label, int* value);
// Single-line text field editing buf (NUL-terminated, capacity cap bytes).
#define GWUI_TEXT_CHANGED   1
#define GWUI_TEXT_SUBMITTED 2   // Enter pressed
int GWUI_TextInput(GWUI* ui, const char* id, char* buf, int cap, const char* placeholder);
// Drop-down list; returns 1 when *selected changed.
int GWUI_Select(GWUI* ui, const char* id, const char** items, int count, int* selected);
// Row of tabs; returns 1 when *active changed.
int GWUI_Tabs(GWUI* ui, const char** labels, int count, int* active);
// Full-width clickable row (lists); returns 1 when clicked.
int GWUI_Selectable(GWUI* ui, const char* label, int selected);
// Icon in the next cell, tinted (tint 0 = draw the image as is).
void GWUI_Icon(GWUI* ui, GW_Image* img, int size, uint32_t tint);
// Small colored badge ("Allowed", "Blocked"...).
void GWUI_Badge(GWUI* ui, const char* text, uint32_t color);
// Horizontal progress bar (0..1).
void GWUI_Progress(GWUI* ui, float value, uint32_t color);

// Interaction on an arbitrary rect (custom widgets): 1 if clicked; hovered
// and held (may be NULL) report the state.
int GWUI_Interact(GWUI* ui, GWUI_Id id, GWUI_Rect r, int* hovered, int* held);
// Mouse position and whether r contains it (and is not covered by a popup
// or, outside a modal, by an open modal).
void GWUI_MousePos(GWUI* ui, int* x, int* y);
int  GWUI_MouseOver(GWUI* ui, GWUI_Rect r);

/* ---- Extensions (feature/ui-widgets) ---------------------------------------
 * Ported from FTIRdex (gui_render.c / main.c), native-notes (gap buffer)
 * and the backport design docs, rebuilt on the GWUI model above. */

// Rect helpers. RectContains is the plain hit test (x in [r.x, r.x + r.w));
// FitRect is the largest rect of aspect w:h centered in r (letterbox).
int       GWUI_RectContains(GWUI_Rect r, int x, int y);
GWUI_Rect GWUI_FitRect(GWUI_Rect r, int w, int h);

// Theme as process-wide state. GWUI_SetGlobalTheme sets the theme every
// GWUI starts with (GWUI_Create; also the built-in X11 dialogs) and applies
// it to every live GWUI, asking their windows to redraw (NULL = back to
// GWUI_DefaultTheme). GWUI_SetTheme still overrides it for one GWUI.
GWUI_Theme GWUI_LightTheme(void);
void       GWUI_SetGlobalTheme(const GWUI_Theme* theme);
GWUI_Theme GWUI_GetGlobalTheme(void);

// Images. DrawImageFit draws img as large as fits in r keeping its aspect
// ratio, scaled by zoom (1 = fit) around r's center and clipped to r.
// WheelZoom: while the pointer is over r, the wheel multiplies *zoom by 1.1
// per notch, clamped to [min_zoom, max_zoom]; returns 1 if it changed.
void GWUI_DrawImageFit(GWUI* ui, GWUI_Rect r, GW_Image* img, float zoom);
int  GWUI_WheelZoom(GWUI* ui, GWUI_Rect r, float* zoom, float min_zoom, float max_zoom);

// Splitter: divides r into two panes with a draggable bar. *pos is the
// size of the first pane in pixels (left or top), clamped so the panes keep
// min_a and min_b. a and b (may be NULL) get the panes. Returns 1 when *pos
// changed (dragged, or clamped after r shrank).
#define GWUI_SPLIT_LEFT_RIGHT 0
#define GWUI_SPLIT_TOP_BOTTOM 1
int GWUI_Splitter(GWUI* ui, const char* id, GWUI_Rect r, int dir, int* pos,
                  int min_a, int min_b, GWUI_Rect* a, GWUI_Rect* b);

// Stand-alone scrollbar in r (vertical if vertical != 0) for content px
// of which view px are visible; *offset is the scroll position. Drag the
// thumb, or press on the track to move a page. Returns 1 when *offset
// changed. Draws nothing when everything is visible.
int GWUI_Scrollbar(GWUI* ui, const char* id, GWUI_Rect r, int vertical, int content, int view, int* offset);

// Drop-down menus (same popup as GWUI_Select). MenuButton is a button that
// opens a list of actions: it returns the index chosen this frame, else -1;
// an empty item "" is a separator. MultiSelect is a drop-down list with a
// checkbox per item that stays open while items are toggled (checked[i] is
// 0/1); it returns 1 when a flag changed.
int GWUI_MenuButton(GWUI* ui, const char* label, const char** items, int count);
int GWUI_MultiSelect(GWUI* ui, const char* id, const char** items, int count, int* checked);

// Modal view: a w x h card (clamped to the window) centered over the
// dimmed window, with a title bar. Call it last in the frame (it draws on
// top); while it is open, widgets outside it get no mouse input. Returns 1
// if it is open: then lay out its content and call GWUI_EndModal. With
// open != NULL it has a close button and also closes on Esc or a click
// outside it (*open = 0); with open == NULL only the program closes it.
int  GWUI_BeginModal(GWUI* ui, const char* title, int w, int h, int* open);
void GWUI_EndModal(GWUI* ui);

// Table view: header, zebra rows, vertical scrolling (wheel, scrollbar) and
// horizontal scrolling when the columns are wider than r. Only the visible
// rows [*first, *end) are drawn by the program:
//
//     GWUI_BeginTable(ui, "peaks", r, cols, 3, nrows, 0, &first, &end);
//     for (int i = first; i < end; i++) {
//         GWUI_PushIDInt(ui, i);
//         if (GWUI_TableRow(ui, i, i == sel)) sel = i;   // click selects
//         GWUI_TableText(ui, 0, rows[i].name, 0);       // a text cell...
//         GWUI_Checkbox(ui, "##on", &rows[i].on);        // ...or a widget
//         GWUI_PopID(ui);                               // in column 1
//     }
//     GWUI_EndTable(ui);
//
// After GWUI_TableRow the layout cells are the row's columns, in order
// (GWUI_TableText on the next one moves past it). A
// column of width 0 shares the free width; columns with a fixed width can
// be resized by dragging their header's right edge (cols[i].width changes).
// row_height 0 = theme row height. The scroll position is GWUI_GetScroll /
// GWUI_SetScroll with the table's id. Tables do not nest.
typedef struct {
    const char* title;
    int width;
    int align;            // GWUI_ALIGN_*
} GWUI_Column;
void GWUI_BeginTable(GWUI* ui, const char* id, GWUI_Rect r, GWUI_Column* cols, int ncols,
                     int nrows, int row_height, int* first, int* end);
// Starts a row: draws its background (selected / hover / zebra) and sets the
// layout to its cells. Returns 1 when the row was clicked outside any widget
// in it (GWUI_LastClickWasDouble tells a double click).
int  GWUI_TableRow(GWUI* ui, int row, int selected);
GWUI_Rect GWUI_TableCell(GWUI* ui, int col);
// Text in a cell of the current row, aligned as its column; color 0 = theme text.
void GWUI_TableText(GWUI* ui, int col, const char* text, uint32_t color);
void GWUI_EndTable(GWUI* ui);

// Multi-line text editor in the next cell (set its height with GWUI_Row)
// editing buf (UTF-8; the program owns it). Click / drag / Shift+click to
// select, arrows, Home/End (Ctrl: whole text), PageUp/PageDown, Ctrl+A/C/X/V,
// Enter, Tab (4 spaces), wheel and scrollbar. No word wrap: long lines
// scroll horizontally with the caret. Returns GWUI_TEXT_CHANGED when edited.
int GWUI_TextArea(GWUI* ui, const char* id, GW_GapBuffer* buf);

#ifdef __cplusplus
}
#endif

#endif // GW_UI_H
