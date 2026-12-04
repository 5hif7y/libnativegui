#ifndef NUI_TUI_INTERNAL_H
#define NUI_TUI_INTERNAL_H

#include "../include/nui_tui.h"

// Writes to the output sink (nui_tui_set_output; stdout by default).
void nui__tui_write(const char* data, size_t len);

// Columns of the character in a cell: 0 for the second half of a wide
// character, else 1 or 2.
int nui__tui_cell_width(const NuiTuiCell* cell);

#endif // NUI_TUI_INTERNAL_H
