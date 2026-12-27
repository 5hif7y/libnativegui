#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#include "nui_internal.h"
#include "nui_gfx_text_ft.h"
#include "antialiasing.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#ifndef _WIN32
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#else
#include <windows.h>
#include <wchar.h>
#endif

// Definition of nui__gfx_glyph
typedef struct {
    int width, height;
    int xoff, yoff;
    unsigned char* pixels;
} nui__gfx_glyph;

// Definition of NuiFont
struct NuiFont {
    unsigned char* font_buffer;
    stbtt_fontinfo info;
    float size;
    float scale;
    int ascent, descent, line_gap;
    nui__gfx_glyph ascii_cache[128];
    NuiFont* fallback; // nui_gfx_set_font_fallback (not owned)
#ifdef NUI_GFX_USE_FREETYPE
    nui__gfx_ft_font* ft; // set: FreeType draws this font (nui_gfx_text_ft.c), stb is unused
#endif
};

// Drawing Helpers
void nui_gfx_clear(NuiWindow* win, uint32_t color) {
    if (!win || !win->backbuffer) return;
    int total_pixels = win->width * win->height;
    for (int i = 0; i < total_pixels; i++) {
        win->backbuffer[i] = color;
    }
}

void nui_gfx_draw_pixel(NuiWindow* win, int x, int y, uint32_t color) {
    if (!win || !win->backbuffer) return;
    int bx1, by1, bx2, by2;
    if (!nui__gfx_draw_bounds(win, &bx1, &by1, &bx2, &by2)) return;
    if (x >= bx1 && x < bx2 && y >= by1 && y < by2) {
        win->backbuffer[y * win->width + x] = color;
    }
}

void nui_gfx_fill_rect(NuiWindow* win, int x, int y, int w, int h, uint32_t color) {
    if (!win || !win->backbuffer || w <= 0 || h <= 0) return;

    // Clip rectangle to the window and the clip rect
    int bx1, by1, bx2, by2;
    if (!nui__gfx_draw_bounds(win, &bx1, &by1, &bx2, &by2)) return;
    int x1 = x;
    int y1 = y;
    int x2 = x + w;
    int y2 = y + h;

    if (x1 < bx1) x1 = bx1;
    if (y1 < by1) y1 = by1;
    if (x2 > bx2) x2 = bx2;
    if (y2 > by2) y2 = by2;

    for (int cy = y1; cy < y2; cy++) {
        int row_offset = cy * win->width;
        for (int cx = x1; cx < x2; cx++) {
            win->backbuffer[row_offset + cx] = color;
        }
    }
}

void nui_gfx_draw_rect(NuiWindow* win, int x, int y, int w, int h, uint32_t color) {
    if (!win || !win->backbuffer || w <= 0 || h <= 0) return;
    nui_gfx_fill_rect(win, x, y, w, 1, color);             // Top
    nui_gfx_fill_rect(win, x, y + h - 1, w, 1, color);     // Bottom
    nui_gfx_fill_rect(win, x, y + 1, 1, h - 2, color);     // Left
    nui_gfx_fill_rect(win, x + w - 1, y + 1, 1, h - 2, color); // Right
}

void nui_gfx_draw_line(NuiWindow* win, int x1, int y1, int x2, int y2, uint32_t color) {
    if (!win || !win->backbuffer) return;
    
    int dx = abs(x2 - x1);
    int dy = abs(y2 - y1);
    int sx = (x1 < x2) ? 1 : -1;
    int sy = (y1 < y2) ? 1 : -1;
    int err = dx - dy;
    
    while (1) {
        nui_gfx_draw_pixel(win, x1, y1, color);
        if (x1 == x2 && y1 == y2) break;
        int e2 = 2 * err;
        if (e2 > -dy) {
            err -= dy;
            x1 += sx;
        }
        if (e2 < dx) {
            err += dx;
            y1 += sy;
        }
    }
}

#ifdef _WIN32
// Convert a UTF-8 string to a freshly allocated UTF-16 string (free it), or NULL.
static wchar_t* nui__gfx_utf8_to_wide(const char* s) {
    if (!s) return NULL;
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t* w = (wchar_t*)malloc(sizeof(wchar_t) * (size_t)n);
    if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}
#endif

// fopen that treats the path as UTF-8 on every platform. MSVC's fopen uses the
// process ANSI code page, so a path with non-ASCII bytes (e.g. C:\Users\Jose\,
// with an accented name) fails or is mangled even though libnativegui's API is
// UTF-8 (LNG-D-15); _wfopen with a UTF-16 path opens it correctly, without
// relying on the application's code-page manifest. On POSIX fopen is already
// UTF-8 (the bytes are passed through).
static FILE* nui__gfx_fopen(const char* path, const char* mode) {
#ifdef _WIN32
    wchar_t* wpath = nui__gfx_utf8_to_wide(path);
    wchar_t* wmode = nui__gfx_utf8_to_wide(mode);
    FILE* f = NULL;
    if (wpath && wmode) f = _wfopen(wpath, wmode);
    free(wpath);
    free(wmode);
    return f;
#else
    return fopen(path, mode);
#endif
}

// Font loading helper
static unsigned char* load_file(const char* path, size_t* out_size) {
    FILE* f = nui__gfx_fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long tell = ftell(f);
    if (tell <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    size_t size = (size_t)tell;
    unsigned char* buf = (unsigned char*)malloc(size);
    if (!buf) { fclose(f); return NULL; }
    // A short read used to be ignored, leaving the tail uninitialised and the
    // reported size too large; downstream parsers then read past the data
    // (libnativegui LNG-D-03). Require the whole file.
    size_t read_bytes = fread(buf, 1, size, f);
    fclose(f);
    if (read_bytes != size) { free(buf); return NULL; }
    *out_size = size;
    return buf;
}

// True if the sfnt offset table and every table record of the first font fit
// inside len. stb_truetype reads table offsets without a length, so a truncated
// or 1-byte "font" otherwise reads out of bounds (libnativegui LNG-D-03).
static int nui__gfx_sfnt_ok(const unsigned char* d, size_t len) {
    if (!d || len < 12) return 0;
    size_t base = 0;
    unsigned tag = ((unsigned)d[0] << 24) | ((unsigned)d[1] << 16) | ((unsigned)d[2] << 8) | d[3];
    if (tag == 0x74746366u) { // 'ttcf' TrueType collection: check the first font
        if (len < 16) return 0;
        base = ((size_t)d[12] << 24) | ((size_t)d[13] << 16) | ((size_t)d[14] << 8) | d[15];
        if (base > len || len - base < 12) return 0;
    }
    unsigned numTables = ((unsigned)d[base + 4] << 8) | d[base + 5];
    size_t dir = base + 12;
    if (numTables == 0 || (len - dir) / 16 < numTables) return 0;
    for (unsigned i = 0; i < numTables; i++) {
        const unsigned char* r = d + dir + (size_t)i * 16;
        size_t off = ((size_t)r[8] << 24) | ((size_t)r[9] << 16) | ((size_t)r[10] << 8) | r[11];
        size_t tlen = ((size_t)r[12] << 24) | ((size_t)r[13] << 16) | ((size_t)r[14] << 8) | r[15];
        if (off > len || len - off < tlen) return 0;
    }
    return 1;
}

static NuiFont* font_from_buffer(unsigned char* font_data, size_t len, float font_size, int backend);

NuiFont* nui_gfx_load_font_from_memory(const unsigned char* data, int len, float font_size) {
    return nui__gfx_load_font_from_memory_with(data, len, font_size, 0);
}

NuiFont* nui__gfx_load_font_from_memory_with(const unsigned char* data, int len, float font_size, int backend) {
    if (!data || len <= 0) return NULL;
#ifndef NUI_GFX_USE_FREETYPE
    if (backend == NUI__GFX_TEXT_FREETYPE) return NULL;
#endif
    unsigned char* copy = (unsigned char*)malloc((size_t)len);
    if (!copy) return NULL;
    memcpy(copy, data, (size_t)len);
    return font_from_buffer(copy, (size_t)len, font_size, backend);
}

static int file_readable(const char* path) {
    if (!path || !*path) return 0;
#ifdef _WIN32
    FILE* f = nui__gfx_fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
#else
    return access(path, R_OK) == 0;
#endif
}

static char* dup_str(const char* s) {
    if (!s) return NULL;
    size_t n = strlen(s) + 1;
    char* out = (char*)malloc(n);
    if (out) memcpy(out, s, n);
    return out;
}

// getenv returning a freshly allocated UTF-8 string (free it), or NULL when the
// variable is unset or empty. On Windows getenv yields the ANSI code page, which
// mangles a non-ASCII value (e.g. NUI_FONT with an accented path) that the API
// documents as UTF-8 (LNG-D-15); _wgetenv + UTF-8 conversion keeps it intact.
static char* nui__gfx_getenv_dup(const char* name) {
#ifdef _WIN32
    wchar_t* wname = nui__gfx_utf8_to_wide(name);
    if (!wname) return NULL;
    const wchar_t* wval = _wgetenv(wname);
    free(wname);
    if (!wval || !wval[0]) return NULL;
    int n = WideCharToMultiByte(CP_UTF8, 0, wval, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    char* s = (char*)malloc((size_t)n);
    if (s) WideCharToMultiByte(CP_UTF8, 0, wval, -1, s, n, NULL, NULL);
    return s;
#else
    const char* v = getenv(name);
    if (!v || !v[0]) return NULL;
    return dup_str(v);
#endif
}

#ifndef _WIN32
static int str_contains_ci(const char* hay, const char* needle) {
    if (!hay || !needle || !*needle) return 0;
    size_t nlen = strlen(needle);
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < nlen && hay[i] && tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == nlen) return 1;
    }
    return 0;
}

static int has_font_ext(const char* name) {
    size_t len = strlen(name);
    if (len < 4) return 0;
    const char* ext = name + len - 4;
    return (tolower((unsigned char)ext[0]) == '.' &&
            ((tolower((unsigned char)ext[1]) == 't' && tolower((unsigned char)ext[2]) == 't' && tolower((unsigned char)ext[3]) == 'f') ||
             (tolower((unsigned char)ext[1]) == 'o' && tolower((unsigned char)ext[2]) == 't' && tolower((unsigned char)ext[3]) == 'f')));
}

static int score_font_name(const char* name, int style) {
    int score = 10;
    int is_mono = str_contains_ci(name, "mono") || str_contains_ci(name, "code") || str_contains_ci(name, "console") || str_contains_ci(name, "term");
    if (style == NUI_GFX_FONT_MONO) {
        if (is_mono) score += 40;
    } else {
        if (str_contains_ci(name, "sans") || str_contains_ci(name, "propo") || str_contains_ci(name, "inter") || str_contains_ci(name, "roboto")) score += 30;
        if (!is_mono) score += 15;
    }
    if (str_contains_ci(name, "regular")) score += 20;
    if (str_contains_ci(name, "bold") || str_contains_ci(name, "italic") || str_contains_ci(name, "oblique") ||
        str_contains_ci(name, "light") || str_contains_ci(name, "thin") || str_contains_ci(name, "black")) score -= 12;
    if (str_contains_ci(name, "emoji") || str_contains_ci(name, "symbol") || str_contains_ci(name, "math")) score -= 30;
    return score;
}

static void scan_font_dir(const char* dir, int style, int depth, char* best, size_t best_cap, int* best_score) {
    if (depth > 4) return;
    DIR* d = opendir(dir);
    if (!d) return;
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char full[1024];
        int n = snprintf(full, sizeof(full), "%s/%s", dir, ent->d_name);
        if (n <= 0 || (size_t)n >= sizeof(full)) continue;
        struct stat st;
        if (stat(full, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            scan_font_dir(full, style, depth + 1, best, best_cap, best_score);
        } else if (S_ISREG(st.st_mode) && has_font_ext(ent->d_name) && access(full, R_OK) == 0) {
            int sc = score_font_name(ent->d_name, style);
            if (sc > *best_score) {
                *best_score = sc;
                snprintf(best, best_cap, "%s", full);
            }
        }
    }
    closedir(d);
}
#endif

char* nui_gfx_find_system_font(int style) {
    // UTF-8 env values (LNG-D-15): nui__gfx_getenv_dup returns a heap copy or
    // NULL for unset/empty, so an accented $NUI_FONT path survives on Windows.
    char* env = NULL;
    if (style == NUI_GFX_FONT_MONO) env = nui__gfx_getenv_dup("NUI_FONT_MONO");
    if (!env) env = nui__gfx_getenv_dup("NUI_FONT");
    if (!env) env = nui__gfx_getenv_dup("GW_FONT");
    if (env) {
        if (file_readable(env)) return env;   // caller frees (same as dup_str)
        free(env);
    }

#ifdef _WIN32
    static const char* const UI_LIST[] = {
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "C:\\Windows\\Fonts\\arial.ttf",
        "C:\\Windows\\Fonts\\tahoma.ttf",
        "C:\\Windows\\Fonts\\consola.ttf",
    };
    static const char* const MONO_LIST[] = {
        "C:\\Windows\\Fonts\\consola.ttf",
        "C:\\Windows\\Fonts\\lucon.ttf",
        "C:\\Windows\\Fonts\\cour.ttf",
        "C:\\Windows\\Fonts\\segoeui.ttf",
    };
    const char* const* list = (style == NUI_GFX_FONT_MONO) ? MONO_LIST : UI_LIST;
    size_t count = (style == NUI_GFX_FONT_MONO) ? (sizeof(MONO_LIST) / sizeof(MONO_LIST[0]))
                                                : (sizeof(UI_LIST) / sizeof(UI_LIST[0]));
    for (size_t i = 0; i < count; i++) {
        if (file_readable(list[i])) return dup_str(list[i]);
    }
    return NULL;
#else
    static const char* const UI_LIST[] = {
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
    };
    static const char* const MONO_LIST[] = {
        "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        "/usr/share/fonts/TTF/FiraCodeNerdFontMono-Regular.ttf",
        "/usr/share/fonts/TTF/JetBrainsMonoNerdFontMono-Regular.ttf",
        "/usr/share/fonts/noto/NotoSansMono-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
        "/usr/share/fonts/truetype/freefont/FreeMono.ttf",
    };
    const char* const* list = (style == NUI_GFX_FONT_MONO) ? MONO_LIST : UI_LIST;
    size_t count = (style == NUI_GFX_FONT_MONO) ? (sizeof(MONO_LIST) / sizeof(MONO_LIST[0]))
                                                : (sizeof(UI_LIST) / sizeof(UI_LIST[0]));
    for (size_t i = 0; i < count; i++) {
        if (file_readable(list[i])) return dup_str(list[i]);
    }

    char best[1024] = {0};
    int best_score = -10000;
    const char* dirs[4];
    int ndirs = 0;
    dirs[ndirs++] = "/usr/share/fonts";
    dirs[ndirs++] = "/usr/local/share/fonts";
    char user_dir[1024] = {0};
    const char* home = getenv("HOME");
    if (home && *home) {
        snprintf(user_dir, sizeof(user_dir), "%s/.local/share/fonts", home);
        dirs[ndirs++] = user_dir;
    }
    for (int i = 0; i < ndirs; i++) {
        scan_font_dir(dirs[i], style, 0, best, sizeof(best), &best_score);
    }
    return best[0] ? dup_str(best) : NULL;
#endif
}

NuiFont* nui_gfx_load_font(const char* font_path, float font_size) {
    unsigned char* font_data = NULL;
    size_t font_size_bytes = 0;
    
    if (font_path) {
        font_data = load_file(font_path, &font_size_bytes);
    }
    
    if (!font_data) {
        char* found = nui_gfx_find_system_font(NUI_GFX_FONT_UI);
        if (found) {
            font_data = load_file(found, &font_size_bytes);
            free(found);
        }
    }
    
    if (!font_data) {
        fprintf(stderr, "libnativegui: Could not load any font file!\n");
        return NULL;
    }

    return font_from_buffer(font_data, font_size_bytes, font_size, 0);
}

// Pixel size (ascent - descent, the size nui_gfx_load_font takes) of the
// font in data when its em square is em_px pixels; em_px if unreadable.
static float em_to_pixel_height(const unsigned char* data, size_t len, float em_px) {
    stbtt_fontinfo info;
    if (!nui__gfx_sfnt_ok(data, len)) return em_px;
    int offset = stbtt_GetFontOffsetForIndex(data, 0);
    if (offset < 0 || !stbtt_InitFont(&info, data, offset)) return em_px;
    int ascent = 0, descent = 0, gap = 0;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &gap);
    float per_unit = stbtt_ScaleForMappingEmToPixels(&info, 1.0f); // 1 / unitsPerEm
    if (ascent - descent <= 0 || per_unit <= 0.0f) return em_px;
    return em_px * (float)(ascent - descent) * per_unit;
}

NuiFont* nui_gfx_load_font_em(const char* font_path, float em_px) {
    size_t len = 0;
    unsigned char* data = font_path ? load_file(font_path, &len) : NULL;
    if (!data) return NULL;
    return font_from_buffer(data, len, em_to_pixel_height(data, len, em_px), 0);
}

// Takes ownership of font_data (malloc'ed); frees it on failure. backend:
// 0 = the library's default (FreeType when built with it, stb_truetype if
// FreeType cannot open the data), or NUI__GFX_TEXT_STB / NUI__GFX_TEXT_FREETYPE only.
static NuiFont* font_from_buffer(unsigned char* font_data, size_t len, float font_size, int backend) {
    NuiFont* font = (NuiFont*)malloc(sizeof(NuiFont));
    if (!font) {
        free(font_data);
        return NULL;
    }
    memset(font, 0, sizeof(NuiFont));
    font->font_buffer = font_data;
    font->size = font_size;
    
#ifdef NUI_GFX_USE_FREETYPE
    if (backend != NUI__GFX_TEXT_STB) {
        font->ft = nui__gfx_ft_load(font_data, len, font_size); // keeps using font_buffer
        if (font->ft) return font;
        if (backend == NUI__GFX_TEXT_FREETYPE) {
            free(font->font_buffer);
            free(font);
            return NULL;
        }
    }
#else
    (void)len;
    (void)backend;
#endif

    // A collection (.ttc) holds several fonts: use the first one.
    // Validate table bounds first: stb_truetype reads offsets without a length.
    if (!nui__gfx_sfnt_ok(font->font_buffer, len)) {
        fprintf(stderr, "libnativegui: Font data is truncated or not an sfnt.\n");
        free(font->font_buffer);
        free(font);
        return NULL;
    }
    int offset = stbtt_GetFontOffsetForIndex(font->font_buffer, 0);
    if (offset < 0 || !stbtt_InitFont(&font->info, font->font_buffer, offset)) {
        fprintf(stderr, "libnativegui: Failed to initialize font info with stb_truetype.\n");
        free(font->font_buffer);
        free(font);
        return NULL;
    }

    font->scale = stbtt_ScaleForPixelHeight(&font->info, font_size);
    // A font that declares a near-zero (ascent - descent) makes the scale
    // explode, so every glyph rasterises to tens of thousands of pixels and the
    // load hangs. Cap it against the em-based scale (libnativegui P2G-05).
    {
        float em_scale = stbtt_ScaleForMappingEmToPixels(&font->info, font_size);
        if (!(font->scale > 0.0f) || !(font->scale < em_scale * 64.0f)) font->scale = em_scale;
    }
    stbtt_GetFontVMetrics(&font->info, &font->ascent, &font->descent, &font->line_gap);
    
    // Pre-cache ASCII range (32 to 127)
    for (int i = 32; i < 128; i++) {
        int w = 0, h = 0, xoff = 0, yoff = 0;
        font->ascii_cache[i].pixels = stbtt_GetCodepointBitmap(&font->info, 0, font->scale, i, &w, &h, &xoff, &yoff);
        font->ascii_cache[i].width = w;
        font->ascii_cache[i].height = h;
        font->ascii_cache[i].xoff = xoff;
        font->ascii_cache[i].yoff = yoff;
    }
    
    return font;
}

void nui_gfx_free_font(NuiFont* font) {
    if (!font) return;
#ifdef NUI_GFX_USE_FREETYPE
    nui__gfx_ft_free(font->ft);
#endif
    for (int i = 32; i < 128; i++) {
        if (font->ascii_cache[i].pixels) {
            stbtt_FreeBitmap(font->ascii_cache[i].pixels, NULL);
        }
    }
    free(font->font_buffer);
    free(font);
}

// Font that draws codepoint: font itself, or the first font of its
// fallback chain (stb_truetype fonts only) that has a glyph for it.
#define NUI__GFX_FALLBACK_DEPTH 8
static NuiFont* font_for_codepoint(NuiFont* font, int codepoint) {
    if (codepoint < 128 || !font->fallback) return font;
    if (stbtt_FindGlyphIndex(&font->info, codepoint)) return font;
    NuiFont* f = font->fallback;
    for (int depth = 0; f && depth < NUI__GFX_FALLBACK_DEPTH; depth++, f = f->fallback) {
#ifdef NUI_GFX_USE_FREETYPE
        if (f->ft) continue;
#endif
        if (stbtt_FindGlyphIndex(&f->info, codepoint)) return f;
    }
    return font;
}

static nui__gfx_glyph get_glyph(NuiFont* font, int codepoint, int* needs_free) {
    *needs_free = 0;
    if (codepoint >= 32 && codepoint < 128) {
        return font->ascii_cache[codepoint];
    }
    
    // Render on the fly for unicode/accents
    nui__gfx_glyph glyph;
    int w = 0, h = 0, xoff = 0, yoff = 0;
    glyph.pixels = stbtt_GetCodepointBitmap(&font->info, 0, font->scale, codepoint, &w, &h, &xoff, &yoff);
    glyph.width = w;
    glyph.height = h;
    glyph.xoff = xoff;
    glyph.yoff = yoff;
    *needs_free = 1;
    return glyph;
}

// Text core: works on Unicode codepoints, so UTF-16 surrogate pairs
// (wchar_t on Windows) and UTF-8 both reach stb_truetype as real
// codepoints. Tab = 4 spaces, as before.
static void text_draw_cps(NuiWindow* win, NuiFont* font, int x, int y, const uint32_t* cps, int n, uint32_t color) {
#ifdef NUI_GFX_USE_FREETYPE
    if (font->ft) { nui__gfx_ft_draw(win, font->ft, x, y, cps, n, color); return; }
#endif
    int cur_x = x;
    int base_y = y + (int)(font->ascent * font->scale);

    uint8_t text_r = (color >> 16) & 0xFF;
    uint8_t text_g = (color >> 8) & 0xFF;
    uint8_t text_b = color & 0xFF;

    int bx1, by1, bx2, by2;
    if (!nui__gfx_draw_bounds(win, &bx1, &by1, &bx2, &by2)) return;

    for (int i = 0; i < n; i++) {
        int codepoint = (int)cps[i];

        // Handle tab
        if (codepoint == '\t') {
            int advance, lsb;
            stbtt_GetCodepointHMetrics(&font->info, ' ', &advance, &lsb);
            cur_x += (int)(advance * font->scale) * 4; // 4 spaces
            continue;
        }

        // Nothing left to draw past the right edge of the drawable area.
        if (cur_x > bx2) break;

        NuiFont* gf = font_for_codepoint(font, codepoint);
        int needs_free = 0;
        nui__gfx_glyph glyph = get_glyph(gf, codepoint, &needs_free);

        int draw_x = cur_x + glyph.xoff;
        int draw_y = base_y + glyph.yoff;

        // Draw the glyph bitmap with alpha blending
        if (glyph.pixels) {
            for (int gy = 0; gy < glyph.height; gy++) {
                int dest_y = draw_y + gy;
                if (dest_y < by1 || dest_y >= by2) continue;

                int dest_row_offset = dest_y * win->width;
                int glyph_row_offset = gy * glyph.width;

                for (int gx = 0; gx < glyph.width; gx++) {
                    int dest_x = draw_x + gx;
                    if (dest_x < bx1 || dest_x >= bx2) continue;

                    uint8_t alpha = glyph.pixels[glyph_row_offset + gx];
                    if (alpha == 0) continue;

                    int dest_idx = dest_row_offset + dest_x;
                    if (alpha == 255) {
                        win->backbuffer[dest_idx] = color;
                    } else {
                        // Linear blend
                        uint32_t bg = win->backbuffer[dest_idx];
                        uint8_t bg_r = (bg >> 16) & 0xFF;
                        uint8_t bg_g = (bg >> 8) & 0xFF;
                        uint8_t bg_b = bg & 0xFF;

                        uint8_t out_r = (uint8_t)(((text_r * alpha) + (bg_r * (255 - alpha))) / 255);
                        uint8_t out_g = (uint8_t)(((text_g * alpha) + (bg_g * (255 - alpha))) / 255);
                        uint8_t out_b = (uint8_t)(((text_b * alpha) + (bg_b * (255 - alpha))) / 255);

                        win->backbuffer[dest_idx] = (out_r << 16) | (out_g << 8) | out_b;
                    }
                }
            }
        }

        // Advance horizontal cursor
        int advance, lsb;
        stbtt_GetCodepointHMetrics(&gf->info, codepoint, &advance, &lsb);
        cur_x += (int)(advance * gf->scale);

        // Apply kerning (only between glyphs of the same font)
        if (i + 1 < n && font_for_codepoint(font, (int)cps[i + 1]) == gf) {
            int kern = stbtt_GetCodepointKernAdvance(&gf->info, codepoint, (int)cps[i + 1]);
            cur_x += (int)(kern * gf->scale);
        }

        if (needs_free && glyph.pixels) {
            stbtt_FreeBitmap(glyph.pixels, NULL);
        }
    }
}

static void text_measure_cps(NuiFont* font, const uint32_t* cps, int n, int* width, int* height) {
#ifdef NUI_GFX_USE_FREETYPE
    if (font->ft) { nui__gfx_ft_measure(font->ft, cps, n, width, height); return; }
#endif
    int cur_x = 0;
    for (int i = 0; i < n; i++) {
        int codepoint = (int)cps[i];

        if (codepoint == '\t') {
            int advance, lsb;
            stbtt_GetCodepointHMetrics(&font->info, ' ', &advance, &lsb);
            cur_x += (int)(advance * font->scale) * 4;
            continue;
        }

        NuiFont* gf = font_for_codepoint(font, codepoint);
        int advance, lsb;
        stbtt_GetCodepointHMetrics(&gf->info, codepoint, &advance, &lsb);
        cur_x += (int)(advance * gf->scale);

        if (i + 1 < n && font_for_codepoint(font, (int)cps[i + 1]) == gf) {
            int kern = stbtt_GetCodepointKernAdvance(&gf->info, codepoint, (int)cps[i + 1]);
            cur_x += (int)(kern * gf->scale);
        }
    }

    if (width) *width = cur_x;
    if (height) {
        *height = (int)((font->ascent - font->descent + font->line_gap) * font->scale);
    }
}

// Decoders into a codepoint buffer: on the stack for short strings, on the
// heap otherwise. Invalid UTF-8 and lone surrogates become U+FFFD.
#define NUI__GFX_TEXT_STACK 256
static uint32_t* cps_from_wide(const wchar_t* text, uint32_t* stack, int* out_n) {
    int len = 0;
    while (text[len]) len++;
    uint32_t* buf = (len <= NUI__GFX_TEXT_STACK) ? stack : (uint32_t*)malloc(sizeof(uint32_t) * len);
    if (!buf) { *out_n = 0; return stack; }
    int n = 0;
    for (int i = 0; i < len; i++) {
        uint32_t c = (uint32_t)text[i];
        if (sizeof(wchar_t) == 2 && c >= 0xD800 && c <= 0xDBFF && i + 1 < len &&
            (uint32_t)text[i + 1] >= 0xDC00 && (uint32_t)text[i + 1] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + ((uint32_t)text[i + 1] - 0xDC00);
            i++;
        } else if (sizeof(wchar_t) == 2 && c >= 0xD800 && c <= 0xDFFF) {
            c = 0xFFFD;
        }
        buf[n++] = c;
    }
    *out_n = n;
    return buf;
}

static uint32_t* cps_from_utf8(const char* text, uint32_t* stack, int* out_n) {
    const unsigned char* s = (const unsigned char*)text;
    int len = (int)strlen(text);
    uint32_t* buf = (len <= NUI__GFX_TEXT_STACK) ? stack : (uint32_t*)malloc(sizeof(uint32_t) * len);
    if (!buf) { *out_n = 0; return stack; }
    int n = 0, i = 0;
    while (i < len) {
        uint32_t c = s[i];
        int extra;
        if (c < 0x80) extra = 0;
        else if ((c & 0xE0) == 0xC0) { c &= 0x1F; extra = 1; }
        else if ((c & 0xF0) == 0xE0) { c &= 0x0F; extra = 2; }
        else if ((c & 0xF8) == 0xF0) { c &= 0x07; extra = 3; }
        else { buf[n++] = 0xFFFD; i++; continue; }
        int ok = 1;
        for (int k = 1; k <= extra; k++) {
            if (i + k >= len || (s[i + k] & 0xC0) != 0x80) { ok = 0; break; }
            c = (c << 6) | (s[i + k] & 0x3F);
        }
        if (!ok) { buf[n++] = 0xFFFD; i++; continue; }
        buf[n++] = c;
        i += 1 + extra;
    }
    *out_n = n;
    return buf;
}

void nui_gfx_draw_text(NuiWindow* win, NuiFont* font, int x, int y, const wchar_t* text, uint32_t color) {
    if (!win || !win->backbuffer || !font || !text) return;
    uint32_t stack[NUI__GFX_TEXT_STACK];
    int n = 0;
    uint32_t* cps = cps_from_wide(text, stack, &n);
    text_draw_cps(win, font, x, y, cps, n, color);
    if (cps != stack) free(cps);
}

void nui_gfx_measure_text(NuiFont* font, const wchar_t* text, int* width, int* height) {
    if (!font || !text) {
        if (width) *width = 0;
        if (height) *height = 0;
        return;
    }
    uint32_t stack[NUI__GFX_TEXT_STACK];
    int n = 0;
    uint32_t* cps = cps_from_wide(text, stack, &n);
    text_measure_cps(font, cps, n, width, height);
    if (cps != stack) free(cps);
}

void nui_gfx_draw_text_utf8(NuiWindow* win, NuiFont* font, int x, int y, const char* text, uint32_t color) {
    if (!win || !win->backbuffer || !font || !text) return;
    uint32_t stack[NUI__GFX_TEXT_STACK];
    int n = 0;
    uint32_t* cps = cps_from_utf8(text, stack, &n);
    text_draw_cps(win, font, x, y, cps, n, color);
    if (cps != stack) free(cps);
}

void nui_gfx_measure_text_utf8(NuiFont* font, const char* text, int* width, int* height) {
    if (!font || !text) {
        if (width) *width = 0;
        if (height) *height = 0;
        return;
    }
    uint32_t stack[NUI__GFX_TEXT_STACK];
    int n = 0;
    uint32_t* cps = cps_from_utf8(text, stack, &n);
    text_measure_cps(font, cps, n, width, height);
    if (cps != stack) free(cps);
}

// Rotated text: the line is rendered white on black into a canvas (any
// text backend), whose red channel is then the coverage mask; each target
// pixel is mapped back into the mask and sampled bilinearly.
void nui_gfx_draw_text_utf8_rotated(NuiWindow* win, NuiFont* font, float x, float y, float angle_deg,
                                    float anchor_x, float anchor_y, const char* text, uint32_t color) {
    if (!win || !win->backbuffer || !font || !text || !text[0] || ((color >> 24) & 0xFF) == 0) return;
    int tw = 0, th = 0;
    nui_gfx_measure_text_utf8(font, text, &tw, &th);
    if (tw <= 0 || th <= 0) return;
    const int pad = 2; // glyphs may overhang the advance box a little
    int mw = tw + 2 * pad, mh = th + 2 * pad;
    NuiWindow* mask = nui_gfx_create_canvas(mw, mh);
    if (!mask) return;
    nui_gfx_draw_text_utf8(mask, font, pad, pad, text, 0xFFFFFFFF);

    // Mask point (u, v) -> screen: rotate (u - pad - ax*tw, v - pad - ay*th) and add (x, y).
    float rad = angle_deg * 3.14159265358979f / 180.0f;
    float c = cosf(rad), s = sinf(rad);
    float ou = pad + anchor_x * (float)tw, ov = pad + anchor_y * (float)th;
    float minx = 1e30f, miny = 1e30f, maxx = -1e30f, maxy = -1e30f;
    for (int k = 0; k < 4; k++) {
        float u = (k & 1) ? (float)mw : 0.0f, v = (k & 2) ? (float)mh : 0.0f;
        float du = u - ou, dv = v - ov;
        float sx = x + du * c - dv * s, sy = y + du * s + dv * c;
        if (sx < minx) minx = sx;
        if (sx > maxx) maxx = sx;
        if (sy < miny) miny = sy;
        if (sy > maxy) maxy = sy;
    }
    int bx1, by1, bx2, by2;
    if (nui__gfx_draw_bounds(win, &bx1, &by1, &bx2, &by2)) {
        int x0 = (int)floorf(minx), x1 = (int)ceilf(maxx), y0 = (int)floorf(miny), y1 = (int)ceilf(maxy);
        if (x0 < bx1) x0 = bx1;
        if (y0 < by1) y0 = by1;
        if (x1 > bx2) x1 = bx2;
        if (y1 > by2) y1 = by2;
        for (int py = y0; py < y1; py++) {
            uint32_t* row = win->backbuffer + (size_t)py * win->width;
            for (int px = x0; px < x1; px++) {
                // Inverse rotation of the pixel center, minus the half-texel
                // so (u, v) addresses texel centers.
                float dx = (float)px + 0.5f - x, dy = (float)py + 0.5f - y;
                float u = ou + dx * c + dy * s - 0.5f;
                float v = ov - dx * s + dy * c - 0.5f;
                if (u <= -1.0f || v <= -1.0f || u >= (float)mw || v >= (float)mh) continue;
                int iu = (int)floorf(u), iv = (int)floorf(v);
                float fu = u - (float)iu, fv = v - (float)iv;
                float acc = 0;
                for (int k = 0; k < 4; k++) {
                    int su = iu + (k & 1), sv = iv + (k >> 1);
                    if (su < 0 || sv < 0 || su >= mw || sv >= mh) continue;
                    float wgt = ((k & 1) ? fu : 1.0f - fu) * ((k >> 1) ? fv : 1.0f - fv);
                    acc += wgt * (float)((mask->backbuffer[(size_t)sv * mw + su] >> 16) & 0xFF);
                }
                unsigned cov = (unsigned)(acc + 0.5f);
                if (cov > 255) cov = 255;
                if (cov) nui__gfx_blend_pixel(&row[px], color, cov);
            }
        }
    }
    nui_gfx_free_canvas(mask);
}

void nui_gfx_set_font_fallback(NuiFont* font, NuiFont* fallback) {
    if (!font || font == fallback) return;
    font->fallback = fallback;
}

int nui_gfx_font_has_glyph(NuiFont* font, uint32_t codepoint) {
    if (!font) return 0;
#ifdef NUI_GFX_USE_FREETYPE
    if (font->ft) return 1; // not queried for FreeType fonts
#endif
    return stbtt_FindGlyphIndex(&font->info, (int)codepoint) != 0;
}

static NuiFont* load_fallback(float font_size, int em);

NuiFont* nui_gfx_load_fallback_font(float font_size) { return load_fallback(font_size, 0); }
NuiFont* nui_gfx_load_fallback_font_em(float em_px) { return load_fallback(em_px, 1); }

static NuiFont* load_fallback(float font_size, int em) {
    static const char* const paths[] = {
#ifdef _WIN32
        "C:/Windows/Fonts/msyh.ttc",     // Microsoft YaHei: Chinese (+ Latin)
        "C:/Windows/Fonts/msyh.ttf",
        "C:/Windows/Fonts/simsun.ttc",
        "C:/Windows/Fonts/YuGothM.ttc",  // Japanese
        "C:/Windows/Fonts/msgothic.ttc",
        "C:/Windows/Fonts/malgun.ttf",   // Korean
        "C:/Windows/Fonts/seguisym.ttf", // symbols
#else
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
        "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
#endif
    };
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        size_t len = 0;
        unsigned char* data = load_file(paths[i], &len);
        if (!data) continue;
        NuiFont* f = font_from_buffer(data, len, em ? em_to_pixel_height(data, len, font_size) : font_size, NUI__GFX_TEXT_STB);
        if (f) return f;
    }
    return NULL;
}

void nui_gfx_get_font_metrics(NuiFont* font, int* ascent, int* descent, int* line_height) {
    if (!font) {
        if (ascent) *ascent = 0;
        if (descent) *descent = 0;
        if (line_height) *line_height = 0;
        return;
    }
#ifdef NUI_GFX_USE_FREETYPE
    if (font->ft) { nui__gfx_ft_metrics(font->ft, ascent, descent, line_height); return; }
#endif
    if (ascent) *ascent = (int)(font->ascent * font->scale + 0.5f);
    if (descent) *descent = (int)(font->descent * font->scale - 0.5f);
    if (line_height) *line_height = (int)((font->ascent - font->descent + font->line_gap) * font->scale + 0.5f);
}

// Text backends (nui_internal.h): what this build has and what a font uses.
int nui__gfx_text_backends(void) {
    int b = NUI__GFX_TEXT_STB;
#ifdef NUI_GFX_USE_FREETYPE
    b |= NUI__GFX_TEXT_FREETYPE;
#ifdef NUI_GFX_USE_HARFBUZZ
    b |= NUI__GFX_TEXT_HARFBUZZ;
#endif
#endif
    return b;
}

int nui__gfx_font_backend(NuiFont* font) {
    if (!font) return 0;
#ifdef NUI_GFX_USE_FREETYPE
    if (font->ft) return NUI__GFX_TEXT_FREETYPE | (nui__gfx_ft_shaped(font->ft) ? NUI__GFX_TEXT_HARFBUZZ : 0);
#endif
    return NUI__GFX_TEXT_STB;
}

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"

#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"

#include <math.h>
#include <limits.h>

// Largest side of a rasterized SVG, in pixels: keeps width * height * 4 and
// nanosvg's int strides far from overflow (an SVG's size comes from the file).
#define NUI__GFX_SVG_MAX_SIDE 16384

// Decodes PNG/JPG/BMP/GIF/... bytes into img (frames for animated GIFs).
// Silent: on failure img->pixels and img->frames stay NULL.
static void decode_raster(NuiImage* img, const unsigned char* file_data, size_t size) {
    if (size == 0 || size > INT_MAX) return; // stb_image takes an int length
    // Try GIF first
    int* delays = NULL;
    int w = 0, h = 0, frames = 0;
    int comp = 4;
    unsigned char* gif_data = stbi_load_gif_from_memory((const stbi_uc*)file_data, (int)size, &delays, &w, &h, &frames, &comp, 4);
    
    if (gif_data && frames > 0) {
        img->w = w;
        img->h = h;
        img->frame_count = frames;
        img->frame_delays = (int*)malloc((size_t)frames * sizeof(int));
        img->frames = (uint32_t**)malloc((size_t)frames * sizeof(uint32_t*));
        
        if (img->frame_delays && img->frames) {
            for (int f = 0; f < frames; f++) {
                img->frame_delays[f] = delays[f];
                img->frames[f] = (uint32_t*)malloc((size_t)w * h * sizeof(uint32_t));
                if (img->frames[f]) {
                    // Convert RGBA bytes to 0xAARRGGBB
                    uint8_t* rgba = gif_data + (size_t)f * w * h * 4;
                    for (int i = 0; i < w * h; i++) {
                        uint8_t r = rgba[i * 4 + 0];
                        uint8_t g = rgba[i * 4 + 1];
                        uint8_t b = rgba[i * 4 + 2];
                        uint8_t a = rgba[i * 4 + 3];
                        img->frames[f][i] = ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
                    }
                }
            }
            img->pixels = img->frames[0];
        }
        if (delays) free(delays);
        stbi_image_free(gif_data);
    } else {
        // General format load using stbi_load
        int w = 0, h = 0, comp = 4;
        unsigned char* img_data = stbi_load_from_memory((const stbi_uc*)file_data, (int)size, &w, &h, &comp, 4);
        if (img_data) {
            img->w = w;
            img->h = h;
            img->frame_count = 1;
            img->pixels = (uint32_t*)malloc((size_t)w * h * sizeof(uint32_t));
            if (img->pixels) {
                // Convert RGBA bytes to 0xAARRGGBB
                for (int i = 0; i < w * h; i++) {
                    uint8_t r = img_data[i * 4 + 0];
                    uint8_t g = img_data[i * 4 + 1];
                    uint8_t b = img_data[i * 4 + 2];
                    uint8_t a = img_data[i * 4 + 3];
                    img->pixels[i] = ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
                }
            }
            stbi_image_free(img_data);
        }
    }
}

NuiImage* nui_gfx_load_image(const char* filepath) {
    if (!filepath) return NULL;
    
    // Check file extension to see if it's SVG (case-insensitive: .svg, .SVG,
    // .Svg all count — LNG-D-15).
    const char* ext = strrchr(filepath, '.');
    int is_svg = (ext && strlen(ext) == 4 &&
                  (ext[1] == 's' || ext[1] == 'S') &&
                  (ext[2] == 'v' || ext[2] == 'V') &&
                  (ext[3] == 'g' || ext[3] == 'G'));
    
    size_t size = 0;
    unsigned char* file_data = load_file(filepath, &size);
    if (!file_data) {
        // A library function reports on stderr; showing a dialog is up to the app.
        fprintf(stderr, "nui_gfx_load_image: cannot read %s\n", filepath);
        return NULL;
    }
    
    NuiImage* img = (NuiImage*)malloc(sizeof(NuiImage));
    if (!img) {
        free(file_data);
        return NULL;
    }
    memset(img, 0, sizeof(NuiImage));
    
    if (is_svg) {
        // Parse SVG using NanoSVG
        // File data must be null-terminated for nanosvg
        unsigned char* svg_str = (unsigned char*)malloc(size + 1);
        if (svg_str) {
            memcpy(svg_str, file_data, size);
            svg_str[size] = '\0';
            
            NSVGimage* svg_img = nsvgParse((char*)svg_str, "px", 96.0f);
            free(svg_str);
            
            // The size comes from the file: checked before it becomes an int
            // and an allocation (NaN or <= 0: the default size).
            float sw = svg_img && svg_img->width > 0 ? svg_img->width : 800.0f;
            float sh = svg_img && svg_img->height > 0 ? svg_img->height : 600.0f;
            if (svg_img && !(sw <= NUI__GFX_SVG_MAX_SIDE && sh <= NUI__GFX_SVG_MAX_SIDE)) {
                nsvgDelete(svg_img);
                svg_img = NULL;
            }
            if (svg_img) {
                img->w = sw < 1.0f ? 1 : (int)sw;
                img->h = sh < 1.0f ? 1 : (int)sh;
                
                img->frame_count = 1;
                img->pixels = (uint32_t*)malloc((size_t)img->w * img->h * sizeof(uint32_t));
                
                NSVGrasterizer* rast = nsvgCreateRasterizer();
                if (rast && img->pixels) {
                    nsvgRasterize(rast, svg_img, 0, 0, 1.0f, (unsigned char*)img->pixels, img->w, img->h, img->w * 4);
                    // NanoSVG rasterizes as RGBA bytes. Convert to our 0xAARRGGBB format.
                    uint8_t* rgba = (uint8_t*)img->pixels;
                    for (int i = 0; i < img->w * img->h; i++) {
                        uint8_t r = rgba[i * 4 + 0];
                        uint8_t g = rgba[i * 4 + 1];
                        uint8_t b = rgba[i * 4 + 2];
                        uint8_t a = rgba[i * 4 + 3];
                        img->pixels[i] = ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
                    }
                }
                if (rast) nsvgDeleteRasterizer(rast);
                nsvgDelete(svg_img);
            }
        }
    } else {
        decode_raster(img, file_data, size);
    }
    
    free(file_data);
    
    if (!img->pixels && !img->frames) {
        fprintf(stderr, "nui_gfx_load_image: %s: unsupported, invalid or too large image\n", filepath);
        free(img);
        return NULL;
    }
    
    return img;
}

void nui_gfx_free_image(NuiImage* img) {
    if (!img) return;
    if (img->frames) {
        for (int f = 0; f < img->frame_count; f++) {
            if (img->frames[f]) {
                free(img->frames[f]);
            }
        }
        free(img->frames);
    } else if (img->pixels) {
        free(img->pixels);
    }
    if (img->frame_delays) {
        free(img->frame_delays);
    }
    free(img);
}

void nui_gfx_draw_image(NuiWindow* win, NuiImage* img, int dx, int dy, int dw, int dh, int sx, int sy, int sw, int sh, int rotation, int flip) {
    if (!win || !win->backbuffer || !img || dw <= 0 || dh <= 0) return;
    
    uint32_t* img_pixels = img->pixels;
    if (img->frames && img->current_frame >= 0 && img->current_frame < img->frame_count) {
        img_pixels = img->frames[img->current_frame];
    }
    if (!img_pixels) return;
    
    // Bounds check for source parameters
    if (sw <= 0) sw = img->w;
    if (sh <= 0) sh = img->h;
    if (sx < 0) sx = 0;
    if (sy < 0) sy = 0;
    if (sx + sw > img->w) sw = img->w - sx;
    if (sy + sh > img->h) sh = img->h - sy;
    if (sw <= 0 || sh <= 0) return;
    
    // Target clipping to the window and the clip rect
    int bx1, by1, bx2, by2;
    if (!nui__gfx_draw_bounds(win, &bx1, &by1, &bx2, &by2)) return;
    int tx1 = dx;
    int ty1 = dy;
    int tx2 = dx + dw;
    int ty2 = dy + dh;

    if (tx1 < bx1) tx1 = bx1;
    if (ty1 < by1) ty1 = by1;
    if (tx2 > bx2) tx2 = bx2;
    if (ty2 > by2) ty2 = by2;
    if (tx1 >= tx2 || ty1 >= ty2) return;
    
    float inv_dw = 1.0f / (float)dw;
    float inv_dh = 1.0f / (float)dh;
    
    for (int y = ty1; y < ty2; y++) {
        int py = y - dy;
        float v = py * inv_dh;
        int row_offset = y * win->width;
        
        for (int x = tx1; x < tx2; x++) {
            int px = x - dx;
            float u = px * inv_dw;
            
            // Map (u, v) based on rotation
            float su = u;
            float sv = v;
            
            if (rotation == 90) {
                su = 1.0f - v;
                sv = u;
            } else if (rotation == 180) {
                su = 1.0f - u;
                sv = 1.0f - v;
            } else if (rotation == 270) {
                su = v;
                sv = 1.0f - u;
            }
            
            // Apply flip
            if (flip & 1) { // Horizontal flip
                su = 1.0f - su;
            }
            if (flip & 2) { // Vertical flip
                sv = 1.0f - sv;
            }
            
            // Map normalized coordinates to source pixel coordinates
            float src_x = sx + su * (sw - 1);
            float src_y = sy + sv * (sh - 1);
            
            float scale_x = (float)sw / (float)dw;
            float scale_y = (float)sh / (float)dh;
            
            AntiAliasColor color;
            if (scale_x > 1.3f || scale_y > 1.3f) {
                color = sample_ssaa_nearest_optimized(img_pixels, img->w, img->h, src_x, src_y, scale_x, scale_y);
            } else {
                color = sample_bilinear_original(img_pixels, img->w, img->h, src_x, src_y);
            }
            uint8_t a = color.a;
            uint8_t r = color.r;
            uint8_t g = color.g;
            uint8_t b = color.b;
            
            int dest_idx = row_offset + x;
            if (a == 255) {
                win->backbuffer[dest_idx] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
            } else if (a > 0) {
                uint32_t bg = win->backbuffer[dest_idx];
                uint8_t bg_r = (bg >> 16) & 0xFF;
                uint8_t bg_g = (bg >> 8) & 0xFF;
                uint8_t bg_b = bg & 0xFF;
                
                uint8_t out_r = (r * a + bg_r * (255 - a)) / 255;
                uint8_t out_g = (g * a + bg_g * (255 - a)) / 255;
                uint8_t out_b = (b * a + bg_b * (255 - a)) / 255;
                
                win->backbuffer[dest_idx] = 0xFF000000u | ((uint32_t)out_r << 16) | ((uint32_t)out_g << 8) | out_b;
            }
        }
    }
}

/* ---- Extensions (feat/portmaster-ui): images from memory ---------------- */

NuiImage* nui_gfx_load_image_from_memory(const unsigned char* data, int len) {
    if (!data || len <= 0) return NULL;
    NuiImage* img = (NuiImage*)malloc(sizeof(NuiImage));
    if (!img) return NULL;
    memset(img, 0, sizeof(NuiImage));
    decode_raster(img, data, (size_t)len);
    if (!img->pixels && !img->frames) {
        free(img);
        return NULL;
    }
    return img;
}

// Rasterizes SVG text at width x height (<= 0: the SVG's own size, scaled
// proportionally if only one side is given).
NuiImage* nui_gfx_load_svg_from_memory(const char* svg_text, int len, int width, int height) {
    if (!svg_text || len <= 0) return NULL;
    char* str = (char*)malloc((size_t)len + 1);
    if (!str) return NULL;
    memcpy(str, svg_text, (size_t)len);
    str[len] = '\0';
    NSVGimage* svg = nsvgParse(str, "px", 96.0f);
    free(str);
    if (!svg) return NULL;
    float sw = svg->width > 0 ? svg->width : 24.0f;
    float sh = svg->height > 0 ? svg->height : 24.0f;
    if (width > NUI__GFX_SVG_MAX_SIDE || height > NUI__GFX_SVG_MAX_SIDE ||
        (width <= 0 && height <= 0 && !(sw <= NUI__GFX_SVG_MAX_SIDE && sh <= NUI__GFX_SVG_MAX_SIDE))) {
        nsvgDelete(svg);
        return NULL;
    }
    float scale;
    if (width <= 0 && height <= 0) { width = (int)(sw + 0.5f); height = (int)(sh + 0.5f); scale = 1.0f; }
    else if (width <= 0) { scale = height / sh; width = (int)(sw * scale + 0.5f); }
    else if (height <= 0) { scale = width / sw; height = (int)(sh * scale + 0.5f); }
    else { float sx = width / sw, sy = height / sh; scale = sx < sy ? sx : sy; }
    if (width <= 0 || height <= 0 || width > NUI__GFX_SVG_MAX_SIDE || height > NUI__GFX_SVG_MAX_SIDE) { nsvgDelete(svg); return NULL; }

    NuiImage* img = (NuiImage*)malloc(sizeof(NuiImage));
    uint32_t* px = (uint32_t*)calloc((size_t)width * height, sizeof(uint32_t));
    NSVGrasterizer* rast = nsvgCreateRasterizer();
    if (!img || !px || !rast) {
        free(img); free(px);
        if (rast) nsvgDeleteRasterizer(rast);
        nsvgDelete(svg);
        return NULL;
    }
    // Center the scaled drawing in the requested box.
    float tx = (width - sw * scale) * 0.5f, ty = (height - sh * scale) * 0.5f;
    nsvgRasterize(rast, svg, tx, ty, scale, (unsigned char*)px, width, height, width * 4);
    nsvgDeleteRasterizer(rast);
    nsvgDelete(svg);
    uint8_t* rgba = (uint8_t*)px;
    for (int i = 0; i < width * height; i++) {
        uint8_t r = rgba[i * 4 + 0], g = rgba[i * 4 + 1], b = rgba[i * 4 + 2], a = rgba[i * 4 + 3];
        px[i] = ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    }
    memset(img, 0, sizeof(NuiImage));
    img->w = width;
    img->h = height;
    img->frame_count = 1;
    img->pixels = px;
    return img;
}

NuiWindow* nui_gfx_create_canvas(int width, int height) {
    if (width <= 0 || height <= 0 || (size_t)width > ((size_t)-1) / sizeof(uint32_t) / (size_t)height) return NULL;
    NuiWindow* c = (NuiWindow*)calloc(1, sizeof(NuiWindow));
    if (!c) return NULL;
    c->backbuffer = (uint32_t*)calloc((size_t)width * height, sizeof(uint32_t));
    if (!c->backbuffer) {
        free(c);
        return NULL;
    }
    c->width = width;
    c->height = height;
    return c;
}

void nui_gfx_free_canvas(NuiWindow* canvas) {
    if (!canvas) return;
    free(canvas->backbuffer);
    free(canvas);
}

static void png_put_be32(unsigned char* p, uint32_t v) {
    p[0] = (unsigned char)((v >> 24) & 0xFF);
    p[1] = (unsigned char)((v >> 16) & 0xFF);
    p[2] = (unsigned char)((v >> 8) & 0xFF);
    p[3] = (unsigned char)(v & 0xFF);
}

static uint32_t png_crc32_update(uint32_t crc, const unsigned char* buf, size_t len) {
    static uint32_t table[256];
    static int init = 0;
    if (!init) {
        for (uint32_t n = 0; n < 256; n++) {
            uint32_t c = n;
            for (int k = 0; k < 8; k++) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[n] = c;
        }
        init = 1;
    }
    for (size_t i = 0; i < len; i++) crc = table[(crc ^ buf[i]) & 0xFFu] ^ (crc >> 8);
    return crc;
}

static int png_write_chunk(FILE* f, const char type[4], const unsigned char* data, uint32_t len) {
    unsigned char hdr[8];
    png_put_be32(hdr, len);
    memcpy(hdr + 4, type, 4);
    if (fwrite(hdr, 1, 8, f) != 8) return 0;
    if (len > 0 && fwrite(data, 1, len, f) != len) return 0;
    uint32_t crc = 0xFFFFFFFFu;
    crc = png_crc32_update(crc, (const unsigned char*)type, 4);
    if (len > 0) crc = png_crc32_update(crc, data, len);
    crc ^= 0xFFFFFFFFu;
    unsigned char cbuf[4];
    png_put_be32(cbuf, crc);
    return fwrite(cbuf, 1, 4, f) == 4;
}

int nui_gfx_save_png(NuiWindow* win, const char* filepath) {
    if (!win || !win->backbuffer || win->width <= 0 || win->height <= 0 || !filepath || !*filepath) return 0;
    uint32_t w = (uint32_t)win->width, h = (uint32_t)win->height;
    size_t row_bytes = 1 + (size_t)w * 3;
    if (row_bytes > ((size_t)-1) / h) return 0;
    size_t raw_len = row_bytes * (size_t)h;
    unsigned char* raw = (unsigned char*)malloc(raw_len);
    if (!raw) return 0;

    uint32_t s1 = 1, s2 = 0;
    for (uint32_t y = 0; y < h; y++) {
        unsigned char* dst = raw + (size_t)y * row_bytes;
        const uint32_t* src = win->backbuffer + (size_t)y * w;
        dst[0] = 0; // filter None
        for (uint32_t x = 0; x < w; x++) {
            uint32_t p = src[x];
            dst[1 + x * 3 + 0] = (unsigned char)((p >> 16) & 0xFF);
            dst[1 + x * 3 + 1] = (unsigned char)((p >> 8) & 0xFF);
            dst[1 + x * 3 + 2] = (unsigned char)(p & 0xFF);
        }
        for (size_t i = 0; i < row_bytes; i++) {
            s1 += dst[i];
            if (s1 >= 65521u) s1 -= 65521u;
            s2 += s1;
            if (s2 >= 65521u) s2 -= 65521u;
        }
    }

    size_t nblocks = (raw_len + 65534) / 65535;
    if (nblocks == 0) nblocks = 1;
    size_t zlen = 2 + nblocks * 5 + raw_len + 4;
    unsigned char* zbuf = (unsigned char*)malloc(zlen);
    if (!zbuf) { free(raw); return 0; }
    size_t zp = 0;
    zbuf[zp++] = 0x78; // CMF: deflate, 32K window
    zbuf[zp++] = 0x01; // FLG: no dict, check bits valid (0x7801 % 31 == 0)
    size_t off = 0;
    while (off < raw_len || off == 0) {
        size_t chunk = raw_len - off;
        if (chunk > 65535) chunk = 65535;
        int is_last = (off + chunk >= raw_len) ? 1 : 0;
        uint16_t len16 = (uint16_t)chunk;
        uint16_t nlen16 = (uint16_t)(~len16);
        zbuf[zp++] = (unsigned char)is_last;
        zbuf[zp++] = (unsigned char)(len16 & 0xFF);
        zbuf[zp++] = (unsigned char)((len16 >> 8) & 0xFF);
        zbuf[zp++] = (unsigned char)(nlen16 & 0xFF);
        zbuf[zp++] = (unsigned char)((nlen16 >> 8) & 0xFF);
        if (chunk > 0) {
            memcpy(zbuf + zp, raw + off, chunk);
            zp += chunk;
            off += chunk;
        }
        if (is_last) break;
    }
    png_put_be32(zbuf + zp, (s2 << 16) | s1);
    zp += 4;
    free(raw);

    FILE* f = nui__gfx_fopen(filepath, "wb");   // UTF-8 path on Windows (LNG-D-15)
    if (!f) { free(zbuf); return 0; }
    static const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    int ok = (fwrite(sig, 1, 8, f) == 8);
    unsigned char ihdr[13];
    png_put_be32(ihdr + 0, w);
    png_put_be32(ihdr + 4, h);
    ihdr[8] = 8; // bit depth
    ihdr[9] = 2; // color type: RGB
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = 0;
    if (ok) ok = png_write_chunk(f, "IHDR", ihdr, 13);
    if (ok) ok = png_write_chunk(f, "IDAT", zbuf, (uint32_t)zp);
    if (ok) ok = png_write_chunk(f, "IEND", NULL, 0);
    if (fclose(f) != 0) ok = 0;
    free(zbuf);
    return ok;
}

NuiImage* nui_gfx_create_image(int w, int h, const uint32_t* pixels) {
    if (w <= 0 || h <= 0) return NULL;
    NuiImage* img = (NuiImage*)malloc(sizeof(NuiImage));
    uint32_t* px = (uint32_t*)malloc((size_t)w * h * sizeof(uint32_t));
    if (!img || !px) { free(img); free(px); return NULL; }
    if (pixels) memcpy(px, pixels, (size_t)w * h * sizeof(uint32_t));
    else memset(px, 0, (size_t)w * h * sizeof(uint32_t));
    memset(img, 0, sizeof(NuiImage));
    img->w = w;
    img->h = h;
    img->frame_count = 1;
    img->pixels = px;
    return img;
}

// Nearest-neighbour scaled, alpha from the image times tint's alpha, color
// from tint. Meant for monochrome icons (e.g. SVGs rasterized once).
void nui_gfx_draw_image_tinted(NuiWindow* win, NuiImage* img, int dx, int dy, int dw, int dh, uint32_t tint) {
    if (!win || !win->backbuffer || !img || dw <= 0 || dh <= 0) return;
    uint32_t* src = img->pixels;
    if (img->frames && img->current_frame >= 0 && img->current_frame < img->frame_count) {
        src = img->frames[img->current_frame];
    }
    if (!src || img->w <= 0 || img->h <= 0) return;
    int bx1, by1, bx2, by2;
    if (!nui__gfx_draw_bounds(win, &bx1, &by1, &bx2, &by2)) return;
    int x1 = dx < bx1 ? bx1 : dx, y1 = dy < by1 ? by1 : dy;
    int x2 = dx + dw > bx2 ? bx2 : dx + dw, y2 = dy + dh > by2 ? by2 : dy + dh;
    unsigned ta = (tint >> 24) & 0xFF;
    uint32_t rgb = tint & 0x00FFFFFFu;
    for (int y = y1; y < y2; y++) {
        int sy = (int)((int64_t)(y - dy) * img->h / dh);
        uint32_t* row = win->backbuffer + (size_t)y * win->width;
        for (int x = x1; x < x2; x++) {
            int sx = (int)((int64_t)(x - dx) * img->w / dw);
            unsigned a = (src[sy * img->w + sx] >> 24) & 0xFF;
            if (a == 0) continue;
            nui__gfx_blend_pixel(&row[x], ((uint32_t)(a * ta / 255) << 24) | rgb, 255);
        }
    }
}
