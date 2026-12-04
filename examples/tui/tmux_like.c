#include "nativetui.h"
#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#endif

// Helper to draw a border box using UTF-8 characters
void draw_box(NT_VirtualScreen* screen, int x, int y, int w, int h, NT_Color border_color, NT_Color bg) {
    if (w <= 0 || h <= 0) return;
    
    const char* h_line = "\xE2\x94\x80"; // ─
    const char* v_line = "\xE2\x94\x82"; // │
    const char* top_left = "\xE2\x94\x8C"; // ┌
    const char* top_right = "\xE2\x94\x90"; // ┐
    const char* bot_left = "\xE2\x94\x94"; // └
    const char* bot_right = "\xE2\x94\x98"; // ┘
    
    // Corners
    nt_draw_cell(screen, x, y, top_left, border_color, bg, 0);
    nt_draw_cell(screen, x+w-1, y, top_right, border_color, bg, 0);
    nt_draw_cell(screen, x, y+h-1, bot_left, border_color, bg, 0);
    nt_draw_cell(screen, x+w-1, y+h-1, bot_right, border_color, bg, 0);
    
    // Horizontal lines
    for (int i = 1; i < w - 1; i++) {
        nt_draw_cell(screen, x+i, y, h_line, border_color, bg, 0);
        nt_draw_cell(screen, x+i, y+h-1, h_line, border_color, bg, 0);
    }
    
    // Vertical lines
    for (int i = 1; i < h - 1; i++) {
        nt_draw_cell(screen, x, y+i, v_line, border_color, bg, 0);
        nt_draw_cell(screen, x+w-1, y+i, v_line, border_color, bg, 0);
    }
}

int main(void) {
    nui_input_init(NUI_INPUT_SUBSYS_TUI);
    nt_init();
    
    int w = 80;
    int h = 24;
    nt_get_terminal_size(&w, &h);
    
    NT_VirtualScreen* screen = nt_screen_create(w, h);
    
    int active_pane = 0;
    bool running = true;
    
    while (running) {
        NT_Color bg = {0, 0, 0};
        nt_clear(screen, bg);
        
        int half_w = screen->width / 2;
        int half_h = screen->height / 2;
        
        NT_Color border_active = {0, 255, 100}; // Neon Green
        NT_Color border_inactive = {50, 50, 50}; // Dark Gray
        
        // Pane 0 (Left full height)
        draw_box(screen, 0, 0, half_w, screen->height - 1, active_pane == 0 ? border_active : border_inactive, bg);
        nt_draw_string(screen, 2, 1, "Pane 0 (Terminal)", (NT_Color){255,255,255}, bg, active_pane == 0 ? NT_STYLE_BOLD : 0);
        nt_draw_string(screen, 2, 3, "shifty@antigravity:~$", (NT_Color){100,200,100}, bg, 0);
        if (active_pane == 0) nt_draw_string(screen, 24, 3, "\xE2\x96\x88", (NT_Color){200,200,200}, bg, 0); // Block cursor
        
        // Pane 1 (Right Top)
        draw_box(screen, half_w, 0, screen->width - half_w, half_h, active_pane == 1 ? border_active : border_inactive, bg);
        nt_draw_string(screen, half_w + 2, 1, "Pane 1 (Neovim)", (NT_Color){255,255,255}, bg, active_pane == 1 ? NT_STYLE_BOLD : 0);
        nt_draw_string(screen, half_w + 2, 3, "int main() {", (NT_Color){200,100,200}, bg, 0);
        nt_draw_string(screen, half_w + 2, 4, "    return 0;", (NT_Color){200,100,200}, bg, 0);
        nt_draw_string(screen, half_w + 2, 5, "}", (NT_Color){200,100,200}, bg, 0);
        if (active_pane == 1) nt_draw_string(screen, half_w + 14, 3, "\xE2\x96\x88", (NT_Color){200,200,200}, bg, 0);
        
        // Pane 2 (Right Bottom)
        draw_box(screen, half_w, half_h, screen->width - half_w, screen->height - half_h - 1, active_pane == 2 ? border_active : border_inactive, bg);
        nt_draw_string(screen, half_w + 2, half_h + 1, "Pane 2 (htop)", (NT_Color){255,255,255}, bg, active_pane == 2 ? NT_STYLE_BOLD : 0);
        nt_draw_string(screen, half_w + 2, half_h + 3, "CPU [||||||||||       32%]", (NT_Color){0,255,255}, bg, 0);
        nt_draw_string(screen, half_w + 2, half_h + 4, "MEM [|||||            12%]", (NT_Color){255,255,0}, bg, 0);
        if (active_pane == 2) nt_draw_string(screen, half_w + 28, half_h + 3, "\xE2\x96\x88", (NT_Color){200,200,200}, bg, 0);
        
        // Tmux Status Bar (Bottom line)
        NT_Color status_bg = {0, 150, 50}; // Tmux Green
        for (int i = 0; i < screen->width; i++) {
            nt_draw_cell(screen, i, screen->height - 1, " ", (NT_Color){0,0,0}, status_bg, 0);
        }
        nt_draw_string(screen, 1, screen->height - 1, "[0] libnativetui  *bash  -", (NT_Color){0,0,0}, status_bg, NT_STYLE_BOLD);
        nt_draw_string(screen, screen->width - 40, screen->height - 1, "TAB or click: switch pane, Q/ESC: quit", (NT_Color){0,0,0}, status_bg, 0);
        
        nt_render(screen);
        
        NuiInputEvent ev;
        if (nui_input_wait_event(&ev)) {
            do {
                if (ev.type == NUI_INPUT_EVENT_QUIT) {
                    running = false;
                } else if (ev.type == NUI_INPUT_EVENT_WINDOW_RESIZED) {
                    nt_screen_resize(screen, ev.data.window.w, ev.data.window.h);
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
    
    nt_screen_destroy(screen);
    nt_quit();
    nui_input_quit();
    return 0;
}
