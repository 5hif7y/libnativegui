// Automated checks for em-sized fonts (feat/font-em-size):
// nui_gfx_load_font_em and nui_gfx_load_fallback_font_em load a font whose
// em square is the requested size, i.e. at the ascent - descent height
// em * (ascent - descent) / unitsPerEm, and draw exactly like
// nui_gfx_load_font at that height. Skips when the system font is missing.
//
// Build: CMake (NATIVEGUI_BUILD_EXAMPLES), or
//   cl /nologo /Iinclude examples\nui_gfx_font_em_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_gfx_font_em_test.exe
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "nui.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void) {
#ifdef _WIN32
    const char* path = getenv("NUI_FONT") ? getenv("NUI_FONT") : "C:/Windows/Fonts/segoeui.ttf";
#else
    const char* path = getenv("NUI_FONT") ? getenv("NUI_FONT") : "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
#endif
    NuiFont* em = nui_gfx_load_font_em(path, 40.0f);
    if (!em) { printf("SKIP: %s not available\n", path); return 0; }

    // Every common UI font has ascent - descent larger than its em square
    // (Segoe UI 1.33, DejaVu Sans 1.16, Arial 1.15).
    int asc = 0, desc = 0, lh = 0;
    nui_gfx_get_font_metrics(em, &asc, &desc, &lh);
    int height = asc - desc;
    CHECK(height > 42 && height < 64, "em 40 gives ascent-descent %d, want 42..64", height);

    // Same glyphs as nui_gfx_load_font at that height.
    NuiFont* by_height = nui_gfx_load_font(path, (float)height);
    CHECK(by_height != NULL, "load_font at %d", height);
    if (by_height) {
        int w1 = 0, h1 = 0, w2 = 0, h2 = 0;
        nui_gfx_measure_text_utf8(em, "Hamburgefonstiv 0123", &w1, &h1);
        nui_gfx_measure_text_utf8(by_height, "Hamburgefonstiv 0123", &w2, &h2);
        CHECK(abs(w1 - w2) <= 2, "width em %d vs by height %d", w1, w2);
        nui_gfx_free_font(by_height);
    }

    // Twice the em, twice the text.
    NuiFont* em2 = nui_gfx_load_font_em(path, 80.0f);
    CHECK(em2 != NULL, "em 80");
    if (em2) {
        int w1 = 0, h1 = 0, w2 = 0, h2 = 0;
        nui_gfx_measure_text_utf8(em, "Hamburgefonstiv", &w1, &h1);
        nui_gfx_measure_text_utf8(em2, "Hamburgefonstiv", &w2, &h2);
        CHECK(fabs((double)w2 / w1 - 2.0) < 0.05, "em 80 / em 40 width ratio %.3f", (double)w2 / w1);
        nui_gfx_free_font(em2);
    }
    nui_gfx_free_font(em);

    CHECK(nui_gfx_load_font_em("no/such/font.ttf", 20.0f) == NULL, "missing file gives NULL");

    NuiFont* fb = nui_gfx_load_fallback_font_em(40.0f);
    if (fb) {
        nui_gfx_get_font_metrics(fb, &asc, &desc, &lh);
        CHECK(asc - desc > 40, "fallback em 40 gives ascent-descent %d", asc - desc);
        nui_gfx_free_font(fb);
    } else {
        printf("note: no fallback font, fallback check skipped\n");
    }

    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
