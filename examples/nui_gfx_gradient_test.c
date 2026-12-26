// Automated pixel checks for nui_gfx_fill_polygon_gradient (feat/gradient-fill):
// endpoints take the end stops, the midpoint interpolates, a decreasing
// channel stays in range (regression for a signed-interpolation bug), a
// middle stop is honoured, and a degenerate axis falls back to a solid fill.
// Draws into the backbuffer of a window that is never shown. Win32 and X11.
//
// Build (Developer prompt, repo root, after building the library):
//   cl /nologo /Iinclude examples\nui_gfx_gradient_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_gfx_gradient_test.exe
// Linux (X11):
//   cc -Iinclude examples/nui_gfx_gradient_test.c build/libnativegui.a -lX11 -lm -o build/nui_gfx_gradient_test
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
static unsigned R(uint32_t c) { return (c >> 16) & 0xFF; }
static unsigned G(uint32_t c) { return (c >> 8) & 0xFF; }
static unsigned B(uint32_t c) { return c & 0xFF; }
static int near(int a, int b, int tol) { int d = a - b; if (d < 0) d = -d; return d <= tol; }

int main(void) {
    W = nui_wsi_create_window("nui_gfx_gradient_test", 200, 120);
    if (!W) { printf("FAIL: no window\n"); return 1; }

    // Rectangle (20,20)..(180,100), filled with a horizontal gradient.
    float rect[8] = {20, 20, 180, 20, 180, 100, 20, 100};

    // 1) Two-stop red->blue, axis left (20) -> right (180).
    {
        nui_gfx_clear(W, 0xFFFFFF);
        float off[2] = {0.0f, 1.0f};
        uint32_t col[2] = {0xFFFF0000, 0xFF0000FF};
        nui_gfx_fill_polygon_gradient(W, rect, 4, 20, 60, 180, 60, off, col, 2);
        uint32_t left = px(23, 60), mid = px(100, 60), right = px(177, 60);
        CHECK(R(left) > 0xF0 && B(left) < 0x10, "left edge is red: %06x", left);
        CHECK(B(right) > 0xF0 && R(right) < 0x10, "right edge is blue: %06x", right);
        CHECK(near(R(mid), 128, 24) && near(B(mid), 128, 24), "midpoint is purple: %06x", mid);
        CHECK(R(px(60, 60)) > R(mid) && B(px(60, 60)) < B(mid), "red falls / blue rises left->right");
    }

    // 2) Decreasing channels: green->yellow (G and B of the delta go down/up
    //    with sign); every pixel must stay a valid in-range colour, no wrap.
    {
        nui_gfx_clear(W, 0xFFFFFF);
        float off[2] = {0.0f, 1.0f};
        uint32_t col[2] = {0xFF11AA55, 0xFFFFEE00}; // B 0x55 -> 0x00 (decreasing)
        nui_gfx_fill_polygon_gradient(W, rect, 4, 20, 60, 180, 60, off, col, 2);
        for (int x = 25; x < 180; x += 10) {
            uint32_t c = px(x, 60);
            CHECK(R(c) >= 0x11 && R(c) <= 0xFF && G(c) >= 0xAA - 2 && B(c) <= 0x55 + 2,
                  "in-range along green->yellow at x=%d: %06x", x, c);
        }
        // Blue decreases monotonically (0x55 at left to 0 at right).
        CHECK(B(px(25, 60)) > B(px(175, 60)), "blue decreases: %02x -> %02x", B(px(25, 60)), B(px(175, 60)));
    }

    // 3) Three stops red@0, green@0.5, blue@1: the middle is green.
    {
        nui_gfx_clear(W, 0xFFFFFF);
        float off[3] = {0.0f, 0.5f, 1.0f};
        uint32_t col[3] = {0xFFFF0000, 0xFF00FF00, 0xFF0000FF};
        nui_gfx_fill_polygon_gradient(W, rect, 4, 20, 60, 180, 60, off, col, 3);
        uint32_t mid = px(100, 60);
        CHECK(G(mid) > 0xC0 && R(mid) < 0x40 && B(mid) < 0x40, "middle stop is green: %06x", mid);
    }

    // 4) Degenerate axis -> solid fill of the first stop.
    {
        nui_gfx_clear(W, 0xFFFFFF);
        float off[2] = {0.0f, 1.0f};
        uint32_t col[2] = {0xFF2277DD, 0xFFFFFFFF};
        nui_gfx_fill_polygon_gradient(W, rect, 4, 50, 60, 50, 60, off, col, 2);
        CHECK(px(30, 60) == 0x2277DD && px(170, 60) == 0x2277DD, "degenerate axis = solid first stop: %06x %06x", px(30, 60), px(170, 60));
    }

    nui_wsi_destroy_window(W);
    printf("%s: %d checks, %d failures\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails ? 1 : 0;
}
