#include "nui_tui_internal.h"
#include <stdio.h>
#include <string.h>

static bool colors_equal(NT_Color a, NT_Color b) {
    return (a.r == b.r && a.g == b.g && a.b == b.b);
}

static bool cells_equal(const NT_Cell* a, const NT_Cell* b) {
    if (a->style != b->style) return false;
    if (a->link != b->link) return false;
    if (!colors_equal(a->fg, b->fg)) return false;
    if (!colors_equal(a->bg, b->bg)) return false;
    if (strncmp(a->ch, b->ch, sizeof(a->ch)) != 0) return false;
    return true;
}

// ANSI emit helpers (into the frame buffer)
static void emit_move_cursor(NT_VirtualScreen* screen, NT_Buffer* out, int x, int y) {
    if (screen->cursor_x != x || screen->cursor_y != y) {
        nt_ansi_move(out, x, y);
        screen->cursor_x = x;
        screen->cursor_y = y;
    }
}

static void emit_style(NT_VirtualScreen* screen, NT_Buffer* out, NT_Color fg, NT_Color bg, uint8_t style) {
    bool fg_changed = !colors_equal(screen->last_fg, fg) || !screen->style_known;
    bool bg_changed = !colors_equal(screen->last_bg, bg) || !screen->style_known;
    bool style_changed = (screen->last_style != style) || !screen->style_known;

    if (!fg_changed && !bg_changed && !style_changed) return;

    // Only reset if we need to turn OFF a style bit
    if (style_changed && ((screen->last_style & ~style) != 0 || !screen->style_known)) {
        nt_ansi_reset(out);
        screen->last_style = 0;
        fg_changed = true;
        bg_changed = true;
    }

    if (style_changed) {
        uint8_t add = style & ~screen->last_style;
        if (add & NT_STYLE_BOLD) nt_buf_puts(out, "\033[1m");
        if (add & NT_STYLE_DIM) nt_buf_puts(out, "\033[2m");
        if (add & NT_STYLE_ITALIC) nt_buf_puts(out, "\033[3m");
        if (add & NT_STYLE_UNDERLINE) nt_buf_puts(out, "\033[4m");
        if (add & NT_STYLE_BLINK) nt_buf_puts(out, "\033[5m");
        if (add & NT_STYLE_REVERSE) nt_buf_puts(out, "\033[7m");
    }

    if (fg_changed) nt_ansi_fg(out, fg);
    if (bg_changed) nt_ansi_bg(out, bg);

    screen->last_fg = fg;
    screen->last_bg = bg;
    screen->last_style = style;
    screen->style_known = 1;
}

static void emit_link(NT_VirtualScreen* screen, NT_Buffer* out, uint16_t link) {
    if (link == screen->last_link) return;
    const char* url = (link && link <= screen->link_count) ? screen->links[link - 1] : NULL;
    nt_ansi_link(out, url);
    screen->last_link = url ? link : 0;
}

void nt_render(NT_VirtualScreen* screen) {
    if (!screen || !screen->frame) return;
    NT_Buffer* out = (NT_Buffer*)screen->frame;
    nt_buf_clear(out);

    // Begin synchronized update (prevents tearing in modern terminals)
    nt_buf_puts(out, "\033[?2026h");

    int w = screen->width;
    int h = screen->height;

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int idx = y * w + x;
            NT_Cell* back = &screen->back_buffer[idx];
            NT_Cell* front = &screen->front_buffer[idx];

            if (!cells_equal(front, back)) {
                if ((x == w - 1 && y == h - 1) || !back->ch[0]) {
                    // Skip drawing the absolute bottom-right character to
                    // prevent terminal scrolling; the right half of a wide
                    // character is drawn with its left half.
                    *front = *back;
                    continue;
                }

                // Cell is dirty
                emit_move_cursor(screen, out, x, y);
                emit_link(screen, out, back->link);
                emit_style(screen, out, back->fg, back->bg, back->style);

                nt_buf_puts(out, back->ch);

                // Cursor implicitly moved right
                screen->cursor_x += nt__cell_width(back);

                // Terminals may disagree on the width of non-ASCII characters
                // (emoji, ambiguous width): reposition explicitly after them.
                if ((unsigned char)back->ch[0] >= 0x80) {
                    screen->cursor_x = -1;
                }

                // Commit to front buffer
                *front = *back;
                if (nt__cell_width(back) == 2 && x + 1 < w) {
                    // The right half is on screen now too.
                    front[1] = back[1];
                    x++;
                }
            }
        }
    }
    emit_link(screen, out, 0);

    // End synchronized update
    nt_buf_puts(out, "\033[?2026l");
    nt__write(out->data, out->len);
}

void nt_force_redraw(NT_VirtualScreen* screen) {
    if (!screen) return;
    for (int i = 0; i < screen->width * screen->height; i++) {
        screen->front_buffer[i].ch[0] = '\0';
        screen->front_buffer[i].link = 0xFFFF;
    }
    static const char clear[] = "\033[2J\033[H";
    nt__write(clear, sizeof(clear) - 1);
    screen->cursor_x = -1;
    screen->cursor_y = -1;
    screen->style_known = 0;
    screen->last_style = 0;
    screen->last_fg = (NT_Color){255,255,255};
    screen->last_bg = (NT_Color){0,0,0};
}
