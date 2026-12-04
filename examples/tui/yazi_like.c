#include "nativetui.h"
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

#define MAX_FILES 100
char files[MAX_FILES][256];
int num_files = 0;
int selected_idx = 0;

void load_files(void) {
    num_files = 0;
#ifdef _WIN32
    WIN32_FIND_DATA fd;
    HANDLE hFind = FindFirstFile("*.*", &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (num_files < MAX_FILES) {
                strncpy(files[num_files], fd.cFileName, 255);
                num_files++;
            }
        } while (FindNextFile(hFind, &fd));
        FindClose(hFind);
    }
#else
    // dummy fallback
    strcpy(files[0], "file1.txt");
    strcpy(files[1], "file2.txt");
    strcpy(files[2], "folderA/");
    num_files = 3;
#endif
}

int main(void) {
    ue_init(UE_SUBSYS_TUI);
    nt_init();
    
    int w = 80;
    int h = 24;
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &csbi)) {
        w = csbi.srWindow.Right - csbi.srWindow.Left + 1;
        h = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
    }
#endif
    
    NT_VirtualScreen* screen = nt_screen_create(w, h);
    load_files();
    
    bool running = true;
    while (running) {
        // Draw Phase
        NT_Color bg = {30, 30, 40};
        nt_clear(screen, bg);
        
        nt_draw_string(screen, 2, 1, "Yazi-like File Browser (Press Q to quit)", (NT_Color){255, 200, 100}, bg, NT_STYLE_BOLD);
        
        for (int i = 0; i < num_files; i++) {
            int y = 3 + i;
            if (y >= screen->height - 1) break;
            
            if (i == selected_idx) {
                // Highlighted
                nt_draw_string(screen, 2, y, files[i], (NT_Color){0, 0, 0}, (NT_Color){100, 200, 255}, NT_STYLE_BOLD);
            } else {
                // Normal
                nt_draw_string(screen, 2, y, files[i], (NT_Color){200, 200, 200}, bg, 0);
            }
        }
        
        // Render diffs to terminal
        nt_render(screen);
        
        // Input Phase (Blocking to save CPU)
        NG_Event ev;
        if (ue_wait_event(&ev)) {
            // Process the first event and any others in queue
            do {
                if (ev.type == NG_EVENT_QUIT) {
                    running = false;
                } else if (ev.type == NG_EVENT_WINDOW_RESIZED) {
                    nt_screen_resize(screen, ev.data.window.w, ev.data.window.h);
                } else if (ev.type == NG_EVENT_KEY_DOWN) {
                    int key = ev.data.key.keycode;
                    if (key == 27) running = false; // ESC
                    if (key == 38) { if (selected_idx > 0) selected_idx--; } // UP
                    if (key == 40) { if (selected_idx < num_files - 1) selected_idx++; } // DOWN
                } else if (ev.type == NG_EVENT_TEXT_INPUT) {
                    char c = ev.data.text[0];
                    if (c == 'q' || c == 'Q') running = false;
                    if (c == 'k' || c == 'K') { if (selected_idx > 0) selected_idx--; }
                    if (c == 'j' || c == 'J') { if (selected_idx < num_files - 1) selected_idx++; }
                }
            } while (ue_poll_event(&ev));
        }
    }
    
    nt_screen_destroy(screen);
    nt_quit();
    ue_quit();
    
    return 0;
}
