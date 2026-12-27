// nui_tui_draw_ansi: styled text (UTF-8 with SGR colours / attributes and
// OSC 8 links) drawn into the cell grid, so programs that build their views
// as ANSI strings (lipgloss / glamour style) get nui_tui's diff rendering.
// See nui_tui.h.
#include "nui_tui_internal.h"
#include <stdlib.h>
#include <string.h>

// xterm's default 16 colours.
static const NuiTuiColor ansi16[16] = {
    {0, 0, 0},       {205, 0, 0},     {0, 205, 0},     {205, 205, 0},
    {0, 0, 238},     {205, 0, 205},   {0, 205, 205},   {229, 229, 229},
    {127, 127, 127}, {255, 0, 0},     {0, 255, 0},     {255, 255, 0},
    {92, 92, 255},   {255, 0, 255},   {0, 255, 255},   {255, 255, 255},
};

// Colour n of the xterm 256-colour palette.
static NuiTuiColor color256(int n) {
    NuiTuiColor c = {0, 0, 0};
    if (n < 0 || n > 255) return c;
    if (n < 16) return ansi16[n];
    if (n < 232) {
        static const uint8_t level[6] = {0, 95, 135, 175, 215, 255};
        n -= 16;
        c.r = level[n / 36];
        c.g = level[(n / 6) % 6];
        c.b = level[n % 6];
        return c;
    }
    c.r = c.g = c.b = (uint8_t)(8 + 10 * (n - 232));
    return c;
}

typedef struct {
    NuiTuiColor fg, bg;
    uint8_t attr;
    uint16_t link;
} Pen;

// SGR parameters (the text between "ESC [" and "m"). Colons work as
// separators too (38:2::r:g:b is read as 38;2;r;g;b when the colour space id
// is empty or missing).
static void apply_sgr(Pen* pen, const Pen* base, const char* p, const char* end) {
    int v[32], n = 0;
    // sub[i] is 1 when parameter i followed a ':' (a colon sub-parameter of the
    // one before it), 0 when it followed a ';' or opened the list. Keeping the
    // separator lets "4:3" (curly underline, one SGR) be told apart from "4;3"
    // (underline then italic) so colon sub-parameters don't corrupt unrelated
    // attributes (P2T-08).
    int sub[32];
    int prev_colon = 0;
    while (p <= end && n < 32) {
        int x = 0, any = 0;
        while (p < end && *p >= '0' && *p <= '9') { x = x * 10 + (*p - '0'); p++; any = 1; }
        sub[n] = prev_colon;
        v[n++] = any ? x : -1;   // -1: empty parameter
        if (p >= end) break;
        prev_colon = (*p == ':');
        p++;                     // ';' or ':'
    }
    if (n == 0) { v[0] = 0; n = 1; }
    for (int i = 0; i < n; i++) {
        int c = v[i] < 0 ? 0 : v[i];
        if (c == 0) { pen->fg = base->fg; pen->bg = base->bg; pen->attr = base->attr; continue; }
        if ((c >= 30 && c <= 38) || (c >= 90 && c <= 97)) pen->attr &= (uint8_t)~NUI_TUI_ATTR_DEFAULT_FG;
        if ((c >= 40 && c <= 48) || (c >= 100 && c <= 107)) pen->attr &= (uint8_t)~NUI_TUI_ATTR_DEFAULT_BG;
        if (c == 1) pen->attr |= NUI_TUI_ATTR_BOLD;
        else if (c == 2) pen->attr |= NUI_TUI_ATTR_DIM;
        else if (c == 3) pen->attr |= NUI_TUI_ATTR_ITALIC;
        else if (c == 4) {
            // "4:x" (colon sub-parameter) is an underline STYLE: 4:0 off,
            // 4:1 single, 4:3 curly, etc. Apply only the underline attribute
            // and consume the sub-parameters, instead of letting the style
            // digit be read as a separate SGR (P2T-08). Plain "4" (or "4;3")
            // still sets underline, leaving the next parameter alone.
            if (i + 1 < n && sub[i + 1]) {
                if (v[i + 1] == 0) pen->attr &= (uint8_t)~NUI_TUI_ATTR_UNDERLINE;
                else pen->attr |= NUI_TUI_ATTR_UNDERLINE;
                while (i + 1 < n && sub[i + 1]) i++;   // skip the whole colon group
            } else {
                pen->attr |= NUI_TUI_ATTR_UNDERLINE;
            }
        }
        else if (c == 5 || c == 6) pen->attr |= NUI_TUI_ATTR_BLINK;
        else if (c == 7) pen->attr |= NUI_TUI_ATTR_REVERSE;
        else if (c == 22) pen->attr &= (uint8_t)~(NUI_TUI_ATTR_BOLD | NUI_TUI_ATTR_DIM);
        else if (c == 23) pen->attr &= (uint8_t)~NUI_TUI_ATTR_ITALIC;
        else if (c == 24) pen->attr &= (uint8_t)~NUI_TUI_ATTR_UNDERLINE;
        else if (c == 25) pen->attr &= (uint8_t)~NUI_TUI_ATTR_BLINK;
        else if (c == 27) pen->attr &= (uint8_t)~NUI_TUI_ATTR_REVERSE;
        else if (c >= 30 && c <= 37) pen->fg = ansi16[c - 30];
        else if (c >= 40 && c <= 47) pen->bg = ansi16[c - 40];
        else if (c >= 90 && c <= 97) pen->fg = ansi16[c - 90 + 8];
        else if (c >= 100 && c <= 107) pen->bg = ansi16[c - 100 + 8];
        else if (c == 39) { pen->fg = base->fg; pen->attr = (uint8_t)((pen->attr & ~NUI_TUI_ATTR_DEFAULT_FG) | (base->attr & NUI_TUI_ATTR_DEFAULT_FG)); }
        else if (c == 49) { pen->bg = base->bg; pen->attr = (uint8_t)((pen->attr & ~NUI_TUI_ATTR_DEFAULT_BG) | (base->attr & NUI_TUI_ATTR_DEFAULT_BG)); }
        else if (c == 38 || c == 48 || c == 58) {
            // 38/48 set the fg/bg colour; 58 is the underline colour. The
            // underline colour itself stays ignored (per the note below), but
            // its "2;r;g;b" / "5;n" payload must be CONSUMED the same way, or
            // the r/g/b/index digits leak out as standalone SGRs and corrupt
            // bold/colour (e.g. 58;2;255;0;0 or 58;5;4 — P2T-08).
            NuiTuiColor col;
            int ok = 0;
            if (i + 2 < n && v[i + 1] == 5) {
                col = color256(v[i + 2]);
                i += 2;
                ok = 1;
            } else if (i + 1 < n && v[i + 1] == 2) {
                // 38;2;r;g;b, or 38:2:id:r:g:b with an (empty) colour space id
                int j = i + 2;
                if (i + 5 < n && v[i + 2] < 0) j = i + 3;
                if (j + 2 < n) {
                    col.r = (uint8_t)(v[j] < 0 ? 0 : v[j]);
                    col.g = (uint8_t)(v[j + 1] < 0 ? 0 : v[j + 1]);
                    col.b = (uint8_t)(v[j + 2] < 0 ? 0 : v[j + 2]);
                    i = j + 2;
                    ok = 1;
                } else {
                    i = n;
                }
            } else {
                i = n;   // malformed: ignore the rest
            }
            if (ok && c != 58) {
                if (c == 38) pen->fg = col;
                else pen->bg = col;
            }
        }
        // anything else (fonts, overline, 59 default underline colour...) is ignored
    }
}

// OSC 8 ("ESC ] 8 ; params ; url" up to the terminator): opens or closes a link.
static void apply_osc(NuiTuiScreen* screen, Pen* pen, const char* s, size_t len) {
    // s points after "ESC ]", len excludes the terminator
    if (len < 2 || s[0] != '8' || s[1] != ';') return;
    const char* semi = memchr(s + 2, ';', len - 2);
    if (!semi) return;
    size_t ulen = len - (size_t)(semi + 1 - s);
    if (ulen == 0) { pen->link = 0; return; }
    char* url = (char*)malloc(ulen + 1);
    if (!url) return;
    memcpy(url, semi + 1, ulen);
    url[ulen] = '\0';
    pen->link = nui__tui_intern_link(screen, url);
    free(url);
}

int nui_tui_draw_ansi(NuiTuiScreen* screen, int x, int y, int w, int h, const char* text, NuiTuiColor fg, NuiTuiColor bg, uint8_t attr) {
    if (!text) return 0;
    Pen base = {fg, bg, attr, 0}, pen = base;
    // The visible box: the given one clipped to the screen.
    int x0 = x, x1 = x + w, y1 = y + h;
    if (screen) {
        if (x0 < 0) x0 = 0;
        if (x1 > screen->width) x1 = screen->width;
        if (y1 > screen->height) y1 = screen->height;
    }
    int cx = x, row = 0;
    const char* p = text;
    while (*p) {
        unsigned char c = (unsigned char)*p;
        if (c == '\033') {
            size_t n = nui_cli_ansi_seq_len(p);
            if (p[1] == '[' && n >= 3 && p[n - 1] == 'm') {
                // SGR only when there are no private / intermediate bytes
                const char* q = p + 2;
                while (q < p + n - 1 && ((*q >= '0' && *q <= '9') || *q == ';' || *q == ':')) q++;
                if (q == p + n - 1) apply_sgr(&pen, &base, p + 2, p + n - 1);
            } else if (p[1] == ']' && screen) {
                size_t body = n - 2;
                if (body > 0 && p[n - 1] == '\a') body -= 1;
                else if (body > 1 && p[n - 1] == '\\' && p[n - 2] == '\033') body -= 2;
                apply_osc(screen, &pen, p + 2, body);
            }
            p += n;
            continue;
        }
        if (c == '\n') { row++; cx = x; p++; continue; }
        if (c == '\r') { cx = x; p++; continue; }
        if (c == '\t') {
            int next = x + ((cx - x) / 8 + 1) * 8;
            int yy = y + row;
            if (screen && yy >= y && yy < y1)
                for (; cx < next; cx++)
                    if (cx >= x0 && cx < x1) nui__tui_put_cell(screen, cx, yy, " ", 1, 1, pen.fg, pen.bg, pen.attr, pen.link);
            cx = next;
            p++;
            continue;
        }
        int len;
        uint32_t cp = nui_cli_utf8_decode(p, &len);
        if (len <= 0) break;
        int cw = nui_cli_wcwidth(cp);
        if (cw <= 0) { p += len; continue; }   // control or zero-width: skipped
        int yy = y + row;
        if (screen && yy >= 0 && yy >= y && yy < y1) {
            char ch[5] = {0};
            int clen;
            int fw = nui__tui_first_char(p, ch, &clen);
            if (cx >= x0 && cx + fw <= x1) {
                nui__tui_put_cell(screen, cx, yy, ch, clen, fw, pen.fg, pen.bg, pen.attr, pen.link);
            } else if (cx < x1 && cx + fw > x0) {
                // a wide character cut by an edge of the box
                int px = cx < x0 ? x0 : cx;
                nui__tui_put_cell(screen, px, yy, " ", 1, 1, pen.fg, pen.bg, pen.attr, pen.link);
            }
        }
        cx += cw;
        p += len;
    }
    // A trailing newline does not start another row.
    size_t tl = strlen(text);
    return row + ((tl > 0 && text[tl - 1] == '\n') ? 0 : 1);
}
