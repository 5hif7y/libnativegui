// X11 dialogs drawn with nui_gfx + nui_ui (feat/portmaster-ui): popup menu,
// message box and open/save file dialogs, without external libraries. The
// message box and the file dialogs are left out when NUI_WSI_X11_EXTERNAL_DIALOGS
// (CMake NATIVEGUI_X11_DIALOGS=ON) selects the MessageBox-X11 + sofd ones in
// nui_wsi_x11.c; the popup menu is always here.
//
// Each dialog is its own window with a modal loop: events of other windows
// that arrive meanwhile are kept and re-queued when the dialog closes
// (mouse motion is dropped). Same results as the Win32 versions:
//   nui_wsi_show_message_box: index of the clicked button; Enter = the first one;
//     Esc or closing the window = the last one (Win32: Cancel / No / OK).
//   nui_wsi_show_open_file_dialog / nui_wsi_show_save_file_dialog: a malloc'd UTF-8 path
//     (free with nui_wsi_free or free), or NULL if cancelled. filter uses the
//     Win32 form "Images|*.png;*.jpg|All files|*.*"; NULL = all files.
//   nui_wsi_show_save_file_dialog_ex: the default extension is added to a name
//     without one (nui__wsi_append_default_ext) before the overwrite question.
// Font: $NUI_FONT (a .ttf path; the old name $GW_FONT also works) or
// DejaVu / Noto / Liberation in the usual places; with none, the dialogs
// print to stderr and return "cancelled".
#if !defined(_WIN32)

#ifndef _GNU_SOURCE
#define _GNU_SOURCE // FNM_CASEFOLD, realpath, strdup
#endif
#include <dirent.h>
#include <fnmatch.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wchar.h>

#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include "nui.h"
#include "nui_internal.h"
#include "nui_ui.h"

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif
#ifndef FNM_CASEFOLD
#define FNM_CASEFOLD 0 // non-GNU libc: case-sensitive filters
#endif

/* ---- shared ---------------------------------------------------------------- */

static NuiFont* dialog_font(float size) {
    char* path = nui_gfx_find_system_font(NUI_GFX_FONT_UI);
    if (!path) return NULL;
    NuiFont* f = nui_gfx_load_font(path, size);
    nui_wsi_free(path);
    return f;
}

static char* wide_to_utf8_alloc(const wchar_t* w) {
    if (!w) w = L"";
    size_t cap = wcslen(w) * 4 + 1;
    char* s = (char*)malloc(cap);
    if (s) nui_wsi_wide_to_utf8(w, s, (int)cap);
    return s;
}

#define DEFERRED_MAX 256
typedef struct { NuiEvent ev[DEFERRED_MAX]; int n; } Deferred;

static void defer_event(Deferred* d, const NuiEvent* e) {
    if (e->type == NUI_EVT_TYPE_MOUSE_MOTION) return;
    if (d->n < DEFERRED_MAX) d->ev[d->n++] = *e;
}

// Frame callback: returns DLG_RUNNING to keep going, anything else ends the
// dialog with that value.
#define DLG_RUNNING (-1000)
typedef int (*DialogFrame)(NuiUiContext* ui, void* ctx, const NuiEvent* key);

// Runs the modal loop of dialog window w. Escape / close -> cancel_value.
// close_outside: a press outside w cancels too (popup menu). grabbed: w holds
// the pointer grab, so its button events keep coming whoever has the focus.
static int run_modal_ex(NuiWindow* w, NuiUiContext* ui, DialogFrame frame, void* ctx, int cancel_value, int close_outside, int grabbed) {
    Deferred* d = (Deferred*)calloc(1, sizeof(Deferred));
    int result = DLG_RUNNING;
    int dirty = 1;
    NuiEvent ev, key;
    memset(&key, 0, sizeof(key));
    nui_wsi_show_window(w, 1);
    nui_wsi_focus_window(w);
    while (result == DLG_RUNNING) {
        if (dirty) {
            do {
                nui_ui_begin(ui);
                int r = frame(ui, ctx, key.type ? &key : NULL);
                if (r != DLG_RUNNING) result = r;
                key.type = NUI_EVT_TYPE_NONE;
            } while (nui_ui_end(ui) && result == DLG_RUNNING);
            nui_wsi_present(w);
            dirty = 0;
            if (result != DLG_RUNNING) break;
        }
        // Native source: an event backend (nui_evt_set_backend) never drives
        // the dialog, as on Win32 where the dialogs run their own loops.
        if (!nui__evt_native_wait_event_timeout(&ev, 500, NUI__EVT_NO_WAKE)) {
            if (nui_ui_text_focused(ui)) dirty = 1; // caret blink
            continue;
        }
        if (ev.window != w) {
            if (d) defer_event(d, &ev);
            continue;
        }
        if (ev.type == NUI_EVT_TYPE_QUIT) { result = cancel_value; break; }
        if (ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == NUI_EVT_KEY_ESCAPE) { result = cancel_value; break; }
        if (close_outside && ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN) {
            int ww, wh;
            nui_wsi_get_window_size(w, &ww, &wh);
            if (ev.mouse_button.x < 0 || ev.mouse_button.y < 0 || ev.mouse_button.x >= ww || ev.mouse_button.y >= wh) {
                result = cancel_value;
                break;
            }
        }
        // Keys go to the frame too (Enter, arrows) unless a text field has them.
        if (ev.type == NUI_EVT_TYPE_KEY_DOWN && !nui_ui_text_focused(ui)) key = ev;
        // Losing the focus makes nui_ui drop the pressed item, because the
        // release may never arrive. With the pointer grabbed it does arrive:
        // another application taking the focus between the press and the
        // release must not lose the click.
        if (grabbed && ev.type == NUI_EVT_TYPE_FOCUS_LOST) continue;
        nui_ui_handle_event(ui, &ev);
        dirty = 1;
    }
    nui_wsi_show_window(w, 0);
    if (d) {
        for (int i = 0; i < d->n; i++) nui__wsi_x11_push_event(d->ev[i]);
        free(d);
    }
    return result;
}

static int run_modal(NuiWindow* w, NuiUiContext* ui, DialogFrame frame, void* ctx, int cancel_value) {
    return run_modal_ex(w, ui, frame, ctx, cancel_value, 0, 0);
}

/* ---- popup menu ------------------------------------------------------------ *
 * nui_wsi_show_popup_menu: an override-redirect window at the pointer with the
 * pointer and keyboard grabbed; click an item, or Up/Down + Enter; Esc or a
 * click outside = -1. NULL or "" items are separators (as on Win32).
 * nui__wsi_popup_menu is the same with disabled (greyed, skipped by the
 * arrows, a click does nothing) and checked items, for the tray menus. */

#define MENU_ITEM_H 28
#define MENU_SEP_H  9
#define MENU_PAD    4
#define MENU_CHECK_W 20 // column of the check marks, only when an item has one

typedef struct { const NuiMenuItem* items; int count; int hot; } Popup;

static int menu_is_sep(const Popup* m, int i) { return !m->items[i].label || !m->items[i].label[0]; }
static int menu_is_off(const Popup* m, int i) { return (m->items[i].flags & NUI_WSI_MENU_DISABLED) != 0; }

// Width of the check mark column: 0 when no item is checked.
static int menu_check_w(const NuiMenuItem* items, int count) {
    for (int i = 0; i < count; i++) if (items[i].flags & NUI_WSI_MENU_CHECKED) return MENU_CHECK_W;
    return 0;
}

static int popup_frame(NuiUiContext* ui, void* ctx, const NuiEvent* key) {
    Popup* m = (Popup*)ctx;
    const NuiUiTheme* t = nui_ui_get_theme(ui);
    NuiWindow* win = nui_ui_get_window(ui);
    if (key) {
        int k = key->key.keycode, step = 0;
        if (k == NUI_EVT_KEY_DOWN) step = 1;
        else if (k == NUI_EVT_KEY_UP) step = -1;
        else if (k == NUI_EVT_KEY_ENTER && m->hot >= 0) return m->hot;
        if (step) {
            int i = m->hot < 0 && step < 0 ? 0 : m->hot; // Up with nothing chosen: the last one
            for (int n = 0; n < m->count; n++) {
                i = (i + step + m->count) % m->count;
                if (!menu_is_sep(m, i) && !menu_is_off(m, i)) { m->hot = i; break; }
            }
        }
    }
    int ww, wh;
    nui_wsi_get_window_size(win, &ww, &wh);
    nui_gfx_fill_rect(win, 0, 0, ww, wh, t->panel & 0xFFFFFF);
    nui_gfx_draw_round_rect(win, 0, 0, ww, wh, 0, 1, t->border);
    int y = MENU_PAD, check_w = menu_check_w(m->items, m->count);
    for (int i = 0; i < m->count; i++) {
        if (menu_is_sep(m, i)) {
            nui_gfx_fill_rect(win, 8, y + MENU_SEP_H / 2, ww - 16, 1, t->border & 0xFFFFFF);
            y += MENU_SEP_H;
            continue;
        }
        NuiUiRect r = { MENU_PAD, y, ww - 2 * MENU_PAD, MENU_ITEM_H };
        int hov = 0, held = 0;
        nui_ui_push_id_int(ui, i);
        int clicked = nui_ui_interact(ui, nui_ui_get_id(ui, "item"), r, &hov, &held);
        nui_ui_pop_id(ui);
        if (hov) m->hot = menu_is_off(m, i) ? -1 : i;
        if (i == m->hot) nui_gfx_fill_round_rect(win, r.x, r.y, r.w, r.h, 4, t->accent);
        uint32_t color = i == m->hot ? t->accent_text : menu_is_off(m, i) ? t->text_dim : t->text;
        if (m->items[i].flags & NUI_WSI_MENU_CHECKED) {
            int cx = r.x + 9, cy = r.y + r.h / 2;
            for (int k = 0; k < 2; k++) {
                nui_gfx_draw_line(win, cx, cy + k, cx + 3, cy + 3 + k, color & 0xFFFFFF);
                nui_gfx_draw_line(win, cx + 3, cy + 3 + k, cx + 9, cy - 3 + k, color & 0xFFFFFF);
            }
        }
        nui_ui_draw_text(ui, (NuiUiRect){ r.x + 10 + check_w, r.y, r.w - 20 - check_w, r.h }, m->items[i].label, NULL,
                      color, NUI_UI_ALIGN_LEFT);
        if (clicked && !menu_is_off(m, i)) return i;
        y += MENU_ITEM_H;
    }
    return DLG_RUNNING;
}

static nui__wsi_popup_hook popup_hook = NULL;

void nui__wsi_set_popup_hook(nui__wsi_popup_hook hook) { popup_hook = hook; }

int nui_wsi_show_popup_menu(NuiWindow* owner, const char** items, int count) {
    if (!items || count <= 0) return -1;
    NuiMenuItem* m = (NuiMenuItem*)calloc((size_t)count, sizeof(NuiMenuItem));
    if (!m) return -1;
    for (int i = 0; i < count; i++) m[i].label = items[i];
    int r = nui__wsi_popup_menu(owner, m, count, 0);
    free(m);
    return r;
}

static int popup_run(const NuiMenuItem* items, int count);

int nui__wsi_popup_menu(NuiWindow* owner, const NuiMenuItem* items, int count, int literal) {
    (void)owner; (void)literal;
    if (!items || count <= 0) return -1;
    if (popup_hook) return popup_hook(NULL, items, count);
    // One at a time: a panel can ask for the tray menu (ContextMenu over
    // D-Bus) while another popup has the grabs.
    static int open = 0;
    if (open) return -1;
    open = 1;
    int r = popup_run(items, count);
    open = 0;
    return r;
}

static int popup_run(const NuiMenuItem* items, int count) {
    NuiFont* font = dialog_font(15.0f);
    if (!font) { fprintf(stderr, "nui_wsi_show_popup_menu: no font (set NUI_FONT)\n"); return -1; }
    int width = 120, height = 2 * MENU_PAD, check_w = menu_check_w(items, count);
    for (int i = 0; i < count; i++) {
        if (!items[i].label || !items[i].label[0]) { height += MENU_SEP_H; continue; }
        int tw = 0, th = 0;
        nui_gfx_measure_text_utf8(font, items[i].label, &tw, &th);
        tw += check_w;
        if (tw + 2 * MENU_PAD + 24 > width) width = tw + 2 * MENU_PAD + 24;
        height += MENU_ITEM_H;
    }
    NuiWindow* w = nui_wsi_create_window("nui-popup-menu", width, height);
    if (!w) { nui_gfx_free_font(font); return -1; }
    Display* d = (Display*)w->dpy;
    Window xw = (Window)w->win;
    XSetWindowAttributes a;
    memset(&a, 0, sizeof(a));
    a.override_redirect = True; // no frame, not managed: a menu
    XChangeWindowAttributes(d, xw, CWOverrideRedirect, &a);
    int px = 0, py = 0;
    nui_wsi_get_mouse_position(NULL, &px, &py, NULL, NULL);
    int sw = DisplayWidth(d, DefaultScreen(d)), sh = DisplayHeight(d, DefaultScreen(d));
    if (px + width > sw) px = sw - width;
    if (py + height > sh) py = py - height; // open upwards near the bottom (trays)
    if (px < 0) px = 0;
    if (py < 0) py = 0;
    XMoveWindow(d, xw, px, py);
    XMapRaised(d, xw);
    XSync(d, False);
    for (int i = 0; i < 30; i++) { // grabs need a viewable window
        XWindowAttributes wa;
        if (XGetWindowAttributes(d, xw, &wa) && wa.map_state == IsViewable) break;
        usleep(10 * 1000);
    }
    int grabbed = XGrabPointer(d, xw, True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                               GrabModeAsync, GrabModeAsync, None, None, CurrentTime) == GrabSuccess;
    XGrabKeyboard(d, xw, True, GrabModeAsync, GrabModeAsync, CurrentTime);
    NuiUiContext* ui = nui_ui_create(w, font, NULL);
    Popup m = { items, count, -1 };
    int r = run_modal_ex(w, ui, popup_frame, &m, -1, 1, grabbed);
    XUngrabKeyboard(d, CurrentTime);
    XUngrabPointer(d, CurrentTime);
    nui_ui_destroy(ui);
    nui_wsi_destroy_window(w);
    nui_gfx_free_font(font);
    return r;
}

#ifndef NUI_WSI_X11_EXTERNAL_DIALOGS

/* ---- message box --------------------------------------------------------- */

#define MB_W 440

typedef struct {
    const char* text;
    char** labels;
    int n;
} MsgBox;

static int msgbox_frame(NuiUiContext* ui, void* ctx, const NuiEvent* key) {
    MsgBox* m = (MsgBox*)ctx;
    const NuiUiTheme* t = nui_ui_get_theme(ui);
    if (key && key->key.keycode == NUI_EVT_KEY_ENTER) return 0;
    nui_ui_paragraph(ui, m->text, NULL, t->text);
    nui_ui_space(ui, t->spacing);
    int widths[9];
    int n = m->n < 8 ? m->n : 8;
    widths[0] = 0; // flexible gap, buttons go right
    for (int i = 0; i < n; i++) {
        int tw = nui_ui_text_width(ui, m->labels[i], NULL) + 32;
        widths[i + 1] = tw < 84 ? 84 : tw;
    }
    nui_ui_row(ui, n + 1, widths, 32);
    (void)nui_ui_next_rect(ui);
    for (int i = 0; i < n; i++) {
        nui_ui_push_id_int(ui, i);
        if (nui_ui_button_ex(ui, m->labels[i], i == 0 ? NUI_UI_BUTTON_PRIMARY : NUI_UI_BUTTON_NORMAL, NULL)) {
            nui_ui_pop_id(ui);
            return i;
        }
        nui_ui_pop_id(ui);
    }
    return DLG_RUNNING;
}

int nui_wsi_show_message_box(NuiWindow* parent, const char* title, const wchar_t* text, const wchar_t** buttons, int num_buttons) {
    (void)parent;
    char* body = wide_to_utf8_alloc(text);
    MsgBox m;
    memset(&m, 0, sizeof(m));
    m.text = body ? body : "";
    static const wchar_t* ok[] = { L"OK" };
    if (!buttons || num_buttons <= 0) { buttons = ok; num_buttons = 1; }
    m.n = num_buttons;
    m.labels = (char**)calloc((size_t)num_buttons, sizeof(char*));
    for (int i = 0; m.labels && i < num_buttons; i++) m.labels[i] = wide_to_utf8_alloc(buttons[i]);
    int cancel = num_buttons - 1;

    int result = cancel;
    NuiFont* font = dialog_font(15.0f);
    if (!font || !m.labels) {
        fprintf(stderr, "[%s] %s\n(no font for the X11 message box: set NUI_FONT)\n", title ? title : "", m.text);
        result = -1;
        goto done;
    }
    // Measure with a hidden window, then make the real one with the height
    // the text needs.
    NuiWindow* probe = nui_wsi_create_window(title ? title : "", MB_W, 100);
    if (!probe) { result = -1; goto done; }
    NuiUiContext* pui = nui_ui_create(probe, font, NULL);
    const NuiUiTheme* t = nui_ui_get_theme(pui);
    int text_h = nui_ui_measure_wrapped(pui, m.text, NULL, MB_W - 2 * t->padding);
    int h = t->padding * 2 + text_h + t->spacing * 2 + 32;
    nui_ui_destroy(pui);
    nui_wsi_destroy_window(probe);

    NuiWindow* w = nui_wsi_create_window(title ? title : "", MB_W, h < 120 ? 120 : h);
    if (!w) { result = -1; goto done; }
    nui_wsi_set_min_window_size(w, MB_W, h < 120 ? 120 : h);
    NuiUiContext* ui = nui_ui_create(w, font, NULL);
    result = run_modal(w, ui, msgbox_frame, &m, cancel);
    nui_ui_destroy(ui);
    nui_wsi_destroy_window(w);
done:
    if (font) nui_gfx_free_font(font);
    for (int i = 0; m.labels && i < num_buttons; i++) free(m.labels[i]);
    free(m.labels);
    free(body);
    return result;
}

/* ---- file dialogs ---------------------------------------------------------- */

typedef struct { char* name; int is_dir; } Entry;

#define MAX_FILTERS 16
typedef struct {
    int save;
    int dir_only;
    const char* default_ext; // save: added to a name without an extension
    char dir[PATH_MAX];
    char name[512];
    char error[256];
    Entry* entries;
    int n_entries, cap_entries;
    int selected;
    // filters: descriptions for the Select, patterns ("*.png;*.jpg")
    const char* filter_desc[MAX_FILTERS];
    char* filter_pat[MAX_FILTERS];
    int n_filters, filter;
    char* filter_buf;
    char* result;
    NuiWindow* win;
    int focused_once;
} FileDlg;

static int entry_cmp(const void* a, const void* b) {
    const Entry* x = (const Entry*)a;
    const Entry* y = (const Entry*)b;
    if (x->is_dir != y->is_dir) return y->is_dir - x->is_dir; // folders first
    if (strcmp(x->name, "..") == 0) return -1;
    if (strcmp(y->name, "..") == 0) return 1;
    return strcasecmp(x->name, y->name);
}

static int matches_filter(FileDlg* f, const char* name) {
    if (f->n_filters == 0) return 1;
    char pats[512];
    snprintf(pats, sizeof(pats), "%s", f->filter_pat[f->filter]);
    for (char* p = strtok(pats, ";"); p; p = strtok(NULL, ";")) {
        while (*p == ' ') p++;
        if (strcmp(p, "*") == 0 || strcmp(p, "*.*") == 0) return 1;
        if (fnmatch(p, name, FNM_CASEFOLD) == 0) return 1;
    }
    return 0;
}

static void free_entries(FileDlg* f) {
    for (int i = 0; i < f->n_entries; i++) free(f->entries[i].name);
    f->n_entries = 0;
}

static void load_dir(FileDlg* f) {
    free_entries(f);
    f->selected = -1;
    f->error[0] = 0;
    DIR* d = opendir(f->dir);
    if (!d) {
        snprintf(f->error, sizeof(f->error), "Cannot open this folder");
        return;
    }
    struct dirent* de;
    while ((de = readdir(d)) != NULL) {
        const char* n = de->d_name;
        if (strcmp(n, ".") == 0) continue;
        if (n[0] == '.' && strcmp(n, "..") != 0) continue; // hidden
        if (strcmp(n, "..") == 0 && strcmp(f->dir, "/") == 0) continue;
        char full[PATH_MAX];
        int fl = snprintf(full, sizeof(full), "%s/%s", strcmp(f->dir, "/") == 0 ? "" : f->dir, n);
        if (fl < 0 || fl >= (int)sizeof(full)) continue; // path too long to stat
        struct stat st;
        int is_dir = stat(full, &st) == 0 && S_ISDIR(st.st_mode);
        if (f->dir_only && !is_dir) continue;
        if (!is_dir && !matches_filter(f, n)) continue;
        if (f->n_entries == f->cap_entries) {
            int cap = f->cap_entries ? f->cap_entries * 2 : 64;
            Entry* e = (Entry*)realloc(f->entries, (size_t)cap * sizeof(Entry));
            if (!e) break;
            f->entries = e;
            f->cap_entries = cap;
        }
        f->entries[f->n_entries].name = strdup(n);
        f->entries[f->n_entries].is_dir = is_dir;
        f->n_entries++;
    }
    closedir(d);
    qsort(f->entries, (size_t)f->n_entries, sizeof(Entry), entry_cmp);
}

// Enters subdirectory name ("..": up). Keeps dir absolute and normalised.
static void enter_dir(FileDlg* f, const char* name) {
    char next[PATH_MAX];
    if (strcmp(name, "..") == 0) {
        snprintf(next, sizeof(next), "%s", f->dir);
        char* slash = strrchr(next, '/');
        if (slash && slash != next) *slash = 0;
        else snprintf(next, sizeof(next), "/");
    } else if (name[0] == '/') {
        snprintf(next, sizeof(next), "%s", name);
    } else {
        snprintf(next, sizeof(next), "%s/%s", strcmp(f->dir, "/") == 0 ? "" : f->dir, name);
    }
    char real[PATH_MAX];
    if (realpath(next, real)) snprintf(f->dir, sizeof(f->dir), "%s", real);
    else snprintf(f->dir, sizeof(f->dir), "%s", next);
    load_dir(f);
}

// Tries to finish with the typed / selected name. Returns 1 when done.
static int accept(FileDlg* f) {
    if (f->dir_only) {
        if (!f->name[0]) {
            f->result = strdup(f->dir);
            return 1;
        }
        char full[PATH_MAX];
        if (f->name[0] == '/') snprintf(full, sizeof(full), "%s", f->name);
        else {
            int fl = snprintf(full, sizeof(full), "%s/%s", strcmp(f->dir, "/") == 0 ? "" : f->dir, f->name);
            if (fl < 0 || fl >= (int)sizeof(full)) { snprintf(f->error, sizeof(f->error), "Path too long"); return 0; }
        }
        struct stat st;
        if (stat(full, &st) != 0 || !S_ISDIR(st.st_mode)) {
            snprintf(f->error, sizeof(f->error), "Folder not found");
            return 0;
        }
        char real[PATH_MAX];
        f->result = strdup(realpath(full, real) ? real : full);
        return 1;
    }
    if (!f->name[0]) return 0;
    char full[PATH_MAX];
    if (f->name[0] == '/') snprintf(full, sizeof(full), "%s", f->name);
    else {
        int fl = snprintf(full, sizeof(full), "%s/%s", strcmp(f->dir, "/") == 0 ? "" : f->dir, f->name);
        if (fl < 0 || fl >= (int)sizeof(full)) { snprintf(f->error, sizeof(f->error), "Path too long"); return 0; }
    }
    struct stat st;
    int exists = stat(full, &st) == 0;
    if (exists && S_ISDIR(st.st_mode)) { // a folder name: go there
        enter_dir(f, full);
        f->name[0] = 0;
        return 0;
    }
    if (!f->save) {
        if (!exists) { snprintf(f->error, sizeof(f->error), "File not found"); return 0; }
    } else {
        // A name without an extension gets the default one first, so that
        // the overwrite question is about the file that will be written.
        const char* ext = "";
        int added = nui__wsi_append_default_ext(full, sizeof(full), f->default_ext);
        if (added < 0) { snprintf(f->error, sizeof(f->error), "Path too long"); return 0; }
        if (added) {
            ext = strrchr(full, '.');
            exists = stat(full, &st) == 0;
            if (exists && S_ISDIR(st.st_mode)) { snprintf(f->error, sizeof(f->error), "There is a folder with that name"); return 0; }
        }
        // The folder must exist; an existing file asks first.
        char parent[PATH_MAX];
        snprintf(parent, sizeof(parent), "%s", full);
        char* slash = strrchr(parent, '/');
        if (slash) { if (slash == parent) slash[1] = 0; else *slash = 0; }
        struct stat ps;
        if (stat(parent, &ps) != 0 || !S_ISDIR(ps.st_mode)) {
            snprintf(f->error, sizeof(f->error), "Folder not found");
            return 0;
        }
        if (exists) {
            static const wchar_t* yn[] = { L"Replace", L"Cancel" };
            char msg8[sizeof(f->name) + 64];
            wchar_t msg[sizeof(f->name) + 64];
            snprintf(msg8, sizeof(msg8), "%s%s already exists. Replace it?", f->name, ext);
            nui_wsi_utf8_to_wide(msg8, msg, (int)(sizeof(msg) / sizeof(msg[0])));
            if (nui_wsi_show_message_box(f->win, "Confirm", msg, yn, 2) != 0) return 0;
        }
    }
    f->result = strdup(full);
    return 1;
}

static int filedlg_frame(NuiUiContext* ui, void* ctx, const NuiEvent* key) {
    FileDlg* f = (FileDlg*)ctx;
    const NuiUiTheme* t = nui_ui_get_theme(ui);
    int w, h;
    nui_wsi_get_window_size(nui_ui_get_window(ui), &w, &h);
    int pad = t->padding, sp = t->spacing, rh = 32;

    if (key && key->key.keycode == NUI_EVT_KEY_ENTER) {
        if (f->selected >= 0 && f->selected < f->n_entries && f->entries[f->selected].is_dir) {
            char name[PATH_MAX];
            snprintf(name, sizeof(name), "%s", f->entries[f->selected].name);
            enter_dir(f, name);
            return DLG_RUNNING;
        }
        if (accept(f)) return 1;
    }

    // Top: folder path and "Up".
    nui_ui_begin_panel(ui, (NuiUiRect){ 0, 0, w, pad * 2 + rh }, 0);
    int top[2] = { 0, 70 };
    nui_ui_row(ui, 2, top, rh);
    nui_ui_label_dim(ui, f->dir);
    if (nui_ui_button(ui, "Up##up")) enter_dir(f, "..");
    nui_ui_end_panel(ui);

    // Bottom: name + filter, error line, buttons.
    int bottom_h = pad * 2 + rh * 2 + sp + 18 + sp;
    NuiUiRect list = { pad, pad * 2 + rh, w - 2 * pad, h - (pad * 2 + rh) - bottom_h };
    if (list.h < 40) list.h = 40;

    nui_ui_begin_scroll(ui, "files", list);
    int clicked_dir = -1;
    for (int i = 0; i < f->n_entries; i++) {
        char label[600];
        snprintf(label, sizeof(label), "%s%s##e", f->entries[i].name, f->entries[i].is_dir ? "/" : "");
        nui_ui_push_id_int(ui, i);
        if (nui_ui_selectable(ui, label, i == f->selected)) {
            f->selected = i;
            f->error[0] = 0;
            if (f->entries[i].is_dir) {
                if (nui_ui_last_click_was_double(ui)) clicked_dir = i;
            } else {
                snprintf(f->name, sizeof(f->name), "%s", f->entries[i].name);
                if (nui_ui_last_click_was_double(ui) && accept(f)) { nui_ui_pop_id(ui); nui_ui_end_scroll(ui); return 1; }
            }
        }
        nui_ui_pop_id(ui);
    }
    nui_ui_end_scroll(ui);
    if (clicked_dir >= 0) {
        char name[PATH_MAX];
        snprintf(name, sizeof(name), "%s", f->entries[clicked_dir].name);
        enter_dir(f, name);
        nui_ui_request_frame(ui);
    }

    nui_ui_begin_panel(ui, (NuiUiRect){ 0, h - bottom_h, w, bottom_h }, 0);
    if (!f->focused_once) { nui_ui_focus_text(ui, "name"); f->focused_once = 1; }
    if (f->n_filters > 0) {
        int row[2] = { 0, 200 };
        nui_ui_row(ui, 2, row, rh);
    } else {
        nui_ui_row(ui, 1, NULL, rh);
    }
    if (nui_ui_text_input(ui, "name", f->name, sizeof(f->name),
                          f->dir_only ? "Folder path (leave empty for current)" : (f->save ? "File name" : "File name or path")) & NUI_UI_TEXT_SUBMITTED) {
        if (accept(f)) { nui_ui_end_panel(ui); return 1; }
    }
    if (f->n_filters > 0) {
        int before = f->filter;
        nui_ui_select(ui, "filter", f->filter_desc, f->n_filters, &f->filter);
        if (f->filter != before) load_dir(f);
    }
    nui_ui_row(ui, 1, NULL, 18);
    nui_ui_label_ex(ui, f->error, NULL, t->danger, NUI_UI_ALIGN_LEFT);
    int btns[3] = { 0, 96, 96 };
    nui_ui_row(ui, 3, btns, rh);
    (void)nui_ui_next_rect(ui);
    if (nui_ui_button(ui, "Cancel##cancel")) { nui_ui_end_panel(ui); return 0; }
    if (nui_ui_button_ex(ui, f->dir_only ? "Select##ok" : (f->save ? "Save##ok" : "Open##ok"), NUI_UI_BUTTON_PRIMARY, NULL)) {
        if (!f->dir_only && f->selected >= 0 && f->selected < f->n_entries && f->entries[f->selected].is_dir && !f->name[0]) {
            char name[PATH_MAX];
            snprintf(name, sizeof(name), "%s", f->entries[f->selected].name);
            enter_dir(f, name);
        } else if (accept(f)) {
            nui_ui_end_panel(ui);
            return 1;
        }
    }
    nui_ui_end_panel(ui);
    return DLG_RUNNING;
}

static void parse_filter(FileDlg* f, const char* filter) {
    if (!filter || !*filter) return;
    f->filter_buf = strdup(filter);
    if (!f->filter_buf) return;
    char* save = NULL;
    char* desc = strtok_r(f->filter_buf, "|", &save);
    while (desc && f->n_filters < MAX_FILTERS) {
        char* pat = strtok_r(NULL, "|", &save);
        if (!pat) break;
        f->filter_desc[f->n_filters] = desc;
        f->filter_pat[f->n_filters] = pat;
        f->n_filters++;
        desc = strtok_r(NULL, "|", &save);
    }
}

static char* file_dialog(NuiWindow* parent, const char* title, const char* filter, int save, int dir_only, const char* default_ext) {
    (void)parent;
    FileDlg* f = (FileDlg*)calloc(1, sizeof(FileDlg));
    if (!f) return NULL;
    f->save = save;
    f->dir_only = dir_only;
    f->default_ext = default_ext;
    f->selected = -1;
    if (!dir_only) parse_filter(f, filter);
    if (!getcwd(f->dir, sizeof(f->dir))) snprintf(f->dir, sizeof(f->dir), "/");
    char* result = NULL;
    NuiFont* font = dialog_font(15.0f);
    if (!font) {
        fprintf(stderr, "nui_wsi_show_%s_dialog: no font for the X11 dialog (set NUI_FONT)\n", dir_only ? "open_dir" : (save ? "save_file" : "open_file"));
        goto done;
    }
    f->win = nui_wsi_create_window(title ? title : (dir_only ? "Select Folder" : (save ? "Save" : "Open")), 640, 460);
    if (!f->win) goto done;
    nui_wsi_set_min_window_size(f->win, 420, 300);
    NuiUiContext* ui = nui_ui_create(f->win, font, NULL);
    load_dir(f);
    if (run_modal(f->win, ui, filedlg_frame, f, 0) == 1) result = f->result;
    else free(f->result);
    nui_ui_destroy(ui);
    nui_wsi_destroy_window(f->win);
done:
    if (font) nui_gfx_free_font(font);
    free_entries(f);
    free(f->entries);
    free(f->filter_buf);
    free(f);
    return result;
}

char* nui_wsi_show_open_file_dialog(NuiWindow* parent, const char* title, const char* filter) {
    return file_dialog(parent, title, filter, 0, 0, NULL);
}

char* nui_wsi_show_save_file_dialog(NuiWindow* parent, const char* title, const char* filter) {
    return nui_wsi_show_save_file_dialog_ex(parent, title, filter, NULL);
}

char* nui_wsi_show_save_file_dialog_ex(NuiWindow* parent, const char* title, const char* filter, const char* default_ext) {
    return file_dialog(parent, title, filter, 1, 0, default_ext);
}

char* nui_wsi_show_open_dir_dialog(NuiWindow* parent, const char* title) {
    return file_dialog(parent, title, NULL, 0, 1, NULL);
}

#endif // !NUI_WSI_X11_EXTERNAL_DIALOGS
#endif // !_WIN32
