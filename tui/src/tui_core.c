#include "../include/nativetui.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include <signal.h>
#include <stdbool.h>

#ifdef _WIN32
static UINT orig_cp = 0;
#endif

int nt_init(void) {
    // Platform-specific terminal initialization (raw mode, hide cursor)
#ifdef _WIN32
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD dwMode = 0;
    GetConsoleMode(hOut, &dwMode);
    dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    SetConsoleMode(hOut, dwMode);
    
    orig_cp = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);
#endif
    
    atexit(nt_quit);
    
    // Set a massive 1MB full buffer for stdout to prevent mid-frame flushing
    static char stdout_buffer[1024 * 1024];
    setvbuf(stdout, stdout_buffer, _IOFBF, sizeof(stdout_buffer));
    
    printf("\033[?1049h"); // Enter Alternate Screen Buffer
    printf("\033[?7l");    // Disable auto-wrap to prevent scrolling when drawing bottom-right character
    printf("\033[2J\033[H"); // Clear screen and home cursor
    printf("\033[?25l"); // Hide cursor
    fflush(stdout);
    return 1;
}

static bool nt_is_quit = false;

void nt_quit(void) {
    if (nt_is_quit) return;
    nt_is_quit = true;
    
    printf("\033[0m"); // Reset all colors/styles
    printf("\033[?25h"); // Show cursor
    printf("\033[?7h");    // Re-enable auto-wrap
    printf("\033[?1049l"); // Leave Alternate Screen Buffer
    fflush(stdout);
#ifdef _WIN32
    if (orig_cp != 0) {
        SetConsoleOutputCP(orig_cp);
    }
#endif
}

static void fill_cell(NT_Cell* cell, char c, NT_Color bg) {
    cell->ch[0] = c;
    cell->ch[1] = '\0';
    cell->fg = (NT_Color){255, 255, 255};
    cell->bg = bg;
    cell->style = 0;
}

NT_VirtualScreen* nt_screen_create(int width, int height) {
    NT_VirtualScreen* screen = (NT_VirtualScreen*)malloc(sizeof(NT_VirtualScreen));
    if (!screen) return NULL;
    
    screen->width = width;
    screen->height = height;
    screen->back_buffer = (NT_Cell*)malloc(width * height * sizeof(NT_Cell));
    screen->front_buffer = (NT_Cell*)malloc(width * height * sizeof(NT_Cell));
    
    screen->cursor_x = -1;
    screen->cursor_y = -1;
    screen->last_fg = (NT_Color){255, 255, 255};
    screen->last_bg = (NT_Color){0, 0, 0};
    screen->last_style = 0;
    
    for (int i = 0; i < width * height; i++) {
        fill_cell(&screen->back_buffer[i], ' ', (NT_Color){0,0,0});
        fill_cell(&screen->front_buffer[i], '\0', (NT_Color){0,0,0}); // Force full redraw on first render
    }
    
    return screen;
}

void nt_screen_destroy(NT_VirtualScreen* screen) {
    if (!screen) return;
    free(screen->back_buffer);
    free(screen->front_buffer);
    free(screen);
}

void nt_screen_resize(NT_VirtualScreen* screen, int width, int height) {
    if (!screen || (screen->width == width && screen->height == height)) return;
    
    NT_Cell* new_back = (NT_Cell*)malloc(width * height * sizeof(NT_Cell));
    NT_Cell* new_front = (NT_Cell*)malloc(width * height * sizeof(NT_Cell));
    
    for (int i = 0; i < width * height; i++) {
        fill_cell(&new_back[i], ' ', (NT_Color){0,0,0});
        fill_cell(&new_front[i], '\0', (NT_Color){0,0,0});
    }
    
    // We could copy old buffer content here if desired, 
    // but usually TUIs trigger a full redraw from the application on resize.
    
    free(screen->back_buffer);
    free(screen->front_buffer);
    
    screen->back_buffer = new_back;
    screen->front_buffer = new_front;
    screen->width = width;
    screen->height = height;
    
    // Invalidate state to force full ANSI redraw
    screen->cursor_x = -1; 
    screen->cursor_y = -1;
}

void nt_draw_cell(NT_VirtualScreen* screen, int x, int y, const char* ch, NT_Color fg, NT_Color bg, uint8_t style) {
    if (!screen || x < 0 || x >= screen->width || y < 0 || y >= screen->height) return;
    
    int idx = y * screen->width + x;
    NT_Cell* cell = &screen->back_buffer[idx];
    
    strncpy(cell->ch, ch, 4);
    cell->ch[4] = '\0';
    cell->fg = fg;
    cell->bg = bg;
    cell->style = style;
}

void nt_draw_string(NT_VirtualScreen* screen, int x, int y, const char* str, NT_Color fg, NT_Color bg, uint8_t style) {
    if (!screen || y < 0 || y >= screen->height) return;
    
    int cx = x;
    const unsigned char* p = (const unsigned char*)str;
    while (*p && cx < screen->width) {
        int char_len = 1;
        if ((*p & 0xE0) == 0xC0) char_len = 2;
        else if ((*p & 0xF0) == 0xE0) char_len = 3;
        else if ((*p & 0xF8) == 0xF0) char_len = 4;

        if (cx >= 0) {
            char ch[5] = {0};
            for (int i = 0; i < char_len && *(p + i); i++) {
                ch[i] = (char)*(p + i);
            }
            if (char_len == 1 && (ch[0] < 32 || ch[0] == 127)) {
                ch[0] = ' '; // Strip control characters to prevent terminal cursor desync
            }
            nt_draw_cell(screen, cx, y, ch, fg, bg, style);
        }
        cx++;
        p += char_len;
    }
}

void nt_clear(NT_VirtualScreen* screen, NT_Color bg) {
    if (!screen) return;
    for (int i = 0; i < screen->width * screen->height; i++) {
        fill_cell(&screen->back_buffer[i], ' ', bg);
    }
}
