#include "nui_tui_internal.h"
#include <stdio.h>
#include <string.h>

static bool colors_equal(NuiTuiColor a, NuiTuiColor b) {
    return (a.r == b.r && a.g == b.g && a.b == b.b);
}

static bool cells_equal(const NuiTuiCell* a, const NuiTuiCell* b) {
    if (a->attr != b->attr) return false;
    if (a->link != b->link) return false;
    if (!colors_equal(a->fg, b->fg)) return false;
    if (!colors_equal(a->bg, b->bg)) return false;
    if (strncmp(a->ch, b->ch, sizeof(a->ch)) != 0) return false;
    return true;
}

// ANSI emit helpers (into the frame buffer)
static void emit_move_cursor(NuiTuiScreen* screen, NuiCliBuffer* out, int x, int y) {
    if (screen->cursor_x != x || screen->cursor_y != y) {
        nui_cli_ansi_move(out, x, y);
        screen->cursor_x = x;
        screen->cursor_y = y;
    }
}

#define SGR_BITS ((uint8_t)~(NUI_TUI_ATTR_DEFAULT_FG | NUI_TUI_ATTR_DEFAULT_BG))

static void emit_style(NuiTuiScreen* screen, NuiCliBuffer* out, NuiTuiColor fg, NuiTuiColor bg, uint8_t attr) {
    uint8_t flip = (uint8_t)(screen->last_attr ^ attr);
    bool fg_changed = (attr & NUI_TUI_ATTR_DEFAULT_FG) ? (flip & NUI_TUI_ATTR_DEFAULT_FG) != 0 : (!colors_equal(screen->last_fg, fg) || (flip & NUI_TUI_ATTR_DEFAULT_FG));
    bool bg_changed = (attr & NUI_TUI_ATTR_DEFAULT_BG) ? (flip & NUI_TUI_ATTR_DEFAULT_BG) != 0 : (!colors_equal(screen->last_bg, bg) || (flip & NUI_TUI_ATTR_DEFAULT_BG));
    bool style_changed = (flip & SGR_BITS) != 0 || !screen->style_known;
    if (!screen->style_known) fg_changed = bg_changed = true;

    if (!fg_changed && !bg_changed && !style_changed) return;

    // Only reset if we need to turn OFF an attribute bit
    if (style_changed && ((screen->last_attr & ~attr & SGR_BITS) != 0 || !screen->style_known)) {
        nui_cli_ansi_reset(out);
        screen->last_attr = 0;
        fg_changed = true;
        bg_changed = true;
    }

    if (style_changed) {
        uint8_t add = attr & ~screen->last_attr & SGR_BITS;
        if (add & NUI_TUI_ATTR_BOLD) nui_cli_buf_puts(out, "\033[1m");
        if (add & NUI_TUI_ATTR_DIM) nui_cli_buf_puts(out, "\033[2m");
        if (add & NUI_TUI_ATTR_ITALIC) nui_cli_buf_puts(out, "\033[3m");
        if (add & NUI_TUI_ATTR_UNDERLINE) nui_cli_buf_puts(out, "\033[4m");
        if (add & NUI_TUI_ATTR_BLINK) nui_cli_buf_puts(out, "\033[5m");
        if (add & NUI_TUI_ATTR_REVERSE) nui_cli_buf_puts(out, "\033[7m");
    }

    if (fg_changed) {
        if (attr & NUI_TUI_ATTR_DEFAULT_FG) nui_cli_buf_puts(out, "\033[39m");
        else nui_cli_ansi_fg(out, fg);
    }
    if (bg_changed) {
        if (attr & NUI_TUI_ATTR_DEFAULT_BG) nui_cli_buf_puts(out, "\033[49m");
        else nui_cli_ansi_bg(out, bg);
    }

    screen->last_fg = fg;
    screen->last_bg = bg;
    screen->last_attr = attr;
    screen->style_known = 1;
}

static void emit_link(NuiTuiScreen* screen, NuiCliBuffer* out, uint16_t link) {
    if (link == screen->last_link) return;
    const char* url = (link && link <= screen->link_count) ? screen->links[link - 1] : NULL;
    nui_cli_ansi_link(out, url);
    screen->last_link = url ? link : 0;
}

void nui_tui_render(NuiTuiScreen* screen) {
    if (!screen || !screen->frame) return;
    NuiCliBuffer* out = (NuiCliBuffer*)screen->frame;
    nui_cli_buf_clear(out);

    // Begin synchronized update (prevents tearing in modern terminals)
    nui_cli_buf_puts(out, "\033[?2026h");

    int w = screen->width;
    int h = screen->height;

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int idx = y * w + x;
            NuiTuiCell* back = &screen->back_buffer[idx];
            NuiTuiCell* front = &screen->front_buffer[idx];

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
                emit_style(screen, out, back->fg, back->bg, back->attr);

                nui_cli_buf_puts(out, back->ch);

                // Cursor implicitly moved right
                screen->cursor_x += nui__tui_cell_width(back);

                // Terminals may disagree on the width of non-ASCII characters
                // (emoji, ambiguous width): reposition explicitly after them.
                if ((unsigned char)back->ch[0] >= 0x80) {
                    screen->cursor_x = -1;
                }

                // Commit to front buffer
                *front = *back;
                if (nui__tui_cell_width(back) == 2 && x + 1 < w) {
                    // The right half is on screen now too.
                    front[1] = back[1];
                    x++;
                }
            }
        }
    }
    emit_link(screen, out, 0);

    // End synchronized update
    nui_cli_buf_puts(out, "\033[?2026l");
    nui__tui_write(out->data, out->len);
}

void nui_tui_force_redraw(NuiTuiScreen* screen) {
    if (!screen) return;
    for (int i = 0; i < screen->width * screen->height; i++) {
        screen->front_buffer[i].ch[0] = '\0';
        screen->front_buffer[i].link = 0xFFFF;
    }
    static const char clear[] = "\033[2J\033[H";
    nui__tui_write(clear, sizeof(clear) - 1);
    screen->cursor_x = -1;
    screen->cursor_y = -1;
    screen->style_known = 0;
    screen->last_attr = 0;
    screen->last_fg = (NuiTuiColor){255,255,255};
    screen->last_bg = (NuiTuiColor){0,0,0};
}
