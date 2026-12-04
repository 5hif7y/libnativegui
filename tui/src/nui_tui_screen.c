#include "nui_tui_internal.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <sys/ioctl.h>
#endif

#include <signal.h>
#include <stdbool.h>

#ifdef _WIN32
static UINT orig_cp = 0;
static DWORD orig_out_mode = 0;
static int have_out_mode = 0;
#endif

/* ---- Output sink ---------------------------------------------------- */

static NT_OutputFn g_out = NULL;
static void* g_out_user = NULL;

void nt_set_output(NT_OutputFn fn, void* user) {
    g_out = fn;
    g_out_user = user;
}

void nt__write(const char* data, size_t len) {
    if (!len) return;
    if (g_out) {
        g_out(g_out_user, data, len);
    } else {
        fwrite(data, 1, len, stdout);
        fflush(stdout);
    }
}

static void write_str(const char* s) {
    nt__write(s, strlen(s));
}

static bool nt_is_quit = true;   // nothing to undo before nt_init

int nt_init(void) {
    // Platform-specific terminal initialization (VT sequences, UTF-8)
#ifdef _WIN32
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD dwMode = 0;
    if (GetConsoleMode(hOut, &dwMode)) {
        orig_out_mode = dwMode;
        have_out_mode = 1;
        SetConsoleMode(hOut, dwMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }

    orig_cp = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);
#endif

    static bool atexit_done = false;
    if (!atexit_done) {
        atexit(nt_quit);
        atexit_done = true;
    }
    nt_is_quit = false;

    // Frames are built in memory and written at once (nt_render), so stdout
    // needs no large buffer of its own.
    write_str("\033[?1049h"   // Enter Alternate Screen Buffer
              "\033[?7l"      // Disable auto-wrap to prevent scrolling when drawing bottom-right character
              "\033[2J\033[H" // Clear screen and home cursor
              "\033[?25l");   // Hide cursor
    return 1;
}

void nt_quit(void) {
    if (nt_is_quit) return;
    nt_is_quit = true;

    write_str("\033]8;;\033\\" // Close a hyperlink left open
              "\033[0m"        // Reset all colors/styles
              "\033[?25h"      // Show cursor
              "\033[?7h"       // Re-enable auto-wrap
              "\033[?1049l");  // Leave Alternate Screen Buffer
#ifdef _WIN32
    if (orig_cp != 0) {
        SetConsoleOutputCP(orig_cp);
    }
    if (have_out_mode) {
        SetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), orig_out_mode);
    }
#endif
}

int nt_get_terminal_size(int* w, int* h) {
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &csbi)) return 0;
    if (w) *w = csbi.srWindow.Right - csbi.srWindow.Left + 1;
    if (h) *h = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
    return 1;
#else
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) != 0 || ws.ws_col == 0) return 0;
    if (w) *w = ws.ws_col;
    if (h) *h = ws.ws_row;
    return 1;
#endif
}

/* ---- Buffers and ANSI helpers ----------------------------------------- */

void nt_buf_append(NT_Buffer* buf, const char* data, size_t len) {
    if (!buf) return;
    if (buf->len + len + 1 > buf->cap) {
        size_t cap = buf->cap ? buf->cap : 256;
        while (cap < buf->len + len + 1) cap *= 2;
        char* p = (char*)realloc(buf->data, cap);
        if (!p) return;
        buf->data = p;
        buf->cap = cap;
    }
    if (len) memcpy(buf->data + buf->len, data, len);
    buf->len += len;
    buf->data[buf->len] = '\0';
}

void nt_buf_puts(NT_Buffer* buf, const char* s) {
    if (s) nt_buf_append(buf, s, strlen(s));
}

void nt_buf_printf(NT_Buffer* buf, const char* fmt, ...) {
    char stackbuf[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(stackbuf, sizeof(stackbuf), fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if ((size_t)n < sizeof(stackbuf)) {
        nt_buf_append(buf, stackbuf, (size_t)n);
        return;
    }
    char* big = (char*)malloc((size_t)n + 1);
    if (!big) return;
    va_start(ap, fmt);
    vsnprintf(big, (size_t)n + 1, fmt, ap);
    va_end(ap);
    nt_buf_append(buf, big, (size_t)n);
    free(big);
}

void nt_buf_clear(NT_Buffer* buf) {
    if (!buf) return;
    buf->len = 0;
    if (buf->data) buf->data[0] = '\0';
}

void nt_buf_free(NT_Buffer* buf) {
    if (!buf) return;
    free(buf->data);
    buf->data = NULL;
    buf->len = buf->cap = 0;
}

void nt_ansi_move(NT_Buffer* buf, int x, int y) {
    nt_buf_printf(buf, "\033[%d;%dH", y + 1, x + 1);
}

void nt_ansi_reset(NT_Buffer* buf) {
    nt_buf_puts(buf, "\033[0m");
}

void nt_ansi_fg(NT_Buffer* buf, NT_Color fg) {
    nt_buf_printf(buf, "\033[38;2;%d;%d;%dm", fg.r, fg.g, fg.b);
}

void nt_ansi_bg(NT_Buffer* buf, NT_Color bg) {
    nt_buf_printf(buf, "\033[48;2;%d;%d;%dm", bg.r, bg.g, bg.b);
}

void nt_ansi_style(NT_Buffer* buf, NT_Color fg, NT_Color bg, uint8_t style) {
    if (style & NT_STYLE_BOLD) nt_buf_puts(buf, "\033[1m");
    if (style & NT_STYLE_DIM) nt_buf_puts(buf, "\033[2m");
    if (style & NT_STYLE_ITALIC) nt_buf_puts(buf, "\033[3m");
    if (style & NT_STYLE_UNDERLINE) nt_buf_puts(buf, "\033[4m");
    if (style & NT_STYLE_BLINK) nt_buf_puts(buf, "\033[5m");
    if (style & NT_STYLE_REVERSE) nt_buf_puts(buf, "\033[7m");
    nt_ansi_fg(buf, fg);
    nt_ansi_bg(buf, bg);
}

void nt_ansi_link(NT_Buffer* buf, const char* url) {
    nt_buf_puts(buf, "\033]8;;");
    if (url) {
        // Control characters would end the sequence early: leave them out.
        for (const unsigned char* p = (const unsigned char*)url; *p; p++)
            if (*p >= 0x20 && *p != 0x7F) nt_buf_append(buf, (const char*)p, 1);
    }
    nt_buf_puts(buf, "\033\\");
}

void nt_ansi_hyperlink(NT_Buffer* buf, const char* url, const char* text) {
    nt_ansi_link(buf, url);
    nt_buf_puts(buf, text);
    nt_ansi_link(buf, NULL);
}

/* ---- UTF-8 and character widths --------------------------------------- */

uint32_t nt_utf8_decode(const char* str, int* len) {
    const unsigned char* s = (const unsigned char*)str;
    if (!s || !s[0]) { if (len) *len = 0; return 0; }
    int n = s[0] < 0x80 ? 1 : (s[0] & 0xE0) == 0xC0 ? 2 : (s[0] & 0xF0) == 0xE0 ? 3 : (s[0] & 0xF8) == 0xF0 ? 4 : 0;
    if (n == 0) { if (len) *len = 1; return 0xFFFD; }
    uint32_t cp = n == 1 ? s[0] : (uint32_t)(s[0] & (0x7F >> n));
    for (int i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) { if (len) *len = 1; return 0xFFFD; }
        cp = (cp << 6) | (s[i] & 0x3F);
    }
    if (len) *len = n;
    return cp;
}

typedef struct { uint32_t first, last; } Range;

// Zero width: combining marks (Mn, Me) of the common scripts, format and
// zero-width characters, variation selectors, Hangul medial / final jamo.
static const Range zero_width[] = {
    {0x0300, 0x036F}, {0x0483, 0x0489}, {0x0591, 0x05BD}, {0x05BF, 0x05BF},
    {0x05C1, 0x05C2}, {0x05C4, 0x05C5}, {0x05C7, 0x05C7}, {0x0610, 0x061A},
    {0x061C, 0x061C}, {0x064B, 0x065F}, {0x0670, 0x0670}, {0x06D6, 0x06DC},
    {0x06DF, 0x06E4}, {0x06E7, 0x06E8}, {0x06EA, 0x06ED}, {0x0711, 0x0711},
    {0x0730, 0x074A}, {0x07A6, 0x07B0}, {0x07EB, 0x07F3}, {0x0816, 0x082D},
    {0x0859, 0x085B}, {0x08D3, 0x0902}, {0x093A, 0x093A}, {0x093C, 0x093C},
    {0x0941, 0x0948}, {0x094D, 0x094D}, {0x0951, 0x0957}, {0x0962, 0x0963},
    {0x0981, 0x0981}, {0x09BC, 0x09BC}, {0x09C1, 0x09C4}, {0x09CD, 0x09CD},
    {0x09E2, 0x09E3}, {0x0A01, 0x0A02}, {0x0A3C, 0x0A3C}, {0x0A41, 0x0A51},
    {0x0A70, 0x0A71}, {0x0A75, 0x0A75}, {0x0A81, 0x0A82}, {0x0ABC, 0x0ABC},
    {0x0AC1, 0x0AC8}, {0x0ACD, 0x0ACD}, {0x0AE2, 0x0AE3}, {0x0B01, 0x0B01},
    {0x0B3C, 0x0B3C}, {0x0B41, 0x0B44}, {0x0B4D, 0x0B4D}, {0x0BC0, 0x0BC0},
    {0x0BCD, 0x0BCD}, {0x0C3E, 0x0C40}, {0x0C46, 0x0C56}, {0x0CBC, 0x0CBC},
    {0x0CCC, 0x0CCD}, {0x0D41, 0x0D44}, {0x0D4D, 0x0D4D}, {0x0DCA, 0x0DCA},
    {0x0DD2, 0x0DD6}, {0x0E31, 0x0E31}, {0x0E34, 0x0E3A}, {0x0E47, 0x0E4E},
    {0x0EB1, 0x0EB1}, {0x0EB4, 0x0EBC}, {0x0EC8, 0x0ECD}, {0x0F18, 0x0F19},
    {0x0F35, 0x0F35}, {0x0F37, 0x0F37}, {0x0F39, 0x0F39}, {0x0F71, 0x0F7E},
    {0x0F80, 0x0F84}, {0x0F86, 0x0F87}, {0x0F8D, 0x0FBC}, {0x0FC6, 0x0FC6},
    {0x102D, 0x1030}, {0x1032, 0x1037}, {0x1039, 0x103A}, {0x1160, 0x11FF},
    {0x135D, 0x135F}, {0x1712, 0x1714}, {0x17B4, 0x17B5}, {0x17B7, 0x17BD},
    {0x17C6, 0x17C6}, {0x17C9, 0x17D3}, {0x180B, 0x180F}, {0x1AB0, 0x1AFF},
    {0x1DC0, 0x1DFF}, {0x200B, 0x200F}, {0x202A, 0x202E}, {0x2060, 0x2064},
    {0x20D0, 0x20FF}, {0x2CEF, 0x2CF1}, {0x2DE0, 0x2DFF}, {0x302A, 0x302D},
    {0x3099, 0x309A}, {0xA66F, 0xA672}, {0xA674, 0xA67D}, {0xA69E, 0xA69F},
    {0xA6F0, 0xA6F1}, {0xA8E0, 0xA8F1}, {0xFB1E, 0xFB1E}, {0xFE00, 0xFE0F},
    {0xFE20, 0xFE2F}, {0xFEFF, 0xFEFF}, {0x1D167, 0x1D169}, {0x1D173, 0x1D182},
    {0x1D185, 0x1D18B}, {0x1D1AA, 0x1D1AD}, {0xE0001, 0xE0001}, {0xE0020, 0xE007F},
    {0xE0100, 0xE01EF},
};

// Double width: East Asian Wide / Fullwidth, and emoji shown as pictures.
static const Range double_width[] = {
    {0x1100, 0x115F}, {0x231A, 0x231B}, {0x2329, 0x232A}, {0x23E9, 0x23EC},
    {0x23F0, 0x23F0}, {0x23F3, 0x23F3}, {0x25FD, 0x25FE}, {0x2614, 0x2615},
    {0x2648, 0x2653}, {0x267F, 0x267F}, {0x2693, 0x2693}, {0x26A1, 0x26A1},
    {0x26AA, 0x26AB}, {0x26BD, 0x26BE}, {0x26C4, 0x26C5}, {0x26CE, 0x26CE},
    {0x26D4, 0x26D4}, {0x26EA, 0x26EA}, {0x26F2, 0x26F3}, {0x26F5, 0x26F5},
    {0x26FA, 0x26FA}, {0x26FD, 0x26FD}, {0x2705, 0x2705}, {0x270A, 0x270B},
    {0x2728, 0x2728}, {0x274C, 0x274C}, {0x274E, 0x274E}, {0x2753, 0x2755},
    {0x2757, 0x2757}, {0x2795, 0x2797}, {0x27B0, 0x27B0}, {0x27BF, 0x27BF},
    {0x2B1B, 0x2B1C}, {0x2B50, 0x2B50}, {0x2B55, 0x2B55}, {0x2E80, 0x303E},
    {0x3041, 0x3096}, {0x309B, 0x33FF}, {0x3400, 0x4DBF}, {0x4E00, 0x9FFF},
    {0xA000, 0xA4CF}, {0xA960, 0xA97F}, {0xAC00, 0xD7A3}, {0xF900, 0xFAFF},
    {0xFE10, 0xFE19}, {0xFE30, 0xFE6F}, {0xFF00, 0xFF60}, {0xFFE0, 0xFFE6},
    {0x16FE0, 0x16FE4}, {0x17000, 0x18AFF}, {0x1B000, 0x1B2FF}, {0x1F004, 0x1F004},
    {0x1F0CF, 0x1F0CF}, {0x1F18E, 0x1F18E}, {0x1F191, 0x1F19A}, {0x1F200, 0x1F202},
    {0x1F210, 0x1F23B}, {0x1F240, 0x1F248}, {0x1F250, 0x1F251}, {0x1F260, 0x1F265},
    {0x1F300, 0x1F64F}, {0x1F680, 0x1F6FF}, {0x1F7E0, 0x1F7EB}, {0x1F90C, 0x1F9FF},
    {0x1FA70, 0x1FAFF}, {0x20000, 0x2FFFD}, {0x30000, 0x3FFFD},
};

static int in_table(uint32_t cp, const Range* t, int n) {
    if (cp < t[0].first || cp > t[n - 1].last) return 0;
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (cp > t[mid].last) lo = mid + 1;
        else if (cp < t[mid].first) hi = mid - 1;
        else return 1;
    }
    return 0;
}

int nt_wcwidth(uint32_t cp) {
    if (cp == 0) return 0;
    if (cp < 0x20 || (cp >= 0x7F && cp < 0xA0)) return -1;
    if (cp < 0x300) return 1;
    if (in_table(cp, zero_width, (int)(sizeof(zero_width) / sizeof(zero_width[0])))) return 0;
    if (in_table(cp, double_width, (int)(sizeof(double_width) / sizeof(double_width[0])))) return 2;
    return 1;
}

int nt_str_width(const char* utf8) {
    int w = 0, len;
    if (!utf8) return 0;
    while (*utf8) {
        int cw = nt_wcwidth(nt_utf8_decode(utf8, &len));
        if (cw > 0) w += cw;
        utf8 += len;
    }
    return w;
}

int nt__cell_width(const NT_Cell* cell) {
    if (!cell->ch[0]) return 0;
    int w = nt_wcwidth(nt_utf8_decode(cell->ch, NULL));
    return w == 2 ? 2 : 1;
}

/* ---- Virtual screen ---------------------------------------------------- */

static void fill_cell(NT_Cell* cell, char c, NT_Color bg) {
    memset(cell, 0, sizeof(*cell));
    cell->ch[0] = c;
    cell->ch[1] = '\0';
    cell->fg = (NT_Color){255, 255, 255};
    cell->bg = bg;
    cell->style = 0;
}

// Front buffer cells that match nothing a program can draw, so the next
// render repaints everything.
static void invalidate_cell(NT_Cell* cell) {
    fill_cell(cell, '\0', (NT_Color){0, 0, 0});
    cell->link = 0xFFFF;
}

NT_VirtualScreen* nt_screen_create(int width, int height) {
    if (width < 1) width = 1;
    if (height < 1) height = 1;
    NT_VirtualScreen* screen = (NT_VirtualScreen*)calloc(1, sizeof(NT_VirtualScreen));
    if (!screen) return NULL;

    screen->width = width;
    screen->height = height;
    screen->back_buffer = (NT_Cell*)malloc((size_t)width * height * sizeof(NT_Cell));
    screen->front_buffer = (NT_Cell*)malloc((size_t)width * height * sizeof(NT_Cell));
    screen->frame = calloc(1, sizeof(NT_Buffer));
    if (!screen->back_buffer || !screen->front_buffer || !screen->frame) {
        nt_screen_destroy(screen);
        return NULL;
    }

    screen->cursor_x = -1;
    screen->cursor_y = -1;
    screen->last_fg = (NT_Color){255, 255, 255};
    screen->last_bg = (NT_Color){0, 0, 0};
    screen->last_style = 0;
    screen->style_known = 0;

    for (int i = 0; i < width * height; i++) {
        fill_cell(&screen->back_buffer[i], ' ', (NT_Color){0,0,0});
        invalidate_cell(&screen->front_buffer[i]); // Force full redraw on first render
    }

    return screen;
}

void nt_screen_destroy(NT_VirtualScreen* screen) {
    if (!screen) return;
    free(screen->back_buffer);
    free(screen->front_buffer);
    for (int i = 0; i < screen->link_count; i++) free(screen->links[i]);
    free(screen->links);
    if (screen->frame) {
        nt_buf_free((NT_Buffer*)screen->frame);
        free(screen->frame);
    }
    free(screen);
}

void nt_screen_resize(NT_VirtualScreen* screen, int width, int height) {
    if (width < 1) width = 1;
    if (height < 1) height = 1;
    if (!screen || (screen->width == width && screen->height == height)) return;

    NT_Cell* new_back = (NT_Cell*)malloc((size_t)width * height * sizeof(NT_Cell));
    NT_Cell* new_front = (NT_Cell*)malloc((size_t)width * height * sizeof(NT_Cell));
    if (!new_back || !new_front) {
        free(new_back);
        free(new_front);
        return;
    }

    for (int i = 0; i < width * height; i++) {
        fill_cell(&new_back[i], ' ', (NT_Color){0,0,0});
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
static void put_cell(NT_VirtualScreen* screen, int x, int y, const char* ch, int len, int width, NT_Color fg, NT_Color bg, uint8_t style, uint16_t link) {
    NT_Cell* row = &screen->back_buffer[y * screen->width];
    NT_Cell* cell = &row[x];

    // Overwriting half of a wide character blanks the other half.
    if (!cell->ch[0] && x > 0 && nt__cell_width(&row[x - 1]) == 2) {
        row[x - 1].ch[0] = ' ';
        row[x - 1].ch[1] = '\0';
    }
    if (nt__cell_width(cell) == 2 && x + 1 < screen->width && !row[x + 1].ch[0]) {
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
    cell->style = style;
    cell->link = link;
    if (width == 2) {
        NT_Cell* right = &row[x + 1];
        if (nt__cell_width(right) == 2 && x + 2 < screen->width && !row[x + 2].ch[0]) {
            row[x + 2].ch[0] = ' ';
            row[x + 2].ch[1] = '\0';
        }
        memset(right->ch, 0, sizeof(right->ch));
        right->fg = fg;
        right->bg = bg;
        right->style = style;
        right->link = link;
    }
}

// Copies the first UTF-8 character of s (len bytes) and returns its width;
// control characters become a space, invalid bytes U+FFFD.
static int first_char(const char* s, char out[5], int* len) {
    int n;
    uint32_t cp = nt_utf8_decode(s, &n);
    int w = nt_wcwidth(cp);
    if (w < 0 || cp == 0) {
        out[0] = ' ';
        *len = 1;
        return w < 0 ? 1 : 0;
    }
    if (cp == 0xFFFD && n == 1 && (unsigned char)s[0] >= 0x80) {
        memcpy(out, "\xEF\xBF\xBD", 3);
        *len = 3;
        return 1;
    }
    memcpy(out, s, (size_t)n);
    *len = n;
    return w;
}

void nt_draw_cell(NT_VirtualScreen* screen, int x, int y, const char* ch, NT_Color fg, NT_Color bg, uint8_t style) {
    if (!screen || !ch || x < 0 || x >= screen->width || y < 0 || y >= screen->height) return;
    char c[5] = {0};
    int len;
    int w = first_char(ch, c, &len);
    if (w == 0) { c[0] = ' '; len = 1; w = 1; }   // a lone combining mark
    put_cell(screen, x, y, c, len, w, fg, bg, style, 0);
}

static void draw_text(NT_VirtualScreen* screen, int x, int y, const char* str, NT_Color fg, NT_Color bg, uint8_t style, uint16_t link) {
    if (!screen || !str || y < 0 || y >= screen->height) return;

    int cx = x;
    const char* p = str;
    while (*p && cx < screen->width) {
        char c[5] = {0};
        int len;
        int w = first_char(p, c, &len);
        int n;
        nt_utf8_decode(p, &n);
        p += n;
        if (w == 0) continue;   // zero-width: not drawn
        if (cx >= 0) put_cell(screen, cx, y, c, len, w, fg, bg, style, link);
        else if (cx + w > 0) put_cell(screen, 0, y, " ", 1, 1, fg, bg, style, link); // wide char cut at the left edge
        cx += w;
    }
}

void nt_draw_string(NT_VirtualScreen* screen, int x, int y, const char* str, NT_Color fg, NT_Color bg, uint8_t style) {
    draw_text(screen, x, y, str, fg, bg, style, 0);
}

static uint16_t intern_link(NT_VirtualScreen* screen, const char* url) {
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

void nt_draw_link(NT_VirtualScreen* screen, int x, int y, const char* text, const char* url, NT_Color fg, NT_Color bg, uint8_t style) {
    if (!screen) return;
    draw_text(screen, x, y, text, fg, bg, style, intern_link(screen, url));
}

void nt_clear(NT_VirtualScreen* screen, NT_Color bg) {
    if (!screen) return;
    for (int i = 0; i < screen->width * screen->height; i++) {
        fill_cell(&screen->back_buffer[i], ' ', bg);
    }
}
