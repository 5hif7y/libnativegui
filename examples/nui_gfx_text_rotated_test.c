// Automated checks for nui_gfx_draw_text_utf8_rotated (feat/rotated-text):
// at 0 degrees it matches nui_gfx_draw_text_utf8; at 90 / -90 / 180 the ink
// box turns and lands on the expected side of the anchor; anchors; clip.
// Hidden window, needs a system font (NUI_FONT overrides). Win32 and X11.
//
// Build: CMake (NATIVEGUI_BUILD_EXAMPLES), or
//   cl /nologo /Iinclude examples\nui_gfx_text_rotated_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_gfx_text_rotated_test.exe
#include <stdio.h>
#include <stdlib.h>
#include "nui.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static NuiWindow* W;
typedef struct { int x0, y0, x1, y1, n; } Box; // ink bounding box, x1/y1 inclusive

static Box ink(void) {
    int bw, bh;
    uint32_t* bb = nui_wsi_get_backbuffer(W, &bw, &bh);
    Box b = { bw, bh, -1, -1, 0 };
    for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++)
            if (((bb[y * bw + x] >> 16) & 0xFF) < 0x80) { // darker than mid-gray
                b.n++;
                if (x < b.x0) b.x0 = x;
                if (y < b.y0) b.y0 = y;
                if (x > b.x1) b.x1 = x;
                if (y > b.y1) b.y1 = y;
            }
    return b;
}

int main(void) {
    W = nui_wsi_create_window("nui_gfx_text_rotated_test", 300, 300);
    if (!W) { printf("FAIL: no window\n"); return 1; }
    NuiFont* f = nui_gfx_load_font(getenv("NUI_FONT"), 20.0f);
    if (!f) { printf("SKIP: no font\n"); return 0; }
    const char* T = "Rotated";
    int tw, th;
    nui_gfx_measure_text_utf8(f, T, &tw, &th);

    // Reference: the plain call at (100, 140).
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_draw_text_utf8(W, f, 100, 140, T, 0xFF000000);
    Box ref = ink();
    CHECK(ref.n > 50, "reference text has ink: %d px", ref.n);

    // 0 degrees, anchor top-left at (100, 140): same box within 1 px.
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_draw_text_utf8_rotated(W, f, 100, 140, 0, 0, 0, T, 0xFF000000);
    Box b0 = ink();
    CHECK(abs(b0.x0 - ref.x0) <= 1 && abs(b0.x1 - ref.x1) <= 1 && abs(b0.y0 - ref.y0) <= 1 && abs(b0.y1 - ref.y1) <= 1,
          "0 deg matches draw_text: (%d,%d)-(%d,%d) vs (%d,%d)-(%d,%d)", b0.x0, b0.y0, b0.x1, b0.y1, ref.x0, ref.y0, ref.x1, ref.y1);
    CHECK(abs(b0.n - ref.n) * 10 <= ref.n, "0 deg: same amount of ink: %d vs %d", b0.n, ref.n);

    int rw = ref.x1 - ref.x0, rh = ref.y1 - ref.y0;

    // 90 deg clockwise about the top-left anchor: the text runs down and
    // sits left of the anchor (its top edge turned to face +x... the box
    // spans x in [150 - th, 150], y in [100, 100 + tw]).
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_draw_text_utf8_rotated(W, f, 150, 100, 90, 0, 0, T, 0xFF000000);
    Box b90 = ink();
    CHECK(b90.y1 - b90.y0 >= rw - 2 && b90.y1 - b90.y0 <= rw + 2, "90 deg: height is the text width: %d vs %d", b90.y1 - b90.y0, rw);
    CHECK(b90.x1 - b90.x0 >= rh - 2 && b90.x1 - b90.x0 <= rh + 2, "90 deg: width is the text height: %d vs %d", b90.x1 - b90.x0, rh);
    CHECK(b90.x1 <= 150 && b90.x0 >= 150 - th - 1 && b90.y0 >= 99 && b90.y1 <= 100 + tw + 1,
          "90 deg: left of the anchor, running down: (%d,%d)-(%d,%d)", b90.x0, b90.y0, b90.x1, b90.y1);

    // -90 deg: right of the anchor, running up.
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_draw_text_utf8_rotated(W, f, 150, 200, -90, 0, 0, T, 0xFF000000);
    Box bm = ink();
    CHECK(bm.x0 >= 149 && bm.x1 <= 150 + th + 1 && bm.y1 <= 200 && bm.y0 >= 200 - tw - 1,
          "-90 deg: right of the anchor, running up: (%d,%d)-(%d,%d)", bm.x0, bm.y0, bm.x1, bm.y1);

    // Center anchor, 180 deg: the ink box stays centered on the anchor.
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_draw_text_utf8_rotated(W, f, 150, 150, 180, 0.5f, 0.5f, T, 0xFF000000);
    Box b180 = ink();
    int cx = (b180.x0 + b180.x1) / 2, cy = (b180.y0 + b180.y1) / 2;
    CHECK(abs(cx - 150) <= 4 && abs(cy - 150) <= 6, "180 deg about the center stays centered: (%d,%d)", cx, cy);
    CHECK(abs((b180.x1 - b180.x0) - rw) <= 2, "180 deg keeps the width: %d vs %d", b180.x1 - b180.x0, rw);

    // Clip rect: nothing outside it.
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_set_clip_rect(W, 0, 0, 150, 300);
    nui_gfx_draw_text_utf8_rotated(W, f, 150, 150, 45, 0.5f, 0.5f, T, 0xFF000000);
    nui_gfx_reset_clip_rect(W);
    Box bc = ink();
    CHECK(bc.n > 0 && bc.x1 < 150, "clipped at x = 150: max x %d", bc.x1);

    nui_gfx_free_font(f);
    nui_wsi_destroy_window(W);
    printf("%s: %d/%d checks passed\n", fails ? "FAILED" : "OK", checks - fails, checks);
    return fails ? 1 : 0;
}
