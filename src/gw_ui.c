// gw_ui: immediate-mode widgets on top of LibGW (feat/portmaster-ui).
// See include/gw_ui.h for the model. Everything is drawn with the LibGW
// software rasterizer; containers clip with GW_SetClipRect.
#include "gw_ui.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CONTAINERS 16
#define MAX_IDSTACK    32
#define MAX_COLS       16
#define SCROLL_SLOTS   64
#define POPUP_MAX      64
#define POPUP_ITEM_LEN 96
#define VOID_ID        ((GWUI_Id)0xFFFFFFFFu)

typedef struct {
    GWUI_Rect rect;       // outer rect
    GWUI_Rect body;       // content area
    int cur_y;            // y of the next row
    int has_row;          // GWUI_Row set for this container
    int row_count, row_h, row_widths[MAX_COLS];
    int row_item;         // next item index in the current row (0 = start a row)
    int row_y, col_x[MAX_COLS], col_w[MAX_COLS];
    int max_y;            // lowest content edge
    int saved_clip[4];    // clip to restore on pop
    int scroll_slot;      // -1 if not a scroll area
    int fixed_cols;       // col_x / col_w / row_y set by the owner (table rows)
} Container;

typedef struct {
    GWUI_Id id;
    int used;
    int offset;
    int content_h;
    int view_h;
} ScrollSlot;

#define POPUP_SELECT 0
#define POPUP_MENU   1
#define POPUP_MULTI  2

typedef struct {
    int active;
    GWUI_Id id;
    GWUI_Rect r, view;        // whole table, rows viewport
    GWUI_Column* cols;
    int ncols, nrows, row_h, header_h;
    int col_x[MAX_COLS], col_w[MAX_COLS]; // scrolled x and width of each column
    int total_w, vbar, hbar;
    int sy, sx;               // scroll slots (indices): rows, columns
    int row;                  // current row, -1 = none
    GWUI_Rect row_r;
    GWUI_Id row_id;
} Table;

struct GWUI {
    GWUI* next_ui;            // live GWUIs (GWUI_SetGlobalTheme)
    GW_Window* win;
    GW_Font* font;
    GW_Font* small;
    GWUI_Theme t;
    int line_h, small_line_h;

    // input accumulated since the last frame
    int mx, my, down, pressed, released, dbl, mods, wheel;
    int last_click_dbl; // the last left press was a double click (kept until the next press)
    char text_in[128];
    int text_len;
    int keys[32];
    int nkeys;
    unsigned pending_high; // UTF-16 high surrogate from WM_CHAR

    // identity
    GWUI_Id id_stack[MAX_IDSTACK];
    int id_depth;
    GWUI_Id hot, active, focus;
    int focus_kept;

    // text field state (for the focused field)
    int caret;
    int text_scroll;
    int select_all;
    uint64_t caret_t0;

    // popup (select)
    GWUI_Id popup;
    GWUI_Rect popup_rect, popup_rect_prev;
    int popup_valid_prev;
    char popup_items[POPUP_MAX][POPUP_ITEM_LEN];
    int popup_count, popup_sel;
    int popup_pressing;
    GWUI_Id popup_chosen_id;
    int popup_chosen;
    int popup_drawn;  // the Select owning the popup ran this frame
    int popup_kind;   // POPUP_*
    char popup_checked[POPUP_MAX];

    // containers and scrolling
    Container cs[MAX_CONTAINERS];
    int nc;
    ScrollSlot scrolls[SCROLL_SLOTS];
    GWUI_Id drag_scroll;
    int drag_m0, drag_off0;   // drags (scroll thumb, splitter, column): mouse and value at the press

    // modal view
    int modal_depth;          // inside BeginModal / EndModal
    int modal_drawn, modal_still_open;
    int modal_block;          // a modal was open in the last frame: block the rest
    int* modal_open;
    GWUI_Rect modal_rect;
    int modal_clip[4];
    GWUI_Id focus_at_begin;

    // table
    Table tb;

    // text area (the focused one)
    GWUI_Id ta_owner;
    size_t ta_caret, ta_anchor;
    int ta_px;                // preferred caret x for Up / Down, -1 = none
    size_t* ta_lines;         // line starts of ta_buf at ta_version
    int ta_n, ta_cap;
    const GW_GapBuffer* ta_buf;
    unsigned ta_version;
    size_t ta_len;

    int again;
    GW_Cursor cursor, cursor_set;
    int in_frame;
};

/* ---- small helpers --------------------------------------------------------- */

static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }

static GWUI_Rect rect_make(int x, int y, int w, int h) { GWUI_Rect r; r.x = x; r.y = y; r.w = w; r.h = h; return r; }

static GWUI_Rect rect_inset(GWUI_Rect r, int d) {
    return rect_make(r.x + d, r.y + d, imax(0, r.w - 2 * d), imax(0, r.h - 2 * d));
}

static GWUI_Rect rect_intersect(GWUI_Rect a, GWUI_Rect b) {
    int x1 = imax(a.x, b.x), y1 = imax(a.y, b.y);
    int x2 = imin(a.x + a.w, b.x + b.w), y2 = imin(a.y + a.h, b.y + b.h);
    return rect_make(x1, y1, imax(0, x2 - x1), imax(0, y2 - y1));
}

static int rect_contains(GWUI_Rect r, int x, int y) {
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

static uint32_t with_alpha(uint32_t c, unsigned a) { return (c & 0x00FFFFFFu) | ((uint32_t)a << 24); }

static GWUI_Id hash_str(GWUI_Id seed, const char* s) {
    GWUI_Id h = seed ? seed : 2166136261u;
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; }
    return h ? h : 1;
}

static GWUI_Id hash_int(GWUI_Id seed, int n) {
    GWUI_Id h = seed ? seed : 2166136261u;
    for (int i = 0; i < 4; i++) { h ^= (unsigned)((n >> (i * 8)) & 0xFF); h *= 16777619u; }
    return h ? h : 1;
}

// The visible part of a label: everything before "##".
static int label_len(const char* s) {
    const char* p = strstr(s, "##");
    return p ? (int)(p - s) : (int)strlen(s);
}

static void copy_label(char* dst, int cap, const char* s) {
    int n = imin(label_len(s), cap - 1);
    memcpy(dst, s, (size_t)n);
    dst[n] = 0;
}

static int text_w(GW_Font* f, const char* s) {
    int w = 0, h = 0;
    GW_MeasureTextUTF8(f, s, &w, &h);
    return w;
}

// Writes s into out, cut with "..." so it fits max_w (UTF-8 safe).
static void fit_text(GW_Font* f, const char* s, int max_w, char* out, int cap) {
    int n = (int)strlen(s);
    if (n >= cap) n = cap - 1;
    memcpy(out, s, (size_t)n);
    out[n] = 0;
    if (text_w(f, out) <= max_w) return;
    int ell = text_w(f, "...");
    while (n > 0) {
        n--;
        while (n > 0 && ((unsigned char)out[n] & 0xC0) == 0x80) n--; // to a char boundary
        out[n] = 0;
        if (text_w(f, out) + ell <= max_w) break;
    }
    if (n + 4 <= cap) memcpy(out + n, "...", 4);
}

/* ---- theme / lifecycle -------------------------------------------------------- */

GWUI_Theme GWUI_DefaultTheme(void) {
    GWUI_Theme t;
    t.bg = 0xFF121417;
    t.panel = 0xFF1B1E23;
    t.panel_alt = 0xFF23272E;
    t.border = 0xFF2F343C;
    t.text = 0xFFE6E8EB;
    t.text_dim = 0xFF8B929C;
    t.accent = 0xFF4E97FA;
    t.accent_text = 0xFFFFFFFF;
    t.hover = 0x14FFFFFF;
    t.pressed = 0x28FFFFFF;
    t.selection = 0xFF26395C;
    t.danger = 0xFFE5484D;
    t.success = 0xFF30A46C;
    t.warning = 0xFFF5A524;
    t.scrollbar = 0x50FFFFFF;
    t.radius = 6;
    t.padding = 10;
    t.spacing = 6;
    t.row_height = 30;
    t.scrollbar_width = 8;
    return t;
}

GWUI_Theme GWUI_LightTheme(void) {
    GWUI_Theme t = GWUI_DefaultTheme();
    t.bg = 0xFFF4F5F7;
    t.panel = 0xFFFFFFFF;
    t.panel_alt = 0xFFECEEF1;
    t.border = 0xFFD0D5DC;
    t.text = 0xFF1C2025;
    t.text_dim = 0xFF68707B;
    t.accent = 0xFF2F6FDE;
    t.accent_text = 0xFFFFFFFF;
    t.hover = 0x10000000;
    t.pressed = 0x20000000;
    t.selection = 0xFFCFE0FC;
    t.danger = 0xFFD93036;
    t.success = 0xFF1F8A54;
    t.warning = 0xFFC27800;
    t.scrollbar = 0x50000000;
    return t;
}

/* Process-wide theme and the list of live GWUIs it is applied to. Like the
 * rest of gw_ui, meant to be used from the UI thread only. */
static GWUI_Theme g_theme;
static int g_theme_set;
static GWUI* g_uis;

GWUI_Theme GWUI_GetGlobalTheme(void) { return g_theme_set ? g_theme : GWUI_DefaultTheme(); }

void GWUI_SetGlobalTheme(const GWUI_Theme* theme) {
    g_theme_set = theme != NULL;
    if (theme) g_theme = *theme;
    for (GWUI* ui = g_uis; ui; ui = ui->next_ui) {
        ui->t = GWUI_GetGlobalTheme();
        ui->again = 1;
        GW_RequestRedraw(ui->win);
    }
}

static void update_metrics(GWUI* ui) {
    int a, d;
    GW_GetFontMetrics(ui->font, &a, &d, &ui->line_h);
    GW_GetFontMetrics(ui->small ? ui->small : ui->font, &a, &d, &ui->small_line_h);
}

GWUI* GWUI_Create(GW_Window* win, GW_Font* regular, GW_Font* small) {
    if (!win || !regular) return NULL;
    GWUI* ui = (GWUI*)calloc(1, sizeof(GWUI));
    if (!ui) return NULL;
    ui->win = win;
    ui->font = regular;
    ui->small = small;
    ui->t = GWUI_GetGlobalTheme();
    ui->mx = ui->my = -10000;
    ui->ta_px = -1;
    update_metrics(ui);
    ui->next_ui = g_uis;
    g_uis = ui;
    GW_SetWheelMode(win, GW_WHEEL_EVENTS);
    return ui;
}

void GWUI_Destroy(GWUI* ui) {
    if (!ui) return;
    for (GWUI** p = &g_uis; *p; p = &(*p)->next_ui)
        if (*p == ui) { *p = ui->next_ui; break; }
    free(ui->ta_lines);
    free(ui);
}
void GWUI_SetTheme(GWUI* ui, const GWUI_Theme* theme) { if (ui && theme) ui->t = *theme; }
const GWUI_Theme* GWUI_GetTheme(GWUI* ui) { return ui ? &ui->t : NULL; }
GW_Window* GWUI_GetWindow(GWUI* ui) { return ui ? ui->win : NULL; }
void GWUI_RequestFrame(GWUI* ui) { if (ui) ui->again = 1; }
int GWUI_TextFocused(GWUI* ui) { return ui && ui->focus != 0; }
int GWUI_LastClickWasDouble(GWUI* ui) { return ui && ui->last_click_dbl; }

void GWUI_FocusText(GWUI* ui, const char* id_str) {
    if (!ui) return;
    GWUI_Id id = GWUI_GetID(ui, id_str);
    if (ui->focus == id) return;
    ui->focus = id;
    ui->text_scroll = 0;
    ui->caret = 1 << 30; // clamped to the end by GWUI_TextInput
    ui->select_all = 0;
    ui->caret_t0 = GW_GetTicks();
    ui->again = 1;
}

/* ---- input --------------------------------------------------------------------- */

static void put_utf8(GWUI* ui, unsigned cp) {
    char b[4];
    int n;
    if (cp < 0x80) { b[0] = (char)cp; n = 1; }
    else if (cp < 0x800) { b[0] = (char)(0xC0 | (cp >> 6)); b[1] = (char)(0x80 | (cp & 0x3F)); n = 2; }
    else if (cp < 0x10000) { b[0] = (char)(0xE0 | (cp >> 12)); b[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); b[2] = (char)(0x80 | (cp & 0x3F)); n = 3; }
    else { b[0] = (char)(0xF0 | (cp >> 18)); b[1] = (char)(0x80 | ((cp >> 12) & 0x3F)); b[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); b[3] = (char)(0x80 | (cp & 0x3F)); n = 4; }
    if (ui->text_len + n >= (int)sizeof(ui->text_in)) return;
    memcpy(ui->text_in + ui->text_len, b, (size_t)n);
    ui->text_len += n;
    ui->text_in[ui->text_len] = 0;
}

void GWUI_HandleEvent(GWUI* ui, const GW_Event* ev) {
    if (!ui || !ev) return;
    switch (ev->type) {
        case GW_EVENT_MOUSE_MOTION:
            ui->mx = ev->mouse_motion.x;
            ui->my = ev->mouse_motion.y;
            break;
        case GW_EVENT_MOUSE_BUTTON_DOWN:
            ui->mx = ev->mouse_button.x;
            ui->my = ev->mouse_button.y;
            if (ev->mouse_button.button == 1) {
                ui->down = 1;
                ui->pressed = 1;
                ui->dbl = ev->mouse_button.clicks >= 2;
                ui->last_click_dbl = ui->dbl;
                ui->mods = ev->mouse_button.mod;
            }
            break;
        case GW_EVENT_MOUSE_BUTTON_UP:
            ui->mx = ev->mouse_button.x;
            ui->my = ev->mouse_button.y;
            if (ev->mouse_button.button == 1) {
                ui->down = 0;
                ui->released = 1;
            }
            break;
        case GW_EVENT_MOUSE_WHEEL:
            ui->mx = ev->wheel.x; // the wheel goes to what is under the pointer
            ui->my = ev->wheel.y;
            if (!ev->wheel.horizontal) ui->wheel += ev->wheel.delta;
            break;
        case GW_EVENT_KEY_DOWN: {
            int k = ev->key.keycode;
            if (k >= 'a' && k <= 'z') k -= 32; // X11 keysyms are lowercase
            if (ui->nkeys < 32) ui->keys[ui->nkeys++] = k | (ev->key.mod << 16);
            ui->mods = ev->key.mod;
            break;
        }
        case GW_EVENT_TEXT_INPUT: {
            unsigned c = (unsigned)ev->text.character;
            if (c >= 0xD800 && c <= 0xDBFF) { ui->pending_high = c; break; }
            if (c >= 0xDC00 && c <= 0xDFFF) {
                if (ui->pending_high) c = 0x10000 + ((ui->pending_high - 0xD800) << 10) + (c - 0xDC00);
                else c = 0xFFFD;
            }
            ui->pending_high = 0;
            if (c < 32 || c == 127) break; // control chars come as keys
            put_utf8(ui, c);
            break;
        }
        case GW_EVENT_FOCUS_LOST:
            ui->down = 0;
            ui->active = 0;
            break;
        default:
            break;
    }
}

static int key_pressed(GWUI* ui, int key, int need_mods) {
    for (int i = 0; i < ui->nkeys; i++) {
        int k = ui->keys[i] & 0xFFFF, m = ui->keys[i] >> 16;
        if (k == key && (m & need_mods) == need_mods) return 1;
    }
    return 0;
}

/* ---- identity ---------------------------------------------------------------------- */

static GWUI_Id id_seed(GWUI* ui) { return ui->id_depth ? ui->id_stack[ui->id_depth - 1] : 0; }

GWUI_Id GWUI_GetID(GWUI* ui, const char* str) { return hash_str(id_seed(ui), str ? str : ""); }

void GWUI_PushID(GWUI* ui, const char* str) {
    if (ui->id_depth < MAX_IDSTACK) { ui->id_stack[ui->id_depth] = GWUI_GetID(ui, str); ui->id_depth++; }
}

void GWUI_PushIDInt(GWUI* ui, int n) {
    if (ui->id_depth < MAX_IDSTACK) { ui->id_stack[ui->id_depth] = hash_int(id_seed(ui), n); ui->id_depth++; }
}

void GWUI_PopID(GWUI* ui) { if (ui->id_depth > 0) ui->id_depth--; }

/* ---- containers / layout ------------------------------------------------------------ */

static Container* top(GWUI* ui) { return &ui->cs[ui->nc - 1]; }

static void current_clip(GWUI* ui, int* c) { GW_GetClipRect(ui->win, &c[0], &c[1], &c[2], &c[3]); }

static GWUI_Rect clip_rect(GWUI* ui) {
    int c[4];
    current_clip(ui, c);
    return rect_make(c[0], c[1], c[2], c[3]);
}

static Container* push_container(GWUI* ui, GWUI_Rect rect, GWUI_Rect body, int scroll_slot) {
    if (ui->nc >= MAX_CONTAINERS) return NULL;
    Container* c = &ui->cs[ui->nc++];
    memset(c, 0, sizeof(*c));
    c->rect = rect;
    c->body = body;
    c->cur_y = body.y;
    c->max_y = body.y;
    c->scroll_slot = scroll_slot;
    current_clip(ui, c->saved_clip);
    GWUI_Rect clip = rect_intersect(clip_rect(ui), rect);
    GW_SetClipRect(ui->win, clip.x, clip.y, clip.w, clip.h);
    return c;
}

static void pop_container(GWUI* ui) {
    if (ui->nc <= 1) return; // the root stays
    Container* c = top(ui);
    GW_SetClipRect(ui->win, c->saved_clip[0], c->saved_clip[1], c->saved_clip[2], c->saved_clip[3]);
    ui->nc--;
}

static void end_row(Container* c, int spacing) {
    if (c->row_item != 0) {
        c->cur_y = c->row_y + c->row_h + spacing;
        c->row_item = 0;
    }
}

void GWUI_Row(GWUI* ui, int count, const int* widths, int height) {
    Container* c = top(ui);
    end_row(c, ui->t.spacing);
    c->fixed_cols = 0;
    if (count < 1) count = 1;
    if (count > MAX_COLS) count = MAX_COLS;
    c->has_row = 1;
    c->row_count = count;
    c->row_h = height > 0 ? height : ui->t.row_height;
    for (int i = 0; i < count; i++) c->row_widths[i] = widths ? widths[i] : 0;
}

GWUI_Rect GWUI_NextRect(GWUI* ui) {
    Container* c = top(ui);
    if (!c->has_row) {
        c->has_row = 1;
        c->row_count = 1;
        c->row_h = ui->t.row_height;
        c->row_widths[0] = 0;
    }
    if (c->row_item == 0 && !c->fixed_cols) {
        c->row_y = c->cur_y;
        int n = c->row_count, fixed = 0, zeros = 0;
        for (int i = 0; i < n; i++) {
            if (c->row_widths[i] > 0) fixed += c->row_widths[i];
            else zeros++;
        }
        int free_w = c->body.w - fixed - ui->t.spacing * (n - 1);
        int share = zeros ? imax(0, free_w / zeros) : 0;
        int x = c->body.x;
        for (int i = 0; i < n; i++) {
            int w = c->row_widths[i] > 0 ? c->row_widths[i] : share;
            // The last zero-width column takes the rounding remainder.
            if (c->row_widths[i] <= 0 && i == n - 1 && zeros) w = imax(0, c->body.x + c->body.w - x);
            c->col_x[i] = x;
            c->col_w[i] = w;
            x += w + ui->t.spacing;
        }
    }
    int i = c->row_item;
    GWUI_Rect r = rect_make(c->col_x[i], c->row_y, c->col_w[i], c->row_h);
    c->max_y = imax(c->max_y, c->row_y + c->row_h);
    c->row_item++;
    if (c->row_item >= c->row_count) end_row(c, ui->t.spacing);
    return r;
}

GWUI_Rect GWUI_ContentRect(GWUI* ui) { return top(ui)->body; }

void GWUI_Space(GWUI* ui, int height) {
    Container* c = top(ui);
    end_row(c, ui->t.spacing);
    c->cur_y += height;
    c->max_y = imax(c->max_y, c->cur_y);
}

void GWUI_Separator(GWUI* ui) {
    Container* c = top(ui);
    end_row(c, ui->t.spacing);
    GW_FillRectBlend(ui->win, c->body.x, c->cur_y, c->body.w, 1, ui->t.border);
    c->cur_y += 1 + ui->t.spacing;
    c->max_y = imax(c->max_y, c->cur_y);
}

void GWUI_BeginPanel(GWUI* ui, GWUI_Rect r, uint32_t color) {
    if ((color >> 24) != 0) GW_FillRoundRect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, color);
    push_container(ui, r, rect_inset(r, ui->t.padding), -1);
}

void GWUI_EndPanel(GWUI* ui) { pop_container(ui); }

static ScrollSlot* scroll_slot(GWUI* ui, GWUI_Id id, int create) {
    ScrollSlot* free_slot = NULL;
    for (int i = 0; i < SCROLL_SLOTS; i++) {
        if (ui->scrolls[i].used && ui->scrolls[i].id == id) return &ui->scrolls[i];
        if (!ui->scrolls[i].used && !free_slot) free_slot = &ui->scrolls[i];
    }
    if (!create) return NULL;
    if (!free_slot) free_slot = &ui->scrolls[id % SCROLL_SLOTS]; // evict
    memset(free_slot, 0, sizeof(*free_slot));
    free_slot->used = 1;
    free_slot->id = id;
    return free_slot;
}

static void clamp_scroll(ScrollSlot* s) {
    int max_off = imax(0, s->content_h - s->view_h);
    if (s->offset > max_off) s->offset = max_off;
    if (s->offset < 0) s->offset = 0;
}

// Scrollbar along track (vertical or horizontal) for content px of which
// view are visible: drag the thumb (id tid), or press on the rest of the
// track (id tid ^ 0x10000) to move a page toward the pointer. *offset is
// clamped. Returns 1 if it changed (and asks for another frame, since the
// content was already laid out with the old offset).
static int scrollbar_impl(GWUI* ui, GWUI_Id tid, GWUI_Rect track, int vertical, int content, int view, int* offset) {
    int max_off = imax(0, content - view);
    int old = *offset;
    if (*offset > max_off) *offset = max_off;
    if (*offset < 0) *offset = 0;
    int len = vertical ? track.h : track.w, thick = vertical ? track.w : track.h;
    if (max_off == 0 || view <= 0 || len <= 0) return *offset != old;
    int thumb_len = imin(len, imax(24, (int)((long long)len * view / content)));
    int m = vertical ? ui->my : ui->mx;
    int pos = (int)((long long)(len - thumb_len) * *offset / max_off);
    GWUI_Rect thumb = vertical ? rect_make(track.x, track.y + pos, thick, thumb_len)
                               : rect_make(track.x + pos, track.y, thumb_len, thick);
    int hovered = 0, held = 0;
    GWUI_Interact(ui, tid, thumb, &hovered, &held);
    if (ui->active == tid && ui->pressed) { ui->drag_m0 = m; ui->drag_off0 = *offset; }
    if (held) *offset = ui->drag_off0 + (int)((long long)(m - ui->drag_m0) * max_off / imax(1, len - thumb_len));
    GWUI_Id track_id = tid ^ 0x10000u;
    GWUI_Interact(ui, track_id, track, NULL, NULL);
    if (ui->active == track_id && ui->pressed) *offset += m < (vertical ? thumb.y : thumb.x) ? -view : view;
    if (*offset > max_off) *offset = max_off;
    if (*offset < 0) *offset = 0;
    pos = (int)((long long)(len - thumb_len) * *offset / max_off);
    if (vertical) thumb.y = track.y + pos; else thumb.x = track.x + pos;
    uint32_t col = (held || hovered) ? with_alpha(ui->t.scrollbar, 0xA0) : ui->t.scrollbar;
    GW_FillRoundRect(ui->win, thumb.x, thumb.y, thumb.w, thumb.h, thick / 2, col);
    if (*offset != old) { ui->again = 1; return 1; }
    return 0;
}

void GWUI_BeginScroll(GWUI* ui, const char* id, GWUI_Rect r) {
    ScrollSlot* s = scroll_slot(ui, GWUI_GetID(ui, id), 1);
    int pad = ui->t.padding;
    s->view_h = imax(0, r.h - 2 * pad);
    clamp_scroll(s);
    int bar = s->content_h > s->view_h ? ui->t.scrollbar_width + 4 : 0;
    GWUI_Rect body = rect_make(r.x + pad, r.y + pad - s->offset, imax(0, r.w - 2 * pad - bar), s->view_h);
    push_container(ui, r, body, (int)(s - ui->scrolls));
}

void GWUI_EndScroll(GWUI* ui) {
    Container* c = top(ui);
    if (c->scroll_slot < 0) { pop_container(ui); return; }
    end_row(c, ui->t.spacing);
    ScrollSlot* s = &ui->scrolls[c->scroll_slot];
    GWUI_Rect r = c->rect;
    int content_h = imax(0, c->max_y - c->body.y);
    if (content_h != s->content_h) { s->content_h = content_h; ui->again = 1; }

    // Wheel: the innermost hovered scroll area takes it (inner ends first).
    if (ui->wheel && GWUI_MouseOver(ui, r)) {
        int step = ui->t.row_height * 3;
        s->offset -= ui->wheel * step / 120;
        ui->wheel = 0;
        clamp_scroll(s);
        ui->again = 1;
    }

    if (s->content_h > s->view_h && s->view_h > 0) {
        GWUI_Rect track = rect_make(r.x + r.w - ui->t.scrollbar_width - 3, r.y + 3, ui->t.scrollbar_width, r.h - 6);
        scrollbar_impl(ui, s->id ^ 0x5C5C5C5Cu, track, 1, s->content_h, s->view_h, &s->offset);
    }
    pop_container(ui);
}

int GWUI_GetScroll(GWUI* ui, const char* id) {
    ScrollSlot* s = scroll_slot(ui, GWUI_GetID(ui, id), 0);
    return s ? s->offset : 0;
}

void GWUI_SetScroll(GWUI* ui, const char* id, int y) {
    ScrollSlot* s = scroll_slot(ui, GWUI_GetID(ui, id), 1);
    s->offset = y;
    clamp_scroll(s);
    ui->again = 1;
}

/* ---- frame --------------------------------------------------------------------------- */

void GWUI_Begin(GWUI* ui) {
    int w, h;
    GW_GetWindowSize(ui->win, &w, &h);
    GW_ResetClipRect(ui->win);
    GW_Clear(ui->win, ui->t.bg);
    ui->nc = 0;
    ui->id_depth = 0;
    ui->hot = 0;
    ui->cursor = GW_CURSOR_ARROW;
    ui->focus_kept = 0;
    ui->popup_drawn = 0;
    ui->modal_depth = 0;
    ui->modal_drawn = 0;
    ui->focus_at_begin = ui->focus;
    ui->tb.active = 0;
    ui->in_frame = 1;
    GWUI_Rect all = rect_make(0, 0, w, h);
    push_container(ui, all, rect_inset(all, ui->t.padding), -1);
}

static void draw_popup_and_input(GWUI* ui);

int GWUI_End(GWUI* ui) {
    while (ui->nc > 1) pop_container(ui);
    GW_ResetClipRect(ui->win);
    if (ui->popup && !ui->popup_drawn) ui->popup = 0; // its Select is gone
    draw_popup_and_input(ui);
    ui->modal_block = ui->modal_drawn && ui->modal_still_open;

    if (ui->pressed && ui->active == 0) ui->active = VOID_ID;
    if (!ui->down) {
        if (ui->active) ui->again = 1; // hover state changes after a release
        ui->active = 0;
    }
    if (ui->pressed && !ui->focus_kept && ui->focus) { ui->focus = 0; ui->again = 1; }

    // Transient input is consumed by the first frame after the events.
    ui->pressed = ui->released = ui->dbl = 0;
    ui->wheel = 0;
    ui->text_len = 0;
    ui->text_in[0] = 0;
    ui->nkeys = 0;

    if (ui->cursor != ui->cursor_set) {
        GW_SetCursor(ui->win, ui->cursor);
        ui->cursor_set = ui->cursor;
    }
    ui->in_frame = 0;
    int again = ui->again;
    ui->again = 0;
    return again;
}

/* ---- interaction ----------------------------------------------------------------------- */

void GWUI_MousePos(GWUI* ui, int* x, int* y) {
    if (x) *x = ui->mx;
    if (y) *y = ui->my;
}

int GWUI_MouseOver(GWUI* ui, GWUI_Rect r) {
    if (!rect_contains(r, ui->mx, ui->my)) return 0;
    if (!rect_contains(clip_rect(ui), ui->mx, ui->my)) return 0;
    if (ui->modal_block && ui->modal_depth == 0) return 0; // an open modal covers the rest
    // Covered by an open popup (its rect from the previous frame)?
    if (ui->popup && ui->popup_valid_prev && rect_contains(ui->popup_rect_prev, ui->mx, ui->my)) return 0;
    return 1;
}

int GWUI_Interact(GWUI* ui, GWUI_Id id, GWUI_Rect r, int* hovered, int* held) {
    int over = GWUI_MouseOver(ui, r);
    int hov = over && (ui->active == 0 || ui->active == id);
    if (hov) ui->hot = id;
    if (over && ui->pressed && ui->active == 0) ui->active = id;
    int clicked = ui->released && ui->active == id && over;
    if (hovered) *hovered = hov;
    if (held) *held = (ui->active == id && ui->down);
    return clicked;
}

/* ---- text ------------------------------------------------------------------------------------ */

int GWUI_TextWidth(GWUI* ui, const char* text, GW_Font* font) {
    return text_w(font ? font : ui->font, text);
}

void GWUI_DrawText(GWUI* ui, GWUI_Rect r, const char* text, GW_Font* font, uint32_t color, int align) {
    if (!font) font = ui->font;
    char buf[512];
    char vis[512];
    copy_label(vis, sizeof(vis), text);
    fit_text(font, vis, r.w, buf, sizeof(buf));
    int a, d, lh;
    GW_GetFontMetrics(font, &a, &d, &lh);
    int tw = text_w(font, buf);
    int x = r.x;
    if (align == GWUI_ALIGN_CENTER) x = r.x + (r.w - tw) / 2;
    else if (align == GWUI_ALIGN_RIGHT) x = r.x + r.w - tw;
    int y = r.y + (r.h - lh) / 2;
    int saved[4];
    current_clip(ui, saved);
    GWUI_Rect clip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), r);
    GW_SetClipRect(ui->win, clip.x, clip.y, clip.w, clip.h);
    GW_DrawTextUTF8(ui->win, font, x, y, buf, color);
    GW_SetClipRect(ui->win, saved[0], saved[1], saved[2], saved[3]);
}

void GWUI_LabelEx(GWUI* ui, const char* text, GW_Font* font, uint32_t color, int align) {
    GWUI_DrawText(ui, GWUI_NextRect(ui), text, font, color, align);
}

/* Word wrapping: walks text one line at a time. A line is the longest run
 * that fits width, broken after the last space in it (the space is not
 * drawn), at "\n", or by characters when a single word is wider than width. */
typedef void (*wrap_line_fn)(void* user, const char* s, int len, int line);

static int wrap_text(GW_Font* f, const char* text, int width, wrap_line_fn fn, void* user) {
    char ch_buf[8];
    int lines = 0;
    const char* p = text;
    if (width < 1) width = 1;
    while (*p) {
        // Width is summed per character (advance widths, no kerning): linear
        // per line, so long texts stay cheap to wrap every frame.
        int n = 0, last_space = -1, fit = 0, w = 0;
        for (;;) {
            unsigned char ch = (unsigned char)p[n];
            if (ch == 0 || ch == '\n') { fit = n; break; }
            int next = n + 1;
            while (p[next] && ((unsigned char)p[next] & 0xC0) == 0x80 && next - n < 4) next++; // whole UTF-8 char
            memcpy(ch_buf, p + n, (size_t)(next - n));
            ch_buf[next - n] = 0;
            w += text_w(f, ch_buf);
            if (n >= 1000) { fit = n; break; } // draw buffer limit
            if (w > width && n > 0) {
                fit = last_space > 0 ? last_space : n;
                break;
            }
            if (ch == ' ') last_space = n;
            n = next;
        }
        if (fn) fn(user, p, fit, lines);
        lines++;
        p += fit;
        if (*p == '\n') p++;
        else while (*p == ' ') p++; // the break swallows the spaces
    }
    return lines;
}

static int line_height(GW_Font* f) {
    int a, d, lh;
    GW_GetFontMetrics(f, &a, &d, &lh);
    return lh;
}

int GWUI_MeasureWrapped(GWUI* ui, const char* text, GW_Font* font, int width) {
    if (!font) font = ui->font;
    if (!text || !*text) return 0;
    return wrap_text(font, text, width, NULL, NULL) * line_height(font);
}

typedef struct {
    GWUI* ui;
    GW_Font* font;
    uint32_t color;
    int x, y, lh;
    int clip_y0, clip_y1;
} WrapDraw;

static void wrap_draw_line(void* user, const char* s, int len, int line) {
    WrapDraw* w = (WrapDraw*)user;
    int y = w->y + line * w->lh;
    if (y + w->lh < w->clip_y0 || y > w->clip_y1) return; // off screen
    char buf[1024];
    if (len >= (int)sizeof(buf)) len = (int)sizeof(buf) - 1;
    memcpy(buf, s, (size_t)len);
    buf[len] = 0;
    GW_DrawTextUTF8(w->ui->win, w->font, w->x, y, buf, w->color);
}

void GWUI_DrawTextWrapped(GWUI* ui, GWUI_Rect r, const char* text, GW_Font* font, uint32_t color) {
    if (!font) font = ui->font;
    if (!text || !*text) return;
    int saved[4];
    current_clip(ui, saved);
    GWUI_Rect clip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), r);
    if (clip.w <= 0 || clip.h <= 0) return;
    GW_SetClipRect(ui->win, clip.x, clip.y, clip.w, clip.h);
    WrapDraw w = {ui, font, color, r.x, r.y, line_height(font), clip.y, clip.y + clip.h};
    wrap_text(font, text, r.w, wrap_draw_line, &w);
    GW_SetClipRect(ui->win, saved[0], saved[1], saved[2], saved[3]);
}

int GWUI_Paragraph(GWUI* ui, const char* text, GW_Font* font, uint32_t color) {
    Container* c = top(ui);
    end_row(c, ui->t.spacing);
    int h = GWUI_MeasureWrapped(ui, text, font, c->body.w);
    if (h <= 0) return 0;
    GWUI_Rect r = rect_make(c->body.x, c->cur_y, c->body.w, h);
    GWUI_DrawTextWrapped(ui, r, text, font, color);
    c->cur_y += h + ui->t.spacing;
    c->max_y = imax(c->max_y, c->cur_y);
    return h;
}

void GWUI_Label(GWUI* ui, const char* text) { GWUI_LabelEx(ui, text, NULL, ui->t.text, GWUI_ALIGN_LEFT); }
void GWUI_LabelDim(GWUI* ui, const char* text) { GWUI_LabelEx(ui, text, NULL, ui->t.text_dim, GWUI_ALIGN_LEFT); }

/* ---- widgets ---------------------------------------------------------------------------------- */

static void hover_overlay(GWUI* ui, GWUI_Rect r, int hovered, int held, int radius) {
    if (held) GW_FillRoundRect(ui->win, r.x, r.y, r.w, r.h, radius, ui->t.pressed);
    else if (hovered) GW_FillRoundRect(ui->win, r.x, r.y, r.w, r.h, radius, ui->t.hover);
}

int GWUI_ButtonEx(GWUI* ui, const char* label, int style, GW_Image* icon) {
    GWUI_Rect r = GWUI_NextRect(ui);
    GWUI_Id id = GWUI_GetID(ui, label);
    int hovered, held;
    int clicked = GWUI_Interact(ui, id, r, &hovered, &held);
    if (hovered) ui->cursor = GW_CURSOR_HAND;
    uint32_t bg, fg;
    switch (style) {
        case GWUI_BUTTON_PRIMARY: bg = ui->t.accent; fg = ui->t.accent_text; break;
        case GWUI_BUTTON_DANGER:  bg = ui->t.danger; fg = 0xFFFFFFFF; break;
        case GWUI_BUTTON_FLAT:    bg = 0; fg = ui->t.text; break;
        default:                  bg = ui->t.panel_alt; fg = ui->t.text; break;
    }
    if (bg) GW_FillRoundRect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, bg);
    if (style == GWUI_BUTTON_NORMAL) GW_DrawRoundRect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, 1, ui->t.border);
    hover_overlay(ui, r, hovered, held, ui->t.radius);
    char vis[256];
    copy_label(vis, sizeof(vis), label);
    if (icon) {
        int isz = imin(r.h - 10, 18);
        int tw = vis[0] ? text_w(ui->font, vis) : 0;
        int total = isz + (tw ? 6 + tw : 0);
        int x = r.x + (r.w - total) / 2;
        GW_DrawImageTinted(ui->win, icon, x, r.y + (r.h - isz) / 2, isz, isz, fg);
        if (tw) GWUI_DrawText(ui, rect_make(x + isz + 6, r.y, r.w - (x + isz + 6 - r.x), r.h), vis, NULL, fg, GWUI_ALIGN_LEFT);
    } else {
        GWUI_DrawText(ui, rect_inset(r, 2), vis, NULL, fg, GWUI_ALIGN_CENTER);
    }
    return clicked;
}

int GWUI_Button(GWUI* ui, const char* label) { return GWUI_ButtonEx(ui, label, GWUI_BUTTON_NORMAL, NULL); }

int GWUI_Toggle(GWUI* ui, const char* label, int* value) {
    GWUI_Rect r = GWUI_NextRect(ui);
    GWUI_Id id = GWUI_GetID(ui, label);
    int hovered, held;
    int clicked = GWUI_Interact(ui, id, r, &hovered, &held);
    if (hovered) ui->cursor = GW_CURSOR_HAND;
    if (clicked && value) { *value = !*value; ui->again = 1; }
    int on = value && *value;
    int sw = 36, sh = 20;
    GWUI_Rect s = rect_make(r.x + r.w - sw, r.y + (r.h - sh) / 2, sw, sh);
    GW_FillRoundRect(ui->win, s.x, s.y, s.w, s.h, sh / 2, on ? ui->t.accent : ui->t.panel_alt);
    if (!on) GW_DrawRoundRect(ui->win, s.x, s.y, s.w, s.h, sh / 2, 1, ui->t.border);
    int knob = sh - 6;
    int kx = on ? s.x + s.w - knob - 3 : s.x + 3;
    GW_FillCircle(ui->win, kx + knob / 2, s.y + 3 + knob / 2, knob / 2, on ? 0xFFFFFFFF : ui->t.text_dim);
    if (hovered) GW_FillRoundRect(ui->win, s.x, s.y, s.w, s.h, sh / 2, ui->t.hover);
    GWUI_DrawText(ui, rect_make(r.x, r.y, imax(0, r.w - sw - 8), r.h), label, NULL, ui->t.text, GWUI_ALIGN_LEFT);
    return clicked;
}

int GWUI_Checkbox(GWUI* ui, const char* label, int* value) {
    GWUI_Rect r = GWUI_NextRect(ui);
    GWUI_Id id = GWUI_GetID(ui, label);
    int hovered, held;
    int clicked = GWUI_Interact(ui, id, r, &hovered, &held);
    if (hovered) ui->cursor = GW_CURSOR_HAND;
    if (clicked && value) { *value = !*value; ui->again = 1; }
    int on = value && *value;
    int bs = 18;
    GWUI_Rect b = rect_make(r.x, r.y + (r.h - bs) / 2, bs, bs);
    if (on) {
        GW_FillRoundRect(ui->win, b.x, b.y, bs, bs, 4, ui->t.accent);
        GW_DrawLineAA(ui->win, b.x + 4.0f, b.y + 9.5f, b.x + 7.5f, b.y + 13.0f, 2.0f, 0xFFFFFFFF);
        GW_DrawLineAA(ui->win, b.x + 7.5f, b.y + 13.0f, b.x + 14.0f, b.y + 5.5f, 2.0f, 0xFFFFFFFF);
    } else {
        GW_FillRoundRect(ui->win, b.x, b.y, bs, bs, 4, ui->t.panel_alt);
        GW_DrawRoundRect(ui->win, b.x, b.y, bs, bs, 4, 1, ui->t.border);
    }
    if (hovered) GW_FillRoundRect(ui->win, b.x, b.y, bs, bs, 4, ui->t.hover);
    GWUI_DrawText(ui, rect_make(r.x + bs + 8, r.y, imax(0, r.w - bs - 8), r.h), label, NULL, ui->t.text, GWUI_ALIGN_LEFT);
    return clicked;
}

/* text field helpers (byte offsets on UTF-8 boundaries) */
static int prev_char(const char* s, int i) {
    if (i <= 0) return 0;
    i--;
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80) i--;
    return i;
}

static int next_char(const char* s, int i) {
    int n = (int)strlen(s);
    if (i >= n) return n;
    i++;
    while (i < n && ((unsigned char)s[i] & 0xC0) == 0x80) i++;
    return i;
}

static int prefix_width(GW_Font* f, const char* s, int bytes) {
    char tmp[1024];
    int n = imin(bytes, (int)sizeof(tmp) - 1);
    memcpy(tmp, s, (size_t)n);
    tmp[n] = 0;
    return text_w(f, tmp);
}

static int insert_text(char* buf, int cap, int at, const char* ins) {
    int len = (int)strlen(buf), n = (int)strlen(ins);
    if (len + n >= cap) n = cap - 1 - len;
    if (n <= 0) return 0;
    while (n > 0 && ((unsigned char)ins[n] & 0xC0) == 0x80) n--; // keep whole chars
    memmove(buf + at + n, buf + at, (size_t)(len - at + 1));
    memcpy(buf + at, ins, (size_t)n);
    return n;
}

int GWUI_TextInput(GWUI* ui, const char* id_str, char* buf, int cap, const char* placeholder) {
    GWUI_Rect r = GWUI_NextRect(ui);
    GWUI_Id id = GWUI_GetID(ui, id_str);
    int hovered, held;
    GWUI_Interact(ui, id, r, &hovered, &held);
    if (hovered) ui->cursor = GW_CURSOR_IBEAM;
    int result = 0;
    int pad = 8;
    GWUI_Rect inner = rect_make(r.x + pad, r.y, imax(0, r.w - 2 * pad), r.h);

    if (ui->pressed && GWUI_MouseOver(ui, r)) {
        if (ui->focus != id) { ui->focus = id; ui->text_scroll = 0; ui->again = 1; }
        ui->focus_kept = 1;
        ui->select_all = ui->dbl;
        // Caret at the click position.
        int target = ui->mx - inner.x + ui->text_scroll, best = 0, i = 0, len = (int)strlen(buf);
        while (i <= len) {
            if (prefix_width(ui->font, buf, i) > target) break;
            best = i;
            if (i == len) break;
            i = next_char(buf, i);
        }
        ui->caret = best;
        ui->caret_t0 = GW_GetTicks();
    }

    int focused = ui->focus == id;
    if (focused) {
        ui->focus_kept |= !ui->pressed || GWUI_MouseOver(ui, r);
        int len = (int)strlen(buf);
        if (ui->caret > len) ui->caret = len;
        int changed = 0;
        if (key_pressed(ui, 'A', GW_MOD_CTRL)) ui->select_all = 1;
        if (key_pressed(ui, 'C', GW_MOD_CTRL)) GW_SetClipboardText(ui->win, buf);
        if (key_pressed(ui, 'X', GW_MOD_CTRL) && ui->select_all) {
            GW_SetClipboardText(ui->win, buf);
            buf[0] = 0; ui->caret = 0; ui->select_all = 0; changed = 1;
        }
        if (key_pressed(ui, 'V', GW_MOD_CTRL)) {
            char* clip = GW_GetClipboardText(ui->win);
            if (clip) {
                for (char* p = clip; *p; p++) if (*p == '\r' || *p == '\n' || *p == '\t') *p = ' ';
                if (ui->select_all) { buf[0] = 0; ui->caret = 0; ui->select_all = 0; }
                ui->caret += insert_text(buf, cap, ui->caret, clip);
                changed = 1;
                GW_Free(clip);
            }
        }
        if (ui->text_len > 0) {
            if (ui->select_all) { buf[0] = 0; ui->caret = 0; ui->select_all = 0; }
            ui->caret += insert_text(buf, cap, ui->caret, ui->text_in);
            changed = 1;
        }
        for (int k = 0; k < ui->nkeys; k++) {
            int key = ui->keys[k] & 0xFFFF;
            int mods = ui->keys[k] >> 16;
            if (mods & GW_MOD_CTRL) continue;
            len = (int)strlen(buf);
            switch (key) {
                case GW_KEY_BACKSPACE:
                    if (ui->select_all) { buf[0] = 0; ui->caret = 0; ui->select_all = 0; changed = 1; }
                    else if (ui->caret > 0) {
                        int p = prev_char(buf, ui->caret);
                        memmove(buf + p, buf + ui->caret, (size_t)(len - ui->caret + 1));
                        ui->caret = p; changed = 1;
                    }
                    break;
                case GW_KEY_DELETE:
                    if (ui->select_all) { buf[0] = 0; ui->caret = 0; ui->select_all = 0; changed = 1; }
                    else if (ui->caret < len) {
                        int n = next_char(buf, ui->caret);
                        memmove(buf + ui->caret, buf + n, (size_t)(len - n + 1));
                        changed = 1;
                    }
                    break;
                case GW_KEY_LEFT:  ui->caret = ui->select_all ? 0 : prev_char(buf, ui->caret); ui->select_all = 0; break;
                case GW_KEY_RIGHT: ui->caret = ui->select_all ? len : next_char(buf, ui->caret); ui->select_all = 0; break;
                case GW_KEY_HOME:  ui->caret = 0; ui->select_all = 0; break;
                case GW_KEY_END:   ui->caret = len; ui->select_all = 0; break;
                case GW_KEY_ENTER: result |= GWUI_TEXT_SUBMITTED; break;
                case GW_KEY_ESCAPE: ui->focus = 0; ui->again = 1; break;
            }
        }
        if (changed) result |= GWUI_TEXT_CHANGED;
        if (ui->nkeys || ui->text_len) ui->caret_t0 = GW_GetTicks();
    }
    focused = ui->focus == id;

    GW_FillRoundRect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, ui->t.panel_alt);
    GW_DrawRoundRect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, focused ? 2 : 1, focused ? ui->t.accent : ui->t.border);

    int saved[4];
    current_clip(ui, saved);
    GWUI_Rect clip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), inner);
    GW_SetClipRect(ui->win, clip.x, clip.y, clip.w, clip.h);
    int a, d, lh;
    GW_GetFontMetrics(ui->font, &a, &d, &lh);
    int ty = r.y + (r.h - lh) / 2;
    if (!buf[0] && !focused && placeholder) {
        GW_DrawTextUTF8(ui->win, ui->font, inner.x, ty, placeholder, ui->t.text_dim);
    } else {
        int cx = focused ? prefix_width(ui->font, buf, ui->caret) : 0;
        if (focused) {
            // Keep the caret visible.
            if (cx - ui->text_scroll > inner.w - 2) ui->text_scroll = cx - inner.w + 2;
            if (cx - ui->text_scroll < 0) ui->text_scroll = cx;
        }
        int scroll = focused ? ui->text_scroll : 0;
        if (focused && ui->select_all && buf[0])
            GW_FillRectBlend(ui->win, inner.x - scroll, ty, text_w(ui->font, buf), lh, ui->t.selection | 0xFF000000u);
        GW_DrawTextUTF8(ui->win, ui->font, inner.x - scroll, ty, buf, ui->t.text);
        if (focused && ((GW_GetTicks() - ui->caret_t0) / 530) % 2 == 0)
            GW_FillRect(ui->win, inner.x - scroll + cx, ty, 1, lh, ui->t.text & 0x00FFFFFFu);
    }
    GW_SetClipRect(ui->win, saved[0], saved[1], saved[2], saved[3]);
    return result;
}

static void draw_chevron(GWUI* ui, int cx, int cy, uint32_t color) {
    GW_DrawLineAA(ui->win, cx - 4.0f, cy - 2.0f, (float)cx, cy + 2.0f, 1.6f, color);
    GW_DrawLineAA(ui->win, (float)cx, cy + 2.0f, cx + 4.0f, cy - 2.0f, 1.6f, color);
}

#define POPUP_SEP_H 9

static int popup_is_sep(GWUI* ui, int i) { return ui->popup_kind == POPUP_MENU && ui->popup_items[i][0] == 0; }

// Called by the widget owning the open popup, every frame: copies its
// items and places the list (w wide) under anchor, or above it if there is
// no room below, kept inside the window horizontally.
static void popup_fill(GWUI* ui, int kind, const char** items, int count, int sel, const int* checked, GWUI_Rect anchor, int w) {
    ui->popup_drawn = 1;
    ui->popup_kind = kind;
    ui->popup_count = imin(imax(count, 0), POPUP_MAX);
    int ih = ui->t.row_height - 4, h = 8;
    for (int i = 0; i < ui->popup_count; i++) {
        copy_label(ui->popup_items[i], POPUP_ITEM_LEN, (items && items[i]) ? items[i] : "");
        ui->popup_checked[i] = (char)(checked && checked[i]);
        h += popup_is_sep(ui, i) ? POPUP_SEP_H : ih;
    }
    ui->popup_sel = sel;
    int ww, wh;
    GW_GetWindowSize(ui->win, &ww, &wh);
    int y = anchor.y + anchor.h + 4;
    if (y + h > wh && anchor.y - h - 4 >= 0) y = anchor.y - h - 4; // open upwards
    int x = anchor.x;
    if (x + w > ww) x = imax(0, ww - w);
    ui->popup_rect = rect_make(x, y, w, h);
}

int GWUI_Select(GWUI* ui, const char* id_str, const char** items, int count, int* selected) {
    GWUI_Rect r = GWUI_NextRect(ui);
    GWUI_Id id = GWUI_GetID(ui, id_str);
    int changed = 0;
    if (ui->popup_chosen_id == id) {
        if (selected && *selected != ui->popup_chosen) { *selected = ui->popup_chosen; changed = 1; }
        ui->popup_chosen_id = 0;
    }
    int hovered, held;
    int clicked = GWUI_Interact(ui, id, r, &hovered, &held);
    if (hovered) ui->cursor = GW_CURSOR_HAND;
    if (clicked) { ui->popup = (ui->popup == id) ? 0 : id; ui->popup_pressing = 0; ui->again = 1; }

    int sel = selected ? *selected : -1;
    GW_FillRoundRect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, ui->t.panel_alt);
    GW_DrawRoundRect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, 1, ui->popup == id ? ui->t.accent : ui->t.border);
    hover_overlay(ui, r, hovered, held, ui->t.radius);
    const char* cur = (sel >= 0 && sel < count && items) ? items[sel] : "";
    GWUI_DrawText(ui, rect_make(r.x + 8, r.y, imax(0, r.w - 30), r.h), cur, NULL, ui->t.text, GWUI_ALIGN_LEFT);
    draw_chevron(ui, r.x + r.w - 14, r.y + r.h / 2, ui->t.text_dim);

    if (ui->popup == id) popup_fill(ui, POPUP_SELECT, items, count, sel, NULL, r, r.w);
    return changed;
}

static void draw_popup_and_input(GWUI* ui) {
    if (!ui->popup) { ui->popup_valid_prev = 0; ui->popup_pressing = 0; return; }
    GWUI_Rect pr = ui->popup_rect;
    int ih = ui->t.row_height - 4;
    // body, border and shadow in one pass
    GW_FillRoundRectWithShadow(ui->win, pr.x, pr.y, pr.w, pr.h, ui->t.radius, ui->t.panel, ui->t.border, 10, 0, 4, 0x60000000);
    int inside = rect_contains(pr, ui->mx, ui->my);
    if (ui->pressed && inside) ui->popup_pressing = 1;
    int iy = pr.y + 4;
    for (int i = 0; i < ui->popup_count; i++) {
        if (popup_is_sep(ui, i)) {
            GW_FillRectBlend(ui->win, pr.x + 10, iy + POPUP_SEP_H / 2, pr.w - 20, 1, ui->t.border);
            iy += POPUP_SEP_H;
            continue;
        }
        GWUI_Rect ir = rect_make(pr.x + 4, iy, pr.w - 8, ih);
        iy += ih;
        int over = rect_contains(ir, ui->mx, ui->my);
        if (i == ui->popup_sel) GW_FillRoundRect(ui->win, ir.x, ir.y, ir.w, ir.h, 4, ui->t.selection);
        if (over) { GW_FillRoundRect(ui->win, ir.x, ir.y, ir.w, ir.h, 4, ui->t.hover); ui->cursor = GW_CURSOR_HAND; }
        int tx = ir.x + 8;
        if (ui->popup_kind == POPUP_MULTI) {
            int bs = 14, by = ir.y + (ir.h - bs) / 2;
            if (ui->popup_checked[i]) {
                GW_FillRoundRect(ui->win, tx, by, bs, bs, 3, ui->t.accent);
                GW_DrawLineAA(ui->win, tx + 3.0f, by + 7.5f, tx + 6.0f, by + 10.5f, 1.6f, 0xFFFFFFFF);
                GW_DrawLineAA(ui->win, tx + 6.0f, by + 10.5f, tx + 11.0f, by + 4.0f, 1.6f, 0xFFFFFFFF);
            } else {
                GW_DrawRoundRect(ui->win, tx, by, bs, bs, 3, 1, ui->t.text_dim);
            }
            tx += bs + 8;
        }
        GWUI_DrawText(ui, rect_make(tx, ir.y, imax(0, ir.x + ir.w - 8 - tx), ir.h), ui->popup_items[i], NULL, ui->t.text, GWUI_ALIGN_LEFT);
        if (over && ui->released && ui->popup_pressing) {
            ui->popup_chosen_id = ui->popup;
            ui->popup_chosen = i;
            ui->again = 1;
            if (ui->popup_kind == POPUP_MULTI) ui->popup_checked[i] = (char)!ui->popup_checked[i]; // stays open
            else ui->popup = 0;
        }
    }
    if (ui->released) ui->popup_pressing = 0;
    // A press outside the popup closes it (the owner's own click toggles it
    // in GWUI_Select, which ran before this).
    if (ui->popup && ui->pressed && !inside && ui->hot != ui->popup) { ui->popup = 0; ui->again = 1; }
    if (ui->popup && inside && ui->active == 0 && ui->pressed) ui->active = VOID_ID; // the press belongs to the popup
    ui->popup_rect_prev = pr;
    ui->popup_valid_prev = ui->popup != 0;
}

int GWUI_Tabs(GWUI* ui, const char** labels, int count, int* active) {
    GWUI_Rect r = GWUI_NextRect(ui);
    int changed = 0;
    int x = r.x;
    for (int i = 0; i < count; i++) {
        char vis[128];
        copy_label(vis, sizeof(vis), labels[i]);
        int w = text_w(ui->font, vis) + 2 * 14;
        GWUI_Rect tr = rect_make(x, r.y, w, r.h);
        GWUI_PushIDInt(ui, i);
        GWUI_Id id = GWUI_GetID(ui, labels[i]);
        GWUI_PopID(ui);
        int hovered, held;
        if (GWUI_Interact(ui, id, tr, &hovered, &held) && active && *active != i) { *active = i; changed = 1; ui->again = 1; }
        if (hovered) ui->cursor = GW_CURSOR_HAND;
        int on = active && *active == i;
        hover_overlay(ui, tr, hovered && !on, held, 4);
        GWUI_DrawText(ui, tr, vis, NULL, on ? ui->t.text : ui->t.text_dim, GWUI_ALIGN_CENTER);
        if (on) GW_FillRoundRect(ui->win, tr.x + 6, tr.y + tr.h - 3, tr.w - 12, 3, 1, ui->t.accent);
        x += w + 2;
    }
    GW_FillRectBlend(ui->win, r.x, r.y + r.h - 1, r.w, 1, ui->t.border);
    return changed;
}

int GWUI_Selectable(GWUI* ui, const char* label, int selected) {
    GWUI_Rect r = GWUI_NextRect(ui);
    GWUI_Id id = GWUI_GetID(ui, label);
    int hovered, held;
    int clicked = GWUI_Interact(ui, id, r, &hovered, &held);
    if (hovered) ui->cursor = GW_CURSOR_HAND;
    if (selected) GW_FillRoundRect(ui->win, r.x, r.y, r.w, r.h, 4, ui->t.selection);
    hover_overlay(ui, r, hovered, held, 4);
    GWUI_DrawText(ui, rect_make(r.x + 8, r.y, imax(0, r.w - 16), r.h), label, NULL, ui->t.text, GWUI_ALIGN_LEFT);
    return clicked;
}

void GWUI_Icon(GWUI* ui, GW_Image* img, int size, uint32_t tint) {
    GWUI_Rect r = GWUI_NextRect(ui);
    if (!img) return;
    if (size <= 0) size = imin(r.w, r.h);
    int x = r.x + (r.w - size) / 2, y = r.y + (r.h - size) / 2;
    if (tint) GW_DrawImageTinted(ui->win, img, x, y, size, size, tint);
    else GW_DrawImage(ui->win, img, x, y, size, size, 0, 0, 0, 0, 0, 0);
}

void GWUI_Badge(GWUI* ui, const char* text, uint32_t color) {
    GWUI_Rect r = GWUI_NextRect(ui);
    GW_Font* f = ui->small ? ui->small : ui->font;
    char vis[128];
    copy_label(vis, sizeof(vis), text);
    int tw = text_w(f, vis);
    int h = ui->small_line_h + 6;
    int w = imin(r.w, tw + 16);
    GWUI_Rect b = rect_make(r.x, r.y + (r.h - h) / 2, w, h);
    GW_FillRoundRect(ui->win, b.x, b.y, b.w, b.h, h / 2, with_alpha(color, 0x33));
    GWUI_DrawText(ui, b, vis, f, color | 0xFF000000u, GWUI_ALIGN_CENTER);
}

void GWUI_Progress(GWUI* ui, float value, uint32_t color) {
    GWUI_Rect r = GWUI_NextRect(ui);
    if (value < 0) value = 0;
    if (value > 1) value = 1;
    int h = 6;
    int y = r.y + (r.h - h) / 2;
    GW_FillRoundRect(ui->win, r.x, y, r.w, h, h / 2, ui->t.panel_alt);
    int fw = (int)(r.w * value + 0.5f);
    if (fw > 0) GW_FillRoundRect(ui->win, r.x, y, imax(fw, h), h, h / 2, color ? color : ui->t.accent);
}

/* ==== Extensions (feature/ui-widgets) ======================================= */

/* ---- rects and images ------------------------------------------------------------ */

int GWUI_RectContains(GWUI_Rect r, int x, int y) { return rect_contains(r, x, y); }

GWUI_Rect GWUI_FitRect(GWUI_Rect r, int w, int h) {
    if (w <= 0 || h <= 0 || r.w <= 0 || r.h <= 0) return rect_make(r.x + r.w / 2, r.y + r.h / 2, 0, 0);
    // Compare w/h with r.w/r.h without floats: w * r.h vs h * r.w.
    long long a = (long long)w * r.h, b = (long long)h * r.w;
    int fw = r.w, fh = r.h;
    if (a > b) fh = (int)((long long)r.w * h / w); // wider than r: full width
    else fw = (int)((long long)r.h * w / h);       // taller: full height
    return rect_make(r.x + (r.w - fw) / 2, r.y + (r.h - fh) / 2, fw, fh);
}

void GWUI_DrawImageFit(GWUI* ui, GWUI_Rect r, GW_Image* img, float zoom) {
    if (!ui || !img || img->w <= 0 || img->h <= 0) return;
    if (!(zoom > 0)) zoom = 1.0f;
    GWUI_Rect f = GWUI_FitRect(r, img->w, img->h);
    int dw = (int)(f.w * zoom + 0.5f), dh = (int)(f.h * zoom + 0.5f);
    if (dw <= 0 || dh <= 0) return;
    int saved[4];
    current_clip(ui, saved);
    GWUI_Rect clip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), r);
    if (clip.w > 0 && clip.h > 0) {
        GW_SetClipRect(ui->win, clip.x, clip.y, clip.w, clip.h);
        GW_DrawImage(ui->win, img, r.x + (r.w - dw) / 2, r.y + (r.h - dh) / 2, dw, dh, 0, 0, img->w, img->h, 0, 0);
        GW_SetClipRect(ui->win, saved[0], saved[1], saved[2], saved[3]);
    }
}

int GWUI_WheelZoom(GWUI* ui, GWUI_Rect r, float* zoom, float min_zoom, float max_zoom) {
    if (!ui || !zoom || !ui->wheel || !GWUI_MouseOver(ui, r)) return 0;
    float old = *zoom;
    float z = old * powf(1.1f, (float)ui->wheel / 120.0f);
    if (z < min_zoom) z = min_zoom;
    if (z > max_zoom) z = max_zoom;
    ui->wheel = 0; // taken
    if (z == old) return 0;
    *zoom = z;
    ui->again = 1;
    return 1;
}

/* ---- splitter / scrollbar ------------------------------------------------------------ */

int GWUI_Splitter(GWUI* ui, const char* id_str, GWUI_Rect r, int dir, int* pos,
                  int min_a, int min_b, GWUI_Rect* a, GWUI_Rect* b) {
    int horiz = dir != GWUI_SPLIT_TOP_BOTTOM; // panes side by side, bar dragged along x
    int len = horiz ? r.w : r.h;
    int bar = imax(4, ui->t.spacing);
    int p = pos ? *pos : len / 2;
    int lo = imax(0, min_a), hi = imax(lo, len - bar - imax(0, min_b));
    hi = imin(hi, imax(0, len - bar));
    lo = imin(lo, hi);
    GWUI_Id id = GWUI_GetID(ui, id_str);
    GWUI_Rect barr = horiz ? rect_make(r.x + p, r.y, bar, r.h) : rect_make(r.x, r.y + p, r.w, bar);
    GWUI_Rect hit = horiz ? rect_make(barr.x - 2, barr.y, barr.w + 4, barr.h) : rect_make(barr.x, barr.y - 2, barr.w, barr.h + 4);
    int hovered = 0, held = 0;
    GWUI_Interact(ui, id, hit, &hovered, &held);
    int m = horiz ? ui->mx : ui->my;
    if (ui->active == id && ui->pressed) { ui->drag_m0 = m; ui->drag_off0 = p; }
    if (held) p = ui->drag_off0 + (m - ui->drag_m0);
    if (p < lo) p = lo;
    if (p > hi) p = hi;
    if (hovered || held) ui->cursor = horiz ? GW_CURSOR_SIZE_WE : GW_CURSOR_SIZE_NS;
    int changed = pos && *pos != p;
    if (changed) { *pos = p; ui->again = 1; }
    barr = horiz ? rect_make(r.x + p, r.y, bar, r.h) : rect_make(r.x, r.y + p, r.w, bar);
    if (hovered || held) GW_FillRectBlend(ui->win, barr.x, barr.y, barr.w, barr.h, with_alpha(ui->t.accent, held ? 0xC0 : 0x70));
    else if (horiz) GW_FillRectBlend(ui->win, barr.x + bar / 2, barr.y, 1, barr.h, ui->t.border);
    else GW_FillRectBlend(ui->win, barr.x, barr.y + bar / 2, barr.w, 1, ui->t.border);
    if (a) *a = horiz ? rect_make(r.x, r.y, p, r.h) : rect_make(r.x, r.y, r.w, p);
    if (b) *b = horiz ? rect_make(r.x + p + bar, r.y, imax(0, r.w - p - bar), r.h)
                      : rect_make(r.x, r.y + p + bar, r.w, imax(0, r.h - p - bar));
    return changed;
}

int GWUI_Scrollbar(GWUI* ui, const char* id_str, GWUI_Rect r, int vertical, int content, int view, int* offset) {
    if (!ui || !offset) return 0;
    int old = *offset;
    // The wheel over the bar itself scrolls it (vertical bars).
    if (vertical && ui->wheel && content > view && GWUI_MouseOver(ui, r)) {
        *offset -= ui->wheel * ui->t.row_height * 3 / 120;
        ui->wheel = 0;
    }
    scrollbar_impl(ui, GWUI_GetID(ui, id_str), r, vertical, content, view, offset);
    if (*offset != old) { ui->again = 1; return 1; }
    return 0;
}

/* ---- drop-down menus -------------------------------------------------------------------- */

int GWUI_MenuButton(GWUI* ui, const char* label, const char** items, int count) {
    GWUI_Rect r = GWUI_NextRect(ui);
    GWUI_Id id = GWUI_GetID(ui, label);
    int chosen = -1;
    if (ui->popup_chosen_id == id) { chosen = ui->popup_chosen; ui->popup_chosen_id = 0; }
    int hovered, held;
    if (GWUI_Interact(ui, id, r, &hovered, &held)) { ui->popup = (ui->popup == id) ? 0 : id; ui->popup_pressing = 0; ui->again = 1; }
    if (hovered) ui->cursor = GW_CURSOR_HAND;
    GW_FillRoundRect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, ui->t.panel_alt);
    GW_DrawRoundRect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, 1, ui->popup == id ? ui->t.accent : ui->t.border);
    hover_overlay(ui, r, hovered, held, ui->t.radius);
    GWUI_DrawText(ui, rect_make(r.x + 8, r.y, imax(0, r.w - 30), r.h), label, NULL, ui->t.text, GWUI_ALIGN_CENTER);
    draw_chevron(ui, r.x + r.w - 14, r.y + r.h / 2, ui->t.text_dim);
    if (ui->popup == id) {
        int w = r.w;
        for (int i = 0; i < count && i < POPUP_MAX; i++)
            if (items && items[i]) w = imax(w, text_w(ui->font, items[i]) + 32);
        popup_fill(ui, POPUP_MENU, items, count, -1, NULL, r, w);
    }
    return chosen;
}

int GWUI_MultiSelect(GWUI* ui, const char* id_str, const char** items, int count, int* checked) {
    GWUI_Rect r = GWUI_NextRect(ui);
    GWUI_Id id = GWUI_GetID(ui, id_str);
    int changed = 0;
    if (ui->popup_chosen_id == id) {
        int i = ui->popup_chosen;
        if (checked && i >= 0 && i < count) { checked[i] = !checked[i]; changed = 1; }
        ui->popup_chosen_id = 0;
    }
    int hovered, held;
    if (GWUI_Interact(ui, id, r, &hovered, &held)) { ui->popup = (ui->popup == id) ? 0 : id; ui->popup_pressing = 0; ui->again = 1; }
    if (hovered) ui->cursor = GW_CURSOR_HAND;
    GW_FillRoundRect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, ui->t.panel_alt);
    GW_DrawRoundRect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, 1, ui->popup == id ? ui->t.accent : ui->t.border);
    hover_overlay(ui, r, hovered, held, ui->t.radius);
    // The field lists the checked items ("a, b, c", cut with "...").
    char sum[512];
    int n = 0, any = 0;
    sum[0] = 0;
    for (int i = 0; i < count && checked && items; i++) {
        if (!checked[i] || !items[i]) continue;
        char vis[POPUP_ITEM_LEN];
        copy_label(vis, sizeof(vis), items[i]);
        int k = (int)strlen(vis);
        if (n + k + 3 >= (int)sizeof(sum)) break;
        if (any) { memcpy(sum + n, ", ", 2); n += 2; }
        memcpy(sum + n, vis, (size_t)k + 1);
        n += k;
        any = 1;
    }
    GWUI_DrawText(ui, rect_make(r.x + 8, r.y, imax(0, r.w - 30), r.h), any ? sum : "-", NULL,
                  any ? ui->t.text : ui->t.text_dim, GWUI_ALIGN_LEFT);
    draw_chevron(ui, r.x + r.w - 14, r.y + r.h / 2, ui->t.text_dim);
    if (ui->popup == id) popup_fill(ui, POPUP_MULTI, items, count, -1, checked, r, r.w);
    return changed;
}

/* ---- modal view ------------------------------------------------------------------------------ */

int GWUI_BeginModal(GWUI* ui, const char* title, int w, int h, int* open) {
    if (!ui || (open && !*open) || ui->modal_depth > 0) return 0;
    int ww, wh;
    GW_GetWindowSize(ui->win, &ww, &wh);
    if (!ui->modal_block) {
        // Just opened: the view behind loses the text focus and any popup.
        ui->focus = 0;
        ui->focus_at_begin = 0;
        ui->popup = 0;
        ui->popup_valid_prev = 0;
    }
    if (w <= 0) w = ww * 2 / 3;
    if (h <= 0) h = wh * 2 / 3;
    w = imax(0, imin(w, ww - 32));
    h = imax(0, imin(h, wh - 32));
    GWUI_Rect card = rect_make((ww - w) / 2, (wh - h) / 2, w, h);
    current_clip(ui, ui->modal_clip);
    GW_ResetClipRect(ui->win);
    GW_FillRectBlend(ui->win, 0, 0, ww, wh, 0x8C000000);
    GW_FillRoundRectWithShadow(ui->win, card.x, card.y, card.w, card.h, ui->t.radius + 2, ui->t.panel, ui->t.border,
                               18, 0, 6, 0x70000000);
    ui->modal_depth = 1;
    ui->modal_drawn = 1;
    ui->modal_rect = card;
    ui->modal_open = open;
    int pad = ui->t.padding, th = ui->t.row_height + 8;
    GWUI_DrawText(ui, rect_make(card.x + pad, card.y, imax(0, card.w - 2 * pad - (open ? th : 0)), th),
                  title ? title : "", NULL, ui->t.text, GWUI_ALIGN_LEFT);
    GW_FillRectBlend(ui->win, card.x + 1, card.y + th, imax(0, card.w - 2), 1, ui->t.border);
    if (open) {
        GWUI_Rect cb = rect_make(card.x + card.w - th + 6, card.y + 6, th - 12, th - 12);
        GWUI_Id cid = hash_str(0x4D6F64u, title ? title : "");
        int hovered, held;
        if (GWUI_Interact(ui, cid, cb, &hovered, &held)) { *open = 0; ui->again = 1; }
        if (hovered) ui->cursor = GW_CURSOR_HAND;
        hover_overlay(ui, cb, hovered, held, 4);
        float cx = cb.x + cb.w * 0.5f, cy = cb.y + cb.h * 0.5f;
        GW_DrawLineAA(ui->win, cx - 4.5f, cy - 4.5f, cx + 4.5f, cy + 4.5f, 1.6f, ui->t.text_dim);
        GW_DrawLineAA(ui->win, cx - 4.5f, cy + 4.5f, cx + 4.5f, cy - 4.5f, 1.6f, ui->t.text_dim);
    }
    GWUI_Rect body = rect_make(card.x + pad, card.y + th + pad, imax(0, w - 2 * pad), imax(0, h - th - 2 * pad));
    push_container(ui, card, body, -1);
    return 1;
}

void GWUI_EndModal(GWUI* ui) {
    if (!ui || ui->modal_depth <= 0) return;
    pop_container(ui);
    ui->modal_depth = 0;
    int* open = ui->modal_open;
    if (open && *open) {
        // A press outside the card closes it, unless it lands on a popup
        // opened from inside the modal.
        int on_popup = ui->popup && (rect_contains(ui->popup_rect, ui->mx, ui->my) ||
                                     (ui->popup_valid_prev && rect_contains(ui->popup_rect_prev, ui->mx, ui->my)));
        if (ui->pressed && !rect_contains(ui->modal_rect, ui->mx, ui->my) && !on_popup) { *open = 0; ui->again = 1; }
        // Esc closes it, unless a text field had the focus (Esc leaves the field first).
        if (!ui->focus_at_begin && key_pressed(ui, GW_KEY_ESCAPE, 0)) { *open = 0; ui->again = 1; }
    }
    ui->modal_still_open = !open || *open;
    GW_SetClipRect(ui->win, ui->modal_clip[0], ui->modal_clip[1], ui->modal_clip[2], ui->modal_clip[3]);
}

/* ---- table view ------------------------------------------------------------------------------- */

#define TABLE_MIN_SHARE 40   // narrowest width a column of width 0 gets
#define TABLE_MIN_COL   24   // narrowest width a column can be resized to
#define TABLE_CELL_PAD  6

void GWUI_BeginTable(GWUI* ui, const char* id_str, GWUI_Rect r, GWUI_Column* cols, int ncols,
                     int nrows, int row_height, int* first, int* end) {
    if (first) *first = 0;
    if (end) *end = 0;
    if (!ui) return;
    if (ui->tb.active) GWUI_EndTable(ui);
    Table* tb = &ui->tb;
    memset(tb, 0, sizeof(*tb));
    if (!cols) ncols = 0;
    ncols = imax(0, imin(ncols, MAX_COLS));
    nrows = imax(0, nrows);
    tb->id = GWUI_GetID(ui, id_str);
    tb->r = r;
    tb->cols = cols;
    tb->ncols = ncols;
    tb->nrows = nrows;
    tb->row_h = row_height > 0 ? row_height : ui->t.row_height;
    tb->header_h = ui->t.row_height;
    tb->row = -1;

    // Scrollbars: vertical if the rows do not fit, horizontal if the columns do not.
    int bar = ui->t.scrollbar_width + 4;
    int fixed = 0, zeros = 0;
    for (int c = 0; c < ncols; c++) {
        if (cols[c].width > 0) fixed += cols[c].width;
        else zeros++;
    }
    int content_h = (int)imin(nrows, 0x7FFFFFFF / tb->row_h) * tb->row_h;
    int inner_w = imax(0, r.w - 2), inner_h = imax(0, r.h - tb->header_h - 1);
    tb->vbar = content_h > inner_h;
    int avail = imax(0, inner_w - (tb->vbar ? bar : 0));
    tb->hbar = fixed + zeros * TABLE_MIN_SHARE > avail;
    if (tb->hbar && !tb->vbar && content_h > inner_h - bar) { tb->vbar = 1; avail = imax(0, inner_w - bar); }
    int view_h = imax(0, inner_h - (tb->hbar ? bar : 0));
    int share = zeros ? imax(TABLE_MIN_SHARE, (avail - fixed) / zeros) : 0;
    tb->view = rect_make(r.x + 1, r.y + tb->header_h, avail, view_h);

    ScrollSlot* sy = scroll_slot(ui, tb->id, 1);
    ScrollSlot* sx = scroll_slot(ui, tb->id ^ 0x7AB1E000u, 1);
    tb->sy = (int)(sy - ui->scrolls);
    tb->sx = (int)(sx - ui->scrolls);
    // Wheel over the table scrolls its rows (before laying them out).
    sy->view_h = view_h;
    sy->content_h = content_h;
    if (ui->wheel && GWUI_MouseOver(ui, r)) {
        sy->offset -= ui->wheel * tb->row_h * 3 / 120;
        ui->wheel = 0;
        ui->again = 1;
    }
    clamp_scroll(sy);

    // Column positions (zero-width columns share the free width; the last
    // one takes the rounding remainder).
    int x, last_zero = -1;
    for (int c = 0; c < ncols; c++) {
        tb->col_w[c] = cols[c].width > 0 ? cols[c].width : share;
        if (cols[c].width <= 0) last_zero = c;
    }
    if (last_zero >= 0 && !tb->hbar) {
        int sum = 0;
        for (int c = 0; c < ncols; c++) if (c != last_zero) sum += tb->col_w[c];
        tb->col_w[last_zero] = imax(TABLE_MIN_SHARE, avail - sum);
    }
    tb->total_w = 0;
    for (int c = 0; c < ncols; c++) tb->total_w += tb->col_w[c];
    sx->view_h = avail;
    sx->content_h = tb->total_w;
    clamp_scroll(sx);
    x = tb->view.x - sx->offset;
    for (int c = 0; c < ncols; c++) { tb->col_x[c] = x; x += tb->col_w[c]; }

    // Background and header.
    GW_FillRoundRect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, ui->t.panel);
    int saved[4];
    current_clip(ui, saved);
    GWUI_Rect hr = rect_make(r.x, r.y, r.w, tb->header_h);
    GWUI_Rect hclip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), hr);
    if (hclip.w > 0 && hclip.h > 0) {
        GW_SetClipRect(ui->win, hclip.x, hclip.y, hclip.w, hclip.h);
        GW_FillRoundRect(ui->win, r.x, r.y, r.w, tb->header_h + ui->t.radius * 2, ui->t.radius, ui->t.panel_alt);
        GW_FillRectBlend(ui->win, r.x, r.y + tb->header_h - 1, r.w, 1, ui->t.border);
        GWUI_Rect hview = rect_intersect(hclip, rect_make(tb->view.x, r.y, tb->view.w, tb->header_h));
        GW_SetClipRect(ui->win, hview.x, hview.y, hview.w, hview.h);
        for (int c = 0; c < ncols; c++) {
            GWUI_Rect cr = rect_make(tb->col_x[c] + TABLE_CELL_PAD, r.y, imax(0, tb->col_w[c] - 2 * TABLE_CELL_PAD), tb->header_h);
            if (cols[c].title) GWUI_DrawText(ui, cr, cols[c].title, NULL, ui->t.text_dim, cols[c].align);
            if (c < ncols - 1) GW_FillRectBlend(ui->win, tb->col_x[c] + tb->col_w[c] - 1, r.y + 6, 1, imax(0, tb->header_h - 12), ui->t.border);
            if (cols[c].width <= 0) continue;
            // Resize a fixed-width column by dragging its right edge.
            GWUI_Rect grip = rect_make(tb->col_x[c] + tb->col_w[c] - 4, r.y, 8, tb->header_h);
            GWUI_Id gid = hash_int(tb->id ^ 0xC0105EEDu, c);
            int hovered = 0, held = 0;
            GWUI_Interact(ui, gid, grip, &hovered, &held);
            if (hovered || held) ui->cursor = GW_CURSOR_SIZE_WE;
            if (ui->active == gid && ui->pressed) { ui->drag_m0 = ui->mx; ui->drag_off0 = cols[c].width; }
            if (held) {
                int nw = imax(TABLE_MIN_COL, ui->drag_off0 + ui->mx - ui->drag_m0);
                if (nw != cols[c].width) { cols[c].width = nw; ui->again = 1; }
            }
        }
        GW_SetClipRect(ui->win, saved[0], saved[1], saved[2], saved[3]);
    }

    // The rows are a container clipped to the viewport.
    push_container(ui, tb->view, tb->view, -1);
    tb->active = 1;
    if (first) *first = imin(nrows, sy->offset / tb->row_h);
    if (end) *end = imin(nrows, (sy->offset + view_h + tb->row_h - 1) / tb->row_h);
}

// A press on the row that no widget in it took selects the row: claimed
// after its cells ran (on release, GWUI_TableRow reports the click).
static void table_finish_row(GWUI* ui) {
    Table* tb = &ui->tb;
    if (tb->row < 0) return;
    GWUI_Interact(ui, tb->row_id, tb->row_r, NULL, NULL);
    tb->row = -1;
}

int GWUI_TableRow(GWUI* ui, int row, int selected) {
    Table* tb = &ui->tb;
    if (!ui || !tb->active) return 0;
    table_finish_row(ui);
    int y = tb->view.y + row * tb->row_h - ui->scrolls[tb->sy].offset;
    GWUI_Rect rr = rect_make(tb->view.x, y, tb->view.w, tb->row_h);
    GWUI_Id rid = hash_int(tb->id ^ 0x0F0F0F0Fu, row);
    tb->row = row;
    tb->row_r = rr;
    tb->row_id = rid;
    int over = GWUI_MouseOver(ui, rr);
    int clicked = ui->released && ui->active == rid && over;
    int hovered = over && (ui->active == 0 || ui->active == rid);
    if (hovered) ui->hot = rid;
    if (selected) GW_FillRectBlend(ui->win, rr.x, rr.y, rr.w, rr.h, ui->t.selection);
    else if (row & 1) GW_FillRectBlend(ui->win, rr.x, rr.y, rr.w, rr.h, with_alpha(ui->t.panel_alt, 0x90));
    if (ui->active == rid && ui->down) GW_FillRectBlend(ui->win, rr.x, rr.y, rr.w, rr.h, ui->t.pressed);
    else if (hovered) GW_FillRectBlend(ui->win, rr.x, rr.y, rr.w, rr.h, ui->t.hover);
    if (clicked) ui->again = 1;
    // Layout: the next cells are this row's columns.
    Container* c = top(ui);
    c->has_row = 1;
    c->fixed_cols = 1;
    c->row_count = imax(1, tb->ncols);
    c->row_h = tb->row_h;
    c->row_item = 0;
    c->row_y = y;
    c->cur_y = y;
    for (int i = 0; i < c->row_count; i++) {
        c->col_x[i] = tb->ncols ? tb->col_x[i] + TABLE_CELL_PAD : rr.x;
        c->col_w[i] = tb->ncols ? imax(0, tb->col_w[i] - 2 * TABLE_CELL_PAD) : rr.w;
    }
    return clicked;
}

GWUI_Rect GWUI_TableCell(GWUI* ui, int col) {
    Table* tb = &ui->tb;
    if (!ui || !tb->active || tb->row < 0 || col < 0 || col >= tb->ncols) return rect_make(0, 0, 0, 0);
    return rect_make(tb->col_x[col] + TABLE_CELL_PAD, tb->row_r.y, imax(0, tb->col_w[col] - 2 * TABLE_CELL_PAD), tb->row_h);
}

void GWUI_TableText(GWUI* ui, int col, const char* text, uint32_t color) {
    Table* tb = &ui->tb;
    if (!ui || !tb->active || tb->row < 0 || col < 0 || col >= tb->ncols || !text) return;
    GWUI_DrawText(ui, GWUI_TableCell(ui, col), text, NULL, color ? color : ui->t.text, tb->cols[col].align);
    Container* c = top(ui);
    if (c->fixed_cols && c->row_item == col) c->row_item = (col + 1) % c->row_count;
}

void GWUI_EndTable(GWUI* ui) {
    Table* tb = &ui->tb;
    if (!ui || !tb->active) return;
    table_finish_row(ui);
    pop_container(ui);
    tb->active = 0;
    ScrollSlot* sy = &ui->scrolls[tb->sy];
    ScrollSlot* sx = &ui->scrolls[tb->sx];
    int sbw = ui->t.scrollbar_width;
    if (tb->vbar)
        scrollbar_impl(ui, tb->id ^ 0x5C5C5C5Cu, rect_make(tb->view.x + tb->view.w + 2, tb->view.y + 2, sbw, imax(0, tb->view.h - 4)),
                       1, sy->content_h, sy->view_h, &sy->offset);
    if (tb->hbar)
        scrollbar_impl(ui, tb->id ^ 0x5D5D5D5Du, rect_make(tb->view.x + 2, tb->view.y + tb->view.h + 2, imax(0, tb->view.w - 4), sbw),
                       0, sx->content_h, sx->view_h, &sx->offset);
    GW_DrawRoundRect(ui->win, tb->r.x, tb->r.y, tb->r.w, tb->r.h, ui->t.radius, 1, ui->t.border);
}

/* ---- text area (gap buffer) ---------------------------------------------------------------------- */

#define TA_PAD      6
#define TA_LINE_MAX 4096   // bytes of a line that are drawn and measured

static int ta_cont(char c) { return ((unsigned char)c & 0xC0) == 0x80; }
static int ta_word(char c) {
    unsigned char u = (unsigned char)c;
    return u >= 0x80 || u == '_' || (u >= '0' && u <= '9') || (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z');
}

static size_t ta_next(const GW_GapBuffer* b, size_t pos) {
    size_t len = GW_GapBufferLength(b);
    if (pos >= len) return len;
    pos++;
    while (pos < len && ta_cont(GW_GapBufferAt(b, pos))) pos++;
    return pos;
}

static size_t ta_prev(const GW_GapBuffer* b, size_t pos) {
    if (pos == 0) return 0;
    pos--;
    while (pos > 0 && ta_cont(GW_GapBufferAt(b, pos))) pos--;
    return pos;
}

static void ta_push_line(GWUI* ui, size_t start) {
    if (ui->ta_n == ui->ta_cap) {
        int cap = ui->ta_cap ? ui->ta_cap * 2 : 256;
        size_t* p = (size_t*)realloc(ui->ta_lines, (size_t)cap * sizeof(size_t));
        if (!p) return;
        ui->ta_lines = p;
        ui->ta_cap = cap;
    }
    ui->ta_lines[ui->ta_n++] = start;
}

// Line starts of b; rebuilt only when the buffer or its contents changed.
static void ta_index(GWUI* ui, const GW_GapBuffer* b) {
    size_t len = GW_GapBufferLength(b);
    if (ui->ta_buf == b && ui->ta_version == GW_GapBufferVersion(b) && ui->ta_len == len && ui->ta_n > 0) return;
    ui->ta_buf = b;
    ui->ta_version = GW_GapBufferVersion(b);
    ui->ta_len = len;
    ui->ta_n = 0;
    ta_push_line(ui, 0);
    char chunk[4096];
    for (size_t pos = 0; pos < len;) {
        size_t n = GW_GapBufferCopy(b, pos, sizeof(chunk), chunk);
        if (n == 0) break;
        for (size_t i = 0; i < n; i++)
            if (chunk[i] == '\n') ta_push_line(ui, pos + i + 1);
        pos += n;
    }
}

static int ta_count(GWUI* ui) { return ui->ta_n > 0 ? ui->ta_n : 1; }
static size_t ta_start(GWUI* ui, int k) { return ui->ta_n > 0 ? ui->ta_lines[k] : 0; }
static size_t ta_end(GWUI* ui, int k) { return k + 1 < ui->ta_n ? ui->ta_lines[k + 1] - 1 : ui->ta_len; }

static int ta_line_of(GWUI* ui, size_t pos) {
    int lo = 0, hi = ta_count(ui) - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (ta_start(ui, mid) <= pos) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

// Line k's bytes (at most TA_LINE_MAX - 1), NUL-terminated; returns the count.
static int ta_line_text(GWUI* ui, const GW_GapBuffer* b, int k, char* out) {
    size_t a = ta_start(ui, k), e = ta_end(ui, k);
    size_t n = e > a ? e - a : 0;
    if (n > TA_LINE_MAX - 1) n = TA_LINE_MAX - 1;
    n = GW_GapBufferCopy(b, a, n, out);
    out[n] = 0;
    return (int)n;
}

// x of byte offset off in line s.
static int ta_x(GW_Font* f, const char* s, int off) {
    char tmp[TA_LINE_MAX];
    if (off <= 0) return 0;
    if (off > TA_LINE_MAX - 1) off = TA_LINE_MAX - 1;
    memcpy(tmp, s, (size_t)off);
    tmp[off] = 0;
    return text_w(f, tmp);
}

// Byte offset in line s (n bytes) of the char boundary nearest to x
// (binary search: prefix widths grow with the offset).
static int ta_hit(GW_Font* f, const char* s, int n, int x) {
    if (x <= 0 || n <= 0) return 0;
    if (ta_x(f, s, n) <= x) return n;
    int lo = 0, hi = n; // width(lo) <= x < width(hi)
    for (;;) {
        int mid = (lo + hi) / 2;
        while (mid > lo && ta_cont(s[mid])) mid--;
        if (mid == lo) {
            mid = lo + 1;
            while (mid < hi && ta_cont(s[mid])) mid++;
            if (mid >= hi) break;
        }
        if (ta_x(f, s, mid) <= x) lo = mid;
        else hi = mid;
    }
    return x - ta_x(f, s, lo) <= ta_x(f, s, hi) - x ? lo : hi;
}

// Text position under the point (px, py) of the text area.
static size_t ta_pos_at(GWUI* ui, const GW_GapBuffer* b, GWUI_Rect inner, int scroll_y, int scroll_x, int px, int py) {
    int lh = imax(1, ui->line_h);
    int dy = py - inner.y + scroll_y;
    int k = dy < 0 ? 0 : dy / lh;
    k = imin(k, ta_count(ui) - 1);
    char line[TA_LINE_MAX];
    int n = ta_line_text(ui, b, k, line);
    return ta_start(ui, k) + (size_t)ta_hit(ui->font, line, n, px - inner.x + scroll_x);
}

static int ta_has_sel(GWUI* ui) { return ui->ta_anchor != ui->ta_caret; }

static void ta_sel(GWUI* ui, size_t* a, size_t* b) {
    *a = ui->ta_anchor < ui->ta_caret ? ui->ta_anchor : ui->ta_caret;
    *b = ui->ta_anchor < ui->ta_caret ? ui->ta_caret : ui->ta_anchor;
}

static int ta_delete_sel(GWUI* ui, GW_GapBuffer* b) {
    if (!ta_has_sel(ui)) return 0;
    size_t a, e;
    ta_sel(ui, &a, &e);
    GW_GapBufferDelete(b, a, e - a);
    ui->ta_caret = ui->ta_anchor = a;
    return 1;
}

static void ta_insert(GWUI* ui, GW_GapBuffer* b, const char* s, size_t n) {
    ta_delete_sel(ui, b);
    if (n && GW_GapBufferInsert(b, ui->ta_caret, s, n)) ui->ta_caret += n;
    ui->ta_anchor = ui->ta_caret;
}

static void ta_copy_sel(GWUI* ui, const GW_GapBuffer* b) {
    if (!ta_has_sel(ui)) return;
    size_t a, e;
    ta_sel(ui, &a, &e);
    char* s = (char*)malloc(e - a + 1);
    if (!s) return;
    s[GW_GapBufferCopy(b, a, e - a, s)] = 0;
    GW_SetClipboardText(ui->win, s);
    free(s);
}

// Pastes the clipboard: CR LF and CR become LF, tabs 4 spaces.
static int ta_paste(GWUI* ui, GW_GapBuffer* b) {
    char* clip = GW_GetClipboardText(ui->win);
    if (!clip) return 0;
    size_t n = strlen(clip);
    char* t = (char*)malloc(n * 4 + 1);
    int done = 0;
    if (t) {
        size_t k = 0;
        for (size_t i = 0; i < n; i++) {
            char c = clip[i];
            if (c == '\r') { t[k++] = '\n'; if (clip[i + 1] == '\n') i++; }
            else if (c == '\t') { memcpy(t + k, "    ", 4); k += 4; }
            else t[k++] = c;
        }
        ta_insert(ui, b, t, k);
        free(t);
        done = 1;
    }
    GW_Free(clip);
    return done;
}

// Caret moved dl lines up (< 0) or down, at the preferred x.
static size_t ta_vertical(GWUI* ui, const GW_GapBuffer* b, int dl) {
    char line[TA_LINE_MAX];
    ta_index(ui, b);
    int k = ta_line_of(ui, ui->ta_caret);
    if (ui->ta_px < 0) {
        ta_line_text(ui, b, k, line);
        ui->ta_px = ta_x(ui->font, line, (int)(ui->ta_caret - ta_start(ui, k)));
    }
    int nk = k + dl;
    if (nk < 0) return 0;                                   // past the first line: its start
    if (nk >= ta_count(ui)) return ui->ta_len;              // past the last: the end
    int n = ta_line_text(ui, b, nk, line);
    return ta_start(ui, nk) + (size_t)ta_hit(ui->font, line, n, ui->ta_px);
}

int GWUI_TextArea(GWUI* ui, const char* id_str, GW_GapBuffer* buf) {
    GWUI_Rect r = GWUI_NextRect(ui);
    if (!buf) return 0;
    GWUI_Id id = GWUI_GetID(ui, id_str);
    GW_Font* f = ui->font;
    int lh = imax(1, ui->line_h);
    int result = 0;
    ScrollSlot* s = scroll_slot(ui, id, 1);
    ta_index(ui, buf);
    int sbw = ui->t.scrollbar_width;
    s->view_h = imax(0, r.h - 2 * TA_PAD);
    s->content_h = ta_count(ui) * lh;
    int bar = s->content_h > s->view_h ? sbw + 4 : 0;
    GWUI_Rect inner = rect_make(r.x + TA_PAD + 2, r.y + TA_PAD, imax(0, r.w - 2 * TA_PAD - 4 - bar), s->view_h);

    int focused = ui->focus == id;
    if (focused && ui->ta_owner != id) { // focused with GWUI_FocusText: caret at the end
        ui->ta_owner = id;
        ui->ta_caret = ui->ta_anchor = ui->ta_len;
        ui->ta_px = -1;
        ui->text_scroll = 0;
    }
    if (ui->ta_owner == id) { // the program may have changed the text
        if (ui->ta_caret > ui->ta_len) ui->ta_caret = ui->ta_len;
        if (ui->ta_anchor > ui->ta_len) ui->ta_anchor = ui->ta_len;
    }

    GW_FillRoundRect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, ui->t.panel_alt);

    // Wheel and scrollbar first: a press on the bar is not a caret move.
    if (ui->wheel && GWUI_MouseOver(ui, r)) {
        s->offset -= ui->wheel * lh * 3 / 120;
        ui->wheel = 0;
        ui->again = 1;
    }
    clamp_scroll(s);
    GWUI_Rect track = rect_make(r.x + r.w - sbw - 3, r.y + 3, sbw, imax(0, r.h - 6));
    if (bar) scrollbar_impl(ui, id ^ 0x5C5C5C5Cu, track, 1, s->content_h, s->view_h, &s->offset);

    int hovered, held, keep_visible = 0;
    GWUI_Interact(ui, id, r, &hovered, &held);
    if (hovered && !(bar && rect_contains(track, ui->mx, ui->my))) ui->cursor = GW_CURSOR_IBEAM;
    if (ui->pressed && ui->active == id) {
        if (ui->focus != id) { ui->focus = id; ui->again = 1; }
        if (ui->ta_owner != id) { ui->ta_owner = id; ui->ta_caret = ui->ta_anchor = 0; ui->text_scroll = 0; }
        focused = 1;
        ui->focus_kept = 1;
        size_t p = ta_pos_at(ui, buf, inner, s->offset, ui->text_scroll, ui->mx, ui->my);
        if (ui->dbl) { // double click: the word (or char) under the pointer
            size_t a = p, e = p, len = ui->ta_len;
            while (a > 0 && ta_word(GW_GapBufferAt(buf, a - 1))) a--;
            while (e < len && ta_word(GW_GapBufferAt(buf, e))) e++;
            if (a == e) e = ta_next(buf, p);
            ui->ta_anchor = a;
            ui->ta_caret = e;
        } else {
            ui->ta_caret = p;
            if (!(ui->mods & GW_MOD_SHIFT)) ui->ta_anchor = p;
        }
        ui->ta_px = -1;
        ui->caret_t0 = GW_GetTicks();
    } else if (held && focused && !ui->dbl) { // drag: the caret follows the pointer
        size_t p = ta_pos_at(ui, buf, inner, s->offset, ui->text_scroll, ui->mx, ui->my);
        if (p != ui->ta_caret) { ui->ta_caret = p; ui->ta_px = -1; keep_visible = 1; }
    }

    if (focused) {
        ui->focus_kept |= !ui->pressed || GWUI_MouseOver(ui, r);
        int changed = 0;
        if (ui->text_len > 0) { ta_insert(ui, buf, ui->text_in, (size_t)ui->text_len); changed = 1; }
        for (int k = 0; k < ui->nkeys; k++) {
            int key = ui->keys[k] & 0xFFFF, mods = ui->keys[k] >> 16;
            int ctrl = mods & GW_MOD_CTRL, shift = mods & GW_MOD_SHIFT;
            size_t len = GW_GapBufferLength(buf), np = ui->ta_caret;
            int moved = 0, vertical = 0;
            ui->ta_len = len;
            if (ctrl) {
                if (key == 'A') { ui->ta_anchor = 0; ui->ta_caret = len; continue; }
                if (key == 'C') { ta_copy_sel(ui, buf); continue; }
                if (key == 'X') { ta_copy_sel(ui, buf); changed |= ta_delete_sel(ui, buf); continue; }
                if (key == 'V') { changed |= ta_paste(ui, buf); continue; }
                if (key == GW_KEY_HOME) { np = 0; moved = 1; }
                else if (key == GW_KEY_END) { np = len; moved = 1; }
                else if (key >= 'A' && key <= 'Z') continue;
            }
            if (!moved) {
                ta_index(ui, buf);
                int line = ta_line_of(ui, ui->ta_caret);
                int page = imax(1, s->view_h / lh);
                size_t a, e;
                ta_sel(ui, &a, &e);
                switch (key) {
                    case GW_KEY_BACKSPACE:
                        if (!ta_delete_sel(ui, buf) && ui->ta_caret > 0) {
                            size_t p = ta_prev(buf, ui->ta_caret);
                            GW_GapBufferDelete(buf, p, ui->ta_caret - p);
                            ui->ta_caret = ui->ta_anchor = p;
                        }
                        changed = 1;
                        break;
                    case GW_KEY_DELETE:
                        if (!ta_delete_sel(ui, buf) && ui->ta_caret < len)
                            GW_GapBufferDelete(buf, ui->ta_caret, ta_next(buf, ui->ta_caret) - ui->ta_caret);
                        changed = 1;
                        break;
                    case GW_KEY_ENTER: ta_insert(ui, buf, "\n", 1); changed = 1; break;
                    case GW_KEY_TAB:   ta_insert(ui, buf, "    ", 4); changed = 1; break;
                    case GW_KEY_ESCAPE: ui->focus = 0; ui->again = 1; break;
                    case GW_KEY_LEFT:  np = (ta_has_sel(ui) && !shift) ? a : ta_prev(buf, ui->ta_caret); moved = 1; break;
                    case GW_KEY_RIGHT: np = (ta_has_sel(ui) && !shift) ? e : ta_next(buf, ui->ta_caret); moved = 1; break;
                    case GW_KEY_UP:       np = ta_vertical(ui, buf, -1); moved = vertical = 1; break;
                    case GW_KEY_DOWN:     np = ta_vertical(ui, buf, 1); moved = vertical = 1; break;
                    case GW_KEY_PAGEUP:   np = ta_vertical(ui, buf, -page); moved = vertical = 1; break;
                    case GW_KEY_PAGEDOWN: np = ta_vertical(ui, buf, page); moved = vertical = 1; break;
                    case GW_KEY_HOME:  np = ta_start(ui, line); moved = 1; break;
                    case GW_KEY_END:   np = ta_end(ui, line); moved = 1; break;
                }
            }
            if (moved) {
                ui->ta_caret = np;
                if (!shift) ui->ta_anchor = np;
            }
            if (!vertical) ui->ta_px = -1;
            keep_visible = 1;
        }
        if (changed) { result |= GWUI_TEXT_CHANGED; keep_visible = 1; ui->again = 1; }
        if (ui->nkeys || ui->text_len) ui->caret_t0 = GW_GetTicks();
        focused = ui->focus == id;
    }

    ta_index(ui, buf);
    s->content_h = ta_count(ui) * lh;
    if (focused && keep_visible) { // scroll the caret's line into view
        int cy = ta_line_of(ui, ui->ta_caret) * lh;
        if (cy < s->offset) s->offset = cy;
        if (cy + lh > s->offset + s->view_h) s->offset = cy + lh - s->view_h;
    }
    clamp_scroll(s);

    GW_DrawRoundRect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, focused ? 2 : 1, focused ? ui->t.accent : ui->t.border);
    int saved[4];
    current_clip(ui, saved);
    GWUI_Rect clip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), rect_make(inner.x - 2, inner.y, inner.w + 2, inner.h));
    if (clip.w > 0 && clip.h > 0) {
        GW_SetClipRect(ui->win, clip.x, clip.y, clip.w, clip.h);
        char line[TA_LINE_MAX];
        int caret_line = focused ? ta_line_of(ui, ui->ta_caret) : -1;
        if (focused) { // keep the caret visible horizontally
            int n = ta_line_text(ui, buf, caret_line, line);
            int off = (int)(ui->ta_caret - ta_start(ui, caret_line));
            int cx = ta_x(f, line, imin(off, n));
            if (cx - ui->text_scroll > inner.w - 2) ui->text_scroll = cx - inner.w + 2;
            if (cx - ui->text_scroll < 0) ui->text_scroll = cx;
        }
        int scroll_x = focused ? ui->text_scroll : 0;
        size_t sa = 0, sb = 0;
        if (focused) ta_sel(ui, &sa, &sb);
        int first = s->offset / lh, last = imin(ta_count(ui), (s->offset + s->view_h) / lh + 1);
        int blink = focused && ((GW_GetTicks() - ui->caret_t0) / 530) % 2 == 0;
        for (int k = first; k < last; k++) {
            size_t a = ta_start(ui, k), e = ta_end(ui, k);
            int n = ta_line_text(ui, buf, k, line);
            int y = inner.y + k * lh - s->offset, x0 = inner.x - scroll_x;
            if (sb > sa && sb > a && sa <= e) { // the selection touches this line
                int o1 = sa > a ? (int)imin((int)(sa - a), n) : 0;
                int o2 = sb < e ? (int)imin((int)(sb - a), n) : n;
                int x1 = ta_x(f, line, o1), x2 = ta_x(f, line, o2);
                if (sb > e) x2 += imax(4, text_w(f, " ")); // the line break is selected too
                GW_FillRectBlend(ui->win, x0 + x1, y, x2 - x1, lh, ui->t.selection | 0xFF000000u);
            }
            GW_DrawTextUTF8(ui->win, f, x0, y, line, ui->t.text);
            if (k == caret_line && blink) {
                int off = (int)(ui->ta_caret - a);
                GW_FillRect(ui->win, x0 + ta_x(f, line, imin(off, n)), y, 1, lh, ui->t.text & 0x00FFFFFFu);
            }
        }
        GW_SetClipRect(ui->win, saved[0], saved[1], saved[2], saved[3]);
    }
    return result;
}
