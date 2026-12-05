// Automated checks for image loading (nui_gfx_load_image, from a file and from
// memory, and the SVG loaders): small PPM, SVG and garbage files written to the
// current directory and removed afterwards. A file that cannot be read or
// decoded gives NULL and a line on stderr, never a dialog. An SVG whose size is
// absurd is refused instead of overflowing the pixel buffer. No window, no
// display.
//
// Build (Developer prompt, repo root, after building the library):
//   cl /nologo /MD /Iinclude examples\nui_gfx_image_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_gfx_image_test.exe
// Linux (X11):
//   cc -Iinclude examples/nui_gfx_image_test.c build/libnativegui.a -lX11 -lm -o build/nui_gfx_image_test
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int write_file(const char* path, const void* data, size_t n) {
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    int ok = fwrite(data, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}

// 2x2 binary PPM: red, green / blue, white. Opaque, so every pixel has 0xFF in
// the top byte (the 'a << 24' that used to overflow an int).
static const unsigned char PPM[] = {
    'P', '6', '\n', '2', ' ', '2', '\n', '2', '5', '5', '\n',
    255, 0, 0,   0, 255, 0,
    0, 0, 255,   255, 255, 255,
};

static void check_ppm(const NuiImage* im, const char* what) {
    CHECK(im && im->w == 2 && im->h == 2 && im->pixels, "%s: 2x2 image", what);
    if (!im || !im->pixels || im->w != 2 || im->h != 2) return;
    CHECK(im->pixels[0] == 0xFFFF0000u && im->pixels[1] == 0xFF00FF00u &&
          im->pixels[2] == 0xFF0000FFu && im->pixels[3] == 0xFFFFFFFFu,
          "%s: pixels %08X %08X %08X %08X", what,
          (unsigned)im->pixels[0], (unsigned)im->pixels[1], (unsigned)im->pixels[2], (unsigned)im->pixels[3]);
}

int main(void) {
    const char* ppm = "nui_gfx_image_test.ppm";
    const char* svg = "nui_gfx_image_test.svg";
    const char* big = "nui_gfx_image_test_big.svg";
    const char* bad = "nui_gfx_image_test_bad.png";

    // Raster file and the same bytes from memory.
    CHECK(write_file(ppm, PPM, sizeof(PPM)), "write %s", ppm);
    NuiImage* im = nui_gfx_load_image(ppm);
    check_ppm(im, "load_image(ppm)");
    nui_gfx_free_image(im);
    im = nui_gfx_load_image_from_memory(PPM, (int)sizeof(PPM));
    check_ppm(im, "load_image_from_memory(ppm)");
    nui_gfx_free_image(im);

    // Errors: NULL (and a line on stderr), no dialog.
    CHECK(nui_gfx_load_image(NULL) == NULL, "NULL path");
    CHECK(nui_gfx_load_image("nui_gfx_image_test_missing.png") == NULL, "missing file -> NULL");
    static const unsigned char junk[] = "this is not an image at all";
    CHECK(write_file(bad, junk, sizeof(junk)), "write %s", bad);
    CHECK(nui_gfx_load_image(bad) == NULL, "garbage file -> NULL");
    CHECK(nui_gfx_load_image_from_memory(junk, (int)sizeof(junk)) == NULL, "garbage bytes -> NULL");
    CHECK(nui_gfx_load_image_from_memory(PPM, 0) == NULL, "empty buffer -> NULL");

    // SVG file: its own size, an opaque fill.
    static const char SVG[] =
        "<svg xmlns='http://www.w3.org/2000/svg' width='4' height='3'>"
        "<rect x='0' y='0' width='4' height='3' fill='#00ff00'/></svg>";
    CHECK(write_file(svg, SVG, sizeof(SVG) - 1), "write %s", svg);
    im = nui_gfx_load_image(svg);
    CHECK(im && im->w == 4 && im->h == 3 && im->pixels, "load_image(svg): 4x3 (%dx%d)", im ? im->w : -1, im ? im->h : -1);
    if (im && im->pixels && im->w == 4 && im->h == 3)
        CHECK(im->pixels[5] == 0xFF00FF00u, "load_image(svg): green inside (%08X)", (unsigned)im->pixels[5]);
    nui_gfx_free_image(im);

    // SVG whose declared size would need 40 GB: refused, not an int overflow
    // into a small buffer that nanosvg then writes past.
    static const char BIG[] =
        "<svg xmlns='http://www.w3.org/2000/svg' width='100000' height='100000'>"
        "<rect x='0' y='0' width='10' height='10' fill='red'/></svg>";
    CHECK(write_file(big, BIG, sizeof(BIG) - 1), "write %s", big);
    CHECK(nui_gfx_load_image(big) == NULL, "load_image(svg 100000x100000) refused");
    CHECK(nui_gfx_load_svg_from_memory(BIG, (int)sizeof(BIG) - 1, 0, 0) == NULL, "load_svg_from_memory(own size 100000x100000) refused");
    CHECK(nui_gfx_load_svg_from_memory(SVG, (int)sizeof(SVG) - 1, 100000, 100000) == NULL, "load_svg_from_memory(asked 100000x100000) refused");
    im = nui_gfx_load_svg_from_memory(BIG, (int)sizeof(BIG) - 1, 64, 64);
    CHECK(im && im->w == 64 && im->h == 64, "load_svg_from_memory(big SVG at 64x64) works");
    nui_gfx_free_image(im);

    remove(ppm);
    remove(svg);
    remove(big);
    remove(bad);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
