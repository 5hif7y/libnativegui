// nui_cli: stateless terminal / CLI helpers (see nui_cli.h). Split out of
// libnativetui's tui_core.c.
#include "nui_cli.h"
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

/* ---- Terminal size ------------------------------------------------------ */

int nui_cli_get_terminal_size(int* w, int* h) {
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

void nui_cli_buf_append(NuiCliBuffer* buf, const char* data, size_t len) {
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

void nui_cli_buf_puts(NuiCliBuffer* buf, const char* s) {
    if (s) nui_cli_buf_append(buf, s, strlen(s));
}

void nui_cli_buf_printf(NuiCliBuffer* buf, const char* fmt, ...) {
    char stackbuf[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(stackbuf, sizeof(stackbuf), fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if ((size_t)n < sizeof(stackbuf)) {
        nui_cli_buf_append(buf, stackbuf, (size_t)n);
        return;
    }
    char* big = (char*)malloc((size_t)n + 1);
    if (!big) return;
    va_start(ap, fmt);
    vsnprintf(big, (size_t)n + 1, fmt, ap);
    va_end(ap);
    nui_cli_buf_append(buf, big, (size_t)n);
    free(big);
}

void nui_cli_buf_clear(NuiCliBuffer* buf) {
    if (!buf) return;
    buf->len = 0;
    if (buf->data) buf->data[0] = '\0';
}

void nui_cli_buf_free(NuiCliBuffer* buf) {
    if (!buf) return;
    free(buf->data);
    buf->data = NULL;
    buf->len = buf->cap = 0;
}

void nui_cli_ansi_move(NuiCliBuffer* buf, int x, int y) {
    nui_cli_buf_printf(buf, "\033[%d;%dH", y + 1, x + 1);
}

void nui_cli_ansi_reset(NuiCliBuffer* buf) {
    nui_cli_buf_puts(buf, "\033[0m");
}

void nui_cli_ansi_fg(NuiCliBuffer* buf, NuiCliColor fg) {
    nui_cli_buf_printf(buf, "\033[38;2;%d;%d;%dm", fg.r, fg.g, fg.b);
}

void nui_cli_ansi_bg(NuiCliBuffer* buf, NuiCliColor bg) {
    nui_cli_buf_printf(buf, "\033[48;2;%d;%d;%dm", bg.r, bg.g, bg.b);
}

void nui_cli_ansi_style(NuiCliBuffer* buf, NuiCliColor fg, NuiCliColor bg, uint8_t attr) {
    if (attr & NUI_CLI_ATTR_BOLD) nui_cli_buf_puts(buf, "\033[1m");
    if (attr & NUI_CLI_ATTR_DIM) nui_cli_buf_puts(buf, "\033[2m");
    if (attr & NUI_CLI_ATTR_ITALIC) nui_cli_buf_puts(buf, "\033[3m");
    if (attr & NUI_CLI_ATTR_UNDERLINE) nui_cli_buf_puts(buf, "\033[4m");
    if (attr & NUI_CLI_ATTR_BLINK) nui_cli_buf_puts(buf, "\033[5m");
    if (attr & NUI_CLI_ATTR_REVERSE) nui_cli_buf_puts(buf, "\033[7m");
    nui_cli_ansi_fg(buf, fg);
    nui_cli_ansi_bg(buf, bg);
}

void nui_cli_ansi_link(NuiCliBuffer* buf, const char* url) {
    nui_cli_buf_puts(buf, "\033]8;;");
    if (url) {
        // Control characters would end the sequence early and let the rest
        // of the URL act as escape sequences: leave out C0, DEL and the C1
        // controls U+0080..U+009F (C2 80..C2 9F in UTF-8; U+009C is the
        // String Terminator, which some terminals honour).
        for (const unsigned char* p = (const unsigned char*)url; *p; p++) {
            if (*p < 0x20 || *p == 0x7F) continue;
            if (*p == 0xC2 && p[1] >= 0x80 && p[1] <= 0x9F) { p++; continue; }
            nui_cli_buf_append(buf, (const char*)p, 1);
        }
    }
    nui_cli_buf_puts(buf, "\033\\");
}

void nui_cli_ansi_hyperlink(NuiCliBuffer* buf, const char* url, const char* text) {
    nui_cli_ansi_link(buf, url);
    nui_cli_buf_puts(buf, text);
    nui_cli_ansi_link(buf, NULL);
}

/* ---- UTF-8 and character widths --------------------------------------- */

uint32_t nui_cli_utf8_decode(const char* str, int* len) {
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
    // Reject ill-formed code points even when the byte shape is valid, per the
    // U+FFFD promise in nui_tui_internal.h (P2T-10): overlong encodings (e.g.
    // C1 81 for 'A'), UTF-16 surrogates (ED A0 80) and values above U+10FFFF
    // (F7 BF BF BF) must not pass through as real characters.
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0xFFFD;
    if ((n == 2 && cp < 0x80) || (n == 3 && cp < 0x800) || (n == 4 && cp < 0x10000)) return 0xFFFD;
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

int nui_cli_wcwidth(uint32_t cp) {
    if (cp == 0) return 0;
    if (cp < 0x20 || (cp >= 0x7F && cp < 0xA0)) return -1;
    if (cp < 0x300) return 1;
    if (in_table(cp, zero_width, (int)(sizeof(zero_width) / sizeof(zero_width[0])))) return 0;
    if (in_table(cp, double_width, (int)(sizeof(double_width) / sizeof(double_width[0])))) return 2;
    return 1;
}

size_t nui_cli_ansi_seq_len(const char* s) {
    if (!s || s[0] != '\033') return 0;
    const unsigned char* p = (const unsigned char*)s + 1;
    unsigned char c = *p;
    if (!c) return 1;
    if (c == '[') {                                   // CSI: params, intermediates, final 0x40..0x7E
        p++;
        while (*p && !(*p >= 0x40 && *p <= 0x7E)) p++;
        if (*p) p++;
        return (size_t)((const char*)p - s);
    }
    if (c == ']' || c == 'P' || c == 'X' || c == '^' || c == '_') {   // string up to BEL or ST
        p++;
        while (*p) {
            if (*p == 0x07) { p++; break; }
            if (*p == 0x1B && p[1] == '\\') { p += 2; break; }
            p++;
        }
        return (size_t)((const char*)p - s);
    }
    while (*p >= 0x20 && *p <= 0x2F) p++;             // ESC ( B and the like
    if (*p) p++;
    return (size_t)((const char*)p - s);
}

int nui_cli_ansi_str_width(const char* s) {
    int w = 0, len;
    if (!s) return 0;
    while (*s) {
        if (*s == '\033') { s += nui_cli_ansi_seq_len(s); continue; }
        int cw = nui_cli_wcwidth(nui_cli_utf8_decode(s, &len));
        if (cw > 0) w += cw;
        s += len;
    }
    return w;
}

void nui_cli_ansi_strip(NuiCliBuffer* buf, const char* s) {
    if (!s) return;
    while (*s) {
        const char* start = s;
        while (*s && *s != '\033') s++;
        if (s > start) nui_cli_buf_append(buf, start, (size_t)(s - start));
        if (*s) s += nui_cli_ansi_seq_len(s);
    }
}

void nui_cli_ansi_clipboard(NuiCliBuffer* buf, const char* text, size_t len) {
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char* t = (const unsigned char*)text;
    char out[4];
    nui_cli_buf_puts(buf, "\033]52;c;");
    for (size_t i = 0; text && i < len; i += 3) {
        uint32_t v = (uint32_t)t[i] << 16;
        if (i + 1 < len) v |= (uint32_t)t[i + 1] << 8;
        if (i + 2 < len) v |= t[i + 2];
        out[0] = b64[(v >> 18) & 63];
        out[1] = b64[(v >> 12) & 63];
        out[2] = i + 1 < len ? b64[(v >> 6) & 63] : '=';
        out[3] = i + 2 < len ? b64[v & 63] : '=';
        nui_cli_buf_append(buf, out, 4);
    }
    nui_cli_buf_puts(buf, "\033\\");
}

int nui_cli_str_width(const char* utf8) {
    int w = 0, len;
    if (!utf8) return 0;
    while (*utf8) {
        int cw = nui_cli_wcwidth(nui_cli_utf8_decode(utf8, &len));
        if (cw > 0) w += cw;
        utf8 += len;
    }
    return w;
}
