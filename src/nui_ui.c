// nui_ui: immediate-mode widgets on top of nui_gfx (feat/portmaster-ui).
// See include/nui_ui.h for the model. Everything is drawn with the nui_gfx
// software rasterizer; containers clip with nui_gfx_set_clip_rect.
#include "nui_ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CONTAINERS 16
#define MAX_IDSTACK    32
#define MAX_COLS       16
#define SCROLL_SLOTS   64
#define POPUP_MAX      512
#define POPUP_ITEM_LEN 96
#define VOID_ID        ((NuiUiId)0xFFFFFFFFu)

// A pressed key is packed into one int of ui->keys[]: the keycode in the low
// 28 bits and the modifier mask (NUI_EVT_MOD_*) in the top bits. The keycode
// must keep its full width, not just the low 16 bits: the X11 backend marks
// ASCII punctuation keysyms with bit 24 (0x01000000) so that, say, " (keysym
// 0x22) is not confused with PageDown (0x22). Masking to 16 bits dropped that
// marker and turned typing " / # / $ ... into navigation keys that wiped the
// selection in text_area / code_view / hex_view (P2G-03). Modifiers live above
// the keycode so the marker bit never collides with them.
#define NUI__KEY_MASK   0x0FFFFFFF
#define NUI__MOD_SHIFT  28

typedef struct {
    NuiUiRect rect;       // outer rect
    NuiUiRect body;       // content area
    int cur_y;            // y of the next row
    int has_row;          // nui_ui_row set for this container
    int row_count, row_h, row_widths[MAX_COLS];
    int row_item;         // next item index in the current row (0 = start a row)
    int row_y, col_x[MAX_COLS], col_w[MAX_COLS];
    int max_y;            // lowest content edge
    int saved_clip[4];    // clip to restore on pop
    int scroll_slot;      // -1 if not a scroll area
    int fixed_cols;       // col_x / col_w / row_y set by the owner (table rows)
} Container;

typedef struct {
    NuiUiId id;
    int used;
    int offset;
    int content_h;
    int view_h;
    int req_into_view;
    int req_y, req_h;
    unsigned tag;         // code view: NuiUiCodeViewOpts.document it belongs to
} ScrollSlot;

#define POPUP_SELECT  0
#define POPUP_MENU    1
#define POPUP_MULTI   2
#define POPUP_MENU_EX 3

typedef struct {
    int active;
    NuiUiId id;
    NuiUiRect r, view;        // whole table, rows viewport
    NuiUiColumn* cols;
    int ncols, nrows, row_h, header_h;
    int col_x[MAX_COLS], col_w[MAX_COLS]; // scrolled x and width of each column
    int total_w, vbar, hbar;
    int sy, sx;               // scroll slots (indices): rows, columns
    int row;                  // current row, -1 = none
    int header_clicked;       // column index clicked this frame, or -1
    NuiUiRect row_r;
    NuiUiId row_id;
} Table;

typedef struct {
    int active;
    NuiUiId id;
    NuiUiRect r, view;
    int content_w, content_h;
    int vbar, hbar;
    int* sx;
    int* sy;
    int saved_clip[4];
} Scroll2D;

struct NuiUiContext {
    NuiUiContext* next_ui;            // live NuiUiContexts (nui_ui_set_global_theme)
    NuiWindow* win;
    NuiFont* font;
    NuiFont* small;
    NuiUiTheme t;
    int line_h, small_line_h;

    // input accumulated since the last frame
    int mx, my, down, pressed, released, dbl, mods, wheel, hwheel;
    int mid_pressed;    // the middle button went down since the last frame
    int right_pressed;  // and the right one
    int last_click_dbl; // the last left press was a double click (kept until the next press)
    char text_in[128];
    int text_len;
    int keys[32];
    int nkeys;
    unsigned pending_high; // UTF-16 high surrogate from WM_CHAR

    // identity
    NuiUiId id_stack[MAX_IDSTACK];
    int id_depth;
    NuiUiId hot, active, focus;
    int focus_kept;

    // text field state (for the focused field)
    int caret;
    int text_scroll;
    int select_all;
    uint64_t caret_t0;

    // popup (select)
    NuiUiId popup;
    NuiUiRect popup_rect, popup_rect_prev;
    int popup_valid_prev;
    char popup_items[POPUP_MAX][POPUP_ITEM_LEN];
    int popup_count, popup_sel;
    int popup_pressing;
    NuiUiId popup_chosen_id;
    int popup_chosen;
    int popup_drawn;  // the Select owning the popup ran this frame
    int popup_kind;   // POPUP_*
    int popup_hot;    // item chosen with the arrow keys, -1 = none
    int popup_key;    // Up, Down, Enter or Esc pressed while it is open
    int popup_scroll, popup_full_h; // a popup taller than the window scrolls
    NuiUiId popup_last; // what the two above are about
    int ctx_x, ctx_y; // where the context menu was opened
    char popup_checked[POPUP_MAX];
    char popup_shortcuts[POPUP_MAX][32];
    int popup_ids[POPUP_MAX];
    int popup_flags[POPUP_MAX];

    // disabled scope, tooltip, menubar
    int disabled_depth;
    int tooltip_active;
    int tooltip_x, tooltip_y;
    char tooltip_text[2048];
    int menubar_active;
    NuiUiRect menubar_rect;
    int menubar_x;
    int menubar_any_open;

    // containers and scrolling
    Container cs[MAX_CONTAINERS];
    int nc;
    ScrollSlot scrolls[SCROLL_SLOTS];
    NuiUiId drag_scroll;
    int drag_m0, drag_off0;   // drags (scroll thumb, splitter, column): mouse and value at the press

    // modal view
    int modal_depth;          // inside BeginModal / EndModal
    int modal_drawn, modal_still_open;
    int modal_block;          // a modal was open in the last frame: block the rest
    int* modal_open;
    NuiUiRect modal_rect;
    int modal_clip[4];
    NuiUiId focus_at_begin;

    // table & 2d scroll
    Table tb;
    Scroll2D s2d;

    // code view (the focused one)
    int cv_px;                // preferred caret x for Up / Down, -1 = none
    int cv_anchor;            // line where a drag over the line numbers began
    int moved;                // the pointer moved (or a timer ticked) since the last frame

    // text area (the focused one)
    NuiUiId ta_owner;
    size_t ta_caret, ta_anchor;
    int ta_px;                // preferred caret x for Up / Down, -1 = none
    size_t* ta_lines;         // line starts of ta_buf at ta_version
    int ta_n, ta_cap;
    const NuiGapBuf* ta_buf;
    unsigned ta_version;
    size_t ta_len;

    int again;
    NuiCursor cursor, cursor_set;
    int in_frame;
};

/* ---- small helpers --------------------------------------------------------- */

static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }

static NuiUiRect rect_make(int x, int y, int w, int h) { NuiUiRect r; r.x = x; r.y = y; r.w = w; r.h = h; return r; }

static NuiUiRect rect_inset(NuiUiRect r, int d) {
    return rect_make(r.x + d, r.y + d, imax(0, r.w - 2 * d), imax(0, r.h - 2 * d));
}

static NuiUiRect rect_intersect(NuiUiRect a, NuiUiRect b) {
    int x1 = imax(a.x, b.x), y1 = imax(a.y, b.y);
    int x2 = imin(a.x + a.w, b.x + b.w), y2 = imin(a.y + a.h, b.y + b.h);
    return rect_make(x1, y1, imax(0, x2 - x1), imax(0, y2 - y1));
}

static int rect_contains(NuiUiRect r, int x, int y) {
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

static uint32_t with_alpha(uint32_t c, unsigned a) { return (c & 0x00FFFFFFu) | ((uint32_t)a << 24); }

static NuiUiId hash_str(NuiUiId seed, const char* s) {
    NuiUiId h = seed ? seed : 2166136261u;
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; }
    return h ? h : 1;
}

static NuiUiId hash_int(NuiUiId seed, int n) {
    NuiUiId h = seed ? seed : 2166136261u;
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

static int text_w(NuiFont* f, const char* s) {
    int w = 0, h = 0;
    nui_gfx_measure_text_utf8(f, s, &w, &h);
    return w;
}

// Writes s into out, cut with "..." so it fits max_w (UTF-8 safe, binary search).
static void fit_text(NuiFont* f, const char* s, int max_w, char* out, int cap) {
    if (cap <= 0) return;
    int n = (int)strlen(s);
    if (n >= cap) n = cap - 1;
    memcpy(out, s, (size_t)n);
    out[n] = 0;
    if (n == 0 || max_w <= 0) { if (max_w <= 0) out[0] = 0; return; }
    if (text_w(f, out) <= max_w) return;
    int ell = text_w(f, "...");
    int budget = max_w - ell;
    if (budget <= 0) {
        if (cap >= 4) memcpy(out, "...", 4);
        else out[0] = 0;
        return;
    }
    // Collect UTF-8 character boundary byte offsets so binary search never splits a codepoint.
    int bounds[512];
    int nb = 0;
    bounds[nb++] = 0;
    for (int i = 0; i < n && nb < 511; ) {
        i++;
        while (i < n && ((unsigned char)s[i] & 0xC0) == 0x80) i++;
        bounds[nb++] = i;
    }
    int lo = 0, hi = nb - 1, best = 0;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        int blen = bounds[mid];
        memcpy(out, s, (size_t)blen);
        out[blen] = 0;
        if (text_w(f, out) <= budget) {
            best = blen;
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    memcpy(out, s, (size_t)best);
    if (best + 4 <= cap) memcpy(out + best, "...", 4);
    else out[best] = 0;
}

/* ---- theme / lifecycle -------------------------------------------------------- */

NuiUiTheme nui_ui_default_theme(void) {
    NuiUiTheme t;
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

NuiUiTheme nui_ui_light_theme(void) {
    NuiUiTheme t = nui_ui_default_theme();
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

/* Process-wide theme and the list of live NuiUiContexts it is applied to. Like the
 * rest of nui_ui, meant to be used from the UI thread only. */
static NuiUiTheme g_theme;
static int g_theme_set;
static NuiUiContext* g_uis;

NuiUiTheme nui_ui_get_global_theme(void) { return g_theme_set ? g_theme : nui_ui_default_theme(); }

void nui_ui_set_global_theme(const NuiUiTheme* theme) {
    g_theme_set = theme != NULL;
    if (theme) g_theme = *theme;
    for (NuiUiContext* ui = g_uis; ui; ui = ui->next_ui) {
        ui->t = nui_ui_get_global_theme();
        ui->again = 1;
        nui_wsi_request_redraw(ui->win);
    }
}

static void update_metrics(NuiUiContext* ui) {
    int a, d;
    nui_gfx_get_font_metrics(ui->font, &a, &d, &ui->line_h);
    nui_gfx_get_font_metrics(ui->small ? ui->small : ui->font, &a, &d, &ui->small_line_h);
}

NuiUiContext* nui_ui_create(NuiWindow* win, NuiFont* regular, NuiFont* small) {
    if (!win || !regular) return NULL;
    NuiUiContext* ui = (NuiUiContext*)calloc(1, sizeof(NuiUiContext));
    if (!ui) return NULL;
    ui->win = win;
    ui->font = regular;
    ui->small = small;
    ui->t = nui_ui_get_global_theme();
    ui->mx = ui->my = -10000;
    ui->ta_px = -1;
    update_metrics(ui);
    ui->cv_px = -1;
    ui->next_ui = g_uis;
    g_uis = ui;
    nui_evt_set_wheel_mode(win, NUI_EVT_WHEEL_EVENTS);
    return ui;
}

void nui_ui_destroy(NuiUiContext* ui) {
    if (!ui) return;
    for (NuiUiContext** p = &g_uis; *p; p = &(*p)->next_ui)
        if (*p == ui) { *p = ui->next_ui; break; }
    free(ui->ta_lines);
    free(ui);
}
void nui_ui_set_theme(NuiUiContext* ui, const NuiUiTheme* theme) { if (ui && theme) ui->t = *theme; }
const NuiUiTheme* nui_ui_get_theme(NuiUiContext* ui) { return ui ? &ui->t : NULL; }
void nui_ui_set_fonts(NuiUiContext* ui, NuiFont* regular, NuiFont* small_font) {
    if (!ui || !regular) return;
    int a, d;
    ui->font = regular;
    ui->small = small_font;
    nui_gfx_get_font_metrics(ui->font, &a, &d, &ui->line_h);
    nui_gfx_get_font_metrics(ui->small ? ui->small : ui->font, &a, &d, &ui->small_line_h);
    ui->again = 1;
}
NuiWindow* nui_ui_get_window(NuiUiContext* ui) { return ui ? ui->win : NULL; }
void nui_ui_request_frame(NuiUiContext* ui) { if (ui) ui->again = 1; }
int nui_ui_text_focused(NuiUiContext* ui) { return ui && ui->focus != 0; }
int nui_ui_middle_clicked(NuiUiContext* ui, NuiUiRect r) {
    return ui && ui->mid_pressed && ui->disabled_depth == 0 && nui_ui_mouse_over(ui, r);
}
int nui_ui_popup_open(NuiUiContext* ui) { return ui && ui->popup != 0; }
int nui_ui_right_clicked(NuiUiContext* ui, NuiUiRect r) {
    return ui && ui->right_pressed && ui->disabled_depth == 0 && nui_ui_mouse_over(ui, r);
}
int nui_ui_last_click_was_double(NuiUiContext* ui) { return ui && ui->last_click_dbl; }

void nui_ui_focus_text(NuiUiContext* ui, const char* id_str) {
    if (!ui) return;
    NuiUiId id = nui_ui_get_id(ui, id_str);
    if (ui->focus == id) return;
    ui->focus = id;
    ui->text_scroll = 0;
    ui->caret = 1 << 30; // clamped to the end by nui_ui_text_input
    ui->select_all = 0;
    ui->caret_t0 = nui_wsi_get_ticks();
    ui->again = 1;
}

/* ---- input --------------------------------------------------------------------- */

static void put_utf8(NuiUiContext* ui, unsigned cp) {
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

void nui_ui_handle_event(NuiUiContext* ui, const NuiEvent* ev) {
    if (!ui || !ev) return;
    switch (ev->type) {
        case NUI_EVT_TYPE_MOUSE_MOTION:
            ui->mx = ev->mouse_motion.x;
            ui->my = ev->mouse_motion.y;
            ui->moved = 1;
            break;
        case NUI_EVT_TYPE_MOUSE_BUTTON_DOWN:
            ui->mx = ev->mouse_button.x;
            ui->my = ev->mouse_button.y;
            if (ev->mouse_button.button == 1) {
                ui->down = 1;
                ui->pressed = 1;
                ui->dbl = ev->mouse_button.clicks >= 2;
                ui->last_click_dbl = ui->dbl;
                ui->mods = ev->mouse_button.mod;
            } else if (ev->mouse_button.button == 2) {
                ui->mid_pressed = 1;
                ui->mods = ev->mouse_button.mod;
            } else if (ev->mouse_button.button == 3) {
                ui->right_pressed = 1;
                ui->mods = ev->mouse_button.mod;
            }
            break;
        case NUI_EVT_TYPE_MOUSE_BUTTON_UP:
            ui->mx = ev->mouse_button.x;
            ui->my = ev->mouse_button.y;
            if (ev->mouse_button.button == 1) {
                ui->down = 0;
                ui->released = 1;
            }
            break;
        case NUI_EVT_TYPE_MOUSE_WHEEL:
            ui->mx = ev->wheel.x; // the wheel goes to what is under the pointer
            ui->my = ev->wheel.y;
            if (!ev->wheel.horizontal) ui->wheel += ev->wheel.delta;
            else ui->hwheel += ev->wheel.delta;
            ui->mods = ev->wheel.mod;
            break;
        case NUI_EVT_TYPE_KEY_DOWN: {
            int k = ev->key.keycode;
            if (k >= 'a' && k <= 'z') k -= 32; // X11 keysyms are lowercase
            if (ui->popup && !(ev->key.mod & (NUI_EVT_MOD_CTRL | NUI_EVT_MOD_ALT)) &&
                (k == NUI_EVT_KEY_UP || k == NUI_EVT_KEY_DOWN || k == NUI_EVT_KEY_ENTER || k == NUI_EVT_KEY_ESCAPE)) {
                ui->popup_key = k; // not for the view behind
                break;
            }
            if (ui->nkeys < 32) ui->keys[ui->nkeys++] = (k & NUI__KEY_MASK) | (ev->key.mod << NUI__MOD_SHIFT);
            ui->mods = ev->key.mod;
            break;
        }
        case NUI_EVT_TYPE_TEXT_INPUT: {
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
        case NUI_EVT_TYPE_TIMER:
            ui->moved = 1; // keeps scrolling while a drag rests outside
            break;
        case NUI_EVT_TYPE_FOCUS_LOST:
            ui->down = 0;
            ui->active = 0;
            break;
        default:
            break;
    }
}

static int key_pressed(NuiUiContext* ui, int key, int need_mods) {
    for (int i = 0; i < ui->nkeys; i++) {
        int k = ui->keys[i] & NUI__KEY_MASK, m = ui->keys[i] >> NUI__MOD_SHIFT;
        if (k == key && (m & need_mods) == need_mods) return 1;
    }
    return 0;
}

int nui_ui_key_pressed(NuiUiContext* ui, int keycode, int mod_mask) {
    if (!ui) return 0;
    return key_pressed(ui, keycode, mod_mask);
}

/* ---- identity ---------------------------------------------------------------------- */

static NuiUiId id_seed(NuiUiContext* ui) { return ui->id_depth ? ui->id_stack[ui->id_depth - 1] : 0; }

NuiUiId nui_ui_get_id(NuiUiContext* ui, const char* str) { return hash_str(id_seed(ui), str ? str : ""); }

void nui_ui_push_id(NuiUiContext* ui, const char* str) {
    if (ui->id_depth < MAX_IDSTACK) { ui->id_stack[ui->id_depth] = nui_ui_get_id(ui, str); ui->id_depth++; }
}

void nui_ui_push_id_int(NuiUiContext* ui, int n) {
    if (ui->id_depth < MAX_IDSTACK) { ui->id_stack[ui->id_depth] = hash_int(id_seed(ui), n); ui->id_depth++; }
}

void nui_ui_pop_id(NuiUiContext* ui) { if (ui->id_depth > 0) ui->id_depth--; }

/* ---- containers / layout ------------------------------------------------------------ */

static Container* top(NuiUiContext* ui) { return &ui->cs[ui->nc - 1]; }

static void current_clip(NuiUiContext* ui, int* c) { nui_gfx_get_clip_rect(ui->win, &c[0], &c[1], &c[2], &c[3]); }

static NuiUiRect clip_rect(NuiUiContext* ui) {
    int c[4];
    current_clip(ui, c);
    return rect_make(c[0], c[1], c[2], c[3]);
}

static Container* push_container(NuiUiContext* ui, NuiUiRect rect, NuiUiRect body, int scroll_slot) {
    if (ui->nc >= MAX_CONTAINERS) return NULL;
    Container* c = &ui->cs[ui->nc++];
    memset(c, 0, sizeof(*c));
    c->rect = rect;
    c->body = body;
    c->cur_y = body.y;
    c->max_y = body.y;
    c->scroll_slot = scroll_slot;
    current_clip(ui, c->saved_clip);
    NuiUiRect clip = rect_intersect(clip_rect(ui), rect);
    nui_gfx_set_clip_rect(ui->win, clip.x, clip.y, clip.w, clip.h);
    return c;
}

static void pop_container(NuiUiContext* ui) {
    if (ui->nc <= 1) return; // the root stays
    Container* c = top(ui);
    nui_gfx_set_clip_rect(ui->win, c->saved_clip[0], c->saved_clip[1], c->saved_clip[2], c->saved_clip[3]);
    ui->nc--;
}

static void end_row(Container* c, int spacing) {
    if (c->row_item != 0) {
        c->cur_y = c->row_y + c->row_h + spacing;
        c->row_item = 0;
    }
}

void nui_ui_row(NuiUiContext* ui, int count, const int* widths, int height) {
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

NuiUiRect nui_ui_next_rect(NuiUiContext* ui) {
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
    NuiUiRect r = rect_make(c->col_x[i], c->row_y, c->col_w[i], c->row_h);
    c->max_y = imax(c->max_y, c->row_y + c->row_h);
    c->row_item++;
    if (c->row_item >= c->row_count) end_row(c, ui->t.spacing);
    return r;
}

NuiUiRect nui_ui_content_rect(NuiUiContext* ui) { return top(ui)->body; }

void nui_ui_space(NuiUiContext* ui, int height) {
    Container* c = top(ui);
    end_row(c, ui->t.spacing);
    c->cur_y += height;
    c->max_y = imax(c->max_y, c->cur_y);
}

void nui_ui_separator(NuiUiContext* ui) {
    Container* c = top(ui);
    end_row(c, ui->t.spacing);
    nui_gfx_fill_rect_blend(ui->win, c->body.x, c->cur_y, c->body.w, 1, ui->t.border);
    c->cur_y += 1 + ui->t.spacing;
    c->max_y = imax(c->max_y, c->cur_y);
}

void nui_ui_begin_panel(NuiUiContext* ui, NuiUiRect r, uint32_t color) {
    if ((color >> 24) != 0) nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, color);
    push_container(ui, r, rect_inset(r, ui->t.padding), -1);
}

void nui_ui_end_panel(NuiUiContext* ui) { pop_container(ui); }

static ScrollSlot* scroll_slot(NuiUiContext* ui, NuiUiId id, int create) {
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

static void apply_scroll_into_view(NuiUiContext* ui, ScrollSlot* s) {
    if (!s->req_into_view || s->view_h <= 0) return;
    int old = s->offset;
    if (s->req_y < s->offset) s->offset = s->req_y;
    else if (s->req_y + s->req_h > s->offset + s->view_h) s->offset = s->req_y + s->req_h - s->view_h;
    clamp_scroll(s);
    s->req_into_view = 0;
    if (s->offset != old) ui->again = 1;
}

// Scrollbar along track (vertical or horizontal) for content px of which
// view are visible: drag the thumb (id tid), or press on the rest of the
// track (id tid ^ 0x10000) to move a page toward the pointer. *offset is
// clamped. Returns 1 if it changed (and asks for another frame, since the
// content was already laid out with the old offset).
static int scrollbar_impl(NuiUiContext* ui, NuiUiId tid, NuiUiRect track, int vertical, int content, int view, int* offset) {
    int max_off = imax(0, content - view);
    int old = *offset;
    if (*offset > max_off) *offset = max_off;
    if (*offset < 0) *offset = 0;
    int len = vertical ? track.h : track.w, thick = vertical ? track.w : track.h;
    if (max_off == 0 || view <= 0 || len <= 0) return *offset != old;
    int thumb_len = imin(len, imax(24, (int)((long long)len * view / content)));
    int m = vertical ? ui->my : ui->mx;
    int pos = (int)((long long)(len - thumb_len) * *offset / max_off);
    NuiUiRect thumb = vertical ? rect_make(track.x, track.y + pos, thick, thumb_len)
                               : rect_make(track.x + pos, track.y, thumb_len, thick);
    int hovered = 0, held = 0;
    nui_ui_interact(ui, tid, thumb, &hovered, &held);
    if (ui->active == tid && ui->pressed) { ui->drag_m0 = m; ui->drag_off0 = *offset; }
    if (held) *offset = ui->drag_off0 + (int)((long long)(m - ui->drag_m0) * max_off / imax(1, len - thumb_len));
    NuiUiId track_id = tid ^ 0x10000u;
    nui_ui_interact(ui, track_id, track, NULL, NULL);
    if (ui->active == track_id && ui->pressed) *offset += m < (vertical ? thumb.y : thumb.x) ? -view : view;
    if (*offset > max_off) *offset = max_off;
    if (*offset < 0) *offset = 0;
    pos = (int)((long long)(len - thumb_len) * *offset / max_off);
    if (vertical) thumb.y = track.y + pos; else thumb.x = track.x + pos;
    uint32_t col = (held || hovered) ? with_alpha(ui->t.scrollbar, 0xA0) : ui->t.scrollbar;
    nui_gfx_fill_round_rect(ui->win, thumb.x, thumb.y, thumb.w, thumb.h, thick / 2, col);
    if (*offset != old) { ui->again = 1; return 1; }
    return 0;
}

void nui_ui_begin_scroll(NuiUiContext* ui, const char* id, NuiUiRect r) {
    ScrollSlot* s = scroll_slot(ui, nui_ui_get_id(ui, id), 1);
    int pad = ui->t.padding;
    s->view_h = imax(0, r.h - 2 * pad);
    clamp_scroll(s);
    int bar = s->content_h > s->view_h ? ui->t.scrollbar_width + 4 : 0;
    NuiUiRect body = rect_make(r.x + pad, r.y + pad - s->offset, imax(0, r.w - 2 * pad - bar), s->view_h);
    push_container(ui, r, body, (int)(s - ui->scrolls));
}

void nui_ui_end_scroll(NuiUiContext* ui) {
    Container* c = top(ui);
    if (c->scroll_slot < 0) { pop_container(ui); return; }
    end_row(c, ui->t.spacing);
    ScrollSlot* s = &ui->scrolls[c->scroll_slot];
    NuiUiRect r = c->rect;
    int content_h = imax(0, c->max_y - c->body.y);
    if (content_h != s->content_h) { s->content_h = content_h; ui->again = 1; }
    apply_scroll_into_view(ui, s);

    // Wheel: the innermost hovered scroll area takes it (inner ends first).
    if (ui->wheel && nui_ui_mouse_over(ui, r)) {
        int step = ui->t.row_height * 3;
        s->offset -= ui->wheel * step / 120;
        ui->wheel = 0;
        clamp_scroll(s);
        ui->again = 1;
    }

    if (s->content_h > s->view_h && s->view_h > 0) {
        NuiUiRect track = rect_make(r.x + r.w - ui->t.scrollbar_width - 3, r.y + 3, ui->t.scrollbar_width, r.h - 6);
        scrollbar_impl(ui, s->id ^ 0x5C5C5C5Cu, track, 1, s->content_h, s->view_h, &s->offset);
    }
    pop_container(ui);
}

int nui_ui_get_scroll(NuiUiContext* ui, const char* id) {
    ScrollSlot* s = scroll_slot(ui, nui_ui_get_id(ui, id), 0);
    return s ? s->offset : 0;
}

void nui_ui_set_scroll(NuiUiContext* ui, const char* id, int y) {
    ScrollSlot* s = scroll_slot(ui, nui_ui_get_id(ui, id), 1);
    s->offset = y;
    clamp_scroll(s);
    ui->again = 1;
}

void nui_ui_scroll_into_view(NuiUiContext* ui, const char* id, int y, int h) {
    if (!ui) return;
    ScrollSlot* s = scroll_slot(ui, nui_ui_get_id(ui, id), 1);
    s->req_into_view = 1;
    s->req_y = y;
    s->req_h = imax(0, h);
    ui->again = 1;
}

void nui_ui_begin_scroll_2d(NuiUiContext* ui, const char* id_str, NuiUiRect r,
                            int content_w, int content_h, int* scroll_x, int* scroll_y,
                            NuiUiRect* viewport) {
    if (!ui) return;
    Scroll2D* s = &ui->s2d;
    memset(s, 0, sizeof(*s));
    s->active = 1;
    s->id = nui_ui_get_id(ui, id_str);
    s->r = r;
    s->content_w = imax(0, content_w);
    s->content_h = imax(0, content_h);
    s->sx = scroll_x;
    s->sy = scroll_y;
    int bar = ui->t.scrollbar_width + 4;
    s->vbar = s->content_h > r.h;
    int vw = imax(0, r.w - (s->vbar ? bar : 0));
    s->hbar = s->content_w > vw;
    if (s->hbar && !s->vbar && s->content_h > r.h - bar) { s->vbar = 1; vw = imax(0, r.w - bar); }
    int vh = imax(0, r.h - (s->hbar ? bar : 0));
    s->view = rect_make(r.x, r.y, vw, vh);

    int ox = scroll_x ? *scroll_x : 0;
    int oy = scroll_y ? *scroll_y : 0;
    if (nui_ui_mouse_over(ui, r)) {
        if (ui->hwheel && scroll_x) {
            ox -= ui->hwheel * 48 / 120;
            ui->hwheel = 0;
            ui->again = 1;
        }
        if (ui->wheel) {
            if ((ui->mods & NUI_EVT_MOD_SHIFT) && scroll_x) ox -= ui->wheel * 48 / 120;
            else if (scroll_y) oy -= ui->wheel * 48 / 120;
            ui->wheel = 0;
            ui->again = 1;
        }
    }
    int max_x = imax(0, s->content_w - vw), max_y = imax(0, s->content_h - vh);
    if (ox < 0) ox = 0;
    if (ox > max_x) ox = max_x;
    if (oy < 0) oy = 0;
    if (oy > max_y) oy = max_y;
    if (scroll_x) *scroll_x = ox;
    if (scroll_y) *scroll_y = oy;
    if (viewport) *viewport = s->view;

    current_clip(ui, s->saved_clip);
    NuiUiRect clip = rect_intersect(rect_make(s->saved_clip[0], s->saved_clip[1], s->saved_clip[2], s->saved_clip[3]), s->view);
    nui_gfx_set_clip_rect(ui->win, clip.x, clip.y, clip.w, clip.h);
}

void nui_ui_end_scroll_2d(NuiUiContext* ui) {
    if (!ui || !ui->s2d.active) return;
    Scroll2D* s = &ui->s2d;
    nui_gfx_set_clip_rect(ui->win, s->saved_clip[0], s->saved_clip[1], s->saved_clip[2], s->saved_clip[3]);
    int sbw = ui->t.scrollbar_width;
    if (s->vbar && s->sy) {
        scrollbar_impl(ui, s->id ^ 0x5C5C5C5Cu,
                       rect_make(s->view.x + s->view.w + 2, s->view.y + 2, sbw, imax(0, s->view.h - 4)),
                       1, s->content_h, s->view.h, s->sy);
    }
    if (s->hbar && s->sx) {
        scrollbar_impl(ui, s->id ^ 0x5D5D5D5Du,
                       rect_make(s->view.x + 2, s->view.y + s->view.h + 2, imax(0, s->view.w - 4), sbw),
                       0, s->content_w, s->view.w, s->sx);
    }
    s->active = 0;
}

/* ---- frame --------------------------------------------------------------------------- */

void nui_ui_begin(NuiUiContext* ui) {
    int w, h;
    nui_wsi_get_window_size(ui->win, &w, &h);
    nui_gfx_reset_clip_rect(ui->win);
    nui_gfx_clear(ui->win, ui->t.bg);
    ui->nc = 0;
    ui->id_depth = 0;
    ui->hot = 0;
    ui->cursor = NUI_WSI_CURSOR_ARROW;
    ui->focus_kept = 0;
    ui->popup_drawn = 0;
    ui->modal_depth = 0;
    ui->modal_drawn = 0;
    ui->focus_at_begin = ui->focus;
    ui->tb.active = 0;
    ui->disabled_depth = 0;
    ui->tooltip_active = 0;
    ui->menubar_active = 0;
    ui->in_frame = 1;
    NuiUiRect all = rect_make(0, 0, w, h);
    push_container(ui, all, rect_inset(all, ui->t.padding), -1);
}

static void draw_popup_and_input(NuiUiContext* ui);
static void draw_tooltip(NuiUiContext* ui);

int nui_ui_end(NuiUiContext* ui) {
    while (ui->nc > 1) pop_container(ui);
    nui_gfx_reset_clip_rect(ui->win);
    if (ui->popup && !ui->popup_drawn) ui->popup = 0; // its Select is gone
    draw_popup_and_input(ui);
    draw_tooltip(ui);
    ui->modal_block = ui->modal_drawn && ui->modal_still_open;

    if (ui->pressed && ui->active == 0) ui->active = VOID_ID;
    if (!ui->down) {
        if (ui->active) ui->again = 1; // hover state changes after a release
        ui->active = 0;
    }
    if (ui->pressed && !ui->focus_kept && ui->focus) { ui->focus = 0; ui->again = 1; }

    // Transient input is consumed by the first frame after the events.
    ui->pressed = ui->released = ui->dbl = ui->moved = ui->mid_pressed = ui->right_pressed = 0;
    ui->wheel = 0;
    ui->hwheel = 0;
    ui->text_len = 0;
    ui->text_in[0] = 0;
    ui->nkeys = 0;

    if (ui->cursor != ui->cursor_set) {
        nui_wsi_set_cursor(ui->win, ui->cursor);
        ui->cursor_set = ui->cursor;
    }
    ui->in_frame = 0;
    int again = ui->again;
    ui->again = 0;
    return again;
}

/* ---- interaction ----------------------------------------------------------------------- */

void nui_ui_mouse_pos(NuiUiContext* ui, int* x, int* y) {
    if (x) *x = ui->mx;
    if (y) *y = ui->my;
}

int nui_ui_mouse_over(NuiUiContext* ui, NuiUiRect r) {
    if (!rect_contains(r, ui->mx, ui->my)) return 0;
    if (!rect_contains(clip_rect(ui), ui->mx, ui->my)) return 0;
    if (ui->modal_block && ui->modal_depth == 0) return 0; // an open modal covers the rest
    // Covered by an open popup (its rect from the previous frame)?
    if (ui->popup && ui->popup_valid_prev && rect_contains(ui->popup_rect_prev, ui->mx, ui->my)) return 0;
    return 1;
}

int nui_ui_interact(NuiUiContext* ui, NuiUiId id, NuiUiRect r, int* hovered, int* held) {
    if (ui->disabled_depth > 0) {
        if (hovered) *hovered = 0;
        if (held) *held = 0;
        return 0;
    }
    int over = nui_ui_mouse_over(ui, r);
    int hov = over && (ui->active == 0 || ui->active == id);
    if (hov) ui->hot = id;
    if (over && ui->pressed && ui->active == 0) ui->active = id;
    int clicked = ui->released && ui->active == id && over;
    if (hovered) *hovered = hov;
    if (held) *held = (ui->active == id && ui->down);
    return clicked;
}

/* ---- text ------------------------------------------------------------------------------------ */

int nui_ui_text_width(NuiUiContext* ui, const char* text, NuiFont* font) {
    return text_w(font ? font : ui->font, text);
}

void nui_ui_draw_text(NuiUiContext* ui, NuiUiRect r, const char* text, NuiFont* font, uint32_t color, int align) {
    if (!text || !*text || r.w <= 0 || r.h <= 0) return;
    int saved[4];
    current_clip(ui, saved);
    NuiUiRect clip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), r);
    if (clip.w <= 0 || clip.h <= 0) return;
    if (!font) font = ui->font;
    char vis[512];
    copy_label(vis, sizeof(vis), text);
    if (!vis[0]) return;
    char buf[512];
    fit_text(font, vis, r.w, buf, sizeof(buf));
    int a, d, lh;
    nui_gfx_get_font_metrics(font, &a, &d, &lh);
    int x = r.x;
    if (align == NUI_UI_ALIGN_CENTER) {
        int tw = text_w(font, buf);
        x = r.x + (r.w - tw) / 2;
    } else if (align == NUI_UI_ALIGN_RIGHT) {
        int tw = text_w(font, buf);
        x = r.x + r.w - tw;
    }
    int y = r.y + (r.h - lh) / 2;
    nui_gfx_set_clip_rect(ui->win, clip.x, clip.y, clip.w, clip.h);
    nui_gfx_draw_text_utf8(ui->win, font, x, y, buf, color);
    nui_gfx_set_clip_rect(ui->win, saved[0], saved[1], saved[2], saved[3]);
}

void nui_ui_label_ex(NuiUiContext* ui, const char* text, NuiFont* font, uint32_t color, int align) {
    nui_ui_draw_text(ui, nui_ui_next_rect(ui), text, font, color, align);
}

/* Word wrapping: walks text one line at a time. A line is the longest run
 * that fits width, broken after the last space in it (the space is not
 * drawn), at "\n", or by characters when a single word is wider than width. */
typedef void (*wrap_line_fn)(void* user, const char* s, int len, int line);

static int wrap_text(NuiFont* f, const char* text, int width, wrap_line_fn fn, void* user) {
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

static int line_height(NuiFont* f) {
    int a, d, lh;
    nui_gfx_get_font_metrics(f, &a, &d, &lh);
    return lh;
}

int nui_ui_measure_wrapped(NuiUiContext* ui, const char* text, NuiFont* font, int width) {
    if (!font) font = ui->font;
    if (!text || !*text) return 0;
    return wrap_text(font, text, width, NULL, NULL) * line_height(font);
}

typedef struct {
    NuiUiContext* ui;
    NuiFont* font;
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
    nui_gfx_draw_text_utf8(w->ui->win, w->font, w->x, y, buf, w->color);
}

void nui_ui_draw_text_wrapped(NuiUiContext* ui, NuiUiRect r, const char* text, NuiFont* font, uint32_t color) {
    if (!font) font = ui->font;
    if (!text || !*text) return;
    int saved[4];
    current_clip(ui, saved);
    NuiUiRect clip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), r);
    if (clip.w <= 0 || clip.h <= 0) return;
    nui_gfx_set_clip_rect(ui->win, clip.x, clip.y, clip.w, clip.h);
    WrapDraw w = {ui, font, color, r.x, r.y, line_height(font), clip.y, clip.y + clip.h};
    wrap_text(font, text, r.w, wrap_draw_line, &w);
    nui_gfx_set_clip_rect(ui->win, saved[0], saved[1], saved[2], saved[3]);
}

int nui_ui_paragraph(NuiUiContext* ui, const char* text, NuiFont* font, uint32_t color) {
    Container* c = top(ui);
    end_row(c, ui->t.spacing);
    int h = nui_ui_measure_wrapped(ui, text, font, c->body.w);
    if (h <= 0) return 0;
    NuiUiRect r = rect_make(c->body.x, c->cur_y, c->body.w, h);
    nui_ui_draw_text_wrapped(ui, r, text, font, color);
    c->cur_y += h + ui->t.spacing;
    c->max_y = imax(c->max_y, c->cur_y);
    return h;
}

void nui_ui_label(NuiUiContext* ui, const char* text) { nui_ui_label_ex(ui, text, NULL, ui->t.text, NUI_UI_ALIGN_LEFT); }
void nui_ui_label_dim(NuiUiContext* ui, const char* text) { nui_ui_label_ex(ui, text, NULL, ui->t.text_dim, NUI_UI_ALIGN_LEFT); }

/* ---- widgets ---------------------------------------------------------------------------------- */

static void hover_overlay(NuiUiContext* ui, NuiUiRect r, int hovered, int held, int radius) {
    if (held) nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, r.h, radius, ui->t.pressed);
    else if (hovered) nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, r.h, radius, ui->t.hover);
}

int nui_ui_button_ex(NuiUiContext* ui, const char* label, int style, NuiImage* icon) {
    NuiUiRect r = nui_ui_next_rect(ui);
    NuiUiId id = nui_ui_get_id(ui, label);
    int hovered, held;
    int clicked = nui_ui_interact(ui, id, r, &hovered, &held);
    if (hovered) ui->cursor = NUI_WSI_CURSOR_HAND;
    uint32_t bg, fg;
    switch (style) {
        case NUI_UI_BUTTON_PRIMARY: bg = ui->t.accent; fg = ui->t.accent_text; break;
        case NUI_UI_BUTTON_DANGER:  bg = ui->t.danger; fg = 0xFFFFFFFF; break;
        case NUI_UI_BUTTON_FLAT:    bg = 0; fg = ui->t.text; break;
        default:                  bg = ui->t.panel_alt; fg = ui->t.text; break;
    }
    if (bg) nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, bg);
    if (style == NUI_UI_BUTTON_NORMAL) nui_gfx_draw_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, 1, ui->t.border);
    hover_overlay(ui, r, hovered, held, ui->t.radius);
    char vis[256];
    copy_label(vis, sizeof(vis), label);
    if (icon) {
        int isz = imin(r.h - 10, 18);
        int tw = vis[0] ? text_w(ui->font, vis) : 0;
        int total = isz + (tw ? 6 + tw : 0);
        int x = r.x + (r.w - total) / 2;
        nui_gfx_draw_image_tinted(ui->win, icon, x, r.y + (r.h - isz) / 2, isz, isz, fg);
        if (tw) nui_ui_draw_text(ui, rect_make(x + isz + 6, r.y, r.w - (x + isz + 6 - r.x), r.h), vis, NULL, fg, NUI_UI_ALIGN_LEFT);
    } else {
        nui_ui_draw_text(ui, rect_inset(r, 2), vis, NULL, fg, NUI_UI_ALIGN_CENTER);
    }
    return clicked;
}

int nui_ui_button(NuiUiContext* ui, const char* label) { return nui_ui_button_ex(ui, label, NUI_UI_BUTTON_NORMAL, NULL); }

int nui_ui_toggle(NuiUiContext* ui, const char* label, int* value) {
    NuiUiRect r = nui_ui_next_rect(ui);
    NuiUiId id = nui_ui_get_id(ui, label);
    int hovered, held;
    int clicked = nui_ui_interact(ui, id, r, &hovered, &held);
    if (hovered) ui->cursor = NUI_WSI_CURSOR_HAND;
    if (clicked && value) { *value = !*value; ui->again = 1; }
    int on = value && *value;
    int sw = 36, sh = 20;
    NuiUiRect s = rect_make(r.x + r.w - sw, r.y + (r.h - sh) / 2, sw, sh);
    nui_gfx_fill_round_rect(ui->win, s.x, s.y, s.w, s.h, sh / 2, on ? ui->t.accent : ui->t.panel_alt);
    if (!on) nui_gfx_draw_round_rect(ui->win, s.x, s.y, s.w, s.h, sh / 2, 1, ui->t.border);
    int knob = sh - 6;
    int kx = on ? s.x + s.w - knob - 3 : s.x + 3;
    nui_gfx_fill_circle(ui->win, kx + knob / 2, s.y + 3 + knob / 2, knob / 2, on ? 0xFFFFFFFF : ui->t.text_dim);
    if (hovered) nui_gfx_fill_round_rect(ui->win, s.x, s.y, s.w, s.h, sh / 2, ui->t.hover);
    nui_ui_draw_text(ui, rect_make(r.x, r.y, imax(0, r.w - sw - 8), r.h), label, NULL, ui->t.text, NUI_UI_ALIGN_LEFT);
    return clicked;
}

int nui_ui_checkbox(NuiUiContext* ui, const char* label, int* value) {
    NuiUiRect r = nui_ui_next_rect(ui);
    NuiUiId id = nui_ui_get_id(ui, label);
    int hovered, held;
    int clicked = nui_ui_interact(ui, id, r, &hovered, &held);
    if (hovered) ui->cursor = NUI_WSI_CURSOR_HAND;
    if (clicked && value) { *value = !*value; ui->again = 1; }
    int on = value && *value;
    int bs = 18;
    NuiUiRect b = rect_make(r.x, r.y + (r.h - bs) / 2, bs, bs);
    if (on) {
        nui_gfx_fill_round_rect(ui->win, b.x, b.y, bs, bs, 4, ui->t.accent);
        nui_gfx_draw_line_aa(ui->win, b.x + 4.0f, b.y + 9.5f, b.x + 7.5f, b.y + 13.0f, 2.0f, 0xFFFFFFFF);
        nui_gfx_draw_line_aa(ui->win, b.x + 7.5f, b.y + 13.0f, b.x + 14.0f, b.y + 5.5f, 2.0f, 0xFFFFFFFF);
    } else {
        nui_gfx_fill_round_rect(ui->win, b.x, b.y, bs, bs, 4, ui->t.panel_alt);
        nui_gfx_draw_round_rect(ui->win, b.x, b.y, bs, bs, 4, 1, ui->t.border);
    }
    if (hovered) nui_gfx_fill_round_rect(ui->win, b.x, b.y, bs, bs, 4, ui->t.hover);
    nui_ui_draw_text(ui, rect_make(r.x + bs + 8, r.y, imax(0, r.w - bs - 8), r.h), label, NULL, ui->t.text, NUI_UI_ALIGN_LEFT);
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

static int prefix_width(NuiFont* f, const char* s, int bytes) {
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

int nui_ui_text_input(NuiUiContext* ui, const char* id_str, char* buf, int cap, const char* placeholder) {
    NuiUiRect r = nui_ui_next_rect(ui);
    NuiUiId id = nui_ui_get_id(ui, id_str);
    int hovered, held;
    nui_ui_interact(ui, id, r, &hovered, &held);
    if (hovered) ui->cursor = NUI_WSI_CURSOR_IBEAM;
    int result = 0;
    int pad = 8;
    NuiUiRect inner = rect_make(r.x + pad, r.y, imax(0, r.w - 2 * pad), r.h);

    if (ui->pressed && nui_ui_mouse_over(ui, r)) {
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
        ui->caret_t0 = nui_wsi_get_ticks();
    }

    int focused = ui->focus == id;
    if (focused) {
        ui->focus_kept |= !ui->pressed || nui_ui_mouse_over(ui, r);
        int len = (int)strlen(buf);
        if (ui->caret > len) ui->caret = len;
        int changed = 0;
        if (key_pressed(ui, 'A', NUI_EVT_MOD_CTRL)) ui->select_all = 1;
        if (key_pressed(ui, 'C', NUI_EVT_MOD_CTRL)) nui_wsi_set_clipboard_text(ui->win, buf);
        if (key_pressed(ui, 'X', NUI_EVT_MOD_CTRL) && ui->select_all) {
            nui_wsi_set_clipboard_text(ui->win, buf);
            buf[0] = 0; ui->caret = 0; ui->select_all = 0; changed = 1;
        }
        if (key_pressed(ui, 'V', NUI_EVT_MOD_CTRL)) {
            char* clip = nui_wsi_get_clipboard_text(ui->win);
            if (clip) {
                for (char* p = clip; *p; p++) if (*p == '\r' || *p == '\n' || *p == '\t') *p = ' ';
                if (ui->select_all) { buf[0] = 0; ui->caret = 0; ui->select_all = 0; }
                ui->caret += insert_text(buf, cap, ui->caret, clip);
                changed = 1;
                nui_wsi_free(clip);
            }
        }
        if (ui->text_len > 0) {
            if (ui->select_all) { buf[0] = 0; ui->caret = 0; ui->select_all = 0; }
            ui->caret += insert_text(buf, cap, ui->caret, ui->text_in);
            changed = 1;
        }
        for (int k = 0; k < ui->nkeys; k++) {
            int key = ui->keys[k] & NUI__KEY_MASK;
            int mods = ui->keys[k] >> NUI__MOD_SHIFT;
            if (mods & NUI_EVT_MOD_CTRL) continue;
            len = (int)strlen(buf);
            switch (key) {
                case NUI_EVT_KEY_BACKSPACE:
                    if (ui->select_all) { buf[0] = 0; ui->caret = 0; ui->select_all = 0; changed = 1; }
                    else if (ui->caret > 0) {
                        int p = prev_char(buf, ui->caret);
                        memmove(buf + p, buf + ui->caret, (size_t)(len - ui->caret + 1));
                        ui->caret = p; changed = 1;
                    }
                    break;
                case NUI_EVT_KEY_DELETE:
                    if (ui->select_all) { buf[0] = 0; ui->caret = 0; ui->select_all = 0; changed = 1; }
                    else if (ui->caret < len) {
                        int n = next_char(buf, ui->caret);
                        memmove(buf + ui->caret, buf + n, (size_t)(len - n + 1));
                        changed = 1;
                    }
                    break;
                case NUI_EVT_KEY_LEFT:  ui->caret = ui->select_all ? 0 : prev_char(buf, ui->caret); ui->select_all = 0; break;
                case NUI_EVT_KEY_RIGHT: ui->caret = ui->select_all ? len : next_char(buf, ui->caret); ui->select_all = 0; break;
                case NUI_EVT_KEY_HOME:  ui->caret = 0; ui->select_all = 0; break;
                case NUI_EVT_KEY_END:   ui->caret = len; ui->select_all = 0; break;
                case NUI_EVT_KEY_ENTER: result |= NUI_UI_TEXT_SUBMITTED; break;
                case NUI_EVT_KEY_ESCAPE: ui->focus = 0; ui->again = 1; break;
            }
        }
        if (changed) result |= NUI_UI_TEXT_CHANGED;
        if (ui->nkeys || ui->text_len) ui->caret_t0 = nui_wsi_get_ticks();
    }
    focused = ui->focus == id;

    nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, ui->t.panel_alt);
    nui_gfx_draw_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, focused ? 2 : 1, focused ? ui->t.accent : ui->t.border);

    int saved[4];
    current_clip(ui, saved);
    NuiUiRect clip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), inner);
    nui_gfx_set_clip_rect(ui->win, clip.x, clip.y, clip.w, clip.h);
    int a, d, lh;
    nui_gfx_get_font_metrics(ui->font, &a, &d, &lh);
    int ty = r.y + (r.h - lh) / 2;
    if (!buf[0] && !focused && placeholder) {
        nui_gfx_draw_text_utf8(ui->win, ui->font, inner.x, ty, placeholder, ui->t.text_dim);
    } else {
        int cx = focused ? prefix_width(ui->font, buf, ui->caret) : 0;
        if (focused) {
            // Keep the caret visible.
            if (cx - ui->text_scroll > inner.w - 2) ui->text_scroll = cx - inner.w + 2;
            if (cx - ui->text_scroll < 0) ui->text_scroll = cx;
        }
        int scroll = focused ? ui->text_scroll : 0;
        if (focused && ui->select_all && buf[0])
            nui_gfx_fill_rect_blend(ui->win, inner.x - scroll, ty, text_w(ui->font, buf), lh, ui->t.selection | 0xFF000000u);
        nui_gfx_draw_text_utf8(ui->win, ui->font, inner.x - scroll, ty, buf, ui->t.text);
        if (focused && ((nui_wsi_get_ticks() - ui->caret_t0) / 530) % 2 == 0)
            nui_gfx_fill_rect(ui->win, inner.x - scroll + cx, ty, 1, lh, ui->t.text & 0x00FFFFFFu);
    }
    nui_gfx_set_clip_rect(ui->win, saved[0], saved[1], saved[2], saved[3]);
    return result;
}

static void draw_chevron(NuiUiContext* ui, int cx, int cy, uint32_t color) {
    nui_gfx_draw_line_aa(ui->win, cx - 4.0f, cy - 2.0f, (float)cx, cy + 2.0f, 1.6f, color);
    nui_gfx_draw_line_aa(ui->win, (float)cx, cy + 2.0f, cx + 4.0f, cy - 2.0f, 1.6f, color);
}

#define POPUP_SEP_H 9

static int popup_is_sep(NuiUiContext* ui, int i) {
    if (ui->popup_kind == POPUP_MENU) return ui->popup_items[i][0] == 0;
    if (ui->popup_kind == POPUP_MENU_EX) return (ui->popup_flags[i] & NUI_UI_MENU_SEPARATOR) != 0;
    return 0;
}

// The popup's rect: below anchor, above it if there is no room below, kept
// inside the window; one taller than the window is cut and scrolls.
static void popup_place(NuiUiContext* ui, NuiUiRect anchor, int gap, int w, int h) {
    int ww = 0, wh = 0;
    nui_wsi_get_window_size(ui->win, &ww, &wh);
    ui->popup_full_h = h;
    int y = anchor.y + anchor.h + gap;
    if (y + h > wh && anchor.y - h - gap >= 0) y = anchor.y - h - gap; // open upwards
    else if (y + h > wh) {
        // Neither fits: the larger side, or all of the window for a point.
        int below = wh - y - 4, above = anchor.y - gap - 4;
        if (anchor.h == 0) { h = imin(h, imax(0, wh - 8)); y = imax(4, wh - 4 - h); }
        else if (above > below) { y = 4; h = above; }
        else h = imax(0, below);
    }
    int x = anchor.x;
    if (x + w > ww) x = imax(0, ww - w);
    ui->popup_rect = rect_make(x, y, w, h);
}

// Called by the widget owning the open popup, every frame: copies its
// items and places the list (w wide) under anchor, or above it if there is
// no room below, kept inside the window horizontally.
static void popup_fill(NuiUiContext* ui, int kind, const char** items, int count, int sel, const int* checked, NuiUiRect anchor, int w) {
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
    popup_place(ui, anchor, 4, w, h);
}

int nui_ui_select(NuiUiContext* ui, const char* id_str, const char** items, int count, int* selected) {
    NuiUiRect r = nui_ui_next_rect(ui);
    NuiUiId id = nui_ui_get_id(ui, id_str);
    int changed = 0;
    if (ui->popup_chosen_id == id) {
        if (selected && *selected != ui->popup_chosen) { *selected = ui->popup_chosen; changed = 1; }
        ui->popup_chosen_id = 0;
    }
    int hovered, held;
    int clicked = nui_ui_interact(ui, id, r, &hovered, &held);
    if (hovered) ui->cursor = NUI_WSI_CURSOR_HAND;
    if (clicked) { ui->popup = (ui->popup == id) ? 0 : id; ui->popup_pressing = 0; ui->again = 1; }

    int sel = selected ? *selected : -1;
    nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, ui->t.panel_alt);
    nui_gfx_draw_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, 1, ui->popup == id ? ui->t.accent : ui->t.border);
    hover_overlay(ui, r, hovered, held, ui->t.radius);
    const char* cur = (sel >= 0 && sel < count && items) ? items[sel] : "";
    nui_ui_draw_text(ui, rect_make(r.x + 8, r.y, imax(0, r.w - 30), r.h), cur, NULL, ui->t.text, NUI_UI_ALIGN_LEFT);
    draw_chevron(ui, r.x + r.w - 14, r.y + r.h / 2, ui->t.text_dim);

    if (ui->popup == id) popup_fill(ui, POPUP_SELECT, items, count, sel, NULL, r, r.w);
    return changed;
}

static void draw_popup_and_input(NuiUiContext* ui) {
    int key = ui->popup_key;
    ui->popup_key = 0;
    if (!ui->popup) { ui->popup_valid_prev = 0; ui->popup_pressing = 0; ui->popup_last = 0; return; }
    NuiUiRect pr = ui->popup_rect;
    int ih = ui->t.row_height - 4;
    if (ui->popup_last != ui->popup) { ui->popup_last = ui->popup; ui->popup_hot = -1; ui->popup_scroll = 0; }
    if (key == NUI_EVT_KEY_ESCAPE) { ui->popup = 0; ui->popup_valid_prev = 0; ui->again = 1; return; }
    if (key == NUI_EVT_KEY_UP || key == NUI_EVT_KEY_DOWN) {
        int step = key == NUI_EVT_KEY_UP ? -1 : 1, n = ui->popup_count;
        int i = ui->popup_hot >= 0 ? ui->popup_hot : ui->popup_sel >= 0 ? ui->popup_sel : step > 0 ? -1 : n;
        for (int k = 0; k < n; k++) {
            i = (i + step + n) % n;
            if (popup_is_sep(ui, i) || (ui->popup_kind == POPUP_MENU_EX && (ui->popup_flags[i] & NUI_UI_MENU_DISABLED))) continue;
            ui->popup_hot = i;
            break;
        }
        int y = 4; // into view
        for (int k = 0; k < ui->popup_hot; k++) y += popup_is_sep(ui, k) ? POPUP_SEP_H : ih;
        if (y - 4 < ui->popup_scroll) ui->popup_scroll = y - 4;
        if (y + ih + 4 > ui->popup_scroll + pr.h) ui->popup_scroll = y + ih + 4 - pr.h;
    }
    if (ui->wheel && rect_contains(pr, ui->mx, ui->my)) {
        ui->popup_scroll -= ui->wheel * ih * 3 / 120;
        ui->wheel = 0;
    }
    ui->popup_scroll = imax(0, imin(ui->popup_scroll, ui->popup_full_h - pr.h));
    // body, border and shadow in one pass
    nui_gfx_fill_round_rect_with_shadow(ui->win, pr.x, pr.y, pr.w, pr.h, ui->t.radius, ui->t.panel, ui->t.border, 10, 0, 4, 0x60000000);
    int inside = rect_contains(pr, ui->mx, ui->my);
    if (ui->pressed && inside) ui->popup_pressing = 1;
    int iy = pr.y + 4 - ui->popup_scroll;
    int clipped = ui->popup_full_h > pr.h;
    if (clipped) nui_gfx_set_clip_rect(ui->win, pr.x, pr.y + 4, pr.w, imax(0, pr.h - 8));
    for (int i = 0; i < ui->popup_count; i++) {
        if (popup_is_sep(ui, i)) {
            nui_gfx_fill_rect_blend(ui->win, pr.x + 10, iy + POPUP_SEP_H / 2, pr.w - 20, 1, ui->t.border);
            iy += POPUP_SEP_H;
            continue;
        }
        NuiUiRect ir = rect_make(pr.x + 4, iy, pr.w - 8, ih);
        iy += ih;
        int disabled = (ui->popup_kind == POPUP_MENU_EX) && ((ui->popup_flags[i] & NUI_UI_MENU_DISABLED) != 0);
        int over = !disabled && inside && rect_contains(ir, ui->mx, ui->my);
        if (over && ui->moved) ui->popup_hot = i;
        if (i == ui->popup_sel) nui_gfx_fill_round_rect(ui->win, ir.x, ir.y, ir.w, ir.h, 4, ui->t.selection);
        if (over || i == ui->popup_hot) nui_gfx_fill_round_rect(ui->win, ir.x, ir.y, ir.w, ir.h, 4, ui->t.hover);
        if (over) ui->cursor = NUI_WSI_CURSOR_HAND;
        int tx = ir.x + 8;
        if (ui->popup_kind == POPUP_MULTI) {
            int bs = 14, by = ir.y + (ir.h - bs) / 2;
            if (ui->popup_checked[i]) {
                nui_gfx_fill_round_rect(ui->win, tx, by, bs, bs, 3, ui->t.accent);
                nui_gfx_draw_line_aa(ui->win, tx + 3.0f, by + 7.5f, tx + 6.0f, by + 10.5f, 1.6f, 0xFFFFFFFF);
                nui_gfx_draw_line_aa(ui->win, tx + 6.0f, by + 10.5f, tx + 11.0f, by + 4.0f, 1.6f, 0xFFFFFFFF);
            } else {
                nui_gfx_draw_round_rect(ui->win, tx, by, bs, bs, 3, 1, ui->t.text_dim);
            }
            tx += bs + 8;
        } else if (ui->popup_kind == POPUP_MENU_EX) {
            int flags = ui->popup_flags[i];
            if (flags & NUI_UI_MENU_CHECKED) {
                int cy = ir.y + ir.h / 2;
                if (flags & NUI_UI_MENU_RADIO) {
                    nui_gfx_fill_circle(ui->win, tx + 5, cy, 3, disabled ? ui->t.text_dim : ui->t.accent);
                } else {
                    nui_gfx_draw_line_aa(ui->win, tx + 1.0f, (float)cy, tx + 4.5f, (float)cy + 3.5f, 1.6f, disabled ? ui->t.text_dim : ui->t.accent);
                    nui_gfx_draw_line_aa(ui->win, tx + 4.5f, (float)cy + 3.5f, tx + 10.0f, (float)cy - 3.5f, 1.6f, disabled ? ui->t.text_dim : ui->t.accent);
                }
            }
            tx += 18;
        }
        int right_x = ir.x + ir.w - 8;
        if (ui->popup_kind == POPUP_MENU_EX && ui->popup_shortcuts[i][0]) {
            NuiFont* sf = ui->small ? ui->small : ui->font;
            int sw = text_w(sf, ui->popup_shortcuts[i]);
            nui_ui_draw_text(ui, rect_make(right_x - sw, ir.y, sw, ir.h), ui->popup_shortcuts[i], sf, ui->t.text_dim, NUI_UI_ALIGN_RIGHT);
            right_x -= sw + 12;
        }
        nui_ui_draw_text(ui, rect_make(tx, ir.y, imax(0, right_x - tx), ir.h), ui->popup_items[i], NULL,
                         disabled ? ui->t.text_dim : ui->t.text, NUI_UI_ALIGN_LEFT);
        if ((over && ui->released && ui->popup_pressing) || (key == NUI_EVT_KEY_ENTER && i == ui->popup_hot)) {
            ui->popup_chosen_id = ui->popup;
            ui->popup_chosen = (ui->popup_kind == POPUP_MENU_EX) ? ui->popup_ids[i] : i;
            ui->again = 1;
            if (ui->popup_kind == POPUP_MULTI) ui->popup_checked[i] = (char)!ui->popup_checked[i]; // stays open
            else ui->popup = 0;
        }
    }
    if (clipped) {
        nui_gfx_reset_clip_rect(ui->win);
        int th = imax(16, pr.h * pr.h / ui->popup_full_h);
        int ty = pr.y + (int)((long long)(pr.h - th) * ui->popup_scroll / (ui->popup_full_h - pr.h));
        nui_gfx_fill_round_rect(ui->win, pr.x + pr.w - 6, ty + 2, 4, imax(0, th - 4), 2, ui->t.text_dim);
    }
    if (ui->released) ui->popup_pressing = 0;
    // A press outside the popup closes it (the owner's own click toggles it
    // in nui_ui_select, which ran before this).
    if (ui->popup && ((ui->pressed && ui->hot != ui->popup) || ui->right_pressed) && !inside) { ui->popup = 0; ui->again = 1; }
    if (ui->popup && inside && ui->active == 0 && ui->pressed) ui->active = VOID_ID; // the press belongs to the popup
    ui->popup_rect_prev = pr;
    ui->popup_valid_prev = ui->popup != 0;
}

int nui_ui_tabs(NuiUiContext* ui, const char** labels, int count, int* active) {
    NuiUiRect r = nui_ui_next_rect(ui);
    int changed = 0;
    int x = r.x;
    for (int i = 0; i < count; i++) {
        char vis[128];
        copy_label(vis, sizeof(vis), labels[i]);
        int w = text_w(ui->font, vis) + 2 * 14;
        NuiUiRect tr = rect_make(x, r.y, w, r.h);
        nui_ui_push_id_int(ui, i);
        NuiUiId id = nui_ui_get_id(ui, labels[i]);
        nui_ui_pop_id(ui);
        int hovered, held;
        if (nui_ui_interact(ui, id, tr, &hovered, &held) && active && *active != i) { *active = i; changed = 1; ui->again = 1; }
        if (hovered) ui->cursor = NUI_WSI_CURSOR_HAND;
        int on = active && *active == i;
        hover_overlay(ui, tr, hovered && !on, held, 4);
        nui_ui_draw_text(ui, tr, vis, NULL, on ? ui->t.text : ui->t.text_dim, NUI_UI_ALIGN_CENTER);
        if (on) nui_gfx_fill_round_rect(ui->win, tr.x + 6, tr.y + tr.h - 3, tr.w - 12, 3, 1, ui->t.accent);
        x += w + 2;
    }
    nui_gfx_fill_rect_blend(ui->win, r.x, r.y + r.h - 1, r.w, 1, ui->t.border);
    return changed;
}

int nui_ui_selectable(NuiUiContext* ui, const char* label, int selected) {
    NuiUiRect r = nui_ui_next_rect(ui);
    NuiUiId id = nui_ui_get_id(ui, label);
    int hovered, held;
    int clicked = nui_ui_interact(ui, id, r, &hovered, &held);
    if (hovered) ui->cursor = NUI_WSI_CURSOR_HAND;
    if (selected) nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, r.h, 4, ui->t.selection);
    hover_overlay(ui, r, hovered, held, 4);
    nui_ui_draw_text(ui, rect_make(r.x + 8, r.y, imax(0, r.w - 16), r.h), label, NULL, ui->t.text, NUI_UI_ALIGN_LEFT);
    return clicked;
}

void nui_ui_icon(NuiUiContext* ui, NuiImage* img, int size, uint32_t tint) {
    NuiUiRect r = nui_ui_next_rect(ui);
    if (!img) return;
    if (size <= 0) size = imin(r.w, r.h);
    int x = r.x + (r.w - size) / 2, y = r.y + (r.h - size) / 2;
    if (tint) nui_gfx_draw_image_tinted(ui->win, img, x, y, size, size, tint);
    else nui_gfx_draw_image(ui->win, img, x, y, size, size, 0, 0, 0, 0, 0, 0);
}

void nui_ui_badge(NuiUiContext* ui, const char* text, uint32_t color) {
    NuiUiRect r = nui_ui_next_rect(ui);
    NuiFont* f = ui->small ? ui->small : ui->font;
    char vis[128];
    copy_label(vis, sizeof(vis), text);
    int tw = text_w(f, vis);
    int h = ui->small_line_h + 6;
    int w = imin(r.w, tw + 16);
    NuiUiRect b = rect_make(r.x, r.y + (r.h - h) / 2, w, h);
    nui_gfx_fill_round_rect(ui->win, b.x, b.y, b.w, b.h, h / 2, with_alpha(color, 0x33));
    nui_ui_draw_text(ui, b, vis, f, color | 0xFF000000u, NUI_UI_ALIGN_CENTER);
}

void nui_ui_progress(NuiUiContext* ui, float value, uint32_t color) {
    NuiUiRect r = nui_ui_next_rect(ui);
    if (!(value >= 0)) value = 0;   // also NaN (0 / 0 before a download starts)
    if (value > 1) value = 1;
    int h = 6;
    int y = r.y + (r.h - h) / 2;
    nui_gfx_fill_round_rect(ui->win, r.x, y, r.w, h, h / 2, ui->t.panel_alt);
    int fw = (int)(r.w * value + 0.5f);
    if (fw > 0) nui_gfx_fill_round_rect(ui->win, r.x, y, imax(fw, h), h, h / 2, color ? color : ui->t.accent);
}

void nui_ui_progress_indeterminate(NuiUiContext* ui, float phase, uint32_t color) {
    NuiUiRect r = nui_ui_next_rect(ui);
    int h = 6;
    int y = r.y + (r.h - h) / 2;
    nui_gfx_fill_round_rect(ui->win, r.x, y, r.w, h, h / 2, ui->t.panel_alt);
    float p = fmodf(phase, 1.0f);
    if (p < 0.0f) p += 1.0f;
    // Ping-pong triangle wave across [0, 1]
    float pos = p < 0.5f ? (p * 2.0f) : (2.0f - p * 2.0f);
    int pw = imax(h * 3, r.w / 3);
    if (pw > r.w) pw = r.w;
    int px = r.x + (int)((float)(r.w - pw) * pos + 0.5f);
    if (pw > 0) nui_gfx_fill_round_rect(ui->win, px, y, pw, h, h / 2, color ? color : ui->t.accent);
}

void nui_ui_begin_disabled(NuiUiContext* ui, int disabled) {
    if (ui && disabled) ui->disabled_depth++;
}

void nui_ui_end_disabled(NuiUiContext* ui) {
    if (ui && ui->disabled_depth > 0) ui->disabled_depth--;
}

int nui_ui_spinbox(NuiUiContext* ui, const char* id_str, int* value, int min_val, int max_val, int step) {
    NuiUiRect r = nui_ui_next_rect(ui);
    if (!ui || !value) return 0;
    if (step <= 0) step = 1;
    if (max_val < min_val) max_val = min_val;
    int v = *value;
    if (v < min_val) v = min_val;
    if (v > max_val) v = max_val;
    int changed = (v != *value);

    int bw = imin(28, r.w / 4);
    NuiUiRect r_dec = rect_make(r.x, r.y, bw, r.h);
    NuiUiRect r_inc = rect_make(r.x + r.w - bw, r.y, bw, r.h);
    NuiUiRect r_mid = rect_make(r.x + bw + 2, r.y, imax(0, r.w - 2 * bw - 4), r.h);
    int disabled = ui->disabled_depth > 0;

    nui_ui_push_id(ui, id_str ? id_str : "spin");
    int h_dec = 0, d_dec = 0, h_inc = 0, d_inc = 0;
    if (nui_ui_interact(ui, nui_ui_get_id(ui, "dec"), r_dec, &h_dec, &d_dec)) { v -= step; changed = 1; ui->again = 1; }
    if (nui_ui_interact(ui, nui_ui_get_id(ui, "inc"), r_inc, &h_inc, &d_inc)) { v += step; changed = 1; ui->again = 1; }
    if (!disabled && ui->wheel && nui_ui_mouse_over(ui, r)) {
        v += (ui->wheel > 0 ? step : -step);
        ui->wheel = 0;
        changed = 1;
        ui->again = 1;
    }
    if (v < min_val) v = min_val;
    if (v > max_val) v = max_val;

    // Draw buttons
    nui_gfx_fill_round_rect(ui->win, r_dec.x, r_dec.y, r_dec.w, r_dec.h, ui->t.radius, ui->t.panel_alt);
    nui_gfx_draw_round_rect(ui->win, r_dec.x, r_dec.y, r_dec.w, r_dec.h, ui->t.radius, 1, ui->t.border);
    hover_overlay(ui, r_dec, h_dec, d_dec, ui->t.radius);
    nui_ui_draw_text(ui, r_dec, "-", NULL, disabled ? ui->t.text_dim : ui->t.text, NUI_UI_ALIGN_CENTER);

    nui_gfx_fill_round_rect(ui->win, r_inc.x, r_inc.y, r_inc.w, r_inc.h, ui->t.radius, ui->t.panel_alt);
    nui_gfx_draw_round_rect(ui->win, r_inc.x, r_inc.y, r_inc.w, r_inc.h, ui->t.radius, 1, ui->t.border);
    hover_overlay(ui, r_inc, h_inc, d_inc, ui->t.radius);
    nui_ui_draw_text(ui, r_inc, "+", NULL, disabled ? ui->t.text_dim : ui->t.text, NUI_UI_ALIGN_CENTER);

    // Middle editable box
    nui_gfx_fill_round_rect(ui->win, r_mid.x, r_mid.y, r_mid.w, r_mid.h, ui->t.radius, ui->t.panel_alt);
    nui_gfx_draw_round_rect(ui->win, r_mid.x, r_mid.y, r_mid.w, r_mid.h, ui->t.radius, 1, ui->t.border);
    char num[32];
    snprintf(num, sizeof(num), "%d", v);
    nui_ui_draw_text(ui, r_mid, num, NULL, disabled ? ui->t.text_dim : ui->t.text, NUI_UI_ALIGN_CENTER);

    // Direct keyboard +/- when hovered or focused
    NuiUiId mid_id = nui_ui_get_id(ui, "mid");
    int h_mid = 0, d_mid = 0;
    nui_ui_interact(ui, mid_id, r_mid, &h_mid, &d_mid);
    if (!disabled && ui->pressed && ui->active == mid_id) { ui->focus = mid_id; ui->focus_kept = 1; ui->again = 1; }
    if (!disabled && ui->focus == mid_id) {
        ui->focus_kept |= !ui->pressed || nui_ui_mouse_over(ui, r_mid);
        nui_gfx_draw_round_rect(ui->win, r_mid.x, r_mid.y, r_mid.w, r_mid.h, ui->t.radius, 2, ui->t.accent);
        for (int k = 0; k < ui->nkeys; k++) {
            int key = ui->keys[k] & NUI__KEY_MASK;
            if (key == NUI_EVT_KEY_UP) { v += step; changed = 1; ui->again = 1; }
            else if (key == NUI_EVT_KEY_DOWN) { v -= step; changed = 1; ui->again = 1; }
            else if (key == NUI_EVT_KEY_BACKSPACE) { v /= 10; changed = 1; ui->again = 1; }
        }
        for (int i = 0; i < ui->text_len; i++) {
            char ch = ui->text_in[i];
            if (ch >= '0' && ch <= '9') {
                long long nv = (long long)v * 10 + (ch - '0');
                if (nv <= max_val) { v = (int)nv; changed = 1; ui->again = 1; }
            } else if (ch == '-' && min_val < 0) {
                v = -v; changed = 1; ui->again = 1;
            }
        }
        if (v < min_val) v = min_val;
        if (v > max_val) v = max_val;
    }
    if (!disabled && (h_dec || h_inc)) ui->cursor = NUI_WSI_CURSOR_HAND;
    nui_ui_pop_id(ui);

    if (changed) *value = v;
    return changed;
}

void nui_ui_tooltip(NuiUiContext* ui, NuiUiRect r, const char* text) {
    if (!ui || !text || !*text || ui->popup) return;
    if (nui_ui_mouse_over(ui, r)) {
        ui->tooltip_active = 1;
        ui->tooltip_x = ui->mx + 12;
        ui->tooltip_y = ui->my + 18;
        snprintf(ui->tooltip_text, sizeof(ui->tooltip_text), "%s", text);
    }
}

// The next line of a tooltip: up to '\n', or to the last space that keeps it
// within max_w. Returns its length; *next = where the following one starts.
static int tooltip_line(NuiFont* f, const char* s, int max_w, const char** next) {
    char buf[2048];
    int n = 0, space = -1;
    while (s[n] && s[n] != '\n' && n < (int)sizeof(buf) - 5) {
        int k = 1;
        while (((unsigned char)s[n + k] & 0xC0) == 0x80) k++;
        memcpy(buf, s, (size_t)(n + k));
        buf[n + k] = 0;
        if (n > 0 && text_w(f, buf) > max_w) {
            if (space > 0) { *next = s + space + 1; return space; }
            *next = s + n;
            return n;
        }
        if (s[n] == ' ') space = n;
        n += k;
    }
    *next = s[n] == '\n' ? s + n + 1 : s + n;
    return n;
}

static void draw_tooltip(NuiUiContext* ui) {
    if (!ui || !ui->tooltip_active || !ui->tooltip_text[0]) return;
    NuiFont* f = ui->small ? ui->small : ui->font;
    int ww = 0, wh = 0, tw = 0, lines = 0;
    nui_wsi_get_window_size(ui->win, &ww, &wh);
    int max_w = imax(60, imin(620, ww - 32));
    char buf[2048];
    for (const char* p = ui->tooltip_text; *p; lines++) {
        const char* next;
        int n = tooltip_line(f, p, max_w, &next);
        memcpy(buf, p, (size_t)n);
        buf[n] = 0;
        tw = imax(tw, text_w(f, buf));
        p = next;
    }
    int w = tw + 16;
    int h = ui->small_line_h * lines + 10;
    int x = ui->tooltip_x, y = ui->tooltip_y;
    if (x + w > ww - 4) x = imax(4, ww - w - 4);
    if (y + h > wh - 4) y = imax(4, ui->my - h - 8);
    nui_gfx_fill_round_rect_with_shadow(ui->win, x, y, w, h, 4, ui->t.panel, ui->t.border, 8, 0, 3, 0x55000000);
    int ly = y + 5;
    for (const char* p = ui->tooltip_text; *p; ly += ui->small_line_h) {
        const char* next;
        int n = tooltip_line(f, p, max_w, &next);
        memcpy(buf, p, (size_t)n);
        buf[n] = 0;
        nui_ui_draw_text(ui, rect_make(x + 8, ly, tw + 4, ui->small_line_h), buf, f, ui->t.text, NUI_UI_ALIGN_LEFT);
        p = next;
    }
}

void nui_ui_begin_menubar(NuiUiContext* ui, NuiUiRect r) {
    if (!ui) return;
    ui->menubar_active = 1;
    ui->menubar_rect = r;
    ui->menubar_x = r.x + 6;
    ui->menubar_any_open = 0;
    nui_gfx_fill_rect_blend(ui->win, r.x, r.y, r.w, r.h, ui->t.panel | 0xFF000000u);
    nui_gfx_fill_rect_blend(ui->win, r.x, r.y + r.h - 1, r.w, 1, ui->t.border);
}

// popup_fill for NuiUiMenuItem lists (menubar, context menus).
static void popup_fill_menu(NuiUiContext* ui, NuiUiRect r, const NuiUiMenuItem* items, int count) {
    ui->popup_drawn = 1;
    ui->popup_kind = POPUP_MENU_EX;
    ui->popup_count = imin(imax(items ? count : 0, 0), POPUP_MAX);
    int ih = ui->t.row_height - 4, ph = 8, pw = 160;
    NuiFont* sf = ui->small ? ui->small : ui->font;
    for (int i = 0; i < ui->popup_count; i++) {
        const NuiUiMenuItem* it = &items[i];
        ui->popup_ids[i] = it->id;
        ui->popup_flags[i] = it->flags;
        copy_label(ui->popup_items[i], POPUP_ITEM_LEN, it->label ? it->label : "");
        if (it->shortcut) snprintf(ui->popup_shortcuts[i], sizeof(ui->popup_shortcuts[i]), "%s", it->shortcut);
        else ui->popup_shortcuts[i][0] = 0;
        if (it->flags & NUI_UI_MENU_SEPARATOR) {
            ph += POPUP_SEP_H;
        } else {
            ph += ih;
            int lw = text_w(ui->font, ui->popup_items[i]);
            int sw = ui->popup_shortcuts[i][0] ? (text_w(sf, ui->popup_shortcuts[i]) + 20) : 0;
            pw = imax(pw, lw + sw + 44);
        }
    }
    ui->popup_sel = -1;
    popup_place(ui, r, 2, pw, ph);
}

int nui_ui_menu_ex(NuiUiContext* ui, const char* label, const NuiUiMenuItem* items, int count) {
    if (!ui || !ui->menubar_active || !label) return 0;
    char vis[128];
    copy_label(vis, sizeof(vis), label);
    int tw = text_w(ui->font, vis);
    int w = tw + 18;
    NuiUiRect r = rect_make(ui->menubar_x, ui->menubar_rect.y + 2, w, imax(0, ui->menubar_rect.h - 4));
    ui->menubar_x += w + 2;

    NuiUiId id = nui_ui_get_id(ui, label);
    int chosen = 0;
    if (ui->popup_chosen_id == id) {
        chosen = ui->popup_chosen;
        ui->popup_chosen_id = 0;
    }
    int hovered = 0, held = 0;
    int clicked = nui_ui_interact(ui, id, r, &hovered, &held);
    if (clicked) {
        ui->popup = (ui->popup == id) ? 0 : id;
        ui->popup_pressing = 0;
        ui->again = 1;
    } else if (hovered && ui->popup && ui->popup != id && ui->popup_kind == POPUP_MENU_EX) {
        // Hover-switch between menubar dropdowns while a menu is already open.
        ui->popup = id;
        ui->popup_pressing = 0;
        ui->again = 1;
    }
    if (hovered) ui->cursor = NUI_WSI_CURSOR_HAND;
    int open = (ui->popup == id);
    if (open) ui->menubar_any_open = 1;
    if (open) nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, r.h, 4, ui->t.selection);
    else hover_overlay(ui, r, hovered, held, 4);
    nui_ui_draw_text(ui, r, vis, NULL, ui->t.text, NUI_UI_ALIGN_CENTER);

    if (open) popup_fill_menu(ui, r, items, count);
    return chosen;
}

void nui_ui_end_menubar(NuiUiContext* ui) {
    if (ui) ui->menubar_active = 0;
}

int nui_ui_context_menu(NuiUiContext* ui, const char* id_str, int open, const NuiUiMenuItem* items, int count) {
    if (!ui || !id_str) return 0;
    NuiUiId id = nui_ui_get_id(ui, id_str);
    int chosen = 0;
    if (ui->popup_chosen_id == id) {
        chosen = ui->popup_chosen;
        ui->popup_chosen_id = 0;
    }
    if (open) {
        ui->popup = id;
        ui->popup_pressing = 0;
        ui->popup_valid_prev = 0;
        ui->popup_hot = -1;
        ui->popup_scroll = 0;
        ui->ctx_x = ui->mx;
        ui->ctx_y = ui->my;
        ui->right_pressed = 0; // one menu per click
        ui->again = 1;
    }
    if (ui->popup == id) popup_fill_menu(ui, rect_make(ui->ctx_x, ui->ctx_y, 0, 0), items, count);
    return chosen;
}

/* ==== Extensions (feature/ui-widgets) ======================================= */

/* ---- rects and images ------------------------------------------------------------ */

int nui_ui_rect_contains(NuiUiRect r, int x, int y) { return rect_contains(r, x, y); }

NuiUiRect nui_ui_fit_rect(NuiUiRect r, int w, int h) {
    if (w <= 0 || h <= 0 || r.w <= 0 || r.h <= 0) return rect_make(r.x + r.w / 2, r.y + r.h / 2, 0, 0);
    // Compare w/h with r.w/r.h without floats: w * r.h vs h * r.w.
    long long a = (long long)w * r.h, b = (long long)h * r.w;
    int fw = r.w, fh = r.h;
    if (a > b) fh = (int)((long long)r.w * h / w); // wider than r: full width
    else fw = (int)((long long)r.h * w / h);       // taller: full height
    return rect_make(r.x + (r.w - fw) / 2, r.y + (r.h - fh) / 2, fw, fh);
}

void nui_ui_draw_image_fit(NuiUiContext* ui, NuiUiRect r, NuiImage* img, float zoom) {
    if (!ui || !img || img->w <= 0 || img->h <= 0) return;
    if (!(zoom > 0)) zoom = 1.0f;
    NuiUiRect f = nui_ui_fit_rect(r, img->w, img->h);
    int dw = (int)(f.w * zoom + 0.5f), dh = (int)(f.h * zoom + 0.5f);
    if (dw <= 0 || dh <= 0) return;
    int saved[4];
    current_clip(ui, saved);
    NuiUiRect clip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), r);
    if (clip.w > 0 && clip.h > 0) {
        nui_gfx_set_clip_rect(ui->win, clip.x, clip.y, clip.w, clip.h);
        nui_gfx_draw_image(ui->win, img, r.x + (r.w - dw) / 2, r.y + (r.h - dh) / 2, dw, dh, 0, 0, img->w, img->h, 0, 0);
        nui_gfx_set_clip_rect(ui->win, saved[0], saved[1], saved[2], saved[3]);
    }
}

int nui_ui_wheel_zoom(NuiUiContext* ui, NuiUiRect r, float* zoom, float min_zoom, float max_zoom) {
    if (!ui || !zoom || !ui->wheel || !nui_ui_mouse_over(ui, r)) return 0;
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

int nui_ui_splitter(NuiUiContext* ui, const char* id_str, NuiUiRect r, int dir, int* pos,
                  int min_a, int min_b, NuiUiRect* a, NuiUiRect* b) {
    int horiz = dir != NUI_UI_SPLIT_TOP_BOTTOM; // panes side by side, bar dragged along x
    int len = horiz ? r.w : r.h;
    int bar = imax(4, ui->t.spacing);
    int p = pos ? *pos : len / 2;
    int lo = imax(0, min_a), hi = imax(lo, len - bar - imax(0, min_b));
    hi = imin(hi, imax(0, len - bar));
    lo = imin(lo, hi);
    NuiUiId id = nui_ui_get_id(ui, id_str);
    NuiUiRect barr = horiz ? rect_make(r.x + p, r.y, bar, r.h) : rect_make(r.x, r.y + p, r.w, bar);
    NuiUiRect hit = horiz ? rect_make(barr.x - 2, barr.y, barr.w + 4, barr.h) : rect_make(barr.x, barr.y - 2, barr.w, barr.h + 4);
    int hovered = 0, held = 0;
    nui_ui_interact(ui, id, hit, &hovered, &held);
    int m = horiz ? ui->mx : ui->my;
    if (ui->active == id && ui->pressed) { ui->drag_m0 = m; ui->drag_off0 = p; }
    if (held) p = ui->drag_off0 + (m - ui->drag_m0);
    if (p < lo) p = lo;
    if (p > hi) p = hi;
    if (hovered || held) ui->cursor = horiz ? NUI_WSI_CURSOR_SIZE_WE : NUI_WSI_CURSOR_SIZE_NS;
    int changed = pos && *pos != p;
    if (changed) { *pos = p; ui->again = 1; }
    barr = horiz ? rect_make(r.x + p, r.y, bar, r.h) : rect_make(r.x, r.y + p, r.w, bar);
    if (hovered || held) nui_gfx_fill_rect_blend(ui->win, barr.x, barr.y, barr.w, barr.h, with_alpha(ui->t.accent, held ? 0xC0 : 0x70));
    else if (horiz) nui_gfx_fill_rect_blend(ui->win, barr.x + bar / 2, barr.y, 1, barr.h, ui->t.border);
    else nui_gfx_fill_rect_blend(ui->win, barr.x, barr.y + bar / 2, barr.w, 1, ui->t.border);
    if (a) *a = horiz ? rect_make(r.x, r.y, p, r.h) : rect_make(r.x, r.y, r.w, p);
    if (b) *b = horiz ? rect_make(r.x + p + bar, r.y, imax(0, r.w - p - bar), r.h)
                      : rect_make(r.x, r.y + p + bar, r.w, imax(0, r.h - p - bar));
    return changed;
}

int nui_ui_scrollbar(NuiUiContext* ui, const char* id_str, NuiUiRect r, int vertical, int content, int view, int* offset) {
    if (!ui || !offset) return 0;
    int old = *offset;
    // The wheel over the bar itself scrolls it (vertical bars).
    if (vertical && ui->wheel && content > view && nui_ui_mouse_over(ui, r)) {
        *offset -= ui->wheel * ui->t.row_height * 3 / 120;
        ui->wheel = 0;
    }
    scrollbar_impl(ui, nui_ui_get_id(ui, id_str), r, vertical, content, view, offset);
    if (*offset != old) { ui->again = 1; return 1; }
    return 0;
}

/* ---- drop-down menus -------------------------------------------------------------------- */

int nui_ui_menu_button(NuiUiContext* ui, const char* label, const char** items, int count) {
    NuiUiRect r = nui_ui_next_rect(ui);
    NuiUiId id = nui_ui_get_id(ui, label);
    int chosen = -1;
    if (ui->popup_chosen_id == id) { chosen = ui->popup_chosen; ui->popup_chosen_id = 0; }
    int hovered, held;
    if (nui_ui_interact(ui, id, r, &hovered, &held)) { ui->popup = (ui->popup == id) ? 0 : id; ui->popup_pressing = 0; ui->again = 1; }
    if (hovered) ui->cursor = NUI_WSI_CURSOR_HAND;
    nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, ui->t.panel_alt);
    nui_gfx_draw_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, 1, ui->popup == id ? ui->t.accent : ui->t.border);
    hover_overlay(ui, r, hovered, held, ui->t.radius);
    nui_ui_draw_text(ui, rect_make(r.x + 8, r.y, imax(0, r.w - 30), r.h), label, NULL, ui->t.text, NUI_UI_ALIGN_CENTER);
    draw_chevron(ui, r.x + r.w - 14, r.y + r.h / 2, ui->t.text_dim);
    if (ui->popup == id) {
        int w = r.w;
        for (int i = 0; i < count && i < POPUP_MAX; i++)
            if (items && items[i]) w = imax(w, text_w(ui->font, items[i]) + 32);
        popup_fill(ui, POPUP_MENU, items, count, -1, NULL, r, w);
    }
    return chosen;
}

int nui_ui_multi_select(NuiUiContext* ui, const char* id_str, const char** items, int count, int* checked) {
    NuiUiRect r = nui_ui_next_rect(ui);
    NuiUiId id = nui_ui_get_id(ui, id_str);
    int changed = 0;
    if (ui->popup_chosen_id == id) {
        int i = ui->popup_chosen;
        if (checked && i >= 0 && i < count) { checked[i] = !checked[i]; changed = 1; }
        ui->popup_chosen_id = 0;
    }
    int hovered, held;
    if (nui_ui_interact(ui, id, r, &hovered, &held)) { ui->popup = (ui->popup == id) ? 0 : id; ui->popup_pressing = 0; ui->again = 1; }
    if (hovered) ui->cursor = NUI_WSI_CURSOR_HAND;
    nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, ui->t.panel_alt);
    nui_gfx_draw_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, 1, ui->popup == id ? ui->t.accent : ui->t.border);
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
    nui_ui_draw_text(ui, rect_make(r.x + 8, r.y, imax(0, r.w - 30), r.h), any ? sum : "-", NULL,
                  any ? ui->t.text : ui->t.text_dim, NUI_UI_ALIGN_LEFT);
    draw_chevron(ui, r.x + r.w - 14, r.y + r.h / 2, ui->t.text_dim);
    if (ui->popup == id) popup_fill(ui, POPUP_MULTI, items, count, -1, checked, r, r.w);
    return changed;
}

/* ---- modal view ------------------------------------------------------------------------------ */

int nui_ui_begin_modal(NuiUiContext* ui, const char* title, int w, int h, int* open) {
    if (!ui || (open && !*open) || ui->modal_depth > 0) return 0;
    int ww, wh;
    nui_wsi_get_window_size(ui->win, &ww, &wh);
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
    NuiUiRect card = rect_make((ww - w) / 2, (wh - h) / 2, w, h);
    current_clip(ui, ui->modal_clip);
    nui_gfx_reset_clip_rect(ui->win);
    nui_gfx_fill_rect_blend(ui->win, 0, 0, ww, wh, 0x8C000000);
    nui_gfx_fill_round_rect_with_shadow(ui->win, card.x, card.y, card.w, card.h, ui->t.radius + 2, ui->t.panel, ui->t.border,
                               18, 0, 6, 0x70000000);
    ui->modal_depth = 1;
    ui->modal_drawn = 1;
    ui->modal_rect = card;
    ui->modal_open = open;
    int pad = ui->t.padding, th = ui->t.row_height + 8;
    nui_ui_draw_text(ui, rect_make(card.x + pad, card.y, imax(0, card.w - 2 * pad - (open ? th : 0)), th),
                  title ? title : "", NULL, ui->t.text, NUI_UI_ALIGN_LEFT);
    nui_gfx_fill_rect_blend(ui->win, card.x + 1, card.y + th, imax(0, card.w - 2), 1, ui->t.border);
    if (open) {
        NuiUiRect cb = rect_make(card.x + card.w - th + 6, card.y + 6, th - 12, th - 12);
        NuiUiId cid = hash_str(0x4D6F64u, title ? title : "");
        int hovered, held;
        if (nui_ui_interact(ui, cid, cb, &hovered, &held)) { *open = 0; ui->again = 1; }
        if (hovered) ui->cursor = NUI_WSI_CURSOR_HAND;
        hover_overlay(ui, cb, hovered, held, 4);
        float cx = cb.x + cb.w * 0.5f, cy = cb.y + cb.h * 0.5f;
        nui_gfx_draw_line_aa(ui->win, cx - 4.5f, cy - 4.5f, cx + 4.5f, cy + 4.5f, 1.6f, ui->t.text_dim);
        nui_gfx_draw_line_aa(ui->win, cx - 4.5f, cy + 4.5f, cx + 4.5f, cy - 4.5f, 1.6f, ui->t.text_dim);
    }
    NuiUiRect body = rect_make(card.x + pad, card.y + th + pad, imax(0, w - 2 * pad), imax(0, h - th - 2 * pad));
    push_container(ui, card, body, -1);
    return 1;
}

void nui_ui_end_modal(NuiUiContext* ui) {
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
        if (!ui->focus_at_begin && key_pressed(ui, NUI_EVT_KEY_ESCAPE, 0)) { *open = 0; ui->again = 1; }
    }
    ui->modal_still_open = !open || *open;
    nui_gfx_set_clip_rect(ui->win, ui->modal_clip[0], ui->modal_clip[1], ui->modal_clip[2], ui->modal_clip[3]);
}

/* ---- table view ------------------------------------------------------------------------------- */

#define TABLE_MIN_SHARE 40   // narrowest width a column of width 0 gets
#define TABLE_MIN_COL   24   // narrowest width a column can be resized to
#define TABLE_CELL_PAD  6

void nui_ui_begin_table(NuiUiContext* ui, const char* id_str, NuiUiRect r, NuiUiColumn* cols, int ncols,
                     int nrows, int row_height, int* first, int* end) {
    if (first) *first = 0;
    if (end) *end = 0;
    if (!ui) return;
    if (ui->tb.active) nui_ui_end_table(ui);
    Table* tb = &ui->tb;
    memset(tb, 0, sizeof(*tb));
    if (!cols) ncols = 0;
    ncols = imax(0, imin(ncols, MAX_COLS));
    nrows = imax(0, nrows);
    tb->id = nui_ui_get_id(ui, id_str);
    tb->r = r;
    tb->cols = cols;
    tb->ncols = ncols;
    tb->nrows = nrows;
    tb->row_h = row_height > 0 ? row_height : ui->t.row_height;
    tb->header_h = ui->t.row_height;
    tb->row = -1;
    tb->header_clicked = -1;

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
    apply_scroll_into_view(ui, sy);
    if (ui->wheel && nui_ui_mouse_over(ui, r)) {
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
    nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, ui->t.panel);
    int saved[4];
    current_clip(ui, saved);
    NuiUiRect hr = rect_make(r.x, r.y, r.w, tb->header_h);
    NuiUiRect hclip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), hr);
    if (hclip.w > 0 && hclip.h > 0) {
        nui_gfx_set_clip_rect(ui->win, hclip.x, hclip.y, hclip.w, hclip.h);
        nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, tb->header_h + ui->t.radius * 2, ui->t.radius, ui->t.panel_alt);
        nui_gfx_fill_rect_blend(ui->win, r.x, r.y + tb->header_h - 1, r.w, 1, ui->t.border);
        NuiUiRect hview = rect_intersect(hclip, rect_make(tb->view.x, r.y, tb->view.w, tb->header_h));
        nui_gfx_set_clip_rect(ui->win, hview.x, hview.y, hview.w, hview.h);
        for (int c = 0; c < ncols; c++) {
            NuiUiRect hcell = rect_make(tb->col_x[c], r.y, imax(0, tb->col_w[c] - (cols[c].width > 0 ? 4 : 0)), tb->header_h);
            int hhov = 0, hheld = 0;
            if (nui_ui_interact(ui, hash_int(tb->id ^ 0x48454144u, c), hcell, &hhov, &hheld)) {
                tb->header_clicked = c;
                ui->again = 1;
            }
            if (hhov) {
                nui_gfx_fill_rect_blend(ui->win, hcell.x, hcell.y, hcell.w, hcell.h, ui->t.hover);
                ui->cursor = NUI_WSI_CURSOR_HAND;
            }
            NuiUiRect cr = rect_make(tb->col_x[c] + TABLE_CELL_PAD, r.y, imax(0, tb->col_w[c] - 2 * TABLE_CELL_PAD), tb->header_h);
            if (cols[c].title) nui_ui_draw_text(ui, cr, cols[c].title, NULL, ui->t.text_dim, cols[c].align);
            if (c < ncols - 1) nui_gfx_fill_rect_blend(ui->win, tb->col_x[c] + tb->col_w[c] - 1, r.y + 6, 1, imax(0, tb->header_h - 12), ui->t.border);
            if (cols[c].width <= 0) continue;
            // Resize a fixed-width column by dragging its right edge.
            NuiUiRect grip = rect_make(tb->col_x[c] + tb->col_w[c] - 4, r.y, 8, tb->header_h);
            NuiUiId gid = hash_int(tb->id ^ 0xC0105EEDu, c);
            int hovered = 0, held = 0;
            nui_ui_interact(ui, gid, grip, &hovered, &held);
            if (hovered || held) ui->cursor = NUI_WSI_CURSOR_SIZE_WE;
            if (ui->active == gid && ui->pressed) { ui->drag_m0 = ui->mx; ui->drag_off0 = cols[c].width; }
            if (held) {
                int nw = imax(TABLE_MIN_COL, ui->drag_off0 + ui->mx - ui->drag_m0);
                if (nw != cols[c].width) { cols[c].width = nw; ui->again = 1; }
            }
        }
        nui_gfx_set_clip_rect(ui->win, saved[0], saved[1], saved[2], saved[3]);
    }

    // The rows are a container clipped to the viewport.
    push_container(ui, tb->view, tb->view, -1);
    tb->active = 1;
    if (first) *first = imin(nrows, sy->offset / tb->row_h);
    if (end) *end = imin(nrows, (sy->offset + view_h + tb->row_h - 1) / tb->row_h);
}

// A press on the row that no widget in it took selects the row: claimed
// after its cells ran (on release, nui_ui_table_row reports the click).
static void table_finish_row(NuiUiContext* ui) {
    Table* tb = &ui->tb;
    if (tb->row < 0) return;
    nui_ui_interact(ui, tb->row_id, tb->row_r, NULL, NULL);
    tb->row = -1;
}

int nui_ui_table_row(NuiUiContext* ui, int row, int selected) {
    if (!ui) return 0;
    Table* tb = &ui->tb;
    if (!tb->active) return 0;
    table_finish_row(ui);
    int y = tb->view.y + row * tb->row_h - ui->scrolls[tb->sy].offset;
    NuiUiRect rr = rect_make(tb->view.x, y, tb->view.w, tb->row_h);
    NuiUiId rid = hash_int(tb->id ^ 0x0F0F0F0Fu, row);
    tb->row = row;
    tb->row_r = rr;
    tb->row_id = rid;
    int over = nui_ui_mouse_over(ui, rr);
    int clicked = ui->released && ui->active == rid && over;
    int hovered = over && (ui->active == 0 || ui->active == rid);
    if (hovered) ui->hot = rid;
    if (selected) nui_gfx_fill_rect_blend(ui->win, rr.x, rr.y, rr.w, rr.h, ui->t.selection);
    else if (row & 1) nui_gfx_fill_rect_blend(ui->win, rr.x, rr.y, rr.w, rr.h, with_alpha(ui->t.panel_alt, 0x90));
    if (ui->active == rid && ui->down) nui_gfx_fill_rect_blend(ui->win, rr.x, rr.y, rr.w, rr.h, ui->t.pressed);
    else if (hovered) nui_gfx_fill_rect_blend(ui->win, rr.x, rr.y, rr.w, rr.h, ui->t.hover);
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

NuiUiRect nui_ui_table_cell(NuiUiContext* ui, int col) {
    if (!ui) return rect_make(0, 0, 0, 0);
    Table* tb = &ui->tb;
    if (!tb->active || tb->row < 0 || col < 0 || col >= tb->ncols) return rect_make(0, 0, 0, 0);
    return rect_make(tb->col_x[col] + TABLE_CELL_PAD, tb->row_r.y, imax(0, tb->col_w[col] - 2 * TABLE_CELL_PAD), tb->row_h);
}

void nui_ui_table_text(NuiUiContext* ui, int col, const char* text, uint32_t color) {
    if (!ui) return;
    Table* tb = &ui->tb;
    if (!tb->active || tb->row < 0 || col < 0 || col >= tb->ncols || !text) return;
    nui_ui_draw_text(ui, nui_ui_table_cell(ui, col), text, NULL, color ? color : ui->t.text, tb->cols[col].align);
    Container* c = top(ui);
    if (c->fixed_cols && c->row_item == col) c->row_item = (col + 1) % c->row_count;
}

int nui_ui_table_header_clicked(NuiUiContext* ui) {
    if (!ui) return -1;
    return ui->tb.header_clicked;
}

void nui_ui_end_table(NuiUiContext* ui) {
    if (!ui) return;
    Table* tb = &ui->tb;
    if (!tb->active) return;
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
    nui_gfx_draw_round_rect(ui->win, tb->r.x, tb->r.y, tb->r.w, tb->r.h, ui->t.radius, 1, ui->t.border);
}

/* ---- text area (gap buffer) ---------------------------------------------------------------------- */

#define TA_PAD      6
#define TA_LINE_MAX 4096   // bytes of a line that are drawn and measured

static int ta_cont(char c) { return ((unsigned char)c & 0xC0) == 0x80; }
static int ta_word(char c) {
    unsigned char u = (unsigned char)c;
    return u >= 0x80 || u == '_' || (u >= '0' && u <= '9') || (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z');
}

static size_t ta_next(const NuiGapBuf* b, size_t pos) {
    size_t len = nui_gapbuf_length(b);
    if (pos >= len) return len;
    pos++;
    while (pos < len && ta_cont(nui_gapbuf_at(b, pos))) pos++;
    return pos;
}

static size_t ta_prev(const NuiGapBuf* b, size_t pos) {
    if (pos == 0) return 0;
    pos--;
    while (pos > 0 && ta_cont(nui_gapbuf_at(b, pos))) pos--;
    return pos;
}

static void ta_push_line(NuiUiContext* ui, size_t start) {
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
static void ta_index(NuiUiContext* ui, const NuiGapBuf* b) {
    size_t len = nui_gapbuf_length(b);
    if (ui->ta_buf == b && ui->ta_version == nui_gapbuf_version(b) && ui->ta_len == len && ui->ta_n > 0) return;
    ui->ta_buf = b;
    ui->ta_version = nui_gapbuf_version(b);
    ui->ta_len = len;
    ui->ta_n = 0;
    ta_push_line(ui, 0);
    char chunk[4096];
    for (size_t pos = 0; pos < len;) {
        size_t n = nui_gapbuf_copy(b, pos, sizeof(chunk), chunk);
        if (n == 0) break;
        for (size_t i = 0; i < n; i++)
            if (chunk[i] == '\n') ta_push_line(ui, pos + i + 1);
        pos += n;
    }
}

static int ta_count(NuiUiContext* ui) { return ui->ta_n > 0 ? ui->ta_n : 1; }
static size_t ta_start(NuiUiContext* ui, int k) { return ui->ta_n > 0 ? ui->ta_lines[k] : 0; }
static size_t ta_end(NuiUiContext* ui, int k) { return k + 1 < ui->ta_n ? ui->ta_lines[k + 1] - 1 : ui->ta_len; }

static int ta_line_of(NuiUiContext* ui, size_t pos) {
    int lo = 0, hi = ta_count(ui) - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (ta_start(ui, mid) <= pos) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

// Line k's bytes (at most TA_LINE_MAX - 1), NUL-terminated; returns the count.
static int ta_line_text(NuiUiContext* ui, const NuiGapBuf* b, int k, char* out) {
    size_t a = ta_start(ui, k), e = ta_end(ui, k);
    size_t n = e > a ? e - a : 0;
    if (n > TA_LINE_MAX - 1) n = TA_LINE_MAX - 1;
    n = nui_gapbuf_copy(b, a, n, out);
    out[n] = 0;
    return (int)n;
}

// x of byte offset off in line s.
static int ta_x(NuiFont* f, const char* s, int off) {
    char tmp[TA_LINE_MAX];
    if (off <= 0) return 0;
    if (off > TA_LINE_MAX - 1) off = TA_LINE_MAX - 1;
    memcpy(tmp, s, (size_t)off);
    tmp[off] = 0;
    return text_w(f, tmp);
}

// Byte offset in line s (n bytes) of the char boundary nearest to x
// (binary search: prefix widths grow with the offset).
static int ta_hit(NuiFont* f, const char* s, int n, int x) {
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
static size_t ta_pos_at(NuiUiContext* ui, const NuiGapBuf* b, NuiUiRect inner, int scroll_y, int scroll_x, int px, int py) {
    int lh = imax(1, ui->line_h);
    int dy = py - inner.y + scroll_y;
    int k = dy < 0 ? 0 : dy / lh;
    k = imin(k, ta_count(ui) - 1);
    char line[TA_LINE_MAX];
    int n = ta_line_text(ui, b, k, line);
    return ta_start(ui, k) + (size_t)ta_hit(ui->font, line, n, px - inner.x + scroll_x);
}

static int ta_has_sel(NuiUiContext* ui) { return ui->ta_anchor != ui->ta_caret; }

static void ta_sel(NuiUiContext* ui, size_t* a, size_t* b) {
    *a = ui->ta_anchor < ui->ta_caret ? ui->ta_anchor : ui->ta_caret;
    *b = ui->ta_anchor < ui->ta_caret ? ui->ta_caret : ui->ta_anchor;
}

static int ta_delete_sel(NuiUiContext* ui, NuiGapBuf* b) {
    if (!ta_has_sel(ui)) return 0;
    size_t a, e;
    ta_sel(ui, &a, &e);
    nui_gapbuf_delete(b, a, e - a);
    ui->ta_caret = ui->ta_anchor = a;
    return 1;
}

static void ta_insert(NuiUiContext* ui, NuiGapBuf* b, const char* s, size_t n) {
    ta_delete_sel(ui, b);
    if (n && nui_gapbuf_insert(b, ui->ta_caret, s, n)) ui->ta_caret += n;
    ui->ta_anchor = ui->ta_caret;
}

static void ta_copy_sel(NuiUiContext* ui, const NuiGapBuf* b) {
    if (!ta_has_sel(ui)) return;
    size_t a, e;
    ta_sel(ui, &a, &e);
    char* s = (char*)malloc(e - a + 1);
    if (!s) return;
    s[nui_gapbuf_copy(b, a, e - a, s)] = 0;
    nui_wsi_set_clipboard_text(ui->win, s);
    free(s);
}

// Pastes the clipboard: CR LF and CR become LF, tabs 4 spaces.
static int ta_paste(NuiUiContext* ui, NuiGapBuf* b) {
    char* clip = nui_wsi_get_clipboard_text(ui->win);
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
    nui_wsi_free(clip);
    return done;
}

// Caret moved dl lines up (< 0) or down, at the preferred x.
static size_t ta_vertical(NuiUiContext* ui, const NuiGapBuf* b, int dl) {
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

static int text_area(NuiUiContext* ui, const char* id_str, NuiGapBuf* buf, const NuiUiTextAreaOpts* opts);

int nui_ui_text_area(NuiUiContext* ui, const char* id_str, NuiGapBuf* buf) { return text_area(ui, id_str, buf, NULL); }

int nui_ui_text_area_ex(NuiUiContext* ui, const char* id_str, NuiGapBuf* buf, const NuiUiTextAreaOpts* opts) {
    // The text of the area is measured and drawn with ui->font.
    NuiFont* font = ui->font;
    int line_h = ui->line_h, a, d;
    if (opts && opts->font) {
        ui->font = opts->font;
        nui_gfx_get_font_metrics(ui->font, &a, &d, &ui->line_h);
    }
    int result = text_area(ui, id_str, buf, opts);
    ui->font = font;
    ui->line_h = line_h;
    return result;
}

static int text_area(NuiUiContext* ui, const char* id_str, NuiGapBuf* buf, const NuiUiTextAreaOpts* opts) {
    NuiUiRect r = nui_ui_next_rect(ui);
    if (!buf) return 0;
    NuiUiId id = nui_ui_get_id(ui, id_str);
    NuiFont* f = ui->font;
    int lh = imax(1, ui->line_h);
    int result = 0;
    ScrollSlot* s = scroll_slot(ui, id, 1);
    ta_index(ui, buf);
    int sbw = ui->t.scrollbar_width;
    s->view_h = imax(0, r.h - 2 * TA_PAD);
    s->content_h = ta_count(ui) * lh;
    int bar = s->content_h > s->view_h ? sbw + 4 : 0;
    NuiUiRect inner = rect_make(r.x + TA_PAD + 2, r.y + TA_PAD, imax(0, r.w - 2 * TA_PAD - 4 - bar), s->view_h);

    int focused = ui->focus == id;
    if (focused && ui->ta_owner != id) { // focused with nui_ui_focus_text: caret at the end
        ui->ta_owner = id;
        ui->ta_caret = ui->ta_anchor = ui->ta_len;
        ui->ta_px = -1;
        ui->text_scroll = 0;
    }
    if (ui->ta_owner == id) { // the program may have changed the text
        if (ui->ta_caret > ui->ta_len) ui->ta_caret = ui->ta_len;
        if (ui->ta_anchor > ui->ta_len) ui->ta_anchor = ui->ta_len;
    }

    nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, ui->t.panel_alt);

    // Wheel and scrollbar first: a press on the bar is not a caret move.
    if (ui->wheel && nui_ui_mouse_over(ui, r)) {
        s->offset -= ui->wheel * lh * 3 / 120;
        ui->wheel = 0;
        ui->again = 1;
    }
    clamp_scroll(s);
    NuiUiRect track = rect_make(r.x + r.w - sbw - 3, r.y + 3, sbw, imax(0, r.h - 6));
    if (bar) scrollbar_impl(ui, id ^ 0x5C5C5C5Cu, track, 1, s->content_h, s->view_h, &s->offset);

    int hovered, held, keep_visible = 0;
    if (opts && opts->select) {
        size_t len = nui_gapbuf_length(buf);
        ui->focus = ui->ta_owner = id;
        ui->focus_kept = 1;
        focused = 1;
        ui->ta_anchor = opts->select_from < len ? opts->select_from : len;
        ui->ta_caret = opts->select_to < len ? opts->select_to : len;
        ui->ta_px = -1;
        ui->text_scroll = 0;
        ui->caret_t0 = nui_wsi_get_ticks();
        keep_visible = 1;
        ui->again = 1;
    }
    nui_ui_interact(ui, id, r, &hovered, &held);
    if (hovered && !(bar && rect_contains(track, ui->mx, ui->my))) ui->cursor = NUI_WSI_CURSOR_IBEAM;
    if (ui->pressed && ui->active == id) {
        if (ui->focus != id) { ui->focus = id; ui->again = 1; }
        if (ui->ta_owner != id) { ui->ta_owner = id; ui->ta_caret = ui->ta_anchor = 0; ui->text_scroll = 0; }
        focused = 1;
        ui->focus_kept = 1;
        size_t p = ta_pos_at(ui, buf, inner, s->offset, ui->text_scroll, ui->mx, ui->my);
        if (ui->dbl) { // double click: the word (or char) under the pointer
            size_t a = p, e = p, len = ui->ta_len;
            while (a > 0 && ta_word(nui_gapbuf_at(buf, a - 1))) a--;
            while (e < len && ta_word(nui_gapbuf_at(buf, e))) e++;
            if (a == e) e = ta_next(buf, p);
            ui->ta_anchor = a;
            ui->ta_caret = e;
        } else {
            ui->ta_caret = p;
            if (!(ui->mods & NUI_EVT_MOD_SHIFT)) ui->ta_anchor = p;
        }
        ui->ta_px = -1;
        ui->caret_t0 = nui_wsi_get_ticks();
    } else if (held && focused && !ui->dbl) { // drag: the caret follows the pointer
        size_t p = ta_pos_at(ui, buf, inner, s->offset, ui->text_scroll, ui->mx, ui->my);
        if (p != ui->ta_caret) { ui->ta_caret = p; ui->ta_px = -1; keep_visible = 1; }
    }

    if (focused) {
        ui->focus_kept |= !ui->pressed || nui_ui_mouse_over(ui, r);
        int changed = 0;
        if (ui->text_len > 0) { ta_insert(ui, buf, ui->text_in, (size_t)ui->text_len); changed = 1; }
        for (int k = 0; k < ui->nkeys; k++) {
            int key = ui->keys[k] & NUI__KEY_MASK, mods = ui->keys[k] >> NUI__MOD_SHIFT;
            int ctrl = mods & NUI_EVT_MOD_CTRL, shift = mods & NUI_EVT_MOD_SHIFT;
            size_t len = nui_gapbuf_length(buf), np = ui->ta_caret;
            int moved = 0, vertical = 0;
            ui->ta_len = len;
            if (ctrl) {
                if (key == 'A') { ui->ta_anchor = 0; ui->ta_caret = len; continue; }
                if (key == 'C') { ta_copy_sel(ui, buf); continue; }
                if (key == 'X') { ta_copy_sel(ui, buf); changed |= ta_delete_sel(ui, buf); continue; }
                if (key == 'V') { changed |= ta_paste(ui, buf); continue; }
                if (key == NUI_EVT_KEY_HOME) { np = 0; moved = 1; }
                else if (key == NUI_EVT_KEY_END) { np = len; moved = 1; }
                else if (key >= 'A' && key <= 'Z') continue;
            }
            if (!moved) {
                ta_index(ui, buf);
                int line = ta_line_of(ui, ui->ta_caret);
                int page = imax(1, s->view_h / lh);
                size_t a, e;
                ta_sel(ui, &a, &e);
                switch (key) {
                    case NUI_EVT_KEY_BACKSPACE:
                        if (!ta_delete_sel(ui, buf) && ui->ta_caret > 0) {
                            size_t p = ta_prev(buf, ui->ta_caret);
                            nui_gapbuf_delete(buf, p, ui->ta_caret - p);
                            ui->ta_caret = ui->ta_anchor = p;
                        }
                        changed = 1;
                        break;
                    case NUI_EVT_KEY_DELETE:
                        if (!ta_delete_sel(ui, buf) && ui->ta_caret < len)
                            nui_gapbuf_delete(buf, ui->ta_caret, ta_next(buf, ui->ta_caret) - ui->ta_caret);
                        changed = 1;
                        break;
                    case NUI_EVT_KEY_ENTER: ta_insert(ui, buf, "\n", 1); changed = 1; break;
                    case NUI_EVT_KEY_TAB:   ta_insert(ui, buf, "    ", 4); changed = 1; break;
                    case NUI_EVT_KEY_ESCAPE: ui->focus = 0; ui->again = 1; break;
                    case NUI_EVT_KEY_LEFT:  np = (ta_has_sel(ui) && !shift) ? a : ta_prev(buf, ui->ta_caret); moved = 1; break;
                    case NUI_EVT_KEY_RIGHT: np = (ta_has_sel(ui) && !shift) ? e : ta_next(buf, ui->ta_caret); moved = 1; break;
                    case NUI_EVT_KEY_UP:       np = ta_vertical(ui, buf, -1); moved = vertical = 1; break;
                    case NUI_EVT_KEY_DOWN:     np = ta_vertical(ui, buf, 1); moved = vertical = 1; break;
                    case NUI_EVT_KEY_PAGEUP:   np = ta_vertical(ui, buf, -page); moved = vertical = 1; break;
                    case NUI_EVT_KEY_PAGEDOWN: np = ta_vertical(ui, buf, page); moved = vertical = 1; break;
                    case NUI_EVT_KEY_HOME:  np = ta_start(ui, line); moved = 1; break;
                    case NUI_EVT_KEY_END:   np = ta_end(ui, line); moved = 1; break;
                }
            }
            if (moved) {
                ui->ta_caret = np;
                if (!shift) ui->ta_anchor = np;
            }
            if (!vertical) ui->ta_px = -1;
            keep_visible = 1;
        }
        if (changed) { result |= NUI_UI_TEXT_CHANGED; keep_visible = 1; ui->again = 1; }
        if (ui->nkeys || ui->text_len) ui->caret_t0 = nui_wsi_get_ticks();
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

    nui_gfx_draw_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, focused ? 2 : 1, focused ? ui->t.accent : ui->t.border);
    int saved[4];
    current_clip(ui, saved);
    NuiUiRect clip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), rect_make(inner.x - 2, inner.y, inner.w + 2, inner.h));
    if (clip.w > 0 && clip.h > 0) {
        nui_gfx_set_clip_rect(ui->win, clip.x, clip.y, clip.w, clip.h);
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
        int blink = focused && ((nui_wsi_get_ticks() - ui->caret_t0) / 530) % 2 == 0;
        for (int k = first; k < last; k++) {
            size_t a = ta_start(ui, k), e = ta_end(ui, k);
            int n = ta_line_text(ui, buf, k, line);
            int y = inner.y + k * lh - s->offset, x0 = inner.x - scroll_x;
            if (sb > sa && sb > a && sa <= e) { // the selection touches this line
                int o1 = sa > a ? (int)imin((int)(sa - a), n) : 0;
                int o2 = sb < e ? (int)imin((int)(sb - a), n) : n;
                int x1 = ta_x(f, line, o1), x2 = ta_x(f, line, o2);
                if (sb > e) x2 += imax(4, text_w(f, " ")); // the line break is selected too
                nui_gfx_fill_rect_blend(ui->win, x0 + x1, y, x2 - x1, lh, ui->t.selection | 0xFF000000u);
            }
            nui_gfx_draw_text_utf8(ui->win, f, x0, y, line, ui->t.text);
            if (k == caret_line && blink) {
                int off = (int)(ui->ta_caret - a);
                nui_gfx_fill_rect(ui->win, x0 + ta_x(f, line, imin(off, n)), y, 1, lh, ui->t.text & 0x00FFFFFFu);
            }
        }
        nui_gfx_set_clip_rect(ui->win, saved[0], saved[1], saved[2], saved[3]);
    }
    return result;
}

/* ---- document tabs (feat/ui-document-tabs) --------------------------------- */

#define DT_PAD    10
#define DT_CLOSE  16
#define DT_MAX_W  260

static int dt_width(NuiUiContext* ui, const NuiUiDocumentTab* t) {
    int w = text_w(ui->font, t->title ? t->title : "") + 2 * DT_PAD + DT_CLOSE + 6;
    if (t->flags & NUI_UI_TAB_PINNED) w += 10;
    return imin(imax(w, 60), DT_MAX_W);
}

void nui_ui_document_tabs(NuiUiContext* ui, const char* id_str, NuiUiRect r,
                          const NuiUiDocumentTab* tabs, int count, int active, NuiUiDocumentTabsResult* out) {
    NuiUiDocumentTabsResult none;
    if (!out) out = &none;
    out->select = out->close = out->toggle_pin = out->move_from = out->move_to = -1;
    if (!ui || r.w <= 0 || r.h <= 0) return;
    NuiUiId id = nui_ui_get_id(ui, id_str);
    nui_gfx_fill_rect_blend(ui->win, r.x, r.y, r.w, r.h, ui->t.panel);
    nui_gfx_fill_rect_blend(ui->win, r.x, r.y + r.h - 1, r.w, 1, ui->t.border);
    if (!tabs || count <= 0) return;

    ScrollSlot* s = scroll_slot(ui, id, 1);
    int total = 0, active_x = 0, active_w = 0;
    for (int i = 0; i < count; i++) {
        int w = dt_width(ui, &tabs[i]);
        if (i == active) { active_x = total; active_w = w; }
        total += w;
    }
    s->view_h = r.w;
    s->content_h = total;
    unsigned tag = active >= 0 && active < count ? tabs[active].id * 2u + 1u : 0;
    if (tag != s->tag) { // another tab became active: bring it into view
        s->tag = tag;
        if (active_x < s->offset) s->offset = active_x;
        else if (active_x + active_w > s->offset + r.w) s->offset = active_x + active_w - r.w;
    }
    if ((ui->wheel || ui->hwheel) && nui_ui_mouse_over(ui, r)) {
        s->offset -= (ui->wheel + ui->hwheel) * 60 / 120;
        ui->wheel = ui->hwheel = 0;
        ui->again = 1;
    }
    clamp_scroll(s);

    int saved[4];
    current_clip(ui, saved);
    NuiUiRect clip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), r);
    nui_gfx_set_clip_rect(ui->win, clip.x, clip.y, clip.w, clip.h);
    int x = r.x - s->offset;
    for (int i = 0; i < count; i++) {
        const NuiUiDocumentTab* t = &tabs[i];
        int w = dt_width(ui, t);
        NuiUiRect tr = rect_make(x, r.y, w, r.h), hit = rect_intersect(tr, r);
        x += w;
        if (hit.w <= 0) continue;
        NuiUiId tid = hash_int(id, (int)t->id), cid = tid ^ 0xC105E000u;
        NuiUiRect cb = rect_make(tr.x + tr.w - DT_CLOSE - 6, tr.y + (tr.h - DT_CLOSE) / 2, DT_CLOSE, DT_CLOSE);
        int c_hov = 0, c_held = 0, hov = 0, held = 0;
        if (nui_ui_interact(ui, cid, rect_intersect(cb, r), &c_hov, &c_held)) out->close = i; // first: it is on top
        nui_ui_interact(ui, tid, hit, &hov, &held);
        if (ui->pressed && ui->active == tid) {
            out->select = i;
            ui->drag_m0 = ui->mx;
            if (ui->dbl) out->toggle_pin = i;
            ui->again = 1;
        }
        if (nui_ui_middle_clicked(ui, hit)) out->close = i;
        // Dragging: past the middle of a neighbour, it takes its place.
        if (held && ui->moved && (ui->mx > ui->drag_m0 + 6 || ui->mx < ui->drag_m0 - 6)) {
            if (i + 1 < count && ui->mx > tr.x + tr.w + dt_width(ui, &tabs[i + 1]) / 2) { out->move_from = i; out->move_to = i + 1; }
            else if (i > 0 && ui->mx < tr.x - dt_width(ui, &tabs[i - 1]) / 2) { out->move_from = i; out->move_to = i - 1; }
            if (out->move_from >= 0) ui->again = 1;
        }
        int on = i == active;
        if (on) {
            nui_gfx_fill_rect_blend(ui->win, tr.x, tr.y, tr.w, tr.h, ui->t.bg | 0xFF000000u);
            nui_gfx_fill_rect_blend(ui->win, tr.x, tr.y, tr.w, 2, ui->t.accent);
        } else if (hov || c_hov) nui_gfx_fill_rect_blend(ui->win, tr.x, tr.y, tr.w, tr.h - 1, ui->t.hover);
        nui_gfx_fill_rect_blend(ui->win, tr.x + tr.w - 1, tr.y + 6, 1, imax(0, tr.h - 12), ui->t.border);
        int tx = tr.x + DT_PAD;
        if (t->flags & NUI_UI_TAB_PINNED) {
            nui_gfx_fill_circle(ui->win, tx + 2, tr.y + tr.h / 2, 3, ui->t.accent);
            tx += 10;
        }
        nui_ui_draw_text(ui, rect_make(tx, tr.y, imax(0, cb.x - 4 - tx), tr.h), t->title ? t->title : "", NULL,
                         on ? ui->t.text : ui->t.text_dim, NUI_UI_ALIGN_LEFT);
        if (on || hov || c_hov) {
            if (c_hov) nui_gfx_fill_round_rect(ui->win, cb.x, cb.y, cb.w, cb.h, 3, c_held ? ui->t.selection : ui->t.hover);
            float cx = cb.x + cb.w / 2.0f, cy = cb.y + cb.h / 2.0f;
            nui_gfx_draw_line_aa(ui->win, cx - 3, cy - 3, cx + 3, cy + 3, 1.3f, ui->t.text_dim);
            nui_gfx_draw_line_aa(ui->win, cx + 3, cy - 3, cx - 3, cy + 3, 1.3f, ui->t.text_dim);
        }
        if (t->tooltip && hov && !held) nui_ui_tooltip(ui, hit, t->tooltip);
    }
    nui_gfx_set_clip_rect(ui->win, saved[0], saved[1], saved[2], saved[3]);
}

/* ---- virtualized read-only code view (feat/ui-code-view) ------------------- */

// Lines may be longer than TA_LINE_MAX (string literals, minified text), so
// text is measured and drawn in chunks that end on a char boundary.
static int cv_chunk(const char* s, int n) {
    if (n <= TA_LINE_MAX - 1) return n;
    n = TA_LINE_MAX - 1;
    while (n > 1 && ta_cont(s[n])) n--;
    return n;
}

static int cv_x(NuiFont* f, const char* s, int off) {
    int x = 0;
    while (off > 0) {
        int n = cv_chunk(s, off);
        x += ta_x(f, s, n);
        s += n;
        off -= n;
    }
    return x;
}

// Byte offset in line s (n bytes) at x: the nearest char boundary, or with
// inside != 0 the start of the char that covers x (-1 = x is outside the text).
static int cv_hit(NuiFont* f, const char* s, int n, int x, int inside) {
    int base = 0, bx = 0;
    if (x < 0) return inside ? -1 : 0;
    while (base < n) {
        int c = cv_chunk(s + base, n - base);
        int w = ta_x(f, s + base, c);
        if (x < bx + w) {
            int o = ta_hit(f, s + base, c, x - bx);
            if (inside && o > 0 && ta_x(f, s + base, o) > x - bx) {
                o--;
                while (o > 0 && ta_cont(s[base + o])) o--;
            }
            return base + o;
        }
        base += c;
        bx += w;
    }
    return inside ? -1 : n;
}

// Draws bytes [a, b) of text at *pen_x and advances it; skips what is clipped.
static void cv_draw_run(NuiUiContext* ui, NuiFont* f, int* pen_x, int y, const int clip[4],
                        const char* text, int a, int b, uint32_t color) {
    char seg[TA_LINE_MAX];
    while (a < b && *pen_x < clip[0] + clip[2]) {
        int n = cv_chunk(text + a, b - a);
        memcpy(seg, text + a, (size_t)n);
        seg[n] = 0;
        int w = text_w(f, seg);
        if (*pen_x + w > clip[0]) nui_gfx_draw_text_utf8(ui->win, f, *pen_x, y, seg, color);
        *pen_x += w;
        a += n;
    }
}

static void cv_draw_colored_line(NuiUiContext* ui, NuiFont* f, int x0, int y,
                                 const char* text, int text_len,
                                 const NuiUiCodeSpan* spans, int span_count) {
    int clip[4];
    current_clip(ui, clip);
    int pos = 0, pen_x = x0;
    for (int i = 0; spans && i < span_count && pen_x < clip[0] + clip[2]; i++) {
        int s = imax(pos, imin(spans[i].start, text_len));
        int e = imax(s, imin(spans[i].start + spans[i].len, text_len));
        cv_draw_run(ui, f, &pen_x, y, clip, text, pos, s, ui->t.text);
        cv_draw_run(ui, f, &pen_x, y, clip, text, s, e, spans[i].color ? spans[i].color : ui->t.text);
        pos = e;
    }
    cv_draw_run(ui, f, &pen_x, y, clip, text, pos, text_len, ui->t.text);
}

// A line of the document; a missing one is empty.
static NuiUiCodeLine cv_line(NuiUiCodeGetLineFn get_line, void* user_data, int k, int* len) {
    NuiUiCodeLine ln;
    memset(&ln, 0, sizeof(ln));
    if (!get_line(k, &ln, user_data) || !ln.text) { memset(&ln, 0, sizeof(ln)); ln.text = ""; }
    *len = (int)strlen(ln.text);
    return ln;
}

// Block selections count columns in cells (the width of a digit) and not in
// bytes, so they can go past the end of short lines.
static float cv_cell_w(NuiFont* f) {
    int w = text_w(f, "0000000000");
    return w > 0 ? (float)w / 10.0f : 1.0f;
}
static int cv_cell_at(NuiFont* f, int x) { return x <= 0 ? 0 : (int)((float)x / cv_cell_w(f) + 0.5f); }
static int cv_cell_x(NuiFont* f, int cell) { return (int)((float)cell * cv_cell_w(f) + 0.5f); }

// The bytes [*a, *b) of line k that the ordered selection covers.
static void cv_line_sel(NuiFont* f, const char* text, int n, int k, int block,
                        int sl, int sc, int el, int ec, int* a, int* b) {
    if (block) {
        *a = cv_hit(f, text, n, cv_cell_x(f, imin(sc, ec)), 0);
        *b = cv_hit(f, text, n, cv_cell_x(f, imax(sc, ec)), 0);
    } else {
        *a = (k == sl) ? imin(imax(sc, 0), n) : 0;
        *b = (k == el) ? imin(imax(ec, 0), n) : n;
    }
    if (*b < *a) *b = *a;
}

static void cv_copy_selection(NuiUiContext* ui, NuiFont* f, int line_count,
                              NuiUiCodeGetLineFn get_line, void* user_data,
                              int sl, int sc, int el, int ec, int block) {
    if (sl < 0 || el < 0 || line_count <= 0) return;
    if (sl > el || (sl == el && sc > ec)) {
        int tl = sl, tc = sc; sl = el; sc = ec; el = tl; ec = tc;
    }
    if (block ? sc == ec : (sl == el && sc == ec)) return;
    if (el >= line_count) el = line_count - 1;
    size_t cap = 4096, len = 0;
    char* buf = (char*)malloc(cap);
    if (!buf) return;
    for (int k = sl; k <= el; k++) {
        int n, a, b;
        NuiUiCodeLine ln = cv_line(get_line, user_data, k, &n);
        cv_line_sel(f, ln.text, n, k, block, sl, sc, el, ec, &a, &b);
        size_t take = (size_t)(b - a), need = len + take + 2;
        if (need > cap) {
            while (cap < need) cap *= 2;
            char* nb = (char*)realloc(buf, cap);
            if (!nb) { free(buf); return; }
            buf = nb;
        }
        memcpy(buf + len, ln.text + a, take);
        len += take;
        if (k < el) buf[len++] = '\n';
    }
    buf[len] = 0;
    nui_wsi_set_clipboard_text(ui->win, buf);
    free(buf);
}

// The word (or run of blanks, or single other char) around byte off.
static void cv_word_at(const char* s, int n, int off, int* a, int* b) {
    if (off >= n && n > 0) { off = n - 1; while (off > 0 && ta_cont(s[off])) off--; }
    *a = *b = off;
    if (n <= 0) { *a = *b = 0; return; }
    int blank = s[off] == ' ' || s[off] == '\t';
    if (blank || ta_word(s[off])) {
        while (*a > 0 && (blank ? (s[*a - 1] == ' ' || s[*a - 1] == '\t') : ta_word(s[*a - 1]))) (*a)--;
        while (*b < n && (blank ? (s[*b] == ' ' || s[*b] == '\t') : ta_word(s[*b]))) (*b)++;
    } else (*b)++;
}

typedef struct {
    int line_count;
    NuiUiCodeGetLineFn get_line;
    void* user;
    NuiFont* f;
    int page;
} CvDoc;

// Moves the caret (line, byte column) for one key. Returns 1 if the key is a movement.
static int cv_move(NuiUiContext* ui, const CvDoc* d, int key, int ctrl, int* line, int* col) {
    int n, dy = 0;
    NuiUiCodeLine ln = cv_line(d->get_line, d->user, *line, &n);
    const char* s = ln.text;
    int c = imin(imax(*col, 0), n);
    switch (key) {
        case NUI_EVT_KEY_LEFT:
            if (c == 0) {
                if (*line > 0) { (*line)--; cv_line(d->get_line, d->user, *line, &c); }
                break;
            }
            if (ctrl) { // to the start of the word (or symbol run) on the left
                while (c > 0 && s[c - 1] == ' ') c--;
                if (c > 0) {
                    int w = ta_word(s[c - 1]);
                    while (c > 0 && s[c - 1] != ' ' && ta_word(s[c - 1]) == w) c--;
                }
            } else {
                c--;
                while (c > 0 && ta_cont(s[c])) c--;
            }
            break;
        case NUI_EVT_KEY_RIGHT:
            if (c >= n) {
                if (*line + 1 < d->line_count) { (*line)++; c = 0; }
                break;
            }
            if (ctrl) {
                int w = ta_word(s[c]);
                while (c < n && s[c] != ' ' && ta_word(s[c]) == w) c++;
                while (c < n && s[c] == ' ') c++;
            } else {
                c++;
                while (c < n && ta_cont(s[c])) c++;
            }
            break;
        case NUI_EVT_KEY_HOME:
            if (ctrl) { *line = 0; c = 0; }
            else { // the first non-blank, then column 0
                int i = 0;
                while (s[i] == ' ' || s[i] == '\t') i++;
                c = c == i ? 0 : i;
            }
            break;
        case NUI_EVT_KEY_END:
            if (ctrl) { *line = d->line_count - 1; cv_line(d->get_line, d->user, *line, &n); }
            c = n;
            break;
        case NUI_EVT_KEY_UP:       dy = -1; break;
        case NUI_EVT_KEY_DOWN:     dy = 1; break;
        case NUI_EVT_KEY_PAGEUP:   dy = -d->page; break;
        case NUI_EVT_KEY_PAGEDOWN: dy = d->page; break;
        default: return 0;
    }
    if (dy) {
        int x = ui->cv_px >= 0 ? ui->cv_px : cv_x(d->f, s, c);
        *line = imin(imax(*line + dy, 0), d->line_count - 1);
        ln = cv_line(d->get_line, d->user, *line, &n);
        c = cv_hit(d->f, ln.text, n, x, 0);
        ui->cv_px = x;
    } else ui->cv_px = -1;
    *col = c;
    return 1;
}

int nui_ui_code_view(NuiUiContext* ui, const char* id_str, NuiUiRect r,
                     int line_count, NuiUiCodeGetLineFn get_line, void* user_data,
                     const NuiUiCodeViewOpts* opts) {
    static const NuiUiCodeViewOpts none = { .highlight_line = -1, .scroll_to_line = -1 };
    if (!opts) opts = &none;
    if (opts->state) {
        memset(opts->state, 0, sizeof(*opts->state));
        opts->state->hover_line = opts->state->link_line = -1;
    }
    if (!ui || !get_line || r.w <= 0 || r.h <= 0) return -1;
    if (line_count < 0) line_count = 0;
    NuiUiId id = nui_ui_get_id(ui, id_str);
    NuiFont* f = opts->font ? opts->font : ui->font;
    int flat = opts->flags & NUI_UI_CODE_FLAT, use_caret = opts->flags & NUI_UI_CODE_CARET;
    int a, d, lh = 16;
    nui_gfx_get_font_metrics(f, &a, &d, &lh);
    if (lh < 1) lh = 1;
    int text_dy = imax(0, opts->line_spacing) / 2;
    lh += imax(0, opts->line_spacing);

    int gutter_w = opts->gutter_width > 0 ? opts->gutter_width : 0;
    int ln_w = 0;
    if (opts->show_line_numbers) {
        int digits = 2, n = opts->line_number_max > 0 ? opts->line_number_max : line_count > 0 ? line_count : 1;
        while (n >= 10) { digits++; n /= 10; }
        char sample[32];
        int p = 0;
        for (int i = 0; i < digits && p < 30; i++) sample[p++] = '9';
        sample[p] = 0;
        ln_w = text_w(f, sample) + 14;
    }

    int sbw = ui->t.scrollbar_width;
    int bar = sbw + 4;
    int content_h = line_count * lh;
    int inner_h = imax(0, r.h - 2);
    int vbar = content_h > inner_h;
    int avail_w = imax(0, r.w - 2 - (vbar ? bar : 0));
    int code_x0 = r.x + 1 + gutter_w + ln_w;
    int code_w = imax(0, r.x + 1 + avail_w - code_x0);

    ScrollSlot* sy_slot = scroll_slot(ui, id, 1);
    ScrollSlot* sx_slot = scroll_slot(ui, id ^ 0xC0DE0001u, 1);
    if (sx_slot->tag != opts->document) { // another text: its own width, and the top
        sx_slot->tag = opts->document;
        sx_slot->content_h = sx_slot->offset = sy_slot->offset = 0;
    }
    int sy_val = opts->scroll_y ? *opts->scroll_y : sy_slot->offset;
    int sx_val = opts->scroll_x ? *opts->scroll_x : sx_slot->offset;

    int hbar = (sx_slot->content_h > code_w && code_w > 0);
    if (hbar && !vbar && content_h > inner_h - bar) {
        vbar = 1;
        avail_w = imax(0, r.w - 2 - bar);
        code_w = imax(0, r.x + 1 + avail_w - code_x0);
    }
    int view_h = imax(0, inner_h - (hbar ? bar : 0));

    if (opts->scroll_to_line >= 0 && opts->scroll_to_line < line_count) {
        int target_y = opts->scroll_to_line * lh - view_h / 3;
        if (target_y < 0) target_y = 0;
        sy_val = target_y;
        ui->again = 1;
    }

    if (nui_ui_mouse_over(ui, r)) {
        if (ui->hwheel) {
            sx_val -= ui->hwheel * 48 / 120;
            ui->hwheel = 0;
            ui->again = 1;
        }
        if (ui->wheel) {
            if (ui->mods & NUI_EVT_MOD_SHIFT) sx_val -= ui->wheel * 48 / 120;
            else sy_val -= ui->wheel * lh * 3 / 120;
            ui->wheel = 0;
            ui->again = 1;
        }
    }

    int max_sy = imax(0, content_h - view_h);
    if (sy_val < 0) sy_val = 0;
    if (sy_val > max_sy) sy_val = max_sy;

    // Background
    if (flat) nui_gfx_fill_rect_blend(ui->win, r.x, r.y, r.w, r.h, opts->background ? opts->background : ui->t.panel);
    else {
        nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, opts->background ? opts->background : ui->t.panel);
        if (ln_w > 0) nui_gfx_fill_rect_blend(ui->win, r.x + 1 + gutter_w, r.y + 1, ln_w, view_h, with_alpha(ui->t.panel_alt, 0x60));
    }
    if (gutter_w > 0) nui_gfx_fill_rect_blend(ui->win, r.x + 1, r.y + 1, gutter_w, view_h, with_alpha(ui->t.panel_alt, 0xA0));

    NuiUiRect code_rect = rect_make(code_x0, r.y + 1, code_w, view_h);
    int hovered = 0, held = 0, clicked_line = -1;
    int clicked = nui_ui_interact(ui, id, code_rect, &hovered, &held);
    if (hovered) ui->cursor = NUI_WSI_CURSOR_IBEAM;
    // Line numbers select whole lines (only with a caret).
    NuiUiId ln_id = id ^ 0x11AE0000u;
    int ln_held = 0;
    if (use_caret && ln_w > 0) nui_ui_interact(ui, ln_id, rect_make(r.x + 1 + gutter_w, r.y + 1, ln_w, view_h), NULL, &ln_held);

    int local_sl = -1, local_sc = 0, local_el = -1, local_ec = 0, local_block = 0;
    int* p_sl = opts->sel_start_line ? opts->sel_start_line : &local_sl;
    int* p_sc = opts->sel_start_col  ? opts->sel_start_col  : &local_sc;
    int* p_el = opts->sel_end_line   ? opts->sel_end_line   : &local_el;
    int* p_ec = opts->sel_end_col    ? opts->sel_end_col    : &local_ec;
    int* p_bl = opts->sel_block      ? opts->sel_block      : &local_block;

    int code_press = ui->pressed && ui->active == id, ln_press = ui->pressed && ui->active == ln_id;
    if (code_press || ln_press) {
        ui->focus = id;
        ui->focus_kept = 1;
        ui->caret_t0 = nui_wsi_get_ticks();
        ui->cv_px = -1;
        ui->again = 1;
    }
    if (line_count > 0 && (code_press || held || ln_press || ln_held)) {
        // Dragging past an edge scrolls, once per pointer move or timer tick.
        if (!ui->pressed && ui->moved) {
            int over = ui->my < code_rect.y ? ui->my - code_rect.y
                     : ui->my >= code_rect.y + view_h ? ui->my - (code_rect.y + view_h) + 1 : 0;
            if (over) sy_val = imin(max_sy, imax(0, sy_val + (over < 0 ? -lh : lh) + over / 2));
            int side = !held ? 0 : ui->mx < code_x0 ? ui->mx - code_x0 : ui->mx >= code_x0 + code_w ? ui->mx - (code_x0 + code_w) + 1 : 0;
            if (side) sx_val = imax(0, sx_val + side);
            if (over || side) ui->again = 1;
        }
        int line_idx = (ui->my - (r.y + 1) + sy_val) / lh;
        if (ui->my < r.y + 1 && sy_val == 0) line_idx = 0;
        if (line_idx < 0) line_idx = 0;
        if (line_idx >= line_count) line_idx = line_count - 1;
        int n;
        NuiUiCodeLine ln = cv_line(get_line, user_data, line_idx, &n);
        int x = ui->mx - (code_x0 + 6) + sx_val;
        int col = cv_hit(f, ln.text, n, x, 0);
        int shift = ui->mods & NUI_EVT_MOD_SHIFT;
        if (code_press) {
            int block = opts->sel_block && (ui->mods & NUI_EVT_MOD_ALT);
            if (block) col = cv_cell_at(f, x);
            if (!shift || *p_sl < 0 || block != *p_bl) { *p_sl = line_idx; *p_sc = col; }
            *p_el = line_idx; *p_ec = col;
            *p_bl = block;
            if (ui->dbl && !block && !shift) {
                int inside = cv_hit(f, ln.text, n, x, 1);
                cv_word_at(ln.text, n, inside < 0 ? n : inside, p_sc, p_ec);
            }
            clicked_line = line_idx;
        } else if (ln_press || ln_held) { // from the anchor's line to this one, with its line break
            if (ln_press) {
                ui->cv_anchor = shift && *p_sl >= 0 ? imin(*p_sl, line_count - 1) : line_idx;
                *p_bl = 0;
                clicked_line = line_idx;
            }
            int sl = ui->cv_anchor, sc = 0, el = line_idx, ec = 0;
            int* down = el >= sl ? &el : &sl; // the end that takes its whole line
            int* down_col = el >= sl ? &ec : &sc;
            if (*down + 1 < line_count) (*down)++;
            else cv_line(get_line, user_data, *down, down_col);
            if (*p_sl != sl || *p_sc != sc || *p_el != el || *p_ec != ec) {
                *p_sl = sl; *p_sc = sc; *p_el = el; *p_ec = ec;
                ui->again = 1;
            }
        } else if (!ui->last_click_dbl) {
            if (*p_bl) col = cv_cell_at(f, x);
            if (*p_el != line_idx || *p_ec != col) {
                *p_el = line_idx; *p_ec = col;
                ui->again = 1;
            }
        }
    }
    if (clicked && clicked_line < 0 && line_count > 0) {
        int line_idx = (ui->my - (r.y + 1) + sy_val) / lh;
        if (line_idx >= 0 && line_idx < line_count) clicked_line = line_idx;
    }

    int focused = (ui->focus == id), reveal = opts->reveal_caret;
    if (reveal) ui->cv_px = -1; // the application moved the caret
    if (focused) {
        ui->focus_kept |= !ui->pressed || nui_ui_mouse_over(ui, r);
        if (key_pressed(ui, 'A', NUI_EVT_MOD_CTRL) && line_count > 0) {
            *p_sl = 0; *p_sc = 0;
            *p_el = line_count - 1;
            cv_line(get_line, user_data, line_count - 1, p_ec);
            *p_bl = 0;
            ui->again = 1;
        }
        if (key_pressed(ui, 'C', NUI_EVT_MOD_CTRL)) {
            cv_copy_selection(ui, f, line_count, get_line, user_data, *p_sl, *p_sc, *p_el, *p_ec, *p_bl);
        }
        if (!use_caret) {
            if (key_pressed(ui, NUI_EVT_KEY_PAGEUP, 0))   { sy_val = imax(0, sy_val - view_h); ui->again = 1; }
            if (key_pressed(ui, NUI_EVT_KEY_PAGEDOWN, 0)) { sy_val = imin(max_sy, sy_val + view_h); ui->again = 1; }
        }
    }
    if (use_caret && focused && line_count > 0) {
        CvDoc doc;
        doc.line_count = line_count; doc.get_line = get_line; doc.user = user_data; doc.f = f;
        doc.page = imax(1, view_h / lh - 1);
        for (int k = 0; k < ui->nkeys; k++) {
            int key = ui->keys[k] & NUI__KEY_MASK, mods = ui->keys[k] >> NUI__MOD_SHIFT;
            int ctrl = mods & NUI_EVT_MOD_CTRL, shift = mods & NUI_EVT_MOD_SHIFT, alt = mods & NUI_EVT_MOD_ALT;
            int block = opts->sel_block && alt && shift;
            if (alt && !block) continue; // Alt+arrows belong to the application
            if (key == NUI_EVT_KEY_ESCAPE) { // drop the selection
                if (*p_el >= 0 && !*p_bl) { *p_sl = *p_el; *p_sc = *p_ec; }
                else if (*p_bl) { *p_sl = *p_el; *p_sc = *p_ec = 0; *p_bl = 0; }
                ui->again = 1;
                continue;
            }
            if (ctrl && (key == NUI_EVT_KEY_UP || key == NUI_EVT_KEY_DOWN)) {
                sy_val = imin(max_sy, imax(0, sy_val + (key == NUI_EVT_KEY_UP ? -lh : lh)));
                ui->again = 1;
                continue;
            }
            int line = imin(imax(*p_el, 0), line_count - 1), col = *p_ec, n;
            if (*p_el < 0) { line = imin(line_count - 1, (sy_val + lh - 1) / lh); col = 0; }
            NuiUiCodeLine ln = cv_line(get_line, user_data, line, &n);
            if (block) { // cells: no line end to stop at
                if (!*p_bl) {
                    int sn;
                    NuiUiCodeLine sln = cv_line(get_line, user_data, imax(*p_sl, 0), &sn);
                    int sx = cv_x(f, sln.text, imin(imax(*p_sc, 0), sn));
                    *p_sl = imax(*p_sl, 0);
                    *p_sc = cv_cell_at(f, sx);
                    ln = cv_line(get_line, user_data, line, &n);
                    col = cv_cell_at(f, cv_x(f, ln.text, imin(imax(col, 0), n)));
                }
                if (key == NUI_EVT_KEY_LEFT) col = imax(0, col - 1);
                else if (key == NUI_EVT_KEY_RIGHT) col++;
                else if (key == NUI_EVT_KEY_UP) line = imax(0, line - 1);
                else if (key == NUI_EVT_KEY_DOWN) line = imin(line_count - 1, line + 1);
                else if (key == NUI_EVT_KEY_PAGEUP) line = imax(0, line - doc.page);
                else if (key == NUI_EVT_KEY_PAGEDOWN) line = imin(line_count - 1, line + doc.page);
                else if (!*p_bl) continue;
                *p_bl = 1;
                *p_el = line; *p_ec = col;
            } else {
                if (*p_bl) col = cv_hit(f, ln.text, n, cv_cell_x(f, col), 0);
                int had = *p_sl >= 0 && !*p_bl && (*p_sl != *p_el || *p_sc != *p_ec);
                if (had && !shift && !ctrl && (key == NUI_EVT_KEY_LEFT || key == NUI_EVT_KEY_RIGHT)) {
                    // Left / Right leave the selection at that end of it.
                    int start_first = *p_sl < *p_el || (*p_sl == *p_el && *p_sc < *p_ec);
                    if (start_first == (key == NUI_EVT_KEY_LEFT)) { line = *p_sl; col = *p_sc; }
                    ui->cv_px = -1;
                } else if (!cv_move(ui, &doc, key, ctrl, &line, &col)) continue;
                int anchor_ok = shift && *p_sl >= 0 && !*p_bl;
                *p_el = line; *p_ec = col;
                if (!anchor_ok) { *p_sl = line; *p_sc = col; }
                *p_bl = 0;
            }
            if (!reveal) reveal = NUI_UI_CODE_REVEAL_NEAR;
            ui->caret_t0 = nui_wsi_get_ticks();
            ui->again = 1;
        }
    }

    int caret_line = *p_el, caret_x = 0;
    if (caret_line >= line_count) caret_line = -1;
    if (caret_line >= 0 && (use_caret || reveal)) {
        int n;
        NuiUiCodeLine ln = cv_line(get_line, user_data, caret_line, &n);
        caret_x = *p_bl ? cv_cell_x(f, *p_ec) : cv_x(f, ln.text, imin(imax(*p_ec, 0), n));
        if (reveal) {
            int y = caret_line * lh, old_y = sy_val, old_x = sx_val;
            if (y < sy_val) sy_val = reveal == NUI_UI_CODE_REVEAL_CENTER ? y - view_h / 3 : y;
            else if (y + lh > sy_val + view_h) sy_val = reveal == NUI_UI_CODE_REVEAL_CENTER ? y - view_h / 3 : y + lh - view_h;
            sy_val = imin(max_sy, imax(0, sy_val));
            int margin = imin(48, code_w / 4);
            if (caret_x < sx_val) sx_val = imax(0, caret_x - margin);
            else if (caret_x + 8 > sx_val + code_w) sx_val = caret_x + 8 - code_w + margin;
            // The scroll range must reach it even before its line was drawn.
            sx_slot->content_h = imax(sx_slot->content_h, imax(cv_x(f, ln.text, n) + 16, sx_val > 0 ? sx_val + code_w : 0));
            if (sy_val != old_y || sx_val != old_x) ui->again = 1;
        }
    }

    // What is under the pointer.
    int hover_line = -1, hover_col = -1, link_start = 0, link_len = 0, on_link = 0;
    if (hovered && line_count > 0) {
        int k = (ui->my - (r.y + 1) + sy_val) / lh;
        if (k >= 0 && k < line_count) {
            int n;
            NuiUiCodeLine ln = cv_line(get_line, user_data, k, &n);
            hover_line = k;
            hover_col = cv_hit(f, ln.text, n, ui->mx - (code_x0 + 6) + sx_val, 1);
            int idle = !held || (*p_sl == *p_el && *p_sc == *p_ec);
            if (hover_col >= 0 && opts->link_fn && idle)
                on_link = opts->link_fn(k, hover_col, &link_start, &link_len, user_data);
            if (on_link) ui->cursor = NUI_WSI_CURSOR_HAND;
        }
    }
    if (opts->state) {
        NuiUiCodeViewState* st = opts->state;
        st->text = code_rect;
        st->line_height = lh;
        st->focused = focused;
        st->hover_line = hover_line;
        st->hover_col = hover_col;
        // A link is followed by a plain click: no drag, no modifiers, not the second of a double click.
        if (on_link && clicked && !ui->last_click_dbl && *p_sl == *p_el && *p_sc == *p_ec &&
            !(ui->mods & (NUI_EVT_MOD_SHIFT | NUI_EVT_MOD_ALT))) {
            st->link_line = hover_line;
            st->link_col = hover_col;
        }
    }

    int first = line_count > 0 ? imin(line_count, sy_val / lh) : 0;
    int end   = line_count > 0 ? imin(line_count, (sy_val + view_h + lh - 1) / lh + 1) : 0;

    int sel_a_l = *p_sl, sel_a_c = *p_sc, sel_b_l = *p_el, sel_b_c = *p_ec, block = *p_bl;
    int has_sel = (sel_a_l >= 0 && sel_b_l >= 0 && (block ? sel_a_c != sel_b_c : (sel_a_l != sel_b_l || sel_a_c != sel_b_c)));
    if (has_sel && (sel_a_l > sel_b_l || (sel_a_l == sel_b_l && sel_a_c > sel_b_c))) {
        int tl = sel_a_l, tc = sel_a_c; sel_a_l = sel_b_l; sel_a_c = sel_b_c; sel_b_l = tl; sel_b_c = tc;
    }

    int saved[4];
    current_clip(ui, saved);
    NuiUiRect view_clip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), rect_make(r.x + 1, r.y + 1, avail_w, view_h));
    int max_line_w = sx_slot->content_h;

    if (view_clip.w > 0 && view_clip.h > 0) {
        for (int k = first; k < end; k++) {
            int y = r.y + 1 + k * lh - sy_val;
            if (y + lh < view_clip.y || y >= view_clip.y + view_clip.h) continue;

            // Highlight line
            if (opts->highlight_line == k) {
                nui_gfx_set_clip_rect(ui->win, view_clip.x, view_clip.y, view_clip.w, view_clip.h);
                nui_gfx_fill_rect_blend(ui->win, code_x0, y, code_w, lh, with_alpha(ui->t.accent, flat ? 0x18 : 0x28));
            }

            // Custom left gutter
            if (gutter_w > 0 && opts->gutter_fn) {
                NuiUiRect gr = rect_make(r.x + 1, y, gutter_w, lh);
                NuiUiRect gclip = rect_intersect(view_clip, gr);
                if (gclip.w > 0 && gclip.h > 0) {
                    nui_gfx_set_clip_rect(ui->win, gclip.x, gclip.y, gclip.w, gclip.h);
                    opts->gutter_fn(ui, k, gr, opts->gutter_user);
                }
            }

            // Line number column
            if (ln_w > 0) {
                NuiUiRect lnr = rect_make(r.x + 1 + gutter_w, y, ln_w - 6, lh);
                NuiUiRect lclip = rect_intersect(view_clip, rect_make(r.x + 1 + gutter_w, y, ln_w, lh));
                if (lclip.w > 0 && lclip.h > 0) {
                    nui_gfx_set_clip_rect(ui->win, lclip.x, lclip.y, lclip.w, lclip.h);
                    char lnbuf[24];
                    int number = opts->line_number_fn ? opts->line_number_fn(k, user_data) : k + 1;
                    lnbuf[0] = 0;
                    if (number > 0) snprintf(lnbuf, sizeof(lnbuf), "%d", number);
                    nui_ui_draw_text(ui, lnr, lnbuf, f, ui->t.text_dim, NUI_UI_ALIGN_RIGHT);
                }
            }

            // Code text
            NuiUiRect cclip = rect_intersect(view_clip, code_rect);
            if (cclip.w > 0 && cclip.h > 0) {
                nui_gfx_set_clip_rect(ui->win, cclip.x, cclip.y, cclip.w, cclip.h);
                int n;
                NuiUiCodeLine ln = cv_line(get_line, user_data, k, &n);
                int lw = cv_x(f, ln.text, n) + 16;
                if (lw > max_line_w) max_line_w = lw;
                int tx = code_x0 + 6 - sx_val;
                if (opts->marks_fn) {
                    NuiUiCodeMark marks[128];
                    int nm = imin(opts->marks_fn(k, marks, 128, user_data), 128);
                    for (int i = 0; i < nm; i++) {
                        int ma = imin(imax(marks[i].start, 0), n), mb = imin(imax(marks[i].start + marks[i].len, ma), n);
                        int x1 = tx + cv_x(f, ln.text, ma), x2 = tx + cv_x(f, ln.text, mb);
                        if (x2 > x1) nui_gfx_fill_rect_blend(ui->win, x1, y, x2 - x1, lh, marks[i].color);
                    }
                }
                if (has_sel && k >= sel_a_l && k <= sel_b_l) {
                    int x1, x2;
                    if (block) {
                        x1 = tx + cv_cell_x(f, imin(sel_a_c, sel_b_c));
                        x2 = tx + cv_cell_x(f, imax(sel_a_c, sel_b_c));
                    } else {
                        int c1, c2;
                        cv_line_sel(f, ln.text, n, k, 0, sel_a_l, sel_a_c, sel_b_l, sel_b_c, &c1, &c2);
                        x1 = tx + cv_x(f, ln.text, c1);
                        x2 = tx + cv_x(f, ln.text, c2);
                        if (k < sel_b_l) x2 += imax(6, text_w(f, " "));
                    }
                    if (x2 > x1) nui_gfx_fill_rect_blend(ui->win, x1, y, x2 - x1, lh, ui->t.selection | 0xFF000000u);
                }
                cv_draw_colored_line(ui, f, tx, y + text_dy, ln.text, n, ln.spans, ln.span_count);
                if (on_link && k == hover_line) {
                    int x1 = tx + cv_x(f, ln.text, imin(link_start, n)), x2 = tx + cv_x(f, ln.text, imin(link_start + link_len, n));
                    uint32_t col = ui->t.text;
                    for (int i = 0; i < ln.span_count; i++)
                        if (hover_col >= ln.spans[i].start && hover_col < ln.spans[i].start + ln.spans[i].len && ln.spans[i].color)
                            col = ln.spans[i].color;
                    nui_gfx_fill_rect(ui->win, x1, y + lh - 2, x2 - x1, 1, col);
                }
                if (use_caret && focused && k == caret_line && ((nui_wsi_get_ticks() - ui->caret_t0) / 530) % 2 == 0)
                    nui_gfx_fill_rect(ui->win, tx + caret_x, y, 1, lh, ui->t.text & 0x00FFFFFFu);
            }
        }
        // Vertical separators
        nui_gfx_set_clip_rect(ui->win, view_clip.x, view_clip.y, view_clip.w, view_clip.h);
        if (gutter_w > 0) nui_gfx_fill_rect_blend(ui->win, r.x + 1 + gutter_w, r.y + 1, 1, view_h, ui->t.border);
        if (ln_w > 0 && !flat) nui_gfx_fill_rect_blend(ui->win, code_x0 - 1, r.y + 1, 1, view_h, ui->t.border);
    }
    nui_gfx_set_clip_rect(ui->win, saved[0], saved[1], saved[2], saved[3]);

    int max_sx = imax(0, max_line_w - code_w);
    if (sx_val < 0) sx_val = 0;
    if (sx_val > max_sx) sx_val = max_sx;
    if ((max_line_w > code_w) != hbar) ui->again = 1; // the horizontal scrollbar comes or goes

    if (vbar)
        scrollbar_impl(ui, id ^ 0x5C5C5C5Cu, rect_make(r.x + 1 + avail_w + 2, r.y + 3, sbw, imax(0, view_h - 4)),
                       1, content_h, view_h, &sy_val);
    if (hbar)
        scrollbar_impl(ui, id ^ 0x5D5D5D5Du, rect_make(code_x0 + 2, r.y + 1 + view_h + 2, imax(0, code_w - 4), sbw),
                       0, max_line_w, code_w, &sx_val);

    sy_slot->view_h = view_h; sy_slot->content_h = content_h; sy_slot->offset = sy_val;
    sx_slot->view_h = code_w; sx_slot->content_h = max_line_w; sx_slot->offset = sx_val;
    if (opts->scroll_y) *opts->scroll_y = sy_val;
    if (opts->scroll_x) *opts->scroll_x = sx_val;

    if (opts->state) {
        opts->state->origin_x = code_x0 + 6 - sx_val;
        opts->state->origin_y = r.y + 1 - sy_val;
    }
    if (!flat) nui_gfx_draw_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, 1, ui->t.border);
    return clicked_line;
}

// ---------------------------------------------------------------------------
// Hexadecimal view

static int64_t imin64(int64_t a, int64_t b) { return a < b ? a : b; }
static int64_t imax64(int64_t a, int64_t b) { return a > b ? a : b; }

typedef struct {
    int cell;             // width of a digit
    int columns, group;
    int x_hex, x_text;    // where the columns start
    int width;
} HexLayout;

static int hex_cell_x(const HexLayout* l, int col) { return l->x_hex + (col * 2 + col / l->group) * l->cell; }

// The byte column at x (clamped); *low: its second digit.
static int hex_col_at(const HexLayout* l, int x, int in_text, int* low) {
    *low = 0;
    if (in_text) return imin(l->columns - 1, imax(0, (x - l->x_text) / imax(1, l->cell)));
    for (int c = l->columns - 1; c > 0; c--)
        if (x >= hex_cell_x(l, c) - l->cell / 2) { *low = x >= hex_cell_x(l, c) + l->cell; return c; }
    *low = x >= hex_cell_x(l, 0) + l->cell;
    return 0;
}

int nui_ui_hex_view(NuiUiContext* ui, const char* id_str, NuiUiRect r, int64_t size, NuiUiHexReadFn read,
                    void* user_data, NuiUiHexState* st, const NuiUiHexViewOpts* opts) {
    static const NuiUiHexViewOpts none;
    if (!opts) opts = &none;
    if (opts->hover) *opts->hover = -1;
    if (!ui || !read || !st || r.w <= 0 || r.h <= 0) return 0;
    NuiUiId id = nui_ui_get_id(ui, id_str);
    NuiFont* f = opts->font ? opts->font : ui->font;
    int a, d, lh = 16, result = 0;
    nui_gfx_get_font_metrics(f, &a, &d, &lh);
    lh = imax(1, lh + 2);
    if (size < 0) size = 0;

    HexLayout l;
    l.columns = opts->columns > 0 ? imin(opts->columns, 64) : 16;
    l.group = opts->group > 0 ? opts->group : 1;
    l.cell = imax(1, text_w(f, "0000000000000000") / 16);
    l.x_hex = 8 * l.cell + 24;
    l.x_text = hex_cell_x(&l, l.columns) + 2 * l.cell;
    l.width = l.x_text + l.columns * l.cell + 8;

    int64_t rows64 = (size + l.columns - 1) / l.columns;
    int rows = (int)(rows64 > 0x7FFFFFFF / (lh * 2) ? 0x7FFFFFFF / (lh * 2) : rows64);
    int sbw = ui->t.scrollbar_width, bar = sbw + 4;
    int view_h = imax(0, r.h - 2), content_h = rows * lh, vbar = content_h > view_h;
    int view_w = imax(0, r.w - 2 - (vbar ? bar : 0));
    int hbar = l.width > view_w;
    if (hbar) { view_h = imax(0, view_h - bar); vbar = content_h > view_h; view_w = imax(0, r.w - 2 - (vbar ? bar : 0)); }
    int max_sy = imax(0, content_h - view_h), max_sx = imax(0, l.width - view_w);
    ScrollSlot* sx_slot = scroll_slot(ui, id ^ 0xC0DE0002u, 1);
    int sx = imin(max_sx, imax(0, sx_slot->offset)), sy = st->scroll;

    if (nui_ui_mouse_over(ui, r)) {
        if (ui->hwheel) { sx = imin(max_sx, imax(0, sx - ui->hwheel * 48 / 120)); ui->hwheel = 0; ui->again = 1; }
        if (ui->wheel) {
            if (ui->mods & NUI_EVT_MOD_SHIFT) sx = imin(max_sx, imax(0, sx - ui->wheel * 48 / 120));
            else sy -= ui->wheel * lh * 3 / 120;
            ui->wheel = 0;
            ui->again = 1;
        }
    }
    sy = imin(max_sy, imax(0, sy));
    if (size && st->caret >= size) st->caret = size - 1;
    if (st->caret < 0) st->caret = 0;
    if (st->anchor < 0 || st->anchor >= size) st->anchor = st->caret;

    uint32_t back = opts->background ? opts->background : ui->t.panel;
    if (opts->flat) nui_gfx_fill_rect_blend(ui->win, r.x, r.y, r.w, r.h, back);
    else nui_gfx_fill_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, back);

    // Pointer
    NuiUiRect area = rect_make(r.x + 1, r.y + 1, view_w, view_h);
    int hovered = 0, held = 0, x0 = r.x + 1 - sx, y0 = r.y + 1 - sy;
    nui_ui_interact(ui, id, area, &hovered, &held);
    if (hovered) ui->cursor = NUI_WSI_CURSOR_IBEAM;
    int press = ui->pressed && ui->active == id;
    if (press) {
        ui->focus = id;
        ui->focus_kept = 1;
        ui->caret_t0 = nui_wsi_get_ticks();
        ui->again = 1;
    }
    int mx = ui->mx - x0, my = ui->my - (r.y + 1) + sy;
    if (size && (press || held)) {
        if (!press && ui->moved) {
            int over = ui->my < area.y ? ui->my - area.y : ui->my >= area.y + view_h ? ui->my - (area.y + view_h) + 1 : 0;
            if (over) { sy = imin(max_sy, imax(0, sy + (over < 0 ? -lh : lh) + over / 2)); ui->again = 1; }
        }
        if (press) st->in_text = mx >= l.x_text - l.cell;
        int low = 0, col = hex_col_at(&l, mx, st->in_text, &low);
        int row = imin(rows - 1, imax(0, my / lh));
        int64_t at = (int64_t)row * l.columns + col;
        if (at >= size) at = size - 1;
        if (press) {
            int shift = ui->mods & NUI_EVT_MOD_SHIFT;
            if (!shift) st->anchor = at;
            st->selecting = shift != 0;
            st->caret = at;
            st->low = shift ? 0 : low;
            result |= NUI_UI_HEX_MOVED;
        } else if (at != st->caret) {
            st->caret = at;
            st->selecting = 1;
            st->low = 0;
            result |= NUI_UI_HEX_MOVED;
            ui->again = 1;
        }
    }
    if (hovered && opts->hover && size && my >= 0 && my / lh < rows) {
        int low, in_text = mx >= l.x_text - l.cell;
        if (mx >= l.x_hex && mx < l.x_text + l.columns * l.cell) {
            int64_t at = (int64_t)(my / lh) * l.columns + hex_col_at(&l, mx, in_text, &low);
            if (at < size) *opts->hover = at;
        }
    }

    // Keyboard
    int focused = ui->focus == id, reveal = opts->reveal;
    if (focused && size) {
        int64_t page = (int64_t)imax(1, view_h / lh - 1) * l.columns;
        ui->focus_kept |= !ui->pressed || nui_ui_mouse_over(ui, r);
        for (int k = 0; k < ui->nkeys; k++) {
            int key = ui->keys[k] & NUI__KEY_MASK, mods = ui->keys[k] >> NUI__MOD_SHIFT;
            int ctrl = mods & NUI_EVT_MOD_CTRL, shift = mods & NUI_EVT_MOD_SHIFT;
            int64_t to = st->caret;
            int low = 0;
            if (mods & NUI_EVT_MOD_ALT) continue; // of the application
            if (ctrl && key == 'A') {
                st->anchor = 0;
                st->caret = size - 1;
                st->selecting = 1;
                st->low = 0;
                result |= NUI_UI_HEX_MOVED;
                ui->again = 1;
                continue;
            }
            switch (key) {
                case NUI_EVT_KEY_LEFT:
                    if (!st->in_text && !shift && !ctrl && st->low) break;
                    to -= ctrl ? 4 : 1;
                    low = !st->in_text && !shift && !ctrl;
                    break;
                case NUI_EVT_KEY_RIGHT:
                    if (!st->in_text && !shift && !ctrl && !st->low) { low = 1; break; }
                    to += ctrl ? 4 : 1;
                    break;
                case NUI_EVT_KEY_UP:       to -= l.columns; low = st->low; break;
                case NUI_EVT_KEY_DOWN:     to += l.columns; low = st->low; break;
                case NUI_EVT_KEY_PAGEUP:   to = to > page ? to - page : to % l.columns; break;
                case NUI_EVT_KEY_PAGEDOWN: to += page; break;
                case NUI_EVT_KEY_HOME:     to = ctrl ? 0 : to - to % l.columns; break;
                case NUI_EVT_KEY_END:      to = ctrl ? size - 1 : to - to % l.columns + l.columns - 1; break;
                case NUI_EVT_KEY_TAB:      if (!ctrl) { st->in_text = !st->in_text; ui->again = 1; } continue;
                case NUI_EVT_KEY_ESCAPE:   st->selecting = 0; st->anchor = st->caret; ui->again = 1; result |= NUI_UI_HEX_MOVED; continue;
                default: continue;
            }
            if (to < 0) { to = key == NUI_EVT_KEY_UP ? st->caret : 0; low = 0; }
            if (to >= size) { to = key == NUI_EVT_KEY_DOWN ? st->caret : size - 1; low = key == NUI_EVT_KEY_RIGHT && !st->in_text && !shift; }
            if (shift && !st->selecting) st->anchor = st->caret;
            st->selecting = shift != 0;
            st->caret = to;
            if (!shift) st->anchor = to;
            st->low = low;
            reveal = 1;
            ui->caret_t0 = nui_wsi_get_ticks();
            result |= NUI_UI_HEX_MOVED;
            ui->again = 1;
        }
        for (int i = 0; opts->write_fn && i < ui->text_len; i++) {
            unsigned char ch = (unsigned char)ui->text_in[i];
            if (st->in_text) {
                if (ch < 0x20 || ch == 0x7F) continue;
                opts->write_fn(st->caret, ch, user_data);
                if (st->caret + 1 < size) st->caret++;
            } else {
                int v = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
                uint8_t old = 0;
                if (v < 0 || !read(st->caret, &old, 1, user_data)) continue;
                opts->write_fn(st->caret, (uint8_t)(st->low ? (old & 0xF0) | v : (old & 0x0F) | v << 4), user_data);
                if (!st->low) st->low = 1;
                else if (st->caret + 1 < size) { st->caret++; st->low = 0; }
            }
            st->anchor = st->caret;
            st->selecting = 0;
            reveal = 1;
            ui->caret_t0 = nui_wsi_get_ticks();
            result |= NUI_UI_HEX_CHANGED | NUI_UI_HEX_MOVED;
            ui->again = 1;
        }
    }
    if (reveal && size) {
        int y = (int)(st->caret / l.columns) * lh, old = sy;
        if (y < sy) sy = opts->reveal ? y - view_h / 3 : y;
        else if (y + lh > sy + view_h) sy = opts->reveal ? y - view_h / 3 : y + lh - view_h;
        sy = imin(max_sy, imax(0, sy));
        int cx = st->in_text ? l.x_text + (int)(st->caret % l.columns) * l.cell : hex_cell_x(&l, (int)(st->caret % l.columns));
        if (cx - l.cell < sx) sx = imax(0, cx - 2 * l.cell);
        else if (cx + 3 * l.cell > sx + view_w) sx = imin(max_sx, cx + 3 * l.cell - view_w);
        if (sy != old) ui->again = 1;
    }
    x0 = r.x + 1 - sx;
    y0 = r.y + 1 - sy;

    // Rows
    int saved[4];
    current_clip(ui, saved);
    NuiUiRect clip = rect_intersect(rect_make(saved[0], saved[1], saved[2], saved[3]), area);
    int64_t from = imin64(st->anchor, st->caret), to = imax64(st->anchor, st->caret);
    if (clip.w > 0 && clip.h > 0) {
        const char* digits = opts->lower_case ? "0123456789abcdef" : "0123456789ABCDEF";
        nui_gfx_set_clip_rect(ui->win, clip.x, clip.y, clip.w, clip.h);
        for (int k = sy / lh; k < rows; k++) {
            int y = y0 + k * lh;
            if (y >= clip.y + clip.h) break;
            uint8_t b[64];
            int64_t at = (int64_t)k * l.columns;
            int n = (int)read(at, b, (size_t)(size - at < l.columns ? size - at : l.columns), user_data);
            char s[16];
            for (int i = 0; i < 8; i++) s[i] = digits[(at >> (28 - 4 * i)) & 15];
            s[8] = 0;
            nui_gfx_draw_text_utf8(ui->win, f, x0 + 8, y + 1, s, ui->t.text_dim);
            for (int c = 0; c < n; c++) {
                uint32_t text = 0, shade = 0;
                int64_t o = at + c;
                int hx = x0 + hex_cell_x(&l, c), tx = x0 + l.x_text + c * l.cell;
                int joined = (c + 1) % l.group != 0; // the gap after it is of the same group
                if (opts->color_fn) opts->color_fn(o, &text, &shade, user_data);
                int selected = st->selecting && o >= from && o <= to;
                if (selected) shade = ui->t.selection | 0xFF000000u;
                if (shade) {
                    int wide = joined || c + 1 == n ? 2 : 3;
                    if (selected && o == to) wide = 2;
                    nui_gfx_fill_rect_blend(ui->win, hx, y, wide * l.cell, lh, shade);
                    nui_gfx_fill_rect_blend(ui->win, tx, y, l.cell, lh, shade);
                }
                if (!text) text = b[c] ? ui->t.text : ui->t.text_dim;
                s[0] = digits[b[c] >> 4];
                s[1] = digits[b[c] & 15];
                s[2] = 0;
                nui_gfx_draw_text_utf8(ui->win, f, hx, y + 1, s, text);
                s[0] = b[c] >= 0x20 && b[c] < 0x7F ? (char)b[c] : '.';
                s[1] = 0;
                nui_gfx_draw_text_utf8(ui->win, f, tx, y + 1, s, b[c] >= 0x20 && b[c] < 0x7F ? text : ui->t.text_dim);
                if (o == st->caret) {
                    int on = !focused || ((nui_wsi_get_ticks() - ui->caret_t0) / 530) % 2 == 0;
                    int cx = hx + (st->low ? l.cell : 0);
                    uint32_t mark = ui->t.accent;
                    // The caret under the digit it would write; the same byte marked in the other column.
                    if (on || st->in_text) nui_gfx_fill_rect(ui->win, st->in_text ? hx : cx, y + lh - 2, st->in_text ? 2 * l.cell : l.cell, 2, mark & 0xFFFFFF);
                    if (on || !st->in_text) nui_gfx_fill_rect(ui->win, tx, y + lh - 2, l.cell, 2, mark & 0xFFFFFF);
                }
            }
        }
        nui_gfx_fill_rect_blend(ui->win, x0 + l.x_hex - l.cell, area.y, 1, view_h, ui->t.border);
        nui_gfx_fill_rect_blend(ui->win, x0 + l.x_text - l.cell, area.y, 1, view_h, ui->t.border);
    }
    nui_gfx_set_clip_rect(ui->win, saved[0], saved[1], saved[2], saved[3]);

    if (vbar) scrollbar_impl(ui, id ^ 0x5C5C5C5Cu, rect_make(r.x + 1 + view_w + 2, r.y + 3, sbw, imax(0, view_h - 4)), 1, content_h, view_h, &sy);
    if (hbar) scrollbar_impl(ui, id ^ 0x5D5D5D5Du, rect_make(r.x + 3, r.y + 1 + view_h + 2, imax(0, view_w - 4), sbw), 0, l.width, view_w, &sx);
    st->scroll = sy;
    sx_slot->offset = sx;
    sx_slot->content_h = l.width;
    sx_slot->view_h = view_w;
    if (!opts->flat) nui_gfx_draw_round_rect(ui->win, r.x, r.y, r.w, r.h, ui->t.radius, 1, ui->t.border);
    return result | (focused ? NUI_UI_HEX_FOCUSED : 0);
}
