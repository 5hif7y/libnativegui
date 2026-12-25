#ifndef NUI_TUI_H
#define NUI_TUI_H

/* nui_tui: double-buffered, diff-rendered ANSI terminal UI (module tui of
 * libnativeui, formerly libnativetui): a virtual screen of cells, drawing
 * into it, and a renderer that sends only what changed. Built on nui_cli
 * (output buffer, ANSI sequences, character widths, terminal size), which
 * this header includes; terminal programs read their input with nui_input
 * (formerly libnativeueis), also included here. Not thread-safe: draw,
 * render and init/quit from one thread. */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "nui_cli.h"
#include "nui_input.h"

#ifdef __cplusplus
extern "C" {
#endif

// Cell attributes: the SGR bits of nui_cli (NUI_CLI_ATTR_*).
#define NUI_TUI_ATTR_BOLD      NUI_CLI_ATTR_BOLD
#define NUI_TUI_ATTR_DIM       NUI_CLI_ATTR_DIM
#define NUI_TUI_ATTR_ITALIC    NUI_CLI_ATTR_ITALIC
#define NUI_TUI_ATTR_UNDERLINE NUI_CLI_ATTR_UNDERLINE
#define NUI_TUI_ATTR_BLINK     NUI_CLI_ATTR_BLINK
#define NUI_TUI_ATTR_REVERSE   NUI_CLI_ATTR_REVERSE
// Not SGR bits: the cell uses the terminal's own default foreground /
// background (SGR 39 / 49) instead of its fg / bg, e.g. to keep the user's
// background (transparency included) behind text.
#define NUI_TUI_ATTR_DEFAULT_FG (1 << 6)
#define NUI_TUI_ATTR_DEFAULT_BG (1 << 7)

// 24-bit colour: the nui_cli type, so cells and nui_cli_ansi_* share it.
typedef NuiCliColor NuiTuiColor;

// A single terminal cell. A double-width character (CJK, emoji) takes two
// cells: the character in the first, an empty string (ch[0] == '\0') in the
// second, which the renderer skips.
typedef struct NuiTuiCell {
    char ch[5];         // UTF-8 char, up to 4 bytes + null terminator
    NuiTuiColor fg;
    NuiTuiColor bg;
    uint8_t attr;       // NUI_TUI_ATTR_*
    uint16_t link;      // hyperlink id (nui_tui_draw_link), 0 = none
} NuiTuiCell;

// Virtual Screen
typedef struct NuiTuiScreen {
    int width;
    int height;
    NuiTuiCell* back_buffer;  // The current frame we are drawing
    NuiTuiCell* front_buffer; // The previous frame sent to terminal

    // Internal cursor tracking to avoid redundant ANSI jumps
    int cursor_x;
    int cursor_y;
    NuiTuiColor last_fg;
    NuiTuiColor last_bg;
    uint8_t last_attr;

    // Extensions (libnativegui import): renderer state and hyperlinks.
    int style_known;       // last_* match the terminal
    uint16_t last_link;    // hyperlink open in the terminal (0 = none)
    char** links;          // interned URLs; id = index + 1
    int link_count;
    int link_cap;
    void* frame;           // NuiCliBuffer the frame is built in
} NuiTuiScreen;

// Global Init/Quit: alternate screen, no auto-wrap, hidden cursor (and, on
// Windows, VT processing and the UTF-8 code page; both restored by
// nui_tui_quit).
int nui_tui_init(void);
void nui_tui_quit(void);

// Screen Management
NuiTuiScreen* nui_tui_screen_create(int width, int height);
void nui_tui_screen_destroy(NuiTuiScreen* screen);
void nui_tui_screen_resize(NuiTuiScreen* screen, int width, int height);

// Drawing API (Writes to back_buffer). nui_tui_draw_cell takes the first
// UTF-8 character of ch; a double-width one also takes the cell to its right
// (replaced by a space if there is none). Writing over half of a wide
// character blanks the other half. An empty ch ("", the content of the right
// half of a wide character) right after a wide character leaves it alone, so
// copying a screen's cells one by one keeps wide characters; elsewhere it
// draws a space.
void nui_tui_draw_cell(NuiTuiScreen* screen, int x, int y, const char* ch, NuiTuiColor fg, NuiTuiColor bg, uint8_t attr);
// Draws UTF-8 text from (x, y), advancing by each character's width
// (nui_cli_wcwidth); control characters are drawn as spaces and zero-width
// ones (combining marks) are skipped. Clipped at the right edge.
void nui_tui_draw_string(NuiTuiScreen* screen, int x, int y, const char* str, NuiTuiColor fg, NuiTuiColor bg, uint8_t attr);
// Hyperlinks in the virtual screen: draws text like nui_tui_draw_string, as
// an OSC 8 link to url. URLs are kept (deduplicated) until the screen is
// destroyed.
void nui_tui_draw_link(NuiTuiScreen* screen, int x, int y, const char* text, const char* url, NuiTuiColor fg, NuiTuiColor bg, uint8_t attr);
void nui_tui_clear(NuiTuiScreen* screen, NuiTuiColor bg);
// Clears to spaces in the terminal's default colours (NUI_TUI_ATTR_DEFAULT_FG
// | NUI_TUI_ATTR_DEFAULT_BG).
void nui_tui_clear_default(NuiTuiScreen* screen);
// Styled text, as CLI tools and string-based TUI libraries (lipgloss,
// glamour...) print it: draws UTF-8 text with embedded escape sequences into
// the box (x, y, w, h), clipped to it and to the screen. Understood: SGR
// (0 reset; 1/2/3/4/5/7 and 22/23/24/25/27; colours 30-37, 90-97, 38;5;n,
// 38;2;r;g;b and the background ones; 39/49 back to the default) and OSC 8
// hyperlinks. '\n' starts the next row at x, '\r' goes back to x, '\t'
// advances to the next multiple of 8 columns from x; other escape sequences
// and control characters are skipped. fg, bg, attr are the starting style,
// which SGR 0 / 39 / 49 return to; with NUI_TUI_ATTR_DEFAULT_FG / _BG in
// attr the starting colours are the terminal's own. Returns the rows the text takes (those
// below the box too), e.g. to scroll it.
int nui_tui_draw_ansi(NuiTuiScreen* screen, int x, int y, int w, int h, const char* text, NuiTuiColor fg, NuiTuiColor bg, uint8_t attr);

// Render API (Compares back vs front, generates ANSI to the output, flips
// buffers)
void nui_tui_render(NuiTuiScreen* screen);
void nui_tui_force_redraw(NuiTuiScreen* screen);

// Output sink: everything nui_tui writes to the terminal (nui_tui_init,
// nui_tui_quit, nui_tui_render, nui_tui_force_redraw) goes through it, a
// frame at a time. fn = NULL restores the default, stdout.
typedef void (*NuiTuiOutputFn)(void* user, const char* data, size_t len);
void nui_tui_set_output(NuiTuiOutputFn fn, void* user);

#ifdef __cplusplus
}
#endif

#endif // NUI_TUI_H
