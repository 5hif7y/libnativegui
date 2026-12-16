// Automated checks for the text backends: stb_truetype (the default) and,
// in a library built with NATIVEGUI_FREETYPE, FreeType (+ HarfBuzz). The
// sanity checks (metrics, widths, ink inside the line box, clip, UTF-8 vs
// wide) run on every font the build has; with FreeType built in, the same
// font file is also loaded with each backend and their metrics, widths and
// glyph ink are compared, and shaping is checked (combining marks;
// ligatures with $NUI_TEST_LIGA_FONT or Cascadia Code, skipped if missing;
// a 1-bit Windows .fon font, $NUI_TEST_BITMAP_FONT or MS Sans Serif).
// Never shows the window. Font: $NUI_TEST_FONT or the platform default.
// The old GW_TEST_* names of these variables also work.
//
// Build (Developer prompt, repo root, after building the library):
//   cl /nologo /MD /Iinclude examples\nui_gfx_text_test.c build\Release\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_gfx_text_test.exe
//   NATIVEGUI_FREETYPE=ON (vcpkg): also <vcpkg>\installed\x64-windows\lib\freetype.lib harfbuzz.lib;
//   run with <vcpkg>\installed\x64-windows\bin on PATH.
// Linux (X11):
//   cc -Iinclude examples/nui_gfx_text_test.c build/libnativegui.a -lX11 -lm -o build/nui_gfx_text_test
//   NATIVEGUI_FREETYPE=ON: also -lfreetype -lharfbuzz
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui.h"
#include "nui_internal.h" // the text backend hooks

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* Test font: $NUI_TEST_FONT (or the old $GW_TEST_FONT), else a platform default. */
static const char* test_font(void) {
    static char cached[1024];
    const char* f = getenv("NUI_TEST_FONT");
    if (!f || !*f) f = getenv("GW_TEST_FONT"); // the name before nui_
    if (f && *f) return f;
    if (!cached[0]) {
        char* found = nui_gfx_find_system_font(NUI_GFX_FONT_UI);
        if (found) {
            snprintf(cached, sizeof(cached), "%s", found);
            nui_wsi_free(found);
        }
    }
    if (cached[0]) return cached;
#ifdef _WIN32
    return "C:\\Windows\\Fonts\\segoeui.ttf";
#else
    return "/usr/share/fonts/TTF/DejaVuSans.ttf";
#endif
}

/* First readable file of an environment variable (or its old name) and a
   list of paths. */
static const char* find_font(const char* env, const char* old_env, const char* const* paths) {
    const char* e = getenv(env);
    if (!e || !*e) e = getenv(old_env);
    if (e && *e) return e;
    for (int i = 0; paths[i]; i++) {
        FILE* f = fopen(paths[i], "rb");
        if (f) { fclose(f); return paths[i]; }
    }
    return NULL;
}

static unsigned char* read_file(const char* path, int* len) {
    *len = 0;
    FILE* f = path ? fopen(path, "rb") : NULL;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char* data = n > 0 ? (unsigned char*)malloc((size_t)n) : NULL;
    if (data && fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); data = NULL; }
    fclose(f);
    if (data) *len = (int)n;
    return data;
}

static int iabs(int v) { return v < 0 ? -v : v; }

/* ---- reading back what was drawn: black text on white -------------------- */

#define W 640
#define H 240

typedef struct {
    int x0, y0, x1, y1; // ink bounding box, [x0, x1) x [y0, y1); x0 = x1 = 0 when empty
    int count;          // pixels with any ink
    long sum;           // total darkness (0..255 per pixel)
    int pure;           // 1 if every inked pixel is fully dark (1-bit glyphs)
} Ink;

static int darkness(NuiWindow* w, int x, int y) {
    int bw, bh;
    uint32_t* bb = nui_wsi_get_backbuffer(w, &bw, &bh);
    return 255 - (int)(bb[y * bw + x] & 0xFF);
}

// Ink of the pixels at least min_dark dark (1 = any ink).
static Ink ink_at(NuiWindow* w, int rx, int ry, int rw, int rh, int min_dark) {
    Ink k;
    memset(&k, 0, sizeof(k));
    k.pure = 1;
    k.x0 = rx + rw; k.y0 = ry + rh;
    for (int y = ry; y < ry + rh; y++) for (int x = rx; x < rx + rw; x++) {
        int d = darkness(w, x, y);
        if (d < min_dark) continue;
        k.count++;
        k.sum += d;
        if (d != 255) k.pure = 0;
        if (x < k.x0) k.x0 = x;
        if (y < k.y0) k.y0 = y;
        if (x + 1 > k.x1) k.x1 = x + 1;
        if (y + 1 > k.y1) k.y1 = y + 1;
    }
    if (!k.count) k.x0 = k.x1 = k.y0 = k.y1 = 0;
    return k;
}

static Ink ink_in(NuiWindow* w, int rx, int ry, int rw, int rh) {
    return ink_at(w, rx, ry, rw, rh, 1);
}

static Ink draw_ink(NuiWindow* w, NuiFont* f, int x, int y, const char* s) {
    nui_gfx_clear(w, 0xFFFFFF);
    nui_gfx_draw_text_utf8(w, f, x, y, s, 0x000000);
    return ink_in(w, 0, 0, W, H);
}

static int text_w(NuiFont* f, const char* s) {
    int w = 0, h = 0;
    nui_gfx_measure_text_utf8(f, s, &w, &h);
    return w;
}

/* ---- checks every backend must pass -------------------------------------- */

static void check_font(NuiWindow* w, NuiFont* f, const char* name) {
    int a, d, lh, tw, th;
    nui_gfx_get_font_metrics(f, &a, &d, &lh);
    CHECK(a > 0 && d < 0 && lh >= a - d && lh <= 2 * (a - d), "%s: metrics %d %d %d", name, a, d, lh);

    const char* hello = "Hello, World";
    nui_gfx_measure_text_utf8(f, hello, &tw, &th);
    CHECK(tw > 0 && iabs(th - lh) <= 1, "%s: measure %d x %d (line %d)", name, tw, th, lh);
    CHECK(text_w(f, "Hello, World!") > tw, "%s: longer text is wider", name);
    CHECK(text_w(f, "") == 0, "%s: empty text has no width", name);

    int ww = 0, wh = 0;
    nui_gfx_measure_text(f, L"Gr\x00fc\x00df" L"e \x20ac", &ww, &wh);
    CHECK(ww == text_w(f, "Gr\xc3\xbc\xc3\x9f" "e \xe2\x82\xac") && ww > 0, "%s: UTF-8 vs wide width %d", name, ww);

    int sp = text_w(f, " ");
    CHECK(sp > 0 && iabs(text_w(f, "\t") - 4 * sp) <= 2, "%s: tab = 4 spaces (%d, space %d)", name, text_w(f, "\t"), sp);

    // Over the 256-codepoint stack buffer: widths still add up.
    char longs[4 * 75 + 1];
    for (int i = 0; i < 75; i++) memcpy(longs + 4 * i, "abc ", 4);
    longs[4 * 75] = 0;
    int w4 = text_w(f, "abc "), wl = text_w(f, longs);
    CHECK(iabs(wl - 75 * w4) <= 75 * w4 / 50 + 2, "%s: long text %d vs 75 x %d", name, wl, w4);

    // Ink of a line drawn at (20, 30) stays inside its box: from x to
    // x + width and from y to y + ascent - descent; "H" sits on the baseline.
    Ink k = draw_ink(w, f, 20, 30, hello);
    CHECK(k.count > 30, "%s: text draws (%d pixels)", name, k.count);
    CHECK(k.x0 >= 19 && k.x1 <= 20 + tw + 2 && k.y0 >= 30 && k.y1 <= 30 + a - d + 1,
          "%s: ink [%d,%d)x[%d,%d) inside the box [20,%d)x[30,%d)", name, k.x0, k.x1, k.y0, k.y1, 20 + tw, 30 + a - d);
    Ink hk = draw_ink(w, f, 20, 30, "H");
    CHECK(iabs(hk.y1 - (30 + a)) <= 1 && hk.y0 < 30 + a / 2, "%s: 'H' rows [%d,%d), baseline %d", name, hk.y0, hk.y1, 30 + a);

    // Drawing is repeatable (glyph caches) and the clip rect is honoured.
    Ink k2 = draw_ink(w, f, 20, 30, hello);
    CHECK(k2.sum == k.sum && k2.count == k.count, "%s: same text, same pixels (%ld vs %ld)", name, k.sum, k2.sum);
    nui_gfx_clear(w, 0xFFFFFF);
    nui_gfx_set_clip_rect(w, 0, 0, 20 + tw / 2, H);
    nui_gfx_draw_text_utf8(w, f, 20, 30, hello, 0x000000);
    nui_gfx_reset_clip_rect(w);
    Ink in = ink_in(w, 0, 0, 20 + tw / 2, H), out = ink_in(w, 20 + tw / 2, 0, W - (20 + tw / 2), H);
    CHECK(in.count > 0 && out.count == 0, "%s: clip, in %d out %d", name, in.count, out.count);

    // Color: red over white keeps R at 255 and G = B.
    nui_gfx_clear(w, 0xFFFFFF);
    nui_gfx_draw_text_utf8(w, f, 20, 30, "HHH", 0xFF0000);
    int red = 0, off = 0, bw, bh;
    uint32_t* bb = nui_wsi_get_backbuffer(w, &bw, &bh);
    for (int i = 0; i < bw * bh; i++) {
        uint32_t p = bb[i] & 0xFFFFFF;
        if (p == 0xFFFFFF) continue;
        unsigned r = p >> 16, g = (p >> 8) & 0xFF, b = p & 0xFF;
        if (r == 255 && g == b && g < 128) red++;
        if (r != 255 || g != b) off++;
    }
    CHECK(red > 0 && off == 0, "%s: red text (%d strong, %d off-color)", name, red, off);

    // Beyond ASCII (Greek, Cyrillic, euro sign).
    Ink u = draw_ink(w, f, 20, 30, "\xce\xa9\xd0\xb6\xe2\x82\xac");
    CHECK(u.count > 10, "%s: non-ASCII glyphs draw (%d pixels)", name, u.count);
}

/* ---- stb_truetype and FreeType side by side ------------------------------ */

static int close_to(int v, int ref, int pct, int slack) {
    return iabs(v - ref) <= iabs(ref) * pct / 100 + slack;
}

// Fraction (in %) of b's strong ink (>= 128) that has some ink in a within 1 px.
static int overlap_pct(const unsigned char* a, const unsigned char* b, int rw, int rh) {
    int strong = 0, hit = 0;
    for (int y = 0; y < rh; y++) for (int x = 0; x < rw; x++) {
        if (b[y * rw + x] < 128) continue;
        strong++;
        int found = 0;
        for (int dy = -1; dy <= 1 && !found; dy++) for (int dx = -1; dx <= 1 && !found; dx++) {
            int xx = x + dx, yy = y + dy;
            if (xx >= 0 && yy >= 0 && xx < rw && yy < rh && a[yy * rw + xx]) found = 1;
        }
        hit += found;
    }
    return strong ? hit * 100 / strong : 0;
}

// Draws s at (10, 10); *k is the box of its solid ink (darkness >= 96: the
// faint antialiased fringe moves with hinting) with the total ink of all.
static void grab(NuiWindow* w, NuiFont* f, const char* s, int rw, int rh, unsigned char* out, Ink* k) {
    long sum = draw_ink(w, f, 10, 10, s).sum;
    *k = ink_at(w, 0, 0, W, H, 96);
    k->sum = sum;
    for (int y = 0; y < rh; y++) for (int x = 0; x < rw; x++) out[y * rw + x] = (unsigned char)darkness(w, x, y);
}

static void compare_backends(NuiWindow* w, NuiFont* stb, NuiFont* ft, float size) {
    int as, ds, ls, af, df, lf;
    nui_gfx_get_font_metrics(stb, &as, &ds, &ls);
    nui_gfx_get_font_metrics(ft, &af, &df, &lf);
    printf("size %4.1f  metrics stb %d %d %d  ft %d %d %d\n", size, as, ds, ls, af, df, lf);
    CHECK(close_to(af, as, 10, 1) && close_to(df, ds, 10, 1) && close_to(lf, ls, 10, 1),
          "size %.0f: metrics stb %d %d %d vs ft %d %d %d", size, as, ds, ls, af, df, lf);

    const char* texts[] = { "Hello, World", "The quick brown fox jumps over the lazy dog",
                            "0123456789", "Gr\xc3\xbc\xc3\x9f" "e \xe2\x82\xac", NULL };
    // stb_truetype rounds every advance down, FreeType adds them up in
    // 1/64 px: FreeType may be up to a pixel per character wider.
    const int chars[] = { 12, 43, 10, 7 };
    for (int i = 0; texts[i]; i++) {
        int s = text_w(stb, texts[i]), f = text_w(ft, texts[i]);
        printf("size %4.1f  width stb %4d  ft %4d  \"%s\"\n", size, s, f, texts[i]);
        CHECK(f >= s - s / 20 - 2 && f <= s + s / 20 + chars[i] + 2,
              "size %.0f: width of \"%s\": stb %d ft %d", size, texts[i], s, f);
    }

    // Single glyphs at the same spot: the same box (within 2 px), similar
    // amount of ink, and the FreeType outline over the stb one.
    enum { RW = 80, RH = 80 };
    static unsigned char ps[RW * RH], pf[RW * RH];
    const char* glyphs[] = { "H", "g", "@", "W", "\xc3\xa9", "8", NULL };
    for (int i = 0; glyphs[i]; i++) {
        Ink ks, kf;
        grab(w, stb, glyphs[i], RW, RH, ps, &ks);
        grab(w, ft, glyphs[i], RW, RH, pf, &kf);
        int ov = overlap_pct(ps, pf, RW, RH);
        long ratio = ks.sum ? kf.sum * 100 / ks.sum : 0;
        CHECK(ks.count && kf.count && iabs(ks.x0 - kf.x0) <= 2 && iabs(ks.x1 - kf.x1) <= 2 &&
              iabs(ks.y0 - kf.y0) <= 2 && iabs(ks.y1 - kf.y1) <= 2,
              "size %.0f '%s': box stb [%d,%d)x[%d,%d) ft [%d,%d)x[%d,%d)", size, glyphs[i],
              ks.x0, ks.x1, ks.y0, ks.y1, kf.x0, kf.x1, kf.y0, kf.y1);
        CHECK(ratio >= 70 && ratio <= 140 && ov >= 90, "size %.0f '%s': ink ft/stb %ld%%, overlap %d%%", size, glyphs[i], ratio, ov);
    }
}

/* ---- shaping (HarfBuzz) -------------------------------------------------- */

// Draws s whole and then one character at a time (each at its measured
// offset); returns how many pixels differ.
static int ligature_diff(NuiWindow* w, NuiFont* f, const char* s) {
    static uint32_t whole[W * H];
    int bw, bh;
    nui_gfx_clear(w, 0xFFFFFF);
    nui_gfx_draw_text_utf8(w, f, 10, 10, s, 0x000000);
    memcpy(whole, nui_wsi_get_backbuffer(w, &bw, &bh), sizeof(whole));
    nui_gfx_clear(w, 0xFFFFFF);
    char pre[16], one[2] = { 0, 0 };
    int n = (int)strlen(s);
    for (int i = 0; i < n && i < 15; i++) {
        memcpy(pre, s, (size_t)i);
        pre[i] = 0;
        one[0] = s[i];
        nui_gfx_draw_text_utf8(w, f, 10 + text_w(f, pre), 10, one, 0x000000);
    }
    uint32_t* bb = nui_wsi_get_backbuffer(w, &bw, &bh);
    int diff = 0;
    for (int i = 0; i < W * H; i++) diff += (bb[i] & 0xFFFFFF) != (whole[i] & 0xFFFFFF);
    return diff;
}

static void check_shaping(NuiWindow* w, NuiFont* ft) {
    // e + U+0301 COMBINING ACUTE is laid out like the precomposed e-acute.
    int dec = text_w(ft, "e\xcc\x81"), pre = text_w(ft, "\xc3\xa9");
    Ink kd = draw_ink(w, ft, 20, 30, "e\xcc\x81");
    Ink kp = draw_ink(w, ft, 20, 30, "\xc3\xa9");
    CHECK(iabs(dec - pre) <= 1 && iabs(kd.y0 - kp.y0) <= 1 && iabs(kd.x0 - kp.x0) <= 1 && iabs(kd.x1 - kp.x1) <= 1,
          "combining mark: width %d vs %d, ink [%d,%d)x%d vs [%d,%d)x%d", dec, pre, kd.x0, kd.x1, kd.y0, kp.x0, kp.x1, kp.y0);

    static const char* liga_paths[] = {
#ifdef _WIN32
        "C:\\Windows\\Fonts\\CascadiaCode.ttf",
#else
        "/usr/share/fonts/TTF/CascadiaCode.ttf",
        "/usr/share/fonts/TTF/FiraCode-Regular.ttf",
        "/mnt/c/Windows/Fonts/CascadiaCode.ttf",
#endif
        NULL };
    const char* lp = find_font("NUI_TEST_LIGA_FONT", "GW_TEST_LIGA_FONT", liga_paths);
    int len = 0;
    unsigned char* data = read_file(lp, &len);
    if (!data) {
        printf("ligatures: no font with ligatures (NUI_TEST_LIGA_FONT), skipped\n");
        return;
    }
    NuiFont* lft = nui__gfx_load_font_from_memory_with(data, len, 20.0f, NUI__GFX_TEXT_FREETYPE);
    NuiFont* lstb = nui__gfx_load_font_from_memory_with(data, len, 20.0f, NUI__GFX_TEXT_STB);
    free(data);
    CHECK(lft && lstb, "ligature font %s loads with both backends", lp);
    if (lft && lstb) {
        const char* seqs[] = { "=>", "!=", "->", "<=", NULL };
        int shaped = 0, plain = 0;
        for (int i = 0; seqs[i]; i++) {
            int df = ligature_diff(w, lft, seqs[i]), ds = ligature_diff(w, lstb, seqs[i]);
            printf("ligature \"%s\": %d pixels differ with FreeType+HarfBuzz, %d with stb\n", seqs[i], df, ds);
            shaped += df > 0;
            plain += ds > 0;
            CHECK(iabs(text_w(lft, seqs[i]) - text_w(lft, "==")) <= 1, "\"%s\" keeps two cells", seqs[i]);
        }
        CHECK(shaped >= 2, "ligatures replace glyphs (%d of 4) (%s)", shaped, lp);
        CHECK(plain == 0, "stb_truetype draws one glyph per character (%d differ)", plain);
    }
    nui_gfx_free_font(lft);
    nui_gfx_free_font(lstb);
}

// A bitmap-only font (Windows .fon, 1-bit glyphs): FreeType only.
static void check_bitmap_font(NuiWindow* w) {
    static const char* paths[] = {
#ifdef _WIN32
        "C:\\Windows\\Fonts\\sserife.fon",
#else
        "/mnt/c/Windows/Fonts/sserife.fon",
#endif
        NULL };
    const char* bp = find_font("NUI_TEST_BITMAP_FONT", "GW_TEST_BITMAP_FONT", paths);
    int len = 0;
    unsigned char* data = read_file(bp, &len);
    if (!data) {
        printf("bitmap font: none found (NUI_TEST_BITMAP_FONT), skipped\n");
        return;
    }
    printf("bitmap font %s (stb_truetype is expected to refuse it)\n", bp);
    NuiFont* stb = nui__gfx_load_font_from_memory_with(data, len, 16.0f, NUI__GFX_TEXT_STB);
    NuiFont* def = nui_gfx_load_font_from_memory(data, len, 16.0f);
    free(data);
    CHECK(stb == NULL, "stb_truetype cannot read %s", bp);
    CHECK(def && nui__gfx_font_backend(def) == NUI__GFX_TEXT_FREETYPE, "bitmap font %s with FreeType, unshaped (%d)", bp, nui__gfx_font_backend(def));
    if (def) {
        int a, d, lh;
        nui_gfx_get_font_metrics(def, &a, &d, &lh);
        Ink k = draw_ink(w, def, 20, 30, "Hello");
        CHECK(a > 0 && lh >= a - d && k.count > 20 && k.pure && k.y0 >= 30 && k.y1 <= 30 + a - d && k.x1 <= 20 + text_w(def, "Hello") + 1,
              "bitmap font: metrics %d %d %d, %d pixels (all solid: %d) in [%d,%d)x[%d,%d)", a, d, lh, k.count, k.pure, k.x0, k.x1, k.y0, k.y1);
    }
    nui_gfx_free_font(stb);
    nui_gfx_free_font(def);
}

// A font collection (.ttc): both backends open its first font.
static void check_collection(NuiWindow* w) {
    static const char* paths[] = {
#ifdef _WIN32
        "C:\\Windows\\Fonts\\msgothic.ttc",
        "C:\\Windows\\Fonts\\msyh.ttc",
#else
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "/mnt/c/Windows/Fonts/msgothic.ttc",
#endif
        NULL };
    const char* cp = find_font("NUI_TEST_TTC_FONT", "GW_TEST_TTC_FONT", paths);
    int len = 0;
    unsigned char* data = read_file(cp, &len);
    if (!data) {
        printf("font collection: none found (NUI_TEST_TTC_FONT), skipped\n");
        return;
    }
    NuiFont* stb = nui__gfx_load_font_from_memory_with(data, len, 16.0f, NUI__GFX_TEXT_STB);
    NuiFont* def = nui_gfx_load_font_from_memory(data, len, 16.0f);
    free(data);
    CHECK(stb && def, "collection %s opens (stb_truetype %d, default %d)", cp, stb != NULL, def != NULL);
    if (stb) {
        Ink k = draw_ink(w, stb, 20, 30, "\xe4\xb8\xad");   // U+4E2D
        CHECK(k.count > 20, "collection: a CJK glyph from its first font (%d pixels)", k.count);
    }
    nui_gfx_free_font(stb);
    nui_gfx_free_font(def);
}

// nui_gfx_draw_text takes wchar_t (UTF-16 on Win32, UTF-32 elsewhere): it
// draws the same pixels as nui_gfx_draw_text_utf8 for the same text, a
// character outside the BMP (a surrogate pair on Win32) included.
static void check_wide(NuiWindow* w, NuiFont* f) {
    static const wchar_t* wide[] = { L"Hello, World", L"A\u00f1\u20ac", L"x\U0001F600y" };
    static const char* utf8[] = { "Hello, World", "A\xc3\xb1\xe2\x82\xac", "x\xf0\x9f\x98\x80y" };
    int bw = 0, bh = 0;
    nui_wsi_get_backbuffer(w, &bw, &bh);
    size_t n = (size_t)bw * bh;
    uint32_t* a = (uint32_t*)malloc(n * sizeof(uint32_t));
    if (!a) return;
    for (int i = 0; i < 3; i++) {
        nui_gfx_clear(w, 0xFFFFFF);
        nui_gfx_draw_text(w, f, 4, 4, wide[i], 0x000000);
        memcpy(a, nui_wsi_get_backbuffer(w, &bw, &bh), n * sizeof(uint32_t));
        nui_gfx_clear(w, 0xFFFFFF);
        nui_gfx_draw_text_utf8(w, f, 4, 4, utf8[i], 0x000000);
        const uint32_t* b = nui_wsi_get_backbuffer(w, &bw, &bh);
        size_t inked = 0;
        for (size_t k = 0; k < n; k++) if ((a[k] & 0xFFFFFF) != 0xFFFFFF) inked++;
        CHECK(inked > 0 && memcmp(a, b, n * sizeof(uint32_t)) == 0, "draw_text(wchar_t) = draw_text_utf8, text %d (%zu inked pixels)", i, inked);
    }
    free(a);
    nui_gfx_draw_text(w, NULL, 0, 0, L"x", 0);
    nui_gfx_draw_text(w, f, 0, 0, NULL, 0);
    nui_gfx_draw_text(NULL, f, 0, 0, L"x", 0);
}

int main(void) {
    NuiWindow* w = nui_wsi_create_window("nui_gfx_text_test", W, H);
    CHECK(w != NULL, "window");
    if (!w) { printf("%d checks, %d failures\n", checks, fails); return 1; }

    int backends = nui__gfx_text_backends();
    printf("text backends built in: stb_truetype%s%s\n",
           (backends & NUI__GFX_TEXT_FREETYPE) ? ", FreeType" : "", (backends & NUI__GFX_TEXT_HARFBUZZ) ? " + HarfBuzz" : "");
    int len = 0;
    unsigned char* data = read_file(test_font(), &len);
    CHECK(data != NULL, "read %s", test_font());
    if (!data) { printf("%d checks, %d failures\n", checks, fails); return 1; }

    // The default backend: FreeType when built in.
    NuiFont* def = nui_gfx_load_font_from_memory(data, len, 16.0f);
    NuiFont* file = nui_gfx_load_font(test_font(), 16.0f);
    int want = (backends & NUI__GFX_TEXT_FREETYPE) ? NUI__GFX_TEXT_FREETYPE : NUI__GFX_TEXT_STB;
    CHECK(def && file && (nui__gfx_font_backend(def) & want) && (nui__gfx_font_backend(file) & want),
          "default backend %d (font %d)", want, def ? nui__gfx_font_backend(def) : 0);
    if (def) check_font(w, def, "default");
    if (def && file) CHECK(text_w(def, "Hello, World") == text_w(file, "Hello, World"), "file = memory");
    if (def) check_wide(w, def);
    check_collection(w);
    nui_gfx_free_font(file);

    NuiFont* stb = nui__gfx_load_font_from_memory_with(data, len, 16.0f, NUI__GFX_TEXT_STB);
    NuiFont* ft = nui__gfx_load_font_from_memory_with(data, len, 16.0f, NUI__GFX_TEXT_FREETYPE);
    CHECK(stb && nui__gfx_font_backend(stb) == NUI__GFX_TEXT_STB, "stb_truetype on request");
    if (!(backends & NUI__GFX_TEXT_FREETYPE)) {
        CHECK(ft == NULL, "no FreeType font without NATIVEGUI_FREETYPE");
        printf("FreeType backend not built in: comparisons skipped\n");
    } else {
        CHECK(ft && (nui__gfx_font_backend(ft) & NUI__GFX_TEXT_FREETYPE), "FreeType on request");
        if (stb) check_font(w, stb, "stb");
        if (ft) check_font(w, ft, "freetype");
        const float sizes[] = { 12.0f, 16.0f, 24.0f, 32.0f };
        for (int i = 0; i < 4; i++) {
            NuiFont* s = nui__gfx_load_font_from_memory_with(data, len, sizes[i], NUI__GFX_TEXT_STB);
            NuiFont* f = nui__gfx_load_font_from_memory_with(data, len, sizes[i], NUI__GFX_TEXT_FREETYPE);
            CHECK(s && f, "size %.0f loads with both", sizes[i]);
            if (s && f) compare_backends(w, s, f, sizes[i]);
            nui_gfx_free_font(s);
            nui_gfx_free_font(f);
        }
        if (ft && (nui__gfx_font_backend(ft) & NUI__GFX_TEXT_HARFBUZZ)) check_shaping(w, ft);
        else printf("HarfBuzz not built in: shaping checks skipped\n");
        check_bitmap_font(w);
    }
    nui_gfx_free_font(stb);
    nui_gfx_free_font(ft);
    nui_gfx_free_font(def);
    free(data);

    // NULL fonts and texts are harmless.
    int nw = -1, nh = -1;
    nui_gfx_measure_text_utf8(NULL, "x", &nw, &nh);
    CHECK(nw == 0 && nh == 0, "NULL font measures 0");
    nui_gfx_draw_text_utf8(w, NULL, 0, 0, "x", 0);
    nui_gfx_free_font(NULL);
    CHECK(nui__gfx_font_backend(NULL) == 0 && nui_gfx_load_font_from_memory(NULL, 0, 16.0f) == NULL, "NULL font / data");

    nui_wsi_destroy_window(w);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
