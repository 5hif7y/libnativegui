#ifndef LIBNATIVETUI_H
#define LIBNATIVETUI_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "nui_input.h"

#ifdef __cplusplus
extern "C" {
#endif

// Styling flags
#define NT_STYLE_BOLD      (1 << 0)
#define NT_STYLE_DIM       (1 << 1)
#define NT_STYLE_ITALIC    (1 << 2)
#define NT_STYLE_UNDERLINE (1 << 3)
#define NT_STYLE_BLINK     (1 << 4)
#define NT_STYLE_REVERSE   (1 << 5)

typedef struct {
    uint8_t r, g, b;
} NT_Color;

// A single terminal cell. A double-width character (CJK, emoji) takes two
// cells: the character in the first, an empty string (ch[0] == '\0') in the
// second, which the renderer skips.
typedef struct {
    char ch[5];         // UTF-8 char, up to 4 bytes + null terminator
    NT_Color fg;
    NT_Color bg;
    uint8_t style;
    uint16_t link;      // hyperlink id (nt_draw_link), 0 = none
} NT_Cell;

// Virtual Screen
typedef struct {
    int width;
    int height;
    NT_Cell* back_buffer;  // The current frame we are drawing
    NT_Cell* front_buffer; // The previous frame sent to terminal

    // Internal cursor tracking to avoid redundant ANSI jumps
    int cursor_x;
    int cursor_y;
    NT_Color last_fg;
    NT_Color last_bg;
    uint8_t last_style;

    // Extensions (libnativegui import): renderer state and hyperlinks.
    int style_known;       // last_* match the terminal
    uint16_t last_link;    // hyperlink open in the terminal (0 = none)
    char** links;          // interned URLs; id = index + 1
    int link_count;
    int link_cap;
    void* frame;           // NT_Buffer the frame is built in
} NT_VirtualScreen;

// Global Init/Quit: alternate screen, no auto-wrap, hidden cursor (and, on
// Windows, VT processing and the UTF-8 code page; both restored by nt_quit).
int nt_init(void);
void nt_quit(void);

// Screen Management
NT_VirtualScreen* nt_screen_create(int width, int height);
void nt_screen_destroy(NT_VirtualScreen* screen);
void nt_screen_resize(NT_VirtualScreen* screen, int width, int height);

// Drawing API (Writes to back_buffer). nt_draw_cell takes the first UTF-8
// character of ch; a double-width one also takes the cell to its right
// (replaced by a space if there is none). Writing over half of a wide
// character blanks the other half.
void nt_draw_cell(NT_VirtualScreen* screen, int x, int y, const char* ch, NT_Color fg, NT_Color bg, uint8_t style);
// Draws UTF-8 text from (x, y), advancing by each character's width
// (nt_wcwidth); control characters are drawn as spaces and zero-width
// ones (combining marks) are skipped. Clipped at the right edge.
void nt_draw_string(NT_VirtualScreen* screen, int x, int y, const char* str, NT_Color fg, NT_Color bg, uint8_t style);
void nt_clear(NT_VirtualScreen* screen, NT_Color bg);

// Render API (Compares back vs front, generates ANSI to the output, flips buffers)
void nt_render(NT_VirtualScreen* screen);
void nt_force_redraw(NT_VirtualScreen* screen);

/* ------------------------------------------------------------------------
 * Extensions (libnativegui import): output sink, CLI/ANSI helpers,
 * character widths, hyperlinks, terminal size.
 * ---------------------------------------------------------------------- */

// Output sink: everything libnativetui writes to the terminal (nt_init,
// nt_quit, nt_render, nt_force_redraw) goes through it, a frame at a time.
// fn = NULL restores the default, stdout.
typedef void (*NT_OutputFn)(void* user, const char* data, size_t len);
void nt_set_output(NT_OutputFn fn, void* user);

// Growable byte buffer (always NUL-terminated once used). Zero-initialize it;
// free with nt_buf_free.
typedef struct {
    char* data;
    size_t len;
    size_t cap;
} NT_Buffer;
void nt_buf_append(NT_Buffer* buf, const char* data, size_t len);
void nt_buf_puts(NT_Buffer* buf, const char* s);
void nt_buf_printf(NT_Buffer* buf, const char* fmt, ...);
void nt_buf_clear(NT_Buffer* buf);   // len = 0, keeps the memory
void nt_buf_free(NT_Buffer* buf);

// ANSI escape sequences appended to a buffer, for CLI output without a
// virtual screen (write buf->data yourself) or custom renderers.
void nt_ansi_move(NT_Buffer* buf, int x, int y);   // 0-based column, row
void nt_ansi_reset(NT_Buffer* buf);                // SGR 0
// Sets the style bits, then the 24-bit foreground and background (SGR).
void nt_ansi_style(NT_Buffer* buf, NT_Color fg, NT_Color bg, uint8_t style);
void nt_ansi_fg(NT_Buffer* buf, NT_Color fg);
void nt_ansi_bg(NT_Buffer* buf, NT_Color bg);
// OSC 8 hyperlink: url = NULL or "" closes the open one. Terminals without
// support show the text alone.
void nt_ansi_link(NT_Buffer* buf, const char* url);
// text as a clickable link (open + text + close).
void nt_ansi_hyperlink(NT_Buffer* buf, const char* url, const char* text);

// UTF-8 decoding: the code point at s (U+FFFD for an invalid byte) and its
// length in bytes (0 at the end of the string).
uint32_t nt_utf8_decode(const char* s, int* len);
// Columns a code point takes in a terminal: 0 (combining marks, zero-width
// characters), 1, or 2 (East Asian wide / fullwidth, most emoji); -1 for
// control characters. A compact table in the spirit of Markus Kuhn's
// wcwidth, not a full Unicode database.
int nt_wcwidth(uint32_t cp);
// Columns UTF-8 text takes (control characters count as 0).
int nt_str_width(const char* utf8);

// Hyperlinks in the virtual screen: draws text like nt_draw_string, as an
// OSC 8 link to url. URLs are kept (deduplicated) until the screen is
// destroyed.
void nt_draw_link(NT_VirtualScreen* screen, int x, int y, const char* text, const char* url, NT_Color fg, NT_Color bg, uint8_t style);

// Size of the terminal in columns and rows; 0 (and *w, *h untouched) if
// stdout is not a terminal.
int nt_get_terminal_size(int* w, int* h);

#ifdef __cplusplus
}
#endif

#endif // LIBNATIVETUI_H
