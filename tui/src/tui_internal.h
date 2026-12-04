#ifndef LIBNATIVETUI_INTERNAL_H
#define LIBNATIVETUI_INTERNAL_H

#include "../include/nativetui.h"

// Writes to the output sink (nt_set_output; stdout by default).
void nt__write(const char* data, size_t len);

// Columns of the character in a cell: 0 for the second half of a wide
// character, else 1 or 2.
int nt__cell_width(const NT_Cell* cell);

#endif // LIBNATIVETUI_INTERNAL_H
