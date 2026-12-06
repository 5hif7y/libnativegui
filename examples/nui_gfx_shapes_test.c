// Automated pixel checks for nui_gfx_fill_round_rect_with_shadow (feature/shapes-sdf):
// body, border, anti-aliased corner, shadow falloff, shadow only outside a
// translucent fill, hard shadow, clip rect and window edges. Draws into the
// backbuffer of a window that is never shown. Win32 and X11.
//
// Build (Developer prompt, repo root, after building the library):
//   cl /nologo /Iinclude examples\nui_gfx_shapes_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_gfx_shapes_test.exe
// Linux (X11):
//   cc -Iinclude examples/nui_gfx_shapes_test.c build/libnativegui.a -lX11 -lm -o build/nui_gfx_shapes_test
// Or configure with CMake (NATIVEGUI_BUILD_EXAMPLES, on by default at top level).
#include <stdio.h>
#include <stdlib.h>
#include "nui.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static NuiWindow* W;

static uint32_t px(int x, int y) {
    int bw, bh;
    uint32_t* bb = nui_wsi_get_backbuffer(W, &bw, &bh);
    return bb[y * bw + x] & 0x00FFFFFF;
}
static unsigned red(uint32_t c) { return (c >> 16) & 0xFF; }
static int is_gray(uint32_t c) { return red(c) == (c & 0xFF) && red(c) == ((c >> 8) & 0xFF); }

int main(void) {
    W = nui_wsi_create_window("nui_gfx_shapes_test", 200, 120);
    if (!W) { printf("FAIL: no window\n"); return 1; }

    const uint32_t FILL = 0xFF3366CC, BORDER = 0xFF102030;

    /* Panel at (40, 30) 80x50, radius 10; shadow 8 px blur, 4 px down,
       black at 50 %, over white. */
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_fill_round_rect_with_shadow(W, 40, 30, 80, 50, 10, FILL, BORDER, 8, 0, 4, 0x80000000);
    CHECK(px(80, 55) == 0x3366CC, "inside is the fill: %06x", px(80, 55));
    CHECK(px(55, 40) == 0x3366CC, "inside near the corner is the fill: %06x", px(55, 40));
    CHECK(px(80, 30) == 0x102030, "top edge is the border: %06x", px(80, 30));
    CHECK(px(40, 55) == 0x102030 && px(119, 55) == 0x102030, "side edges are the border: %06x %06x", px(40, 55), px(119, 55));
    CHECK(px(80, 79) == 0x102030, "bottom edge is the border: %06x", px(80, 79));
    CHECK(px(80, 31) == 0x3366CC, "border is 1 px: %06x", px(80, 31));
    /* (42.5, 33.5) is 9.92 px from the arc center (50, 40): on the edge. */
    uint32_t aa = px(42, 33);
    CHECK(aa != 0x102030 && aa != 0x3366CC && aa != 0xFFFFFF, "corner is anti-aliased: %06x", aa);
    /* The corner square outside the arc gets only a little shadow. */
    uint32_t corner = px(40, 30);
    CHECK(is_gray(corner) && red(corner) > 0xE0 && red(corner) < 0xFF, "corner outside the arc: faint shadow: %06x", corner);
    /* Shadow below: full strength inside the moved rect (y < 84), then
       fading out over 8 px. */
    uint32_t s82 = px(80, 82), s86 = px(80, 86), s90 = px(80, 90), s93 = px(80, 93);
    CHECK(is_gray(s82) && red(s82) >= 0x7E && red(s82) <= 0x80, "shadow at full strength under the panel: %06x", s82);
    CHECK(red(s82) < red(s86) && red(s86) < red(s90) && red(s90) < 0xFF, "shadow fades out: %06x %06x %06x", s82, s86, s90);
    CHECK(s93 == 0xFFFFFF, "nothing past the blur: %06x", s93);
    CHECK(red(s86) >= 0x98 && red(s86) <= 0xA2, "smoothstep falloff at 2.5 px: %06x", s86);
    /* Offset: lighter above than below, symmetric left and right. */
    uint32_t above = px(80, 28);
    CHECK(red(above) > red(s82) && red(above) < 0xFF, "shadow above is lighter: %06x vs %06x", above, s82);
    CHECK(px(36, 55) == px(123, 55) && px(36, 55) != 0xFFFFFF, "left and right shadow match: %06x %06x", px(36, 55), px(123, 55));
    CHECK(px(31, 55) == 0xFFFFFF, "nothing left of the blur: %06x", px(31, 55));

    /* No border (alpha 0): the edge is the fill. */
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_fill_round_rect_with_shadow(W, 40, 30, 80, 50, 10, FILL, 0x00000000, 8, 0, 4, 0x80000000);
    CHECK(px(80, 30) == 0x3366CC, "no border: %06x", px(80, 30));

    /* The shadow is only drawn outside the rect: with a transparent fill
       the inside stays white, while the shadow still shows below it. */
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_fill_round_rect_with_shadow(W, 40, 30, 80, 50, 10, 0x00000000, 0x00000000, 8, 0, 4, 0xFF000000);
    CHECK(px(80, 55) == 0xFFFFFF, "no shadow under a transparent fill: %06x", px(80, 55));
    CHECK(px(80, 82) == 0x000000, "opaque shadow below: %06x", px(80, 82));
    /* Half-transparent fill: only the fill, no shadow mixed in. */
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_fill_round_rect_with_shadow(W, 40, 30, 80, 50, 10, 0x80000000, 0x00000000, 8, 0, 4, 0xFF000000);
    uint32_t half = px(80, 70);
    CHECK(is_gray(half) && red(half) >= 0x7E && red(half) <= 0x80, "translucent fill over white only: %06x", half);
    /* Anti-aliased edge over the shadow: between the fill and the shadow,
       never lighter than both (no white seam). */
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_fill_round_rect_with_shadow(W, 40, 30, 80, 50, 10, 0xFF808080, 0x00000000, 8, 0, 4, 0xFF000000);
    uint32_t seam = px(42, 33);
    CHECK(is_gray(seam) && red(seam) <= 0x80, "no seam between the body and its shadow: %06x", seam);

    /* Hard shadow (blur 0), moved right and down. */
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_fill_round_rect_with_shadow(W, 20, 20, 40, 30, 0, 0xFFFF0000, 0x00000000, 0, 5, 5, 0xFF00FF00);
    CHECK(px(30, 30) == 0xFF0000, "hard: body: %06x", px(30, 30));
    CHECK(px(62, 40) == 0x00FF00 && px(40, 52) == 0x00FF00, "hard: shadow: %06x %06x", px(62, 40), px(40, 52));
    CHECK(px(65, 40) == 0xFFFFFF && px(18, 30) == 0xFFFFFF, "hard: edges are sharp: %06x %06x", px(65, 40), px(18, 30));

    /* Clip rect: only the left part (x < 80) is drawn, shadow included. */
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_set_clip_rect(W, 0, 0, 80, 120);
    nui_gfx_fill_round_rect_with_shadow(W, 40, 30, 80, 50, 10, FILL, BORDER, 8, 0, 4, 0x80000000);
    CHECK(px(60, 55) == 0x3366CC && px(100, 55) == 0xFFFFFF, "clip: body: %06x %06x", px(60, 55), px(100, 55));
    CHECK(red(px(60, 82)) < 0x90 && px(100, 82) == 0xFFFFFF, "clip: shadow: %06x %06x", px(60, 82), px(100, 82));
    CHECK(px(79, 55) == 0x3366CC && px(80, 55) == 0xFFFFFF, "clip is exclusive at x+w: %06x %06x", px(79, 55), px(80, 55));
    nui_gfx_reset_clip_rect(W);

    /* Partly outside the window: clipped, no crash. */
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_fill_round_rect_with_shadow(W, -30, 90, 80, 50, 12, FILL, BORDER, 10, 3, 6, 0x60000000);
    CHECK(px(10, 110) == 0x3366CC, "off-window panel: %06x", px(10, 110));
    nui_gfx_fill_round_rect_with_shadow(W, 150, -40, 100, 60, 8, FILL, BORDER, 6, 0, 3, 0x60000000);
    CHECK(px(190, 5) == 0x3366CC, "off-window panel 2: %06x", px(190, 5));

    /* Radius clamped to half the smaller side: a 20x20 rect with radius 50
       is a disc. Degenerate sizes and all-transparent colors draw nothing. */
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_fill_round_rect_with_shadow(W, 100, 50, 20, 20, 50, 0xFF000000, 0x00000000, 0, 0, 0, 0x00000000);
    CHECK(px(110, 60) == 0x000000 && px(110, 51) == 0x000000 && px(101, 60) == 0x000000 && px(101, 51) == 0xFFFFFF, "clamped radius: %06x %06x %06x %06x", px(110, 60), px(110, 51), px(101, 60), px(101, 51));
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_fill_round_rect_with_shadow(W, 10, 10, 0, 30, 4, FILL, BORDER, 8, 0, 4, 0x80000000);
    nui_gfx_fill_round_rect_with_shadow(W, 10, 10, 30, -5, 4, FILL, BORDER, 8, 0, 4, 0x80000000);
    nui_gfx_fill_round_rect_with_shadow(W, 10, 10, 30, 30, 4, 0, 0, 8, 0, 4, 0);
    nui_gfx_fill_round_rect_with_shadow(NULL, 10, 10, 30, 30, 4, FILL, BORDER, 8, 0, 4, 0x80000000);
    int untouched = 1;
    for (int y = 0; y < 60 && untouched; y++)
        for (int x = 0; x < 60; x++)
            if (px(x, y) != 0xFFFFFF) { untouched = 0; break; }
    CHECK(untouched, "degenerate calls draw nothing");

    // nui_gfx_draw_rect: a 1-pixel outline, the inside untouched; 1x1, a line,
    // clipped at the window edge, degenerate sizes.
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_draw_rect(W, 10, 10, 20, 12, 0x112233);
    CHECK(px(10, 10) == 0x112233 && px(29, 10) == 0x112233 && px(10, 21) == 0x112233 && px(29, 21) == 0x112233 &&
          px(20, 10) == 0x112233 && px(20, 21) == 0x112233 && px(10, 15) == 0x112233 && px(29, 15) == 0x112233,
          "draw_rect: corners and sides");
    CHECK(px(20, 15) == 0xFFFFFF && px(11, 11) == 0xFFFFFF && px(9, 10) == 0xFFFFFF && px(30, 10) == 0xFFFFFF &&
          px(10, 9) == 0xFFFFFF && px(10, 22) == 0xFFFFFF, "draw_rect: inside and outside untouched");
    nui_gfx_draw_rect(W, 50, 10, 1, 1, 0x445566);
    CHECK(px(50, 10) == 0x445566 && px(51, 10) == 0xFFFFFF && px(50, 11) == 0xFFFFFF && px(49, 10) == 0xFFFFFF, "draw_rect 1x1: one pixel");
    nui_gfx_draw_rect(W, 60, 10, 5, 1, 0x445566);
    CHECK(px(60, 10) == 0x445566 && px(64, 10) == 0x445566 && px(65, 10) == 0xFFFFFF && px(62, 9) == 0xFFFFFF && px(62, 11) == 0xFFFFFF,
          "draw_rect 5x1: one row");
    nui_gfx_draw_rect(W, 190, 110, 30, 30, 0x778899);
    CHECK(px(199, 110) == 0x778899 && px(190, 119) == 0x778899 && px(195, 115) == 0xFFFFFF, "draw_rect: clipped at the window edge");
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_draw_rect(W, 5, 5, 0, 10, 0x000000);
    nui_gfx_draw_rect(W, 5, 5, 10, -1, 0x000000);
    nui_gfx_draw_rect(NULL, 5, 5, 10, 10, 0x000000);
    CHECK(px(5, 5) == 0xFFFFFF && px(14, 5) == 0xFFFFFF, "draw_rect: w or h <= 0, or no window, draws nothing");

    nui_wsi_destroy_window(W);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
