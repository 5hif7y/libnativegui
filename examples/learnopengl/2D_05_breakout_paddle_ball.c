// 2D_05 Breakout paddle and ball: a real-time loop with delta time.
//
// Events are polled, the game advances by the elapsed time (speeds are in
// pixels per second, so the motion does not depend on the frame rate) and
// the frame is drawn with the 2D layer; the clock then waits for the rest of
// the frame (-fps N, default 60) while still taking events. Left/Right or
// A/D move the paddle; Esc or closing the window quits.

#include "logl_common.h"

typedef struct {
    float paddle_x, paddle_w, paddle_h, paddle_speed;
    float ball_x, ball_y, ball_r, ball_vx, ball_vy;
    int left, right;   // keys held
} Game;

static int handle(Game* g, const NuiEvent* ev) {
    if (ev->type == NUI_EVT_TYPE_QUIT) return 0;
    if (ev->type == NUI_EVT_TYPE_KEY_DOWN || ev->type == NUI_EVT_TYPE_KEY_UP) {
        int down = ev->type == NUI_EVT_TYPE_KEY_DOWN;
        int k = ev->key.keycode;
        if (down && k == NUI_EVT_KEY_ESCAPE) return 0;
        if (k == NUI_EVT_KEY_LEFT || k == 'A') g->left = down;
        if (k == NUI_EVT_KEY_RIGHT || k == 'D') g->right = down;
    }
    if (ev->type == NUI_EVT_TYPE_FOCUS_LOST) g->left = g->right = 0;
    return 1;
}

static void update(Game* g, float dt, int w, int h) {
    float paddle_y = h - 50.0f;
    g->paddle_x += ((g->right ? 1.0f : 0.0f) - (g->left ? 1.0f : 0.0f)) * g->paddle_speed * dt;
    if (g->paddle_x < 0) g->paddle_x = 0;
    if (g->paddle_x + g->paddle_w > w) g->paddle_x = w - g->paddle_w;

    g->ball_x += g->ball_vx * dt;
    g->ball_y += g->ball_vy * dt;
    if (g->ball_x - g->ball_r <= 0.0f) { g->ball_x = g->ball_r; g->ball_vx = -g->ball_vx; }
    else if (g->ball_x + g->ball_r >= w) { g->ball_x = w - g->ball_r; g->ball_vx = -g->ball_vx; }
    if (g->ball_y - g->ball_r <= 0.0f) { g->ball_y = g->ball_r; g->ball_vy = -g->ball_vy; }
    else if (g->ball_y - g->ball_r >= h) {
        // Lost: serve again from above the paddle.
        g->ball_x = g->paddle_x + g->paddle_w * 0.5f;
        g->ball_y = paddle_y - 100.0f;
        g->ball_vx = 150.0f;
        g->ball_vy = -300.0f;
    }
    // Paddle (AABB against the ball's bounding box), only while falling.
    if (g->ball_vy > 0 && g->ball_y + g->ball_r >= paddle_y && g->ball_y - g->ball_r <= paddle_y + g->paddle_h &&
        g->ball_x >= g->paddle_x && g->ball_x <= g->paddle_x + g->paddle_w) {
        float hit = (g->ball_x - (g->paddle_x + g->paddle_w * 0.5f)) / (g->paddle_w * 0.5f);
        g->ball_vx = hit * 300.0f;   // the further from the centre, the wider the angle
        g->ball_vy = -g->ball_vy;
        g->ball_y = paddle_y - g->ball_r;
    }
}

int main(int argc, char* argv[]) {
    LoglOptions opt = logl_parse_args(argc, argv);
    NuiWindow* window = nui_wsi_create_window("LearnOpenGL-style 2D_05 - Breakout paddle and ball", 800, 600);
    if (!window) return 1;
    NuiRhiDevice* renderer = logl_create_renderer(window, &opt);
    if (!renderer) {
        nui_wsi_destroy_window(window);
        return 1;
    }
    nui_wsi_show_window(window, 1);
    NuiFont* font = logl_load_font(16.0f);

    Game g;
    memset(&g, 0, sizeof(g));
    g.paddle_w = 100.0f;
    g.paddle_h = 20.0f;
    g.paddle_x = 350.0f;
    g.paddle_speed = 500.0f;
    g.ball_r = 12.0f;
    g.ball_x = 400.0f;
    g.ball_y = 450.0f;
    g.ball_vx = 150.0f;
    g.ball_vy = -300.0f;

    NuiRhiColor bg = { 10, 10, 10, 255 };
    NuiRhiColor paddle_color = { 50, 255, 50, 255 };
    NuiRhiColor ball_color = { 255, 255, 255, 255 };
    LoglClock clock;
    logl_clock_init(&clock, opt.max_fps);
    int running = 1;

    while (running) {
        NuiEvent ev;
        while (running && nui_evt_poll(&ev)) running = handle(&g, &ev);
        if (!running) break;

        int w, h;
        nui_rhi_get_size(renderer, &w, &h);
        float dt = logl_clock_tick(&clock);
        update(&g, dt, w, h);

        nui_rhi2d_begin_frame(renderer);
        nui_rhi2d_clear(renderer, bg);
        nui_rhi2d_fill_rect(renderer, g.paddle_x, h - 50.0f, g.paddle_w, g.paddle_h, paddle_color);
        nui_rhi2d_fill_ellipse(renderer, g.ball_x, g.ball_y, g.ball_r, g.ball_r, ball_color);
        nui_rhi2d_flush(renderer);
        char info[96];
        snprintf(info, sizeof(info), "%s  %d fps  (Left/Right or A/D)", nui_rhi_get_backend_name(renderer), clock.fps);
        logl_overlay(renderer, font, info);
        nui_rhi_present(renderer);

        if (logl_clock_wait(&clock, &ev)) running = handle(&g, &ev);
    }

    if (font) nui_gfx_free_font(font);
    nui_rhi_destroy_device(renderer);
    nui_wsi_destroy_window(window);
    return 0;
}
