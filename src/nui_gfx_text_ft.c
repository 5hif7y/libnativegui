// Optional text backend: FreeType rasterizer (+ HarfBuzz shaping) behind the
// same nui_gfx_load_font / nui_gfx_draw_text* / nui_gfx_measure_text* / nui_gfx_get_font_metrics API
// as the default stb_truetype path in nui_gfx_draw.c. Compiled only with
// NATIVEGUI_FREETYPE (NUI_GFX_USE_FREETYPE); without it this file is empty, so a
// build that globs src/*.c still needs no FreeType.
//
// Same meaning as the stb_truetype path: the size is ascent - descent in
// pixels, (x, y) is the top-left of the line box with the baseline at
// y + ascent, a tab is 4 spaces, text is drawn with 8-bit coverage blended
// over the backbuffer, the text color's alpha byte is ignored, and the clip
// rect is honoured. What it adds:
// - hinting: FreeType's light hinting (vertical only) puts stems, x-height
//   and baseline on the pixel grid; crisper at terminal and UI sizes;
// - shaping with HarfBuzz (NUI_GFX_USE_HARFBUZZ): ligatures and contextual
//   alternates ("=>" in Fira Code / Cascadia Code), GPOS kerning, combining
//   marks, complex scripts; without HarfBuzz one glyph per codepoint with
//   'kern' table kerning;
// - advances added up in 1/64 pixel (stb rounds each advance down);
// - every format FreeType reads: font collections (first face), bitmap-only
//   fonts (BDF, PCF, FON: the strike nearest the size), embedded bitmaps.
// Not done: falling back to another font for missing glyphs, color (emoji)
// glyphs, BiDi reordering, LCD subpixel rendering.
#include "nui_gfx_text_ft.h"

#ifdef NUI_GFX_USE_FREETYPE
#include <ft2build.h>
#include FT_FREETYPE_H
#ifdef NUI_GFX_USE_HARFBUZZ
#include <hb.h>
#include <hb-ft.h>
#endif
#include "nui_internal.h"
#include <stdlib.h>
#include <string.h>

// One cached glyph: its advance and its coverage bitmap.
typedef struct {
    int state;             // 0 = not loaded yet, 1 = loaded, -1 = FreeType failed
    FT_Pos advance;        // 26.6 (unshaped layout and the tab width)
    int left, top;         // bitmap offset from the pen; top counts up from the baseline
    int width, height;
    unsigned char* pixels; // width * height coverage, NULL when the glyph has no ink
} ft_glyph;

// Glyphs are cached by glyph index in pages allocated on first use.
#define FT_PAGE_BITS 8
#define FT_PAGE_SIZE (1 << FT_PAGE_BITS)

struct nui__gfx_ft_font {
    FT_Face face;
    FT_Int32 load_flags;
    FT_Pos ascent, descent, height; // 26.6, from the sized face
    ft_glyph** pages;
    int page_count;
#ifdef NUI_GFX_USE_HARFBUZZ
    hb_font_t* hb;                  // NULL for bitmap-only fonts (not shaped)
    hb_buffer_t* buf;
#endif
};

// One FreeType library for every font, released with the last font.
static FT_Library g_lib = NULL;
static int g_lib_users = 0;

// 26.6 -> whole pixels, rounded half up (also for negative values).
static int ft_round(FT_Pos v) {
    return v >= 0 ? (int)((v + 32) >> 6) : -(int)((-v + 31) >> 6);
}

nui__gfx_ft_font* nui__gfx_ft_load(const unsigned char* data, size_t len, float px_size) {
    if (!data || len == 0 || px_size <= 0.0f) return NULL;
    if (!g_lib && FT_Init_FreeType(&g_lib)) {
        g_lib = NULL;
        return NULL;
    }
    nui__gfx_ft_font* f = (nui__gfx_ft_font*)calloc(1, sizeof(nui__gfx_ft_font));
    if (!f) {
        if (g_lib_users == 0) { FT_Done_FreeType(g_lib); g_lib = NULL; }
        return NULL;
    }
    g_lib_users++;

    FT_Face face = NULL;
    if (FT_New_Memory_Face(g_lib, data, (FT_Long)len, 0, &face)) goto fail;
    f->face = face;
    // No Unicode charmap (symbol fonts, some bitmap fonts): use the first.
    if (!face->charmap && face->num_charmaps > 0) FT_Set_Charmap(face, face->charmaps[0]);
    if (FT_IS_SCALABLE(face)) {
        // stb_truetype's ScaleForPixelHeight: ascent - descent = px_size.
        FT_Size_RequestRec req;
        memset(&req, 0, sizeof(req));
        req.type = FT_SIZE_REQUEST_TYPE_REAL_DIM;
        req.height = (FT_Long)(px_size * 64.0f + 0.5f);
        if (FT_Request_Size(face, &req) &&
            FT_Set_Pixel_Sizes(face, 0, (FT_UInt)(px_size + 0.5f))) goto fail;
        f->load_flags = FT_LOAD_TARGET_LIGHT;
    } else if (face->num_fixed_sizes > 0) {
        // Bitmap-only font: the strike closest to the requested size.
        int best = 0, want = (int)(px_size + 0.5f);
        for (int i = 1; i < face->num_fixed_sizes; i++) {
            if (abs(face->available_sizes[i].height - want) < abs(face->available_sizes[best].height - want)) best = i;
        }
        if (FT_Select_Size(face, best)) goto fail;
        f->load_flags = FT_LOAD_DEFAULT;
    } else {
        goto fail;
    }
    f->ascent = face->size->metrics.ascender;
    f->descent = face->size->metrics.descender;
    f->height = face->size->metrics.height;
    // A line is at least ascent - descent pixels tall, as callers expect:
    // each is rounded on its own, so their sum can exceed the rounded height.
    {
        FT_Pos box = (FT_Pos)(ft_round(f->ascent) - ft_round(f->descent)) * 64;
        if (f->height < box) f->height = box;
    }

    f->page_count = (int)((face->num_glyphs + FT_PAGE_SIZE - 1) >> FT_PAGE_BITS);
    if (f->page_count < 1) f->page_count = 1;
    f->pages = (ft_glyph**)calloc((size_t)f->page_count, sizeof(ft_glyph*));
    if (!f->pages) goto fail;

#ifdef NUI_GFX_USE_HARFBUZZ
    // HarfBuzz scales positions by the face's em size, which bitmap-only
    // fonts do not have: those keep the unshaped layout.
    if (FT_IS_SCALABLE(face)) {
        f->hb = hb_ft_font_create_referenced(face);
        f->buf = hb_buffer_create();
        if (!f->hb || !hb_buffer_allocation_successful(f->buf)) goto fail;
        // Advances from the same (hinted) glyphs that are drawn.
        hb_ft_font_set_load_flags(f->hb, f->load_flags);
    }
#endif
    return f;

fail:
    nui__gfx_ft_free(f);
    return NULL;
}

void nui__gfx_ft_free(nui__gfx_ft_font* f) {
    if (!f) return;
    if (f->pages) {
        for (int p = 0; p < f->page_count; p++) {
            if (!f->pages[p]) continue;
            for (int i = 0; i < FT_PAGE_SIZE; i++) free(f->pages[p][i].pixels);
            free(f->pages[p]);
        }
        free(f->pages);
    }
#ifdef NUI_GFX_USE_HARFBUZZ
    if (f->buf) hb_buffer_destroy(f->buf);
    if (f->hb) hb_font_destroy(f->hb);
#endif
    if (f->face) FT_Done_Face(f->face);
    free(f);
    if (--g_lib_users == 0) {
        FT_Done_FreeType(g_lib);
        g_lib = NULL;
    }
}

int nui__gfx_ft_shaped(nui__gfx_ft_font* f) {
#ifdef NUI_GFX_USE_HARFBUZZ
    return f && f->hb != NULL;
#else
    (void)f;
    return 0;
#endif
}

// Loads, renders and keeps one glyph. Coverage is 8-bit: gray bitmaps are
// copied, 1-bit ones (bitmap fonts, embedded strikes) expanded to 0 / 255;
// other pixel modes (color) are kept as advance only.
static void ft_load_glyph(nui__gfx_ft_font* f, FT_UInt gid, ft_glyph* g) {
    FT_GlyphSlot slot = f->face->glyph;
    g->state = -1;
    if (FT_Load_Glyph(f->face, gid, f->load_flags)) return;
    g->state = 1;
    g->advance = slot->advance.x;
    if (slot->format != FT_GLYPH_FORMAT_BITMAP && FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL)) return;
    FT_Bitmap* bm = &slot->bitmap;
    if (bm->width == 0 || bm->rows == 0 || !bm->buffer) return;
    if (bm->pixel_mode != FT_PIXEL_MODE_GRAY && bm->pixel_mode != FT_PIXEL_MODE_MONO) return;
    unsigned char* px = (unsigned char*)malloc((size_t)bm->width * bm->rows);
    if (!px) return;
    for (unsigned int y = 0; y < bm->rows; y++) {
        // A negative pitch stores the rows bottom-up.
        const unsigned char* row = bm->pitch >= 0
            ? bm->buffer + (size_t)y * (size_t)bm->pitch
            : bm->buffer + (size_t)(bm->rows - 1 - y) * (size_t)(-bm->pitch);
        unsigned char* out = px + (size_t)y * bm->width;
        if (bm->pixel_mode == FT_PIXEL_MODE_MONO) {
            for (unsigned int x = 0; x < bm->width; x++) out[x] = (row[x >> 3] & (0x80 >> (x & 7))) ? 255 : 0;
        } else if (bm->num_grays == 256) {
            memcpy(out, row, bm->width);
        } else {
            unsigned int top = bm->num_grays > 1 ? (unsigned int)bm->num_grays - 1 : 1;
            for (unsigned int x = 0; x < bm->width; x++) out[x] = (unsigned char)(row[x] * 255u / top);
        }
    }
    g->left = slot->bitmap_left;
    g->top = slot->bitmap_top;
    g->width = (int)bm->width;
    g->height = (int)bm->rows;
    g->pixels = px;
}

static ft_glyph* ft_get_glyph(nui__gfx_ft_font* f, FT_UInt gid) {
    int p = (int)(gid >> FT_PAGE_BITS);
    if (p >= f->page_count) return NULL;
    if (!f->pages[p]) {
        f->pages[p] = (ft_glyph*)calloc(FT_PAGE_SIZE, sizeof(ft_glyph));
        if (!f->pages[p]) return NULL;
    }
    ft_glyph* g = &f->pages[p][gid & (FT_PAGE_SIZE - 1)];
    if (g->state == 0) ft_load_glyph(f, gid, g);
    return g->state > 0 ? g : NULL;
}

/* ---- layout: one walk shared by drawing and measuring ------------------ */

// Called for every glyph with its pen position (26.6, y up). Returning 0
// stops the walk. NULL when only the width is wanted.
typedef int (*ft_glyph_fn)(void* user, const ft_glyph* g, FT_Pos pen_x, FT_Pos pen_y);

#ifdef NUI_GFX_USE_HARFBUZZ
static FT_Pos ft_shape_run(nui__gfx_ft_font* f, const uint32_t* cps, int n, FT_Pos pen, ft_glyph_fn fn, void* user, int* stop) {
    hb_buffer_clear_contents(f->buf);
    hb_buffer_add_codepoints(f->buf, (const hb_codepoint_t*)cps, n, 0, n);
    hb_buffer_guess_segment_properties(f->buf);
    hb_shape(f->hb, f->buf, NULL, 0);
    unsigned int count = 0;
    hb_glyph_info_t* info = hb_buffer_get_glyph_infos(f->buf, &count);
    hb_glyph_position_t* pos = hb_buffer_get_glyph_positions(f->buf, &count);
    for (unsigned int i = 0; i < count; i++) {
        if (fn) {
            const ft_glyph* g = ft_get_glyph(f, info[i].codepoint);
            if (g && !fn(user, g, pen + pos[i].x_offset, pos[i].y_offset)) { *stop = 1; return pen; }
        }
        pen += pos[i].x_advance;
    }
    return pen;
}
#endif

// One glyph per codepoint, with the font's 'kern' table.
static FT_Pos ft_map_run(nui__gfx_ft_font* f, const uint32_t* cps, int n, FT_Pos pen, ft_glyph_fn fn, void* user, int* stop) {
    FT_UInt prev = 0;
    int kerning = FT_HAS_KERNING(f->face) != 0;
    for (int i = 0; i < n; i++) {
        FT_UInt gid = FT_Get_Char_Index(f->face, cps[i]);
        if (kerning && prev && gid) {
            FT_Vector k;
            if (!FT_Get_Kerning(f->face, prev, gid, FT_KERNING_DEFAULT, &k)) pen += k.x;
        }
        const ft_glyph* g = ft_get_glyph(f, gid);
        if (fn && g && !fn(user, g, pen, 0)) { *stop = 1; return pen; }
        if (g) pen += g->advance;
        prev = gid;
    }
    return pen;
}

// Lays out cps from pen 0 and returns the advance width (26.6). Text is
// split at tabs (4 spaces, as in the stb_truetype path); each piece is
// shaped by HarfBuzz when the font has it.
static FT_Pos ft_layout(nui__gfx_ft_font* f, const uint32_t* cps, int n, ft_glyph_fn fn, void* user) {
    FT_Pos pen = 0;
    int stop = 0, start = 0;
    for (int i = 0; i <= n && !stop; i++) {
        if (i < n && cps[i] != '\t') continue;
        if (i > start) {
#ifdef NUI_GFX_USE_HARFBUZZ
            if (f->hb) pen = ft_shape_run(f, cps + start, i - start, pen, fn, user, &stop);
            else
#endif
            pen = ft_map_run(f, cps + start, i - start, pen, fn, user, &stop);
        }
        if (i < n) {
            const ft_glyph* space = ft_get_glyph(f, FT_Get_Char_Index(f->face, ' '));
            if (space) pen += space->advance * 4;
        }
        start = i + 1;
    }
    return pen;
}

/* ---- drawing ------------------------------------------------------------- */

typedef struct {
    NuiWindow* win;
    int x, base_y;              // origin of the pen and baseline, pixels
    int bx1, by1, bx2, by2;     // drawable area (window and clip rect)
    uint32_t color;             // opaque text color
} ft_draw_ctx;

static int ft_draw_glyph(void* user, const ft_glyph* g, FT_Pos pen_x, FT_Pos pen_y) {
    ft_draw_ctx* c = (ft_draw_ctx*)user;
    int origin = c->x + ft_round(pen_x);
    if (origin > c->bx2) return 0; // nothing left to draw past the right edge
    if (!g->pixels) return 1;
    int dx = origin + g->left;
    int dy = c->base_y - ft_round(pen_y) - g->top;
    int x0 = dx < c->bx1 ? c->bx1 : dx, x1 = dx + g->width > c->bx2 ? c->bx2 : dx + g->width;
    int y0 = dy < c->by1 ? c->by1 : dy, y1 = dy + g->height > c->by2 ? c->by2 : dy + g->height;
    for (int y = y0; y < y1; y++) {
        const unsigned char* src = g->pixels + (size_t)(y - dy) * g->width;
        uint32_t* dst = c->win->backbuffer + (size_t)y * c->win->width;
        for (int x = x0; x < x1; x++) {
            unsigned char a = src[x - dx];
            if (a) nui__gfx_blend_pixel(&dst[x], c->color, a);
        }
    }
    return 1;
}

void nui__gfx_ft_draw(NuiWindow* win, nui__gfx_ft_font* f, int x, int y, const uint32_t* cps, int n, uint32_t color) {
    if (!win || !win->backbuffer || !f || !cps || n <= 0) return;
    ft_draw_ctx c;
    if (!nui__gfx_draw_bounds(win, &c.bx1, &c.by1, &c.bx2, &c.by2)) return;
    c.win = win;
    c.x = x;
    c.base_y = y + ft_round(f->ascent);
    c.color = 0xFF000000u | (color & 0x00FFFFFFu);
    ft_layout(f, cps, n, ft_draw_glyph, &c);
}

void nui__gfx_ft_measure(nui__gfx_ft_font* f, const uint32_t* cps, int n, int* width, int* height) {
    if (width) *width = (f && cps && n > 0) ? ft_round(ft_layout(f, cps, n, NULL, NULL)) : 0;
    if (height) *height = f ? ft_round(f->height) : 0;
}

void nui__gfx_ft_metrics(nui__gfx_ft_font* f, int* ascent, int* descent, int* line_height) {
    if (ascent) *ascent = f ? ft_round(f->ascent) : 0;
    if (descent) *descent = f ? ft_round(f->descent) : 0;
    if (line_height) *line_height = f ? ft_round(f->height) : 0;
}

#else
// Built without NATIVEGUI_FREETYPE: nothing here (ISO C wants a declaration).
typedef int nui__gfx_text_ft_unused;
#endif
