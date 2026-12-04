// 2D_04 Breakout level: a brick level drawn with the 2D layer.
//
// The book's 2D game section renders sprites (textured quads) with an
// orthographic projection; here each brick is a filled rectangle with an
// outline, and the 2D layer batches all of them into a single draw. The
// layout scales with the window. Esc or closing the window quits.

#include "logl_common.h"

// 0 = empty, 1 = solid (indestructible), 2..5 = coloured bricks
static const int level_data[5][10] = {
    { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 },
    { 2, 3, 4, 5, 2, 3, 4, 5, 2, 3 },
    { 3, 4, 5, 2, 3, 4, 5, 2, 3, 4 },
    { 4, 5, 2, 3, 4, 5, 2, 3, 4, 5 },
    { 5, 2, 3, 4, 5, 2, 3, 4, 5, 2 },
};

static NuiRhiColor brick_color(int type) {
    NuiRhiColor c = { 0, 0, 0, 255 };
    switch (type) {
        case 1: c.r = 128; c.g = 128; c.b = 128; break;   // solid: grey
        case 2: c.r = 200; break;                         // red
        case 3: c.g = 200; break;                         // green
        case 4: c.b = 200; break;                         // blue
        case 5: c.r = 200; c.g = 200; break;              // yellow
    }
    return c;
}

int main(int argc, char* argv[]) {
    LoglOptions opt = logl_parse_args(argc, argv);
    NuiWindow* window = nui_wsi_create_window("LearnOpenGL-style 2D_04 - Breakout level", 800, 600);
    if (!window) return 1;
    NuiRhiDevice* renderer = logl_create_renderer(window, &opt);
    if (!renderer) {
        nui_wsi_destroy_window(window);
        return 1;
    }
    nui_wsi_show_window(window, 1);

    NuiRhiColor bg = { 10, 10, 10, 255 };
    NuiRhiColor outline = { 0, 0, 0, 255 };

    NuiEvent ev;
    while (nui_evt_wait(&ev)) {
        if (ev.type == NUI_EVT_TYPE_QUIT) break;
        if (ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == NUI_EVT_KEY_ESCAPE) break;
        if (ev.type != NUI_EVT_TYPE_WINDOW_EXPOSE && ev.type != NUI_EVT_TYPE_WINDOW_RESIZE) continue;

        int win_w, win_h;
        nui_rhi_get_size(renderer, &win_w, &win_h);
        float brick_w = win_w / 10.0f;
        float brick_h = (win_h / 2.0f) / 5.0f;   // the bricks fill the top half

        nui_rhi2d_begin_frame(renderer);
        nui_rhi2d_clear(renderer, bg);
        for (int y = 0; y < 5; y++) {
            for (int x = 0; x < 10; x++) {
                if (level_data[y][x] <= 0) continue;
                float bx = x * brick_w, by = y * brick_h;
                nui_rhi2d_fill_rect(renderer, bx, by, brick_w, brick_h, brick_color(level_data[y][x]));
                nui_rhi2d_draw_rect(renderer, bx, by, brick_w, brick_h, outline, 2.0f);
            }
        }
        nui_rhi2d_end_frame(renderer);
    }

    nui_rhi_destroy_device(renderer);
    nui_wsi_destroy_window(window);
    return 0;
}
