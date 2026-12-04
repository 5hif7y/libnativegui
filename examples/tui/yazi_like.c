#include "nui_tui.h"
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#endif

#define MAX_FILES 100
char files[MAX_FILES][256];
int num_files = 0;
int selected_idx = 0;

void load_files(void) {
    num_files = 0;
#ifdef _WIN32
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA("*.*", &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (num_files < MAX_FILES) {
                strncpy(files[num_files], fd.cFileName, 255);
                files[num_files][255] = '\0';
                num_files++;
            }
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }
#else
    DIR* dir = opendir(".");
    if (dir) {
        struct dirent* de;
        while ((de = readdir(dir)) != NULL && num_files < MAX_FILES) {
            strncpy(files[num_files], de->d_name, 255);
            files[num_files][255] = '\0';
            num_files++;
        }
        closedir(dir);
    }
#endif
}

int main(void) {
    nui_input_init(NUI_INPUT_SUBSYS_TUI);
    nui_tui_init();
    
    int w = 80;
    int h = 24;
    nui_cli_get_terminal_size(&w, &h);
    
    NuiTuiScreen* screen = nui_tui_screen_create(w, h);
    load_files();
    
    bool running = true;
    while (running) {
        // Draw Phase
        NuiTuiColor bg = {30, 30, 40};
        nui_tui_clear(screen, bg);
        
        nui_tui_draw_string(screen, 2, 1, "Yazi-like File Browser (Press Q to quit)", (NuiTuiColor){255, 200, 100}, bg, NUI_TUI_ATTR_BOLD);
        
        for (int i = 0; i < num_files; i++) {
            int y = 3 + i;
            if (y >= screen->height - 1) break;
            
            if (i == selected_idx) {
                // Highlighted
                nui_tui_draw_string(screen, 2, y, files[i], (NuiTuiColor){0, 0, 0}, (NuiTuiColor){100, 200, 255}, NUI_TUI_ATTR_BOLD);
            } else {
                // Normal
                nui_tui_draw_string(screen, 2, y, files[i], (NuiTuiColor){200, 200, 200}, bg, 0);
            }
        }
        
        // Render diffs to terminal
        nui_tui_render(screen);
        
        // Input Phase (Blocking to save CPU)
        NuiInputEvent ev;
        if (nui_input_wait_event(&ev)) {
            // Process the first event and any others in queue
            do {
                if (ev.type == NUI_INPUT_EVENT_QUIT) {
                    running = false;
                } else if (ev.type == NUI_INPUT_EVENT_WINDOW_RESIZED) {
                    nui_tui_screen_resize(screen, ev.data.window.w, ev.data.window.h);
                } else if (ev.type == NUI_INPUT_EVENT_KEY_DOWN) {
                    int key = ev.data.key.keycode;
                    if (key == 27) running = false; // ESC
                    if (key == 38) { if (selected_idx > 0) selected_idx--; } // UP
                    if (key == 40) { if (selected_idx < num_files - 1) selected_idx++; } // DOWN
                } else if (ev.type == NUI_INPUT_EVENT_TEXT_INPUT) {
                    char c = ev.data.text[0];
                    if (c == 'q' || c == 'Q') running = false;
                    if (c == 'k' || c == 'K') { if (selected_idx > 0) selected_idx--; }
                    if (c == 'j' || c == 'J') { if (selected_idx < num_files - 1) selected_idx++; }
                } else if (ev.type == NUI_INPUT_EVENT_MOUSE_WHEEL) {
                    // Wheel up (dy > 0) moves the selection up.
                    if (ev.data.wheel.dy > 0 && selected_idx > 0) selected_idx--;
                    if (ev.data.wheel.dy < 0 && selected_idx < num_files - 1) selected_idx++;
                } else if (ev.type == NUI_INPUT_EVENT_MOUSE_DOWN && ev.data.mouse_btn.button == 1) {
                    int i = ev.data.mouse_btn.y - 3; // the list starts on row 3
                    if (i >= 0 && i < num_files) selected_idx = i;
                }
            } while (nui_input_poll_event(&ev));
        }
    }
    
    nui_tui_screen_destroy(screen);
    nui_tui_quit();
    nui_input_quit();
    
    return 0;
}
