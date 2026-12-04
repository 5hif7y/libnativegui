#include "nui_tui.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#ifdef _WIN32
#include <windows.h>
#endif

typedef enum { MODE_NORMAL, MODE_INSERT } VimMode;

#define MAX_LINES 1000
#define MAX_LINE_LEN 256

char text[MAX_LINES][MAX_LINE_LEN];
int num_lines = 1;
int cx = 0, cy = 0;
VimMode mode = MODE_NORMAL;

void init_text(void) {
    strcpy(text[0], "Welcome to the Neovim-like prototype!");
    strcpy(text[1], "Built on top of nui_tui & nui_input.");
    strcpy(text[2], "");
    strcpy(text[3], "Press 'i' to enter INSERT mode.");
    strcpy(text[4], "Press 'ESC' to return to NORMAL mode.");
    strcpy(text[5], "Press 'q' in NORMAL mode to quit.");
    num_lines = 6;
}

// Basic insert string
void insert_string(const char* s) {
    int slen = (int)strlen(s);
    int len = (int)strlen(text[cy]);
    if (len + slen < MAX_LINE_LEN - 1 && cx <= len) {
        memmove(&text[cy][cx + slen], &text[cy][cx], len - cx + 1);
        memcpy(&text[cy][cx], s, slen);
        cx += slen;
    }
}

// Basic backspace
void backspace(void) {
    if (cx > 0) {
        int len = (int)strlen(text[cy]);
        memmove(&text[cy][cx - 1], &text[cy][cx], len - cx + 1);
        cx--;
    } else if (cy > 0) {
        int old_len = (int)strlen(text[cy-1]);
        if (old_len + (int)strlen(text[cy]) < MAX_LINE_LEN - 1) {
            strcat(text[cy-1], text[cy]);
            // Shift lines up
            for (int i = cy; i < num_lines - 1; i++) {
                strcpy(text[i], text[i+1]);
            }
            num_lines--;
            cy--;
            cx = old_len;
        }
    }
}

void enter(void) {
    if (num_lines < MAX_LINES) {
        // Shift lines down
        for (int i = num_lines; i > cy; i--) {
            strcpy(text[i], text[i-1]);
        }
        num_lines++;
        
        // Split line
        strcpy(text[cy+1], &text[cy][cx]);
        text[cy][cx] = '\0';
        cy++;
        cx = 0;
    }
}

int main(void) {
    nui_input_init(NUI_INPUT_SUBSYS_TUI);
    nui_tui_init();
    
    int w = 80;
    int h = 24;
    nui_cli_get_terminal_size(&w, &h);
    NuiTuiScreen* screen = nui_tui_screen_create(w, h);
    init_text();
    
    bool running = true;
    int skip_text = 0; // the key that entered INSERT mode also arrives as text
    while (running) {
        NuiTuiColor bg = {30, 30, 30};
        NuiTuiColor fg = {220, 220, 220};
        nui_tui_clear(screen, bg);
        
        // Draw text
        for (int i = 0; i < num_lines && i < screen->height - 1; i++) {
            nui_tui_draw_string(screen, 0, i, text[i], fg, bg, 0);
        }
        
        // Draw vim tildes for EOF
        for (int i = num_lines; i < screen->height - 1; i++) {
            nui_tui_draw_string(screen, 0, i, "~", (NuiTuiColor){100,100,200}, bg, 0);
        }
        
        // Draw cursor (by inverting the character under it)
        char cursor_ch[5] = {' ', '\0'};
        if (cx < (int)strlen(text[cy])) {
            const unsigned char* p = (const unsigned char*)&text[cy][cx];
            int char_len = 1;
            if ((*p & 0xE0) == 0xC0) char_len = 2;
            else if ((*p & 0xF0) == 0xE0) char_len = 3;
            else if ((*p & 0xF8) == 0xF0) char_len = 4;
            
            for (int k = 0; k < char_len && *(p + k); k++) {
                cursor_ch[k] = (char)*(p + k);
            }
            cursor_ch[char_len] = '\0';
        }
        NuiTuiColor cursor_bg = (mode == MODE_NORMAL) ? (NuiTuiColor){200, 200, 200} : (NuiTuiColor){100, 255, 100};
        NuiTuiColor cursor_fg = {0, 0, 0};
        nui_tui_draw_cell(screen, cx, cy, cursor_ch, cursor_fg, cursor_bg, 0);
        
        // Status bar
        NuiTuiColor status_bg = (mode == MODE_NORMAL) ? (NuiTuiColor){50, 150, 255} : (NuiTuiColor){50, 200, 50};
        for (int i = 0; i < screen->width; i++) {
            nui_tui_draw_cell(screen, i, screen->height - 1, " ", fg, status_bg, 0);
        }
        
        char status_txt[128];
        snprintf(status_txt, sizeof(status_txt), " %s \xE2\x94\x82 nui_tui \xE2\x94\x82 %d:%d ", 
            (mode == MODE_NORMAL) ? "NORMAL" : "INSERT", cy + 1, cx + 1);
        nui_tui_draw_string(screen, 0, screen->height - 1, status_txt, (NuiTuiColor){0,0,0}, status_bg, NUI_TUI_ATTR_BOLD);
        
        nui_tui_render(screen);
        
        NuiInputEvent ev;
        if (nui_input_wait_event(&ev)) {
            do {
                if (ev.type == NUI_INPUT_EVENT_QUIT) running = false;
                else if (ev.type == NUI_INPUT_EVENT_WINDOW_RESIZED) {
                    nui_tui_screen_resize(screen, ev.data.window.w, ev.data.window.h);
                }
                else if (ev.type == NUI_INPUT_EVENT_KEY_DOWN) {
                    int k = ev.data.key.keycode;
                    if (k != 'I') skip_text = 0;
                    if (k == 27) { // ESC
                        mode = MODE_NORMAL;
                        if (cx > 0 && cx == (int)strlen(text[cy])) cx--;
                    }
                    else if (mode == MODE_NORMAL) {
                        if (k == 'H' || k == 37) { if (cx > 0) cx--; } // LEFT
                        else if (k == 'L' || k == 39) { if (cx < (int)strlen(text[cy])) cx++; } // RIGHT
                        else if (k == 'K' || k == 38) { if (cy > 0) cy--; } // UP
                        else if (k == 'J' || k == 40) { if (cy < num_lines - 1) cy++; } // DOWN
                        else if (k == 'I') { mode = MODE_INSERT; skip_text = 1; } // the 'i' is not text
                        else if (k == 'Q') running = false;
                    }
                    else if (mode == MODE_INSERT) {
                        if (k == 37) { if (cx > 0) cx--; } // LEFT
                        else if (k == 39) { if (cx < (int)strlen(text[cy])) cx++; } // RIGHT
                        else if (k == 38) { if (cy > 0) cy--; } // UP
                        else if (k == 40) { if (cy < num_lines - 1) cy++; } // DOWN
                        else if (k == 8) backspace(); // Backspace
                        else if (k == 13) enter(); // Enter
                    }
                    
                    // Constrain cursor vertically
                    if (cy >= num_lines) cy = num_lines - 1;
                    
                    // Constrain cursor horizontally
                    int len = (int)strlen(text[cy]);
                    int max_cx = (mode == MODE_NORMAL) ? (len > 0 ? len - 1 : 0) : len;
                    if (cx > max_cx) cx = max_cx;
                }
                else if (ev.type == NUI_INPUT_EVENT_MOUSE_WHEEL) {
                    if (ev.data.wheel.dy > 0 && cy > 0) cy--;
                    if (ev.data.wheel.dy < 0 && cy < num_lines - 1) cy++;
                    int len = (int)strlen(text[cy]);
                    if (cx > len) cx = len;
                }
                else if (ev.type == NUI_INPUT_EVENT_TEXT_INPUT) {
                    if (skip_text) {
                        skip_text = 0;
                    } else if (mode == MODE_INSERT) {
                        unsigned char c = (unsigned char)ev.data.text[0];
                        // Allow multi-byte (c >= 128) and normal ASCII (c >= 32 && c <= 126)
                        if (c >= 32 && c != 127) {
                            insert_string(ev.data.text);
                        }
                    }
                }
            } while (nui_input_poll_event(&ev));
        }
    }
    
    nui_tui_screen_destroy(screen);
    nui_tui_quit();
    nui_input_quit();
    return 0;
}
