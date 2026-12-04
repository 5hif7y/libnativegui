#include "nui_tui.h"
#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#endif

// Helper to draw a border box using UTF-8 characters
void draw_box(NuiTuiScreen* screen, int x, int y, int w, int h, NuiTuiColor border_color, NuiTuiColor bg) {
    if (w <= 0 || h <= 0) return;
    
    const char* h_line = "\xE2\x94\x80"; // ─
    const char* v_line = "\xE2\x94\x82"; // │
    const char* top_left = "\xE2\x94\x8C"; // ┌
    const char* top_right = "\xE2\x94\x90"; // ┐
    const char* bot_left = "\xE2\x94\x94"; // └
    const char* bot_right = "\xE2\x94\x98"; // ┘
    
    // Corners
    nui_tui_draw_cell(screen, x, y, top_left, border_color, bg, 0);
    nui_tui_draw_cell(screen, x+w-1, y, top_right, border_color, bg, 0);
    nui_tui_draw_cell(screen, x, y+h-1, bot_left, border_color, bg, 0);
    nui_tui_draw_cell(screen, x+w-1, y+h-1, bot_right, border_color, bg, 0);
    
    // Horizontal lines
    for (int i = 1; i < w - 1; i++) {
        nui_tui_draw_cell(screen, x+i, y, h_line, border_color, bg, 0);
        nui_tui_draw_cell(screen, x+i, y+h-1, h_line, border_color, bg, 0);
    }
    
    // Vertical lines
    for (int i = 1; i < h - 1; i++) {
        nui_tui_draw_cell(screen, x, y+i, v_line, border_color, bg, 0);
        nui_tui_draw_cell(screen, x+w-1, y+i, v_line, border_color, bg, 0);
    }
}

int main(void) {
    nui_input_init(NUI_INPUT_SUBSYS_TUI);
    nui_tui_init();
    
    int w = 80;
    int h = 24;
    nui_cli_get_terminal_size(&w, &h);
    
    NuiTuiScreen* screen = nui_tui_screen_create(w, h);
    
    int active_pane = 0;
    bool running = true;
    
    while (running) {
        NuiTuiColor bg = {0, 0, 0};
        nui_tui_clear(screen, bg);
        
        int half_w = screen->width / 2;
        int half_h = screen->height / 2;
        
        NuiTuiColor border_active = {0, 255, 100}; // Neon Green
        NuiTuiColor border_inactive = {50, 50, 50}; // Dark Gray
        
        // Pane 0 (Left full height)
        draw_box(screen, 0, 0, half_w, screen->height - 1, active_pane == 0 ? border_active : border_inactive, bg);
        nui_tui_draw_string(screen, 2, 1, "Pane 0 (Terminal)", (NuiTuiColor){255,255,255}, bg, active_pane == 0 ? NUI_TUI_ATTR_BOLD : 0);
        nui_tui_draw_string(screen, 2, 3, "shifty@antigravity:~$", (NuiTuiColor){100,200,100}, bg, 0);
        if (active_pane == 0) nui_tui_draw_string(screen, 24, 3, "\xE2\x96\x88", (NuiTuiColor){200,200,200}, bg, 0); // Block cursor
        
        // Pane 1 (Right Top)
        draw_box(screen, half_w, 0, screen->width - half_w, half_h, active_pane == 1 ? border_active : border_inactive, bg);
        nui_tui_draw_string(screen, half_w + 2, 1, "Pane 1 (Neovim)", (NuiTuiColor){255,255,255}, bg, active_pane == 1 ? NUI_TUI_ATTR_BOLD : 0);
        nui_tui_draw_string(screen, half_w + 2, 3, "int main() {", (NuiTuiColor){200,100,200}, bg, 0);
        nui_tui_draw_string(screen, half_w + 2, 4, "    return 0;", (NuiTuiColor){200,100,200}, bg, 0);
        nui_tui_draw_string(screen, half_w + 2, 5, "}", (NuiTuiColor){200,100,200}, bg, 0);
        if (active_pane == 1) nui_tui_draw_string(screen, half_w + 14, 3, "\xE2\x96\x88", (NuiTuiColor){200,200,200}, bg, 0);
        
        // Pane 2 (Right Bottom)
        draw_box(screen, half_w, half_h, screen->width - half_w, screen->height - half_h - 1, active_pane == 2 ? border_active : border_inactive, bg);
        nui_tui_draw_string(screen, half_w + 2, half_h + 1, "Pane 2 (htop)", (NuiTuiColor){255,255,255}, bg, active_pane == 2 ? NUI_TUI_ATTR_BOLD : 0);
        nui_tui_draw_string(screen, half_w + 2, half_h + 3, "CPU [||||||||||       32%]", (NuiTuiColor){0,255,255}, bg, 0);
        nui_tui_draw_string(screen, half_w + 2, half_h + 4, "MEM [|||||            12%]", (NuiTuiColor){255,255,0}, bg, 0);
        if (active_pane == 2) nui_tui_draw_string(screen, half_w + 28, half_h + 3, "\xE2\x96\x88", (NuiTuiColor){200,200,200}, bg, 0);
        
        // Tmux Status Bar (Bottom line)
        NuiTuiColor status_bg = {0, 150, 50}; // Tmux Green
        for (int i = 0; i < screen->width; i++) {
            nui_tui_draw_cell(screen, i, screen->height - 1, " ", (NuiTuiColor){0,0,0}, status_bg, 0);
        }
        nui_tui_draw_string(screen, 1, screen->height - 1, "[0] nui_tui  *bash  -", (NuiTuiColor){0,0,0}, status_bg, NUI_TUI_ATTR_BOLD);
        nui_tui_draw_string(screen, screen->width - 40, screen->height - 1, "TAB or click: switch pane, Q/ESC: quit", (NuiTuiColor){0,0,0}, status_bg, 0);
        
        nui_tui_render(screen);
        
        NuiInputEvent ev;
        if (nui_input_wait_event(&ev)) {
            do {
                if (ev.type == NUI_INPUT_EVENT_QUIT) {
                    running = false;
                } else if (ev.type == NUI_INPUT_EVENT_WINDOW_RESIZED) {
                    nui_tui_screen_resize(screen, ev.data.window.w, ev.data.window.h);
                } else if (ev.type == NUI_INPUT_EVENT_KEY_DOWN) {
                    int key = ev.data.key.keycode;
                    if (key == 27) running = false; // ESC
                    if (key == 9) active_pane = (active_pane + 1) % 3; // TAB
                } else if (ev.type == NUI_INPUT_EVENT_TEXT_INPUT) {
                    char c = ev.data.text[0];
                    if (c == 'q' || c == 'Q') running = false;
                } else if (ev.type == NUI_INPUT_EVENT_MOUSE_DOWN && ev.data.mouse_btn.button == 1) {
                    // Click a pane to focus it.
                    int mx = ev.data.mouse_btn.x, my = ev.data.mouse_btn.y;
                    if (mx < half_w) active_pane = 0;
                    else active_pane = my < half_h ? 1 : 2;
                }
            } while (nui_input_poll_event(&ev));
        }
    }
    
    nui_tui_screen_destroy(screen);
    nui_tui_quit();
    nui_input_quit();
    return 0;
}
