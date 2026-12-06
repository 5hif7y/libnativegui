#ifndef NUI_TUI_INTERNAL_H
#define NUI_TUI_INTERNAL_H

#include "../include/nui_tui.h"

// Writes to the output sink (nui_tui_set_output; stdout by default).
void nui__tui_write(const char* data, size_t len);

// Columns of the character in a cell: 0 for the second half of a wide
// character, else 1 or 2.
int nui__tui_cell_width(const NuiTuiCell* cell);

// Shared by the drawing calls (nui_tui_screen.c, nui_tui_ansi.c):
// nui__tui_put_cell writes one character (len bytes, width columns) at x, y
// keeping wide characters whole; nui__tui_first_char copies the first UTF-8
// character of s and returns its width (control characters -> a space,
// invalid bytes -> U+FFFD); nui__tui_intern_link returns the id of url
// (0 = none).
void nui__tui_put_cell(NuiTuiScreen* screen, int x, int y, const char* ch, int len, int width, NuiTuiColor fg, NuiTuiColor bg, uint8_t attr, uint16_t link);
int nui__tui_first_char(const char* s, char out[5], int* len);
uint16_t nui__tui_intern_link(NuiTuiScreen* screen, const char* url);

#endif // NUI_TUI_INTERNAL_H
