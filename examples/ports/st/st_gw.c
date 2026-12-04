/* st_gw: a minimal terminal on LibGW, after suckless st
 * (https://st.suckless.org/). It shares no code with st: a fixed 100x30
 * grid, an ANSI subset (cursor moves, erase, 8 colors) and the shell from
 * GW_SpawnProcess (pipes + CREATE_NO_WINDOW on Win32, forkpty on X11).
 * Shell: $NUI_SHELL (or the old $GW_SHELL), else %COMSPEC% / $SHELL.
 * Font: $NUI_FONT or a monospace system font. st's MIT/X LICENSE is kept
 * in this folder. */
#include "gw.h"
#include "../port_font.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

// Max terminal grid size
#define MAX_COLS 100
#define MAX_ROWS 30

wchar_t grid[MAX_ROWS][MAX_COLS];
uint32_t fg_grid[MAX_ROWS][MAX_COLS];
uint32_t bg_grid[MAX_ROWS][MAX_COLS];

int cursor_x = 0;
int cursor_y = 0;

// Current text attributes
uint32_t current_fg = 0xD4D4D4; // Light gray
uint32_t current_bg = 0x1E1E1E; // Dark gray

// ANSI Parser state
typedef enum {
    STATE_NORMAL,
    STATE_ESC,
    STATE_CSI
} ParserState;

ParserState parser_state = STATE_NORMAL;

#define CSI_BUF_SIZE 64
char csi_buf[CSI_BUF_SIZE];
int csi_len = 0;

// UTF-8 decoder state
uint32_t utf8_state = 0;
uint32_t utf8_codepoint = 0;

int decode_utf8(uint8_t byte, wchar_t* out_char) {
    if (byte <= 0x7F) {
        *out_char = (wchar_t)byte;
        utf8_state = 0;
        return 1;
    }
    if (utf8_state == 0) {
        if ((byte & 0xE0) == 0xC0) {
            utf8_codepoint = byte & 0x1F;
            utf8_state = 1;
        } else if ((byte & 0xF0) == 0xE0) {
            utf8_codepoint = byte & 0x0F;
            utf8_state = 2;
        } else if ((byte & 0xF8) == 0xF0) {
            utf8_codepoint = byte & 0x07;
            utf8_state = 3;
        } else {
            utf8_state = 0;
        }
        return 0;
    } else {
        if ((byte & 0xC0) == 0x80) {
            utf8_codepoint = (utf8_codepoint << 6) | (byte & 0x3F);
            utf8_state--;
            if (utf8_state == 0) {
                *out_char = (wchar_t)utf8_codepoint;
                return 1;
            }
        } else {
            utf8_state = 0;
        }
        return 0;
    }
}

void clear_screen() {
    for (int r = 0; r < MAX_ROWS; r++) {
        for (int c = 0; c < MAX_COLS; c++) {
            grid[r][c] = L' ';
            fg_grid[r][c] = current_fg;
            bg_grid[r][c] = current_bg;
        }
    }
}

void clear_screen_area(int mode) {
    if (mode == 2) {
        clear_screen();
    } else if (mode == 1) {
        // Clear from start of screen to cursor
        for (int r = 0; r <= cursor_y; r++) {
            int max_c = (r == cursor_y) ? cursor_x : MAX_COLS - 1;
            for (int c = 0; c <= max_c; c++) {
                grid[r][c] = L' ';
                fg_grid[r][c] = current_fg;
                bg_grid[r][c] = current_bg;
            }
        }
    } else {
        // Clear from cursor to end of screen (mode == 0 or default)
        for (int r = cursor_y; r < MAX_ROWS; r++) {
            int min_c = (r == cursor_y) ? cursor_x : 0;
            for (int c = min_c; c < MAX_COLS; c++) {
                grid[r][c] = L' ';
                fg_grid[r][c] = current_fg;
                bg_grid[r][c] = current_bg;
            }
        }
    }
}

void clear_line_area(int r, int from_c, int to_c) {
    if (r < 0 || r >= MAX_ROWS) return;
    if (from_c < 0) from_c = 0;
    if (to_c >= MAX_COLS) to_c = MAX_COLS - 1;
    for (int c = from_c; c <= to_c; c++) {
        grid[r][c] = L' ';
        fg_grid[r][c] = current_fg;
        bg_grid[r][c] = current_bg;
    }
}

void clear_line(int r, int from_c) {
    clear_line_area(r, from_c, MAX_COLS - 1);
}

void parse_char(wchar_t ch) {
    if (parser_state == STATE_NORMAL) {
        if (ch == L'\033') {
            parser_state = STATE_ESC;
        } else if (ch == L'\n') {
            cursor_y++;
            if (cursor_y >= MAX_ROWS) {
                // Scroll up
                for (int r = 0; r < MAX_ROWS - 1; r++) {
                    memcpy(grid[r], grid[r+1], MAX_COLS * sizeof(wchar_t));
                    memcpy(fg_grid[r], fg_grid[r+1], MAX_COLS * sizeof(uint32_t));
                    memcpy(bg_grid[r], bg_grid[r+1], MAX_COLS * sizeof(uint32_t));
                }
                clear_line(MAX_ROWS - 1, 0);
                cursor_y = MAX_ROWS - 1;
            }
        } else if (ch == L'\r') {
            cursor_x = 0;
        } else if (ch == L'\b') {
            if (cursor_x > 0) cursor_x--;
        } else if (ch == L'\t') {
            cursor_x = (cursor_x + 8) & ~7;
            if (cursor_x >= MAX_COLS) cursor_x = MAX_COLS - 1;
        } else if (ch == L'\f') {
            // Form Feed (used by Windows cls command in redirected streams)
            clear_screen();
            cursor_x = 0;
            cursor_y = 0;
        } else {
            if (cursor_x >= MAX_COLS) {
                cursor_x = 0;
                cursor_y++;
                if (cursor_y >= MAX_ROWS) {
                    for (int r = 0; r < MAX_ROWS - 1; r++) {
                        memcpy(grid[r], grid[r+1], MAX_COLS * sizeof(wchar_t));
                        memcpy(fg_grid[r], fg_grid[r+1], MAX_COLS * sizeof(uint32_t));
                        memcpy(bg_grid[r], bg_grid[r+1], MAX_COLS * sizeof(uint32_t));
                    }
                    clear_line(MAX_ROWS - 1, 0);
                    cursor_y = MAX_ROWS - 1;
                }
            }
            grid[cursor_y][cursor_x] = ch;
            fg_grid[cursor_y][cursor_x] = current_fg;
            bg_grid[cursor_y][cursor_x] = current_bg;
            cursor_x++;
        }
    } else if (parser_state == STATE_ESC) {
        if (ch == L'[') {
            parser_state = STATE_CSI;
            csi_len = 0;
        } else {
            parser_state = STATE_NORMAL;
        }
    } else if (parser_state == STATE_CSI) {
        if (csi_len < CSI_BUF_SIZE - 1) {
            csi_buf[csi_len++] = (char)ch;
        }
        if (ch >= 0x40 && ch <= 0x7E) {
            csi_buf[csi_len] = '\0';
            parser_state = STATE_NORMAL;
            char cmd = (char)ch;
            
            if (cmd == 'H' || cmd == 'f') {
                int r = 1, c = 1;
                sscanf(csi_buf, "%d;%d", &r, &c);
                cursor_y = r - 1;
                cursor_x = c - 1;
                if (cursor_y < 0) cursor_y = 0;
                if (cursor_y >= MAX_ROWS) cursor_y = MAX_ROWS - 1;
                if (cursor_x < 0) cursor_x = 0;
                if (cursor_x >= MAX_COLS) cursor_x = MAX_COLS - 1;
            } else if (cmd == 'J') {
                int mode = 0;
                if (csi_len > 1 && csi_buf[0] >= '0' && csi_buf[0] <= '9') {
                    sscanf(csi_buf, "%d", &mode);
                }
                clear_screen_area(mode);
                if (mode == 2) {
                    cursor_x = 0;
                    cursor_y = 0;
                }
            } else if (cmd == 'K') {
                int mode = 0;
                if (csi_len > 1 && csi_buf[0] >= '0' && csi_buf[0] <= '9') {
                    sscanf(csi_buf, "%d", &mode);
                }
                if (mode == 0) {
                    clear_line_area(cursor_y, cursor_x, MAX_COLS - 1);
                } else if (mode == 1) {
                    clear_line_area(cursor_y, 0, cursor_x);
                } else if (mode == 2) {
                    clear_line_area(cursor_y, 0, MAX_COLS - 1);
                }
            } else if (cmd == 'm') {
                int codes[8] = {0};
                int code_count = 0;
                char* tok = strtok(csi_buf, ";");
                while (tok && code_count < 8) {
                    codes[code_count++] = atoi(tok);
                    tok = strtok(NULL, ";");
                }
                if (code_count == 0) {
                    codes[0] = 0;
                    code_count = 1;
                }
                
                for (int i = 0; i < code_count; i++) {
                    int code = codes[i];
                    if (code == 0) {
                        current_fg = 0xD4D4D4;
                        current_bg = 0x1E1E1E;
                    } else if (code >= 30 && code <= 37) {
                        uint32_t colors[] = {
                            0x000000, 0xCD3131, 0x0DBC79, 0xE5E510,
                            0x2472C8, 0xBC3FBC, 0x11A8CD, 0xE5E5E5
                        };
                        current_fg = colors[code - 30];
                    } else if (code == 39) {
                        current_fg = 0xD4D4D4;
                    } else if (code >= 40 && code <= 47) {
                        uint32_t colors[] = {
                            0x000000, 0xCD3131, 0x0DBC79, 0xE5E510,
                            0x2472C8, 0xBC3FBC, 0x11A8CD, 0xE5E5E5
                        };
                        current_bg = colors[code - 40];
                    } else if (code == 49) {
                        current_bg = 0x1E1E1E;
                    }
                }
            } else if (cmd == 'A') {
                int n = 1;
                sscanf(csi_buf, "%d", &n);
                cursor_y -= n;
                if (cursor_y < 0) cursor_y = 0;
            } else if (cmd == 'B') {
                int n = 1;
                sscanf(csi_buf, "%d", &n);
                cursor_y += n;
                if (cursor_y >= MAX_ROWS) cursor_y = MAX_ROWS - 1;
            } else if (cmd == 'C') {
                int n = 1;
                sscanf(csi_buf, "%d", &n);
                cursor_x += n;
                if (cursor_x >= MAX_COLS) cursor_x = MAX_COLS - 1;
            } else if (cmd == 'D') {
                int n = 1;
                sscanf(csi_buf, "%d", &n);
                cursor_x -= n;
                if (cursor_x < 0) cursor_x = 0;
            }
        }
    }
}

void draw_terminal(GW_Window* win, GW_Font* font) {
    int w, h;
    GW_GetWindowSize(win, &w, &h);
    
    // Clear entire window surface first
    GW_Clear(win, 0x1E1E1E);
    
    // Draw cells
    int char_w = 9;
    int char_h = 20;
    GW_MeasureText(font, L"A", &char_w, &char_h);
    
    // Adjust font line gap size if needed
    if (char_h <= 0) char_h = 20;
    if (char_w <= 0) char_w = 9;
    
    for (int r = 0; r < MAX_ROWS; r++) {
        int draw_y = r * char_h;
        if (draw_y >= h) break;
        
        for (int c = 0; c < MAX_COLS; c++) {
            int draw_x = c * char_w;
            if (draw_x >= w) break;
            
            // Draw cell background
            GW_FillRect(win, draw_x, draw_y, char_w, char_h, bg_grid[r][c]);
            
            // Draw character
            wchar_t cell_str[2] = { grid[r][c], L'\0' };
            if (cell_str[0] != L' ') {
                GW_DrawText(win, font, draw_x, draw_y, cell_str, fg_grid[r][c]);
            }
        }
    }
    
    // Draw terminal cursor
    if (cursor_x >= 0 && cursor_x < MAX_COLS && cursor_y >= 0 && cursor_y < MAX_ROWS) {
        GW_FillRect(win, cursor_x * char_w, cursor_y * char_h, char_w, char_h, 0x569CD6);
        wchar_t cell_str[2] = { grid[cursor_y][cursor_x], L'\0' };
        if (cell_str[0] != L' ') {
            GW_DrawText(win, font, cursor_x * char_w, cursor_y * char_h, cell_str, 0x1E1E1E);
        }
    }
}

int main(int argc, char** argv) {
    // 1. Get shell configuration
    const char* env_shell = getenv("NUI_SHELL");
    if (!env_shell || !*env_shell) env_shell = getenv("GW_SHELL"); // the name before nui_
    if (!env_shell || strlen(env_shell) == 0) {
        #ifdef _WIN32
        env_shell = getenv("COMSPEC");
        if (!env_shell) env_shell = "cmd.exe";
        #else
        env_shell = getenv("SHELL");
        if (!env_shell) env_shell = "/bin/sh";
        #endif
    }
    
    // 2. Search path for the shell executable
    char* resolved_path = GW_SearchPath(env_shell);
    if (!resolved_path) {
        wchar_t wshell[256];
        wchar_t error_msg[512];
        GW_UTF8ToWide(env_shell, wshell, 256);
        swprintf(error_msg, 512, L"Error: No se encontró la shell '%ls' en las rutas del PATH.", wshell);
        GW_ShowMessageBox(NULL, "Error de Ejecución", error_msg, NULL, 1);
        return 1;
    }
    free(resolved_path);

    // 3. Create window
    GW_Window* win = GW_CreateWindow("LibGW Terminal (st clone)", 900, 600);
    if (!win) {
        return 1;
    }

    GW_Font* font = port_load_font(NULL, 16.0f, PORT_FONT_MONO);
    if (!font) {
        GW_DestroyWindow(win);
        return 1;
    }
    
    clear_screen();
    
    // 4. Spawn PTY process
    GW_Process* proc = GW_SpawnProcess(env_shell);
    if (!proc) {
        GW_ShowMessageBox(win, "Error", L"No se pudo iniciar el proceso de la shell.", NULL, 1);
        GW_FreeFont(font);
        GW_DestroyWindow(win);
        return 1;
    }
    
    GW_ShowWindow(win, 1);
    
    // Initial draw
    draw_terminal(win, font);
    GW_Present(win);
    
    int running = 1;
    int needs_redraw = 0;
    
    while (running) {
        // Poll GUI Events
        GW_Event event;
        while (GW_PollEvent(&event)) {
            if (event.type == GW_EVENT_QUIT) {
                running = 0;
            } else if (event.type == GW_EVENT_WINDOW_EXPOSE) {
                needs_redraw = 1;
            } else if (event.type == GW_EVENT_TEXT_INPUT) {
                wchar_t ch = event.text.character;
                if (ch >= 32 && ch != 127) {
                    wchar_t wstr[2] = { ch, L'\0' };
                    char utf8_buf[8];
                    int bytes = GW_WideToUTF8(wstr, utf8_buf, sizeof(utf8_buf));
                    if (bytes > 1) {
                        GW_WriteProcess(proc, utf8_buf, bytes - 1);
#ifdef _WIN32
                        parse_char(ch);
                        needs_redraw = 1;
#endif
                    }
                }
            } else if (event.type == GW_EVENT_KEY_DOWN) {
                int key = event.key.keycode;
                if (key == GW_KEY_ENTER) {
#ifdef _WIN32
                    GW_WriteProcess(proc, "\r\n", 2);
                    parse_char(L'\r');
                    parse_char(L'\n');
#else
                    GW_WriteProcess(proc, "\n", 1);
#endif
                    needs_redraw = 1;
                } else if (key == GW_KEY_BACKSPACE) {
#ifdef _WIN32
                    GW_WriteProcess(proc, "\x08", 1);
                    if (cursor_x > 0) {
                        cursor_x--;
                        grid[cursor_y][cursor_x] = L' ';
                    }
#else
                    GW_WriteProcess(proc, "\x7f", 1);
#endif
                    needs_redraw = 1;
                } else if (key == GW_KEY_TAB) {
                    GW_WriteProcess(proc, "\t", 1);
#ifdef _WIN32
                    parse_char(L'\t');
#endif
                    needs_redraw = 1;
                } else if (key == GW_KEY_ESCAPE) {
                    GW_WriteProcess(proc, "\033", 1);
                } else if (key == GW_KEY_UP) {
                    GW_WriteProcess(proc, "\033[A", 3);
                } else if (key == GW_KEY_DOWN) {
                    GW_WriteProcess(proc, "\033[B", 3);
                } else if (key == GW_KEY_RIGHT) {
                    GW_WriteProcess(proc, "\033[C", 3);
                } else if (key == GW_KEY_LEFT) {
                    GW_WriteProcess(proc, "\033[D", 3);
                } else if (key == GW_KEY_DELETE) {
                    GW_WriteProcess(proc, "\033[3~", 4);
                } else if (key == GW_KEY_HOME) {
                    GW_WriteProcess(proc, "\033[H", 3);
                } else if (key == GW_KEY_END) {
                    GW_WriteProcess(proc, "\033[F", 3);
                }
            }
        }
        
        // Read shell output
        char read_buf[2048];
        int bytes = GW_ReadProcess(proc, read_buf, sizeof(read_buf));
        if (bytes < 0) {
            // Process terminated
            running = 0;
        } else if (bytes > 0) {
            for (int i = 0; i < bytes; i++) {
                wchar_t wch;
                if (decode_utf8((uint8_t)read_buf[i], &wch)) {
                    parse_char(wch);
                }
            }
            needs_redraw = 1;
        }
        
        if (needs_redraw) {
            draw_terminal(win, font);
            GW_Present(win);
            needs_redraw = 0;
        }
        
        // 10ms sleep to control CPU usage
        #ifdef _WIN32
        Sleep(10);
        #else
        usleep(10000);
        #endif
    }
    
    GW_CloseProcess(proc);
    GW_FreeFont(font);
    GW_DestroyWindow(win);
    
    return 0;
}
