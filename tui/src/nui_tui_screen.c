// nui_tui: output sink, init / quit and the virtual screen (see nui_tui.h).
// The renderer is nui_tui_render.c; buffers, ANSI sequences and widths come
// from nui_cli.
#include "nui_tui_internal.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>

#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <signal.h>
#include <unistd.h>
#endif

#ifdef _WIN32
static UINT orig_cp = 0;
static DWORD orig_out_mode = 0;
static int have_out_mode = 0;
static int orig_out_trans = -1;     // stdout's _O_TEXT / _O_BINARY before init
#endif

/* ---- Output sink ---------------------------------------------------- */

static NuiTuiOutputFn g_out = NULL;
static void* g_out_user = NULL;

void nui_tui_set_output(NuiTuiOutputFn fn, void* user) {
    g_out = fn;
    g_out_user = user;
}

void nui__tui_write(const char* data, size_t len) {
    if (!len) return;
    if (g_out) {
        g_out(g_out_user, data, len);
    } else {
        fwrite(data, 1, len, stdout);
        fflush(stdout);
    }
}

static void write_str(const char* s) {
    nui__tui_write(s, strlen(s));
}

static bool g_is_quit = true;   // nothing to undo before nui_tui_init

#define NUI_TUI_RESTORE_SEQ "\033]8;;\033\\\033[0m\033[?25h\033[?7h\033[?1049l"

#ifndef _WIN32
// SIGTERM, SIGHUP and SIGQUIT end the program without running atexit, which
// would leave the terminal on the alternate screen with the cursor hidden.
// The handler writes the same sequence as nui_tui_quit (write() is
// async-signal-safe), puts back the handler that was there before and sends
// the signal again, so a handler installed earlier (nui_input restores the
// terminal mode the same way) or the default action still runs.
static const int g_fatal_sigs[3] = { SIGTERM, SIGHUP, SIGQUIT };
static struct sigaction g_old_fatal[3];
static int g_fatal_installed = 0;

static void on_fatal(int sig) {
    if (!g_is_quit && !g_out) {
        static const char seq[] = NUI_TUI_RESTORE_SEQ;
        ssize_t r = write(STDOUT_FILENO, seq, sizeof(seq) - 1);
        (void)r;
    }
    for (int i = 0; i < 3; i++)
        if (g_fatal_sigs[i] == sig) sigaction(sig, &g_old_fatal[i], NULL);
    raise(sig);
}

static void install_fatal_handlers(void) {
    if (g_fatal_installed) return;
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sigemptyset(&sa.sa_mask);
    sa.sa_handler = on_fatal;
    for (int i = 0; i < 3; i++) {
        struct sigaction old;
        sigaction(g_fatal_sigs[i], NULL, &old);
        if (old.sa_handler == SIG_IGN) { g_old_fatal[i] = old; continue; } // e.g. nohup
        sigaction(g_fatal_sigs[i], &sa, &g_old_fatal[i]);
    }
    g_fatal_installed = 1;
}

static void remove_fatal_handlers(void) {
    if (!g_fatal_installed) return;
    for (int i = 0; i < 3; i++) {
        struct sigaction cur;
        sigaction(g_fatal_sigs[i], NULL, &cur);
        if (cur.sa_handler == on_fatal) sigaction(g_fatal_sigs[i], &g_old_fatal[i], NULL);
    }
    g_fatal_installed = 0;
}
#endif

int nui_tui_init(void) {
    // Platform-specific terminal initialization (VT sequences, UTF-8)
#ifdef _WIN32
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD dwMode = 0;
    if (GetConsoleMode(hOut, &dwMode)) {
        orig_out_mode = dwMode;
        have_out_mode = 1;
        SetConsoleMode(hOut, dwMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }

    // In text mode, with a UTF-8 LC_CTYPE, the CRT sends one character per
    // console call, which takes seconds per frame on a busy machine.
    if (orig_out_trans == -1) {
        fflush(stdout);
        orig_out_trans = _setmode(_fileno(stdout), _O_BINARY);
    }

    orig_cp = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);
#endif

    static bool atexit_done = false;
    if (!atexit_done) {
        atexit(nui_tui_quit);
        atexit_done = true;
    }
    g_is_quit = false;
#ifndef _WIN32
    install_fatal_handlers();
#endif

    // Frames are built in memory and written at once (nui_tui_render), so stdout
    // needs no large buffer of its own.
    write_str("\033[?1049h"   // Enter Alternate Screen Buffer
              "\033[?7l"      // Disable auto-wrap to prevent scrolling when drawing bottom-right character
              "\033[2J\033[H" // Clear screen and home cursor
              "\033[?25l");   // Hide cursor
    return 1;
}

void nui_tui_quit(void) {
    if (g_is_quit) return;
    g_is_quit = true;

    // Close a hyperlink left open, reset colors/styles, show the cursor,
    // re-enable auto-wrap, leave the alternate screen.
    write_str(NUI_TUI_RESTORE_SEQ);
#ifndef _WIN32
    remove_fatal_handlers();
#endif
#ifdef _WIN32
    if (orig_out_trans != -1) {
        fflush(stdout);
        _setmode(_fileno(stdout), orig_out_trans);
        orig_out_trans = -1;
    }
    if (orig_cp != 0) {
        SetConsoleOutputCP(orig_cp);
    }
    if (have_out_mode) {
        SetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), orig_out_mode);
    }
#endif
}

int nui__tui_cell_width(const NuiTuiCell* cell) {
    if (!cell->ch[0]) return 0;
    int w = nui_cli_wcwidth(nui_cli_utf8_decode(cell->ch, NULL));
    return w == 2 ? 2 : 1;
}

/* ---- Virtual screen ---------------------------------------------------- */

static void fill_cell(NuiTuiCell* cell, char c, NuiTuiColor bg) {
    memset(cell, 0, sizeof(*cell));
    cell->ch[0] = c;
    cell->ch[1] = '\0';
    cell->fg = (NuiTuiColor){255, 255, 255};
    cell->bg = bg;
    cell->attr = 0;
}

// Front buffer cells that match nothing a program can draw, so the next
// render repaints everything.
static void invalidate_cell(NuiTuiCell* cell) {
    fill_cell(cell, '\0', (NuiTuiColor){0, 0, 0});
    cell->link = 0xFFFF;
}

NuiTuiScreen* nui_tui_screen_create(int width, int height) {
    if (width < 1) width = 1;
    if (height < 1) height = 1;
    NuiTuiScreen* screen = (NuiTuiScreen*)calloc(1, sizeof(NuiTuiScreen));
    if (!screen) return NULL;

    screen->width = width;
    screen->height = height;
    screen->back_buffer = (NuiTuiCell*)malloc((size_t)width * height * sizeof(NuiTuiCell));
    screen->front_buffer = (NuiTuiCell*)malloc((size_t)width * height * sizeof(NuiTuiCell));
    screen->frame = calloc(1, sizeof(NuiCliBuffer));
    if (!screen->back_buffer || !screen->front_buffer || !screen->frame) {
        nui_tui_screen_destroy(screen);
        return NULL;
    }

    screen->cursor_x = -1;
    screen->cursor_y = -1;
    screen->last_fg = (NuiTuiColor){255, 255, 255};
    screen->last_bg = (NuiTuiColor){0, 0, 0};
    screen->last_attr = 0;
    screen->style_known = 0;

    for (int i = 0; i < width * height; i++) {
        fill_cell(&screen->back_buffer[i], ' ', (NuiTuiColor){0,0,0});
        invalidate_cell(&screen->front_buffer[i]); // Force full redraw on first render
    }

    return screen;
}

void nui_tui_screen_destroy(NuiTuiScreen* screen) {
    if (!screen) return;
    free(screen->back_buffer);
    free(screen->front_buffer);
    for (int i = 0; i < screen->link_count; i++) free(screen->links[i]);
    free(screen->links);
    if (screen->frame) {
        nui_cli_buf_free((NuiCliBuffer*)screen->frame);
        free(screen->frame);
    }
    free(screen);
}

void nui_tui_screen_resize(NuiTuiScreen* screen, int width, int height) {
    if (width < 1) width = 1;
    if (height < 1) height = 1;
    if (!screen || (screen->width == width && screen->height == height)) return;

    NuiTuiCell* new_back = (NuiTuiCell*)malloc((size_t)width * height * sizeof(NuiTuiCell));
    NuiTuiCell* new_front = (NuiTuiCell*)malloc((size_t)width * height * sizeof(NuiTuiCell));
    if (!new_back || !new_front) {
        free(new_back);
        free(new_front);
        return;
    }

    for (int i = 0; i < width * height; i++) {
        fill_cell(&new_back[i], ' ', (NuiTuiColor){0,0,0});
        invalidate_cell(&new_front[i]);
    }

    // We could copy old buffer content here if desired,
    // but usually TUIs trigger a full redraw from the application on resize.

    free(screen->back_buffer);
    free(screen->front_buffer);

    screen->back_buffer = new_back;
    screen->front_buffer = new_front;
    screen->width = width;
    screen->height = height;

    // Invalidate state to force full ANSI redraw
    screen->cursor_x = -1;
    screen->cursor_y = -1;
    screen->style_known = 0;
}

// Writes one cell; keeps wide characters whole.
void nui__tui_put_cell(NuiTuiScreen* screen, int x, int y, const char* ch, int len, int width, NuiTuiColor fg, NuiTuiColor bg, uint8_t attr, uint16_t link) {
    NuiTuiCell* row = &screen->back_buffer[y * screen->width];
    NuiTuiCell* cell = &row[x];

    // Overwriting half of a wide character blanks the other half.
    if (!cell->ch[0] && x > 0 && nui__tui_cell_width(&row[x - 1]) == 2) {
        row[x - 1].ch[0] = ' ';
        row[x - 1].ch[1] = '\0';
    }
    if (nui__tui_cell_width(cell) == 2 && x + 1 < screen->width && !row[x + 1].ch[0]) {
        row[x + 1].ch[0] = ' ';
        row[x + 1].ch[1] = '\0';
    }

    if (width == 2 && x + 1 >= screen->width) {
        ch = " ";               // no room for the right half
        len = 1;
        width = 1;
    }
    memset(cell->ch, 0, sizeof(cell->ch));
    memcpy(cell->ch, ch, (size_t)len);
    cell->fg = fg;
    cell->bg = bg;
    cell->attr = attr;
    cell->link = link;
    if (width == 2) {
        NuiTuiCell* right = &row[x + 1];
        if (nui__tui_cell_width(right) == 2 && x + 2 < screen->width && !row[x + 2].ch[0]) {
            row[x + 2].ch[0] = ' ';
            row[x + 2].ch[1] = '\0';
        }
        memset(right->ch, 0, sizeof(right->ch));
        right->fg = fg;
        right->bg = bg;
        right->attr = attr;
        right->link = link;
    }
}

// Copies the first UTF-8 character of s (len bytes) and returns its width;
// control characters become a space, invalid bytes U+FFFD.
int nui__tui_first_char(const char* s, char out[5], int* len) {
    int n;
    uint32_t cp = nui_cli_utf8_decode(s, &n);
    int w = nui_cli_wcwidth(cp);
    if (w < 0 || cp == 0) {
        out[0] = ' ';
        *len = 1;
        return w < 0 ? 1 : 0;
    }
    if (cp == 0xFFFD) {
        // The decoder flags any ill-formed sequence as U+FFFD (a stray byte, or
        // an overlong / surrogate / out-of-range multi-byte form, n = 1..4).
        // Store the replacement character's bytes rather than the raw invalid
        // bytes, which honours the U+FFFD promise for every length, not only a
        // single bad byte as before (P2T-10). A genuine U+FFFD is EF BF BD, so
        // writing those same bytes leaves it unchanged.
        memcpy(out, "\xEF\xBF\xBD", 3);
        *len = 3;
        return 1;
    }
    memcpy(out, s, (size_t)n);
    *len = n;
    return w;
}

void nui_tui_draw_cell(NuiTuiScreen* screen, int x, int y, const char* ch, NuiTuiColor fg, NuiTuiColor bg, uint8_t attr) {
    if (!screen || !ch || x < 0 || x >= screen->width || y < 0 || y >= screen->height) return;
    char c[5] = {0};
    int len;
    int w = nui__tui_first_char(ch, c, &len);
    if (!ch[0] && x > 0) {
        // "" is what the right half of a wide character holds: copying the
        // cells of one screen onto another must not blank the wide character
        // just drawn on its left.
        NuiTuiCell* row = &screen->back_buffer[y * screen->width];
        if (!row[x].ch[0] && nui__tui_cell_width(&row[x - 1]) == 2) return;
    }
    if (w == 0) { c[0] = ' '; len = 1; w = 1; }   // a lone combining mark
    nui__tui_put_cell(screen, x, y, c, len, w, fg, bg, attr, 0);
}

static void draw_text(NuiTuiScreen* screen, int x, int y, const char* str, NuiTuiColor fg, NuiTuiColor bg, uint8_t attr, uint16_t link) {
    if (!screen || !str || y < 0 || y >= screen->height) return;

    int cx = x;
    const char* p = str;
    while (*p && cx < screen->width) {
        char c[5] = {0};
        int len;
        int w = nui__tui_first_char(p, c, &len);
        int n;
        nui_cli_utf8_decode(p, &n);
        p += n;
        if (w == 0) continue;   // zero-width: not drawn
        if (cx >= 0) nui__tui_put_cell(screen, cx, y, c, len, w, fg, bg, attr, link);
        else if (cx + w > 0) nui__tui_put_cell(screen, 0, y, " ", 1, 1, fg, bg, attr, link); // wide char cut at the left edge
        cx += w;
    }
}

void nui_tui_draw_string(NuiTuiScreen* screen, int x, int y, const char* str, NuiTuiColor fg, NuiTuiColor bg, uint8_t attr) {
    draw_text(screen, x, y, str, fg, bg, attr, 0);
}

uint16_t nui__tui_intern_link(NuiTuiScreen* screen, const char* url) {
    if (!url || !url[0]) return 0;
    for (int i = 0; i < screen->link_count; i++)
        if (strcmp(screen->links[i], url) == 0) return (uint16_t)(i + 1);
    if (screen->link_count >= 0xFFFE) return 0;
    if (screen->link_count == screen->link_cap) {
        int cap = screen->link_cap ? screen->link_cap * 2 : 8;
        char** p = (char**)realloc(screen->links, (size_t)cap * sizeof(char*));
        if (!p) return 0;
        screen->links = p;
        screen->link_cap = cap;
    }
    size_t n = strlen(url) + 1;
    char* copy = (char*)malloc(n);
    if (!copy) return 0;
    memcpy(copy, url, n);
    screen->links[screen->link_count++] = copy;
    return (uint16_t)screen->link_count;
}

void nui_tui_draw_link(NuiTuiScreen* screen, int x, int y, const char* text, const char* url, NuiTuiColor fg, NuiTuiColor bg, uint8_t attr) {
    if (!screen) return;
    draw_text(screen, x, y, text, fg, bg, attr, nui__tui_intern_link(screen, url));
}

void nui_tui_clear_default(NuiTuiScreen* screen) {
    if (!screen) return;
    NuiTuiColor black = {0, 0, 0};
    for (int i = 0; i < screen->width * screen->height; i++) {
        fill_cell(&screen->back_buffer[i], ' ', black);
        screen->back_buffer[i].attr = NUI_TUI_ATTR_DEFAULT_FG | NUI_TUI_ATTR_DEFAULT_BG;
    }
}

void nui_tui_clear(NuiTuiScreen* screen, NuiTuiColor bg) {
    if (!screen) return;
    for (int i = 0; i < screen->width * screen->height; i++) {
        fill_cell(&screen->back_buffer[i], ' ', bg);
    }
}
