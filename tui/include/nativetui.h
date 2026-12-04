#ifndef LIBNATIVETUI_H
#define LIBNATIVETUI_H

#include <stdint.h>
#include <stdbool.h>
#include "ueis.h"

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

// A single terminal cell
typedef struct {
    char ch[5];         // UTF-8 char, up to 4 bytes + null terminator
    NT_Color fg;
    NT_Color bg;
    uint8_t style;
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
} NT_VirtualScreen;

// Global Init/Quit
int nt_init(void);
void nt_quit(void);

// Screen Management
NT_VirtualScreen* nt_screen_create(int width, int height);
void nt_screen_destroy(NT_VirtualScreen* screen);
void nt_screen_resize(NT_VirtualScreen* screen, int width, int height);

// Drawing API (Writes to back_buffer)
void nt_draw_cell(NT_VirtualScreen* screen, int x, int y, const char* ch, NT_Color fg, NT_Color bg, uint8_t style);
void nt_draw_string(NT_VirtualScreen* screen, int x, int y, const char* str, NT_Color fg, NT_Color bg, uint8_t style);
void nt_clear(NT_VirtualScreen* screen, NT_Color bg);

// Render API (Compares back vs front, generates ANSI to stdout, flips buffers)
void nt_render(NT_VirtualScreen* screen);
void nt_force_redraw(NT_VirtualScreen* screen);

#ifdef __cplusplus
}
#endif

#endif // LIBNATIVETUI_H
