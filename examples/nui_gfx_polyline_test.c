// Automated pixel checks for nui_gfx_draw_polyline_aa (feat/dashed-polyline):
// solid polylines, dash patterns, the pattern running on across a vertex,
// dash_offset, odd-count patterns and zero-length (dot) dashes. Draws into
// the backbuffer of a window that is never shown. Win32 and X11.
//
// Build: configure with CMake (NATIVEGUI_BUILD_EXAMPLES), or
//   cl /nologo /Iinclude examples\nui_gfx_polyline_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_gfx_polyline_test.exe
//   cc -Iinclude examples/nui_gfx_polyline_test.c build/libnativegui.a -lX11 -lm -o build/nui_gfx_polyline_test
#include <stdio.h>
#include "nui.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static NuiWindow* W;
static uint32_t px(int x, int y) {
    int bw, bh;
    uint32_t* bb = nui_wsi_get_backbuffer(W, &bw, &bh);
    return bb[y * bw + x] & 0x00FFFFFF;
}
#define INK   0x000000
#define PAPER 0xFFFFFF

int main(void) {
    W = nui_wsi_create_window("nui_gfx_polyline_test", 200, 120);
    if (!W) { printf("FAIL: no window\n"); return 1; }

    /* Solid: dash NULL draws every segment. y = 10.5 is a pixel center. */
    nui_gfx_clear(W, PAPER);
    float l1[] = { 10, 10.5f, 60, 10.5f, 60, 40.5f };
    nui_gfx_draw_polyline_aa(W, l1, 3, 1.0f, 0xFF000000, NULL, 0, 0);
    CHECK(px(30, 10) == INK, "solid first segment: %06x", px(30, 10));
    CHECK(px(59, 25) != PAPER, "solid second segment: %06x", px(59, 25));
    CHECK(px(30, 20) == PAPER, "nothing off the line: %06x", px(30, 20));

    /* Dashes 10 on / 10 off from x = 10: [10,20) drawn, [20,30) gap... */
    nui_gfx_clear(W, PAPER);
    float l2[] = { 10, 30.5f, 110, 30.5f };
    float d2[] = { 10, 10 };
    nui_gfx_draw_polyline_aa(W, l2, 2, 1.0f, 0xFF000000, d2, 2, 0);
    CHECK(px(15, 30) == INK, "first dash drawn: %06x", px(15, 30));
    CHECK(px(25, 30) == PAPER, "first gap empty: %06x", px(25, 30));
    CHECK(px(35, 30) == INK, "second dash drawn: %06x", px(35, 30));
    CHECK(px(45, 30) == PAPER, "second gap empty: %06x", px(45, 30));
    CHECK(px(105, 30) == PAPER, "last gap empty: %06x", px(105, 30));

    /* Offset 10 starts in the gap. */
    nui_gfx_clear(W, PAPER);
    nui_gfx_draw_polyline_aa(W, l2, 2, 1.0f, 0xFF000000, d2, 2, 10);
    CHECK(px(15, 30) == PAPER, "offset: starts with a gap: %06x", px(15, 30));
    CHECK(px(25, 30) == INK, "offset: then a dash: %06x", px(25, 30));

    /* The pattern runs on across a vertex: the first segment is 15.5 px
       (10 drawn + 5.5 gap), so the vertical one starts with 4.5 px of gap,
       then 10 drawn, 10 gap, 10 drawn. */
    nui_gfx_clear(W, PAPER);
    float l3[] = { 10, 60.5f, 25.5f, 60.5f, 25.5f, 110 };
    nui_gfx_draw_polyline_aa(W, l3, 3, 1.0f, 0xFF000000, d2, 2, 0);
    CHECK(px(25, 62) == PAPER, "gap carried over the vertex: %06x", px(25, 62));
    CHECK(px(25, 70) == INK, "then a dash on the second segment: %06x", px(25, 70));
    CHECK(px(25, 80) == PAPER, "then a gap: %06x", px(25, 80));
    CHECK(px(25, 90) == INK, "then the next dash: %06x", px(25, 90));

    /* Odd count {6} = {6, 6}. */
    nui_gfx_clear(W, PAPER);
    float d4[] = { 6 };
    nui_gfx_draw_polyline_aa(W, l2, 2, 1.0f, 0xFF000000, d4, 1, 0);
    CHECK(px(13, 30) == INK && px(19, 30) == PAPER && px(25, 30) == INK, "odd pattern repeats: %06x %06x %06x", px(13, 30), px(19, 30), px(25, 30));

    /* Zero-length dashes with a 3 px pen are dots every 8 px. */
    nui_gfx_clear(W, PAPER);
    float d5[] = { 0, 8 };
    nui_gfx_draw_polyline_aa(W, l2, 2, 3.0f, 0xFF000000, d5, 2, 0);
    CHECK(px(10, 30) != PAPER && px(18, 30) != PAPER && px(26, 30) != PAPER, "dots at 10, 18, 26: %06x %06x %06x", px(10, 30), px(18, 30), px(26, 30));
    CHECK(px(14, 30) == PAPER, "nothing between dots: %06x", px(14, 30));

    /* An all-zero pattern is solid; the clip rect is honoured. */
    nui_gfx_clear(W, PAPER);
    float d6[] = { 0, 0 };
    nui_gfx_set_clip_rect(W, 0, 0, 50, 120);
    nui_gfx_draw_polyline_aa(W, l2, 2, 1.0f, 0xFF000000, d6, 2, 0);
    nui_gfx_reset_clip_rect(W);
    CHECK(px(40, 30) == INK, "zero pattern is solid: %06x", px(40, 30));
    CHECK(px(60, 30) == PAPER, "clipped: %06x", px(60, 30));

    nui_wsi_destroy_window(W);
    printf("%s: %d/%d checks passed\n", fails ? "FAILED" : "OK", checks - fails, checks);
    return fails ? 1 : 0;
}
