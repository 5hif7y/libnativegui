#ifndef NUI_CLI_H
#define NUI_CLI_H

/* nui_cli: terminal and CLI helpers without screen state (module cli of
 * libnativeui, split out of libnativetui): a growable output buffer, ANSI
 * escape sequences (cursor, SGR colours and attributes, OSC 8 hyperlinks),
 * UTF-8 decoding and terminal character widths, and the terminal size.
 * Stateless: every function works on its arguments only, so it is safe from
 * any thread on distinct buffers. nui_tui (the cell screen and renderer) is
 * built on it; nui_cli does not depend on nui_tui. */

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// SGR attributes (nui_cli_ansi_style; NUI_TUI_ATTR_* are the same bits).
#define NUI_CLI_ATTR_BOLD      (1 << 0)
#define NUI_CLI_ATTR_DIM       (1 << 1)
#define NUI_CLI_ATTR_ITALIC    (1 << 2)
#define NUI_CLI_ATTR_UNDERLINE (1 << 3)
#define NUI_CLI_ATTR_BLINK     (1 << 4)
#define NUI_CLI_ATTR_REVERSE   (1 << 5)

// 24-bit colour (NuiTuiColor is the same type).
typedef struct NuiCliColor {
    uint8_t r, g, b;
} NuiCliColor;

// Growable byte buffer (always NUL-terminated once used). Zero-initialize it;
// free with nui_cli_buf_free.
typedef struct NuiCliBuffer {
    char* data;
    size_t len;
    size_t cap;
} NuiCliBuffer;
void nui_cli_buf_append(NuiCliBuffer* buf, const char* data, size_t len);
void nui_cli_buf_puts(NuiCliBuffer* buf, const char* s);
#if defined(__GNUC__) || defined(__clang__)
#define NUI_CLI_PRINTF_FORMAT(f, a) __attribute__((format(printf, f, a)))
#else
#define NUI_CLI_PRINTF_FORMAT(f, a)
#endif
void nui_cli_buf_printf(NuiCliBuffer* buf, const char* fmt, ...) NUI_CLI_PRINTF_FORMAT(2, 3);
void nui_cli_buf_clear(NuiCliBuffer* buf);   // len = 0, keeps the memory
void nui_cli_buf_free(NuiCliBuffer* buf);

// ANSI escape sequences appended to a buffer, for CLI output without a
// virtual screen (write buf->data yourself) or custom renderers.
void nui_cli_ansi_move(NuiCliBuffer* buf, int x, int y);   // 0-based column, row
void nui_cli_ansi_reset(NuiCliBuffer* buf);                // SGR 0
// Sets the attribute bits (NUI_CLI_ATTR_*), then the 24-bit foreground and
// background (SGR).
void nui_cli_ansi_style(NuiCliBuffer* buf, NuiCliColor fg, NuiCliColor bg, uint8_t attr);
void nui_cli_ansi_fg(NuiCliBuffer* buf, NuiCliColor fg);
void nui_cli_ansi_bg(NuiCliBuffer* buf, NuiCliColor bg);
// OSC 8 hyperlink: url = NULL or "" closes the open one. Terminals without
// support show the text alone.
void nui_cli_ansi_link(NuiCliBuffer* buf, const char* url);
// text as a clickable link (open + text + close).
void nui_cli_ansi_hyperlink(NuiCliBuffer* buf, const char* url, const char* text);

// UTF-8 decoding: the code point at s (U+FFFD for an invalid byte) and its
// length in bytes (0 at the end of the string).
uint32_t nui_cli_utf8_decode(const char* s, int* len);
// Columns a code point takes in a terminal: 0 (combining marks, zero-width
// characters), 1, or 2 (East Asian wide / fullwidth, most emoji); -1 for
// control characters. A compact table in the spirit of Markus Kuhn's
// wcwidth, not a full Unicode database.
int nui_cli_wcwidth(uint32_t cp);
// Columns UTF-8 text takes (control characters count as 0).
int nui_cli_str_width(const char* utf8);

// Escape sequences inside text (what styled CLI output is made of).
// nui_cli_ansi_seq_len: length in bytes of the sequence starting at s
// (s[0] == ESC): CSI (ESC [ ... final byte), OSC / DCS / SOS / PM / APC
// strings (up to BEL or ESC \), ESC + intermediates + final, ESC + one byte;
// an unterminated one runs to the end of the string. 0 if s is not ESC.
size_t nui_cli_ansi_seq_len(const char* s);
// Columns UTF-8 text takes once its escape sequences are left out: the
// printed width of styled text (nui_cli_str_width of the visible part).
int nui_cli_ansi_str_width(const char* s);
// Appends s without its escape sequences.
void nui_cli_ansi_strip(NuiCliBuffer* buf, const char* s);
// OSC 52: asks the terminal to put len bytes of text on the system clipboard
// (sent base64-encoded). Terminals without support, or with it turned off,
// ignore it; there is no answer.
void nui_cli_ansi_clipboard(NuiCliBuffer* buf, const char* text, size_t len);

// Size of the terminal in columns and rows; 0 (and *w, *h untouched) if
// stdout is not a terminal.
int nui_cli_get_terminal_size(int* w, int* h);

#ifdef __cplusplus
}
#endif

#endif // NUI_CLI_H
