// Automated pixel checks for nui_gfx_fill_polygon_shadow (feat/polygon-shadow)
// and for nui_gfx_fill_polygon honouring the fill colour's alpha: a hard
// shadow sits at the offset, a blurred shadow fades out past the edge, and a
// 50%-alpha fill blends halfway over white. Offscreen; Win32 and X11.
//
// Build (Developer prompt, repo root, after building the library):
//   cl /nologo /Iinclude examples\nui_gfx_polygon_shadow_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_gfx_polygon_shadow_test.exe
// Linux (X11):
//   cc -Iinclude examples/nui_gfx_polygon_shadow_test.c build/libnativegui.a -lX11 -lm -o build/nui_gfx_polygon_shadow_test
#include <stdio.h>
#include "nui.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static NuiWindow* W;
static uint32_t px(int x, int y) {
    int bw, bh; uint32_t* bb = nui_wsi_get_backbuffer(W, &bw, &bh);
    return bb[y * bw + x] & 0x00FFFFFF;
}
static unsigned R(uint32_t c) { return (c >> 16) & 0xFF; }
static int gray(uint32_t c) { return R(c) == (c & 0xFF) && R(c) == ((c >> 8) & 0xFF); }

int main(void) {
    W = nui_wsi_create_window("nui_gfx_polygon_shadow_test", 160, 160);
    if (!W) { printf("FAIL: no window\n"); return 1; }

    // A 40x40 square at (40,40).
    float sq[8] = {40, 40, 80, 40, 80, 80, 40, 80};

    // 1) Hard shadow (blur 0), offset (6,6), black at 50%, over white.
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_fill_polygon_shadow(W, sq, 4, 6, 6, 0, 0x80000000);
    // Inside the offset square (e.g. 70,70 -> source 64,64 covered): ~50% gray.
    uint32_t s = px(70, 70);
    CHECK(gray(s) && R(s) >= 0x70 && R(s) <= 0x90, "hard shadow ~50%% gray: %06x", s);
    // The square's own area with no shadow offset back (10,10) is still white.
    CHECK(px(20, 20) == 0xFFFFFF, "far corner untouched: %06x", px(20, 20));
    // Not shifted: at the un-offset square top-left (41,41) the shadow has moved away.
    CHECK(px(41, 41) == 0xFFFFFF, "shadow is offset, not under the shape origin: %06x", px(41, 41));

    // 2) Blurred shadow fades: sample just outside the offset square edge.
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_fill_polygon_shadow(W, sq, 4, 6, 6, 6, 0x80000000);
    uint32_t core = px(70, 70);           // inside -> strong
    uint32_t edge = px(88, 70);           // just past the right edge (86) -> faint
    uint32_t far  = px(100, 70);          // well past -> white
    CHECK(R(core) < R(edge), "core darker than edge (fade): %06x %06x", core, edge);
    CHECK(R(edge) < 0xFF && R(edge) > R(core), "edge is a partial (blurred) shadow: %06x", edge);
    CHECK(far == 0xFFFFFF, "nothing far past the blur: %06x", far);

    // 3) fill_polygon honours the colour's alpha: 50% red over white -> pink.
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_fill_polygon(W, sq, 4, 0x80FF0000);
    uint32_t p = px(60, 60);
    CHECK(R(p) > 0xF0 && (p & 0xFF) > 0x60 && (p & 0xFF) < 0xA0, "50%% red over white is pink: %06x", p);
    // Opaque still fully opaque.
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_fill_polygon(W, sq, 4, 0xFF0000FF);
    CHECK(px(60, 60) == 0x0000FF, "opaque fill unchanged: %06x", px(60, 60));

    nui_wsi_destroy_window(W);
    printf("%s: %d checks, %d failures\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails ? 1 : 0;
}
