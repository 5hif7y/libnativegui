#include "../include/nativetui.h"
#include <stdio.h>
#include <string.h>

static bool colors_equal(NT_Color a, NT_Color b) {
    return (a.r == b.r && a.g == b.g && a.b == b.b);
}

static bool cells_equal(const NT_Cell* a, const NT_Cell* b) {
    if (a->style != b->style) return false;
    if (!colors_equal(a->fg, b->fg)) return false;
    if (!colors_equal(a->bg, b->bg)) return false;
    if (strncmp(a->ch, b->ch, sizeof(a->ch)) != 0) return false;
    return true;
}

// ANSI emit helpers
static void emit_move_cursor(NT_VirtualScreen* screen, int x, int y) {
    if (screen->cursor_x != x || screen->cursor_y != y) {
        printf("\033[%d;%dH", y + 1, x + 1);
        screen->cursor_x = x;
        screen->cursor_y = y;
    }
}

static void emit_style(NT_VirtualScreen* screen, NT_Color fg, NT_Color bg, uint8_t style) {
    bool fg_changed = !colors_equal(screen->last_fg, fg) || screen->cursor_x == -1;
    bool bg_changed = !colors_equal(screen->last_bg, bg) || screen->cursor_x == -1;
    bool style_changed = (screen->last_style != style) || screen->cursor_x == -1;
    
    if (!fg_changed && !bg_changed && !style_changed) return;
    
    // Only reset if we need to turn OFF a style bit
    if (style_changed && ((screen->last_style & ~style) != 0)) {
        printf("\033[0m");
        screen->last_fg = (NT_Color){255,255,255};
        screen->last_bg = (NT_Color){0,0,0};
        screen->last_style = 0;
        fg_changed = true;
        bg_changed = true;
        style_changed = true;
    }
    
    if (style_changed) {
        if (style & NT_STYLE_BOLD) printf("\033[1m");
        if (style & NT_STYLE_DIM) printf("\033[2m");
        if (style & NT_STYLE_ITALIC) printf("\033[3m");
        if (style & NT_STYLE_UNDERLINE) printf("\033[4m");
        if (style & NT_STYLE_BLINK) printf("\033[5m");
        if (style & NT_STYLE_REVERSE) printf("\033[7m");
    }
    
    if (fg_changed) printf("\033[38;2;%d;%d;%dm", fg.r, fg.g, fg.b);
    if (bg_changed) printf("\033[48;2;%d;%d;%dm", bg.r, bg.g, bg.b);
    
    screen->last_fg = fg;
    screen->last_bg = bg;
    screen->last_style = style;
}

void nt_render(NT_VirtualScreen* screen) {
    if (!screen) return;
    
    // Begin synchronized update (prevents tearing in modern terminals)
    fputs("\033[?2026h", stdout);
    
    int w = screen->width;
    int h = screen->height;
    
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int idx = y * w + x;
            NT_Cell* back = &screen->back_buffer[idx];
            NT_Cell* front = &screen->front_buffer[idx];
            
            if (!cells_equal(front, back)) {
                if (x == w - 1 && y == h - 1) {
                    // Skip drawing the absolute bottom-right character to prevent terminal scrolling
                    *front = *back;
                    continue;
                }
                
                // Cell is dirty
                emit_move_cursor(screen, x, y);
                emit_style(screen, back->fg, back->bg, back->style);
                
                fputs(back->ch, stdout);
                
                // Cursor implicitly moved right
                screen->cursor_x++;
                
                // If it's a multi-byte character, it might be double-width (like emoji).
                // We invalidate the cursor so the next cell forces an explicit ANSI reposition.
                if ((unsigned char)back->ch[0] >= 0x80) {
                    screen->cursor_x = -1;
                }
                
                // Commit to front buffer
                *front = *back;
            }
        }
    }
    
    // End synchronized update
    fputs("\033[?2026l", stdout);
    fflush(stdout);
}

void nt_force_redraw(NT_VirtualScreen* screen) {
    if (!screen) return;
    for (int i = 0; i < screen->width * screen->height; i++) {
        screen->front_buffer[i].ch[0] = '\0';
    }
    printf("\033[2J\033[H");
    screen->cursor_x = -1;
    screen->cursor_y = -1;
    screen->last_style = 0;
    screen->last_fg = (NT_Color){255,255,255};
    screen->last_bg = (NT_Color){0,0,0};
    fflush(stdout);
}
