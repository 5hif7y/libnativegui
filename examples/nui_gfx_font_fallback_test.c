// Automated checks for the font fallback chain (feat/font-fallback):
// nui_gfx_font_has_glyph, nui_gfx_load_fallback_font, and that text the
// primary font cannot draw is drawn and measured with the fallback, on the
// primary's baseline, while ASCII stays with the primary. Hidden window.
// Skips when the system has no wide-coverage font. Win32 and X11.
//
// Build: CMake (NATIVEGUI_BUILD_EXAMPLES), or
//   cl /nologo /Iinclude examples\nui_gfx_font_fallback_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_gfx_font_fallback_test.exe
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static NuiWindow* W;
static uint32_t* snapshot(void) {
    int bw, bh;
    uint32_t* bb = nui_wsi_get_backbuffer(W, &bw, &bh);
    uint32_t* copy = (uint32_t*)malloc((size_t)bw * bh * 4);
    memcpy(copy, bb, (size_t)bw * bh * 4);
    return copy;
}
typedef struct { int x0, y0, x1, y1, n; } Box;
static Box ink(const uint32_t* px) {
    int bw, bh;
    nui_wsi_get_backbuffer(W, &bw, &bh);
    Box b = { bw, bh, -1, -1, 0 };
    for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++)
            if (((px[y * bw + x] >> 16) & 0xFF) < 0x80) {
                b.n++;
                if (x < b.x0) b.x0 = x;
                if (y < b.y0) b.y0 = y;
                if (x > b.x1) b.x1 = x;
                if (y > b.y1) b.y1 = y;
            }
    return b;
}
static int diff(const uint32_t* a, const uint32_t* b) {
    int bw, bh, n = 0;
    nui_wsi_get_backbuffer(W, &bw, &bh);
    for (int i = 0; i < bw * bh; i++) if ((a[i] & 0xFFFFFF) != (b[i] & 0xFFFFFF)) n++;
    return n;
}

#define ZHONG 0x4E2D /* 中 */

int main(void) {
    W = nui_wsi_create_window("nui_gfx_font_fallback_test", 240, 80);
    if (!W) { printf("FAIL: no window\n"); return 1; }
#ifdef _WIN32
    const char* latin = getenv("NUI_FONT") ? getenv("NUI_FONT") : "C:/Windows/Fonts/arial.ttf";
#else
    const char* latin = getenv("NUI_FONT") ? getenv("NUI_FONT") : "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf";
#endif
    NuiFont* primary = nui_gfx_load_font(latin, 20.0f);
    NuiFont* fb = nui_gfx_load_fallback_font(20.0f);
    const char* skip = !primary || !fb ? "fonts not available"
                     : nui_gfx_font_has_glyph(primary, ZHONG) ? "the primary font already has CJK" : NULL;
    if (skip) { // free what was loaded: LeakSanitizer fails the test otherwise
        printf("SKIP: %s\n", skip);
        if (primary) nui_gfx_free_font(primary);
        if (fb) nui_gfx_free_font(fb);
        nui_wsi_destroy_window(W);
        return 0;
    }

    CHECK(nui_gfx_font_has_glyph(primary, 'A'), "primary has 'A'");
    CHECK(nui_gfx_font_has_glyph(fb, ZHONG), "fallback has U+4E2D");

    const char* cjk = "\xE4\xB8\xAD\xE6\x96\x87"; // 中文
    int w_no = 0, w_fb = 0, w_mix = 0, w_a = 0, h = 0;
    nui_gfx_measure_text_utf8(primary, cjk, &w_no, &h);
    nui_gfx_measure_text_utf8(fb, cjk, &w_fb, &h);

    // Without a fallback: drawn with the primary (.notdef), unlike the fallback font.
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_draw_text_utf8(W, fb, 10, 10, cjk, 0xFF000000);
    uint32_t* ref = snapshot();
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_draw_text_utf8(W, primary, 10, 10, cjk, 0xFF000000);
    uint32_t* nofb = snapshot();
    CHECK(diff(ref, nofb) > 20, "without a fallback the glyphs differ (notdef): %d px", diff(ref, nofb));

    // With the fallback: measured as the fallback and drawn like it, on the
    // primary's baseline (shifted by the ascent difference).
    nui_gfx_set_font_fallback(primary, fb);
    int w_set = 0;
    nui_gfx_measure_text_utf8(primary, cjk, &w_set, &h);
    CHECK(w_set == w_fb, "CJK measured with the fallback: %d vs %d (notdef %d)", w_set, w_fb, w_no);
    int pa, pd, pl, fa, fd, fl;
    nui_gfx_get_font_metrics(primary, &pa, &pd, &pl);
    nui_gfx_get_font_metrics(fb, &fa, &fd, &fl);
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_draw_text_utf8(W, fb, 10, 10 + pa - fa, cjk, 0xFF000000);
    free(ref);
    ref = snapshot();
    nui_gfx_clear(W, 0xFFFFFF);
    nui_gfx_draw_text_utf8(W, primary, 10, 10, cjk, 0xFF000000);
    uint32_t* withfb = snapshot();
    // Same glyphs, possibly 1 px apart vertically (each font rounds its ascent).
    Box br = ink(ref), bw2 = ink(withfb);
    CHECK(br.x0 == bw2.x0 && br.x1 == bw2.x1 && abs(br.y0 - bw2.y0) <= 1 && abs(br.y1 - bw2.y1) <= 1,
          "drawn with the fallback on the primary baseline: (%d,%d)-(%d,%d) vs (%d,%d)-(%d,%d)",
          bw2.x0, bw2.y0, bw2.x1, bw2.y1, br.x0, br.y0, br.x1, br.y1);
    CHECK(abs(br.n - bw2.n) * 20 <= br.n, "same amount of ink: %d vs %d", bw2.n, br.n);

    // Mixed text: ASCII from the primary, CJK from the fallback.
    nui_gfx_measure_text_utf8(primary, "A", &w_a, &h);
    nui_gfx_measure_text_utf8(primary, "A\xE4\xB8\xAD", &w_mix, &h);
    int w_z = 0;
    nui_gfx_measure_text_utf8(fb, "\xE4\xB8\xAD", &w_z, &h);
    CHECK(w_mix == w_a + w_z, "mixed width = primary 'A' + fallback CJK: %d vs %d + %d", w_mix, w_a, w_z);

    // Clearing the fallback restores the old behavior; a self-fallback is ignored.
    nui_gfx_set_font_fallback(primary, NULL);
    nui_gfx_set_font_fallback(primary, primary);
    nui_gfx_measure_text_utf8(primary, cjk, &w_set, &h);
    CHECK(w_set == w_no, "fallback removed: %d vs %d", w_set, w_no);

    free(ref); free(nofb); free(withfb);
    nui_gfx_free_font(primary);
    nui_gfx_free_font(fb);
    nui_wsi_destroy_window(W);
    printf("%s: %d/%d checks passed\n", fails ? "FAILED" : "OK", checks - fails, checks);
    return fails ? 1 : 0;
}
