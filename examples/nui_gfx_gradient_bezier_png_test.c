// Automated headless test for gradient fill, cubic Bezier, and PNG export.
#include "nui.h"
#include <stdio.h>
#include <stdlib.h>

static int checks = 0, failures = 0;
#define CHECK(cond, msg) do { checks++; if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); } } while (0)

static uint32_t get_px(NuiWindow* c, int x, int y) {
    int w = 0, h = 0;
    uint32_t* bb = nui_wsi_get_backbuffer(c, &w, &h);
    return bb[y * w + x] & 0x00FFFFFFu;
}

int main(void) {
    NuiWindow* c = nui_gfx_create_canvas(120, 80);
    CHECK(c != NULL, "create canvas");

    // 1. Horizontal gradient green -> red
    nui_gfx_clear(c, 0xFF000000u);
    nui_gfx_fill_rect_gradient(c, 10, 10, 100, 20, 0xFF00FF00u, 0xFFFF0000u, 1);
    uint32_t left = get_px(c, 10, 15);
    uint32_t mid  = get_px(c, 60, 15);
    uint32_t right = get_px(c, 109, 15);
    CHECK(((left >> 8) & 0xFF) > 240 && ((left >> 16) & 0xFF) < 10, "gradient left is green");
    CHECK(((right >> 16) & 0xFF) > 240 && ((right >> 8) & 0xFF) < 10, "gradient right is red");
    CHECK(((mid >> 16) & 0xFF) > 100 && ((mid >> 8) & 0xFF) > 100, "gradient middle blends red+green");
    CHECK(get_px(c, 5, 15) == 0x000000u, "outside gradient untouched");

    // 2. Vertical gradient with clip
    nui_gfx_set_clip_rect(c, 10, 40, 30, 10);
    nui_gfx_fill_rect_gradient(c, 10, 35, 40, 30, 0xFF0000FFu, 0xFFFFFFFFu, 0);
    nui_gfx_reset_clip_rect(c);
    CHECK(get_px(c, 15, 37) == 0x000000u, "clip protects top");
    CHECK(get_px(c, 45, 45) == 0x000000u, "clip protects right");
    CHECK((get_px(c, 15, 45) & 0xFF) > 200, "inside clip rendered");

    // 3. Cubic Bezier curve
    nui_gfx_clear(c, 0xFFFFFFFFu);
    nui_gfx_draw_cubic_bezier_aa(c, 10.0f, 70.0f, 30.0f, 10.0f, 90.0f, 10.0f, 110.0f, 70.0f,
                                 2.0f, 0xFF000000u, NULL, 0, 0.0f);
    // Curve midpoint at t=0.5: x=60, y = 0.125*70 + 0.375*10 + 0.375*10 + 0.125*70 = 25
    int dark_near_mid = 0;
    for (int dy = -2; dy <= 2; dy++)
        if ((get_px(c, 60, 25 + dy) & 0xFF) < 128) dark_near_mid++;
    CHECK(dark_near_mid > 0, "cubic bezier passes through midpoint (60, 25)");

    // Dashed cubic bezier
    float dash[2] = { 4.0f, 4.0f };
    nui_gfx_draw_cubic_bezier_aa(c, 10.0f, 40.0f, 40.0f, 40.0f, 80.0f, 40.0f, 110.0f, 40.0f,
                                 2.0f, 0xFFFF0000u, dash, 2, 0.0f);
    int red_px = 0, white_px = 0;
    for (int x = 15; x < 105; x++) {
        uint32_t p = get_px(c, x, 40);
        if (((p >> 16) & 0xFF) > 200 && (p & 0xFF) < 80) red_px++;
        else if (p == 0xFFFFFFu) white_px++;
    }
    CHECK(red_px > 10 && white_px > 10, "dashed bezier draws both dashes and gaps");

    // 4. Save PNG and roundtrip reload with nui_gfx_load_image (stb_image)
    const char* tmp_png = "nui_gfx_save_png_test.png"; // the build directory: Windows has no /tmp
    nui_gfx_clear(c, 0xFF123456u);
    nui_gfx_fill_rect(c, 5, 5, 10, 10, 0xFFABCDEFu);
    CHECK(nui_gfx_save_png(c, tmp_png) == 1, "nui_gfx_save_png returns 1");

    NuiImage* img = nui_gfx_load_image(tmp_png);
    CHECK(img != NULL, "stb_image reloads saved PNG");
    if (img) {
        CHECK(img->w == 120 && img->h == 80, "reloaded PNG dimensions match");
        CHECK((img->pixels[0] & 0x00FFFFFFu) == 0x123456u, "reloaded PNG background pixel exact");
        CHECK((img->pixels[7 * 120 + 7] & 0x00FFFFFFu) == 0xABCDEFu, "reloaded PNG rect pixel exact");
        nui_gfx_free_image(img);
    }
    remove(tmp_png);
    nui_gfx_free_canvas(c);

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
