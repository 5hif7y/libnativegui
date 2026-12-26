#ifndef NUI_GFX_H
#define NUI_GFX_H

/* nui_gfx: 2D software drawing into a window's backbuffer. Pixels, lines,
 * rects, circles, polygons, anti-aliasing, alpha blending, clipping,
 * rounded rects and shadows, text and fonts, images, SVG. Part of nui.h.
 *
 * Colors are 0xAARRGGBB. The plain drawing calls (clear, pixel, line, rect,
 * text, image) ignore the alpha byte; the *_blend, rounded, AA, polygon and
 * tinted calls honour it (0xFF = opaque). Every call but nui_gfx_clear
 * honours the clip rectangle.
 */

#include "nui_wsi.h"

#ifdef __cplusplus
extern "C" {
#endif

// Drawing utilities
void nui_gfx_clear(NuiWindow* win, uint32_t color);
void nui_gfx_draw_pixel(NuiWindow* win, int x, int y, uint32_t color);
void nui_gfx_draw_line(NuiWindow* win, int x1, int y1, int x2, int y2, uint32_t color);
void nui_gfx_draw_rect(NuiWindow* win, int x, int y, int w, int h, uint32_t color);
void nui_gfx_fill_rect(NuiWindow* win, int x, int y, int w, int h, uint32_t color);

// Font rendering
typedef struct NuiFont NuiFont;
NuiFont* nui_gfx_load_font(const char* font_path, float font_size);
// Like nui_gfx_load_font, but em_px is the em size (what documents and
// most toolkits call the font size: "12 px" = 12 px em square). The font is
// loaded at the ascent - descent height that gives that em. No fallback list:
// NULL if font_path cannot be read.
NuiFont* nui_gfx_load_font_em(const char* font_path, float em_px);
void nui_gfx_free_font(NuiFont* font);
void nui_gfx_draw_text(NuiWindow* win, NuiFont* font, int x, int y, const wchar_t* text, uint32_t color);
void nui_gfx_measure_text(NuiFont* font, const wchar_t* text, int* width, int* height);

// Images (typedef NuiImage: nui_wsi.h, which uses it for icons).
struct NuiImage {
    uint32_t* pixels;      // RGBA8888 pixels (or frame array)
    int w;                 // Width
    int h;                 // Height
    int frame_count;       // GIF frame count (1 for static)
    int* frame_delays;     // GIF frame delays (ms)
    int current_frame;     // GIF current frame
    uint32_t** frames;     // Array of frame pixel buffers for animated GIFs
};

NuiImage* nui_gfx_load_image(const char* filepath);
void nui_gfx_free_image(NuiImage* img);
void nui_gfx_draw_image(NuiWindow* win, NuiImage* img, int dx, int dy, int dw, int dh, int sx, int sy, int sw, int sh, int rotation, int flip);

// Images from memory (PNG/JPG/BMP/GIF via stb_image, or SVG text) and from
// raw pixels (0xAARRGGBB, copied). Free with nui_gfx_free_image.
NuiImage* nui_gfx_load_image_from_memory(const unsigned char* data, int len);
NuiImage* nui_gfx_load_svg_from_memory(const char* svg_text, int len, int width, int height);
NuiImage* nui_gfx_create_image(int w, int h, const uint32_t* pixels);

// Canvas: a NuiWindow that is only a backbuffer (no system window), for
// drawing with the nui_gfx_* functions in memory: text masks, thumbnails,
// tests. Pixels are 0xAARRGGBB, cleared to 0; read them with
// nui_wsi_get_backbuffer. Other nui_wsi_* calls do nothing on a canvas.
// Free it with nui_gfx_free_canvas, not nui_wsi_destroy_window.
NuiWindow* nui_gfx_create_canvas(int width, int height);
void nui_gfx_free_canvas(NuiWindow* canvas);
// Writes the window or canvas backbuffer as an RGB PNG file. Returns 1 on success.
int nui_gfx_save_png(NuiWindow* win, const char* filepath);

// Fonts from memory (the buffer is copied).
NuiFont* nui_gfx_load_font_from_memory(const unsigned char* data, int len, float font_size);
// Vertical metrics in pixels: ascent (> 0), descent (< 0), line height.
void nui_gfx_get_font_metrics(NuiFont* font, int* ascent, int* descent, int* line_height);
// UTF-8 variants of DrawText / MeasureText.
void nui_gfx_draw_text_utf8(NuiWindow* win, NuiFont* font, int x, int y, const char* text, uint32_t color);
void nui_gfx_measure_text_utf8(NuiFont* font, const char* text, int* width, int* height);
// Rotated UTF-8 text (one line). The text box is the one
// nui_gfx_draw_text_utf8 fills (measured width x line height); its point at
// fractions (anchor_x, anchor_y) of the box (0,0 = top-left, 0.5,0.5 =
// center) is placed at (x, y) and the box is rotated about it by angle_deg,
// clockwise on screen. Anti-aliased (bilinear), works with either text
// backend, honours the clip rect. angle 0 matches nui_gfx_draw_text_utf8
// up to sub-pixel placement.
void nui_gfx_draw_text_utf8_rotated(NuiWindow* win, NuiFont* font, float x, float y, float angle_deg,
                                    float anchor_x, float anchor_y, const char* text, uint32_t color);
// Font fallback: characters font has no glyph for are drawn (and measured)
// with the first font of its fallback chain that has one (each font may have
// its own fallback; chains are followed up to 8 fonts). The fallback is not
// owned: free it after the fonts that use it. Glyphs share font's baseline;
// sizes are each font's own (load the fallback at the same size). Applies
// to stb_truetype fonts; a FreeType font ignores its fallback for now.
void nui_gfx_set_font_fallback(NuiFont* font, NuiFont* fallback);
// 1 if font has a glyph for codepoint (always 1 for FreeType fonts).
int nui_gfx_font_has_glyph(NuiFont* font, uint32_t codepoint);
// Loads the first system font found with wide coverage (CJK first:
// Microsoft YaHei, SimSun, Yu Gothic, Malgun on Windows; Noto Sans CJK,
// WenQuanYi, Droid Fallback, DejaVu on Unix) at font_size, with
// stb_truetype, or NULL.
NuiFont* nui_gfx_load_fallback_font(float font_size);
// nui_gfx_load_fallback_font with an em size (see nui_gfx_load_font_em).
NuiFont* nui_gfx_load_fallback_font_em(float em_px);

// System font discovery. Returns a heap-allocated UTF-8 path (free with
// nui_wsi_free) to a readable TrueType/OpenType font matching style, or NULL.
// Checks $NUI_FONT / $GW_FONT (and $NUI_FONT_MONO for MONO), curated OS paths,
// and a bounded scan of standard font directories on Unix.
#define NUI_GFX_FONT_UI   0
#define NUI_GFX_FONT_MONO 1
char* nui_gfx_find_system_font(int style);

// Clip rectangle for every drawing call except nui_gfx_clear (which always
// fills the whole backbuffer). It is intersected with the window at draw
// time, so it survives resizes.
void nui_gfx_set_clip_rect(NuiWindow* win, int x, int y, int w, int h);
void nui_gfx_reset_clip_rect(NuiWindow* win);
void nui_gfx_get_clip_rect(NuiWindow* win, int* x, int* y, int* w, int* h);

// Alpha-aware shapes (color = 0xAARRGGBB).
void nui_gfx_fill_rect_blend(NuiWindow* win, int x, int y, int w, int h, uint32_t color);
// Linear gradient fill from c0 to c1 (horizontal != 0: left->right; 0: top->bottom).
void nui_gfx_fill_rect_gradient(NuiWindow* win, int x, int y, int w, int h, uint32_t c0, uint32_t c1, int horizontal);
void nui_gfx_fill_round_rect(NuiWindow* win, int x, int y, int w, int h, int radius, uint32_t color);
void nui_gfx_draw_round_rect(NuiWindow* win, int x, int y, int w, int h, int radius, int thickness, uint32_t color);
void nui_gfx_fill_circle(NuiWindow* win, int cx, int cy, int radius, uint32_t color);
void nui_gfx_draw_line_aa(NuiWindow* win, float x1, float y1, float x2, float y2, float thickness, uint32_t color);
// Even-odd, anti-aliased polygon fill; xy = n points as x0, y0, x1, y1, ...
void nui_gfx_fill_polygon(NuiWindow* win, const float* xy, int n, uint32_t color);
// As nui_gfx_fill_polygon, but filled with a linear gradient running from
// (x0,y0) [stop offset 0] to (x1,y1) [stop offset 1]; bands are perpendicular
// to that axis. stops are nstops color stops given as parallel arrays
// `offsets` (0..1, ascending) and `colors` (0xAARRGGBB), interpolated per
// channel in sRGB; a pixel before the first / after the last stop takes that
// stop's color. nstops < 1 or a zero-length axis fall back to a solid fill of
// the first stop (or nothing when there are no stops).
void nui_gfx_fill_polygon_gradient(NuiWindow* win, const float* xy, int n,
                                   float x0, float y0, float x1, float y1,
                                   const float* offsets, const uint32_t* colors, int nstops);
// Soft drop shadow of an arbitrary polygon: the polygon's coverage mask is
// Gaussian-blurred by `blur` px (0 = hard), offset by (dx,dy), and composited
// at `color` (its alpha scales the shadow strength). Draw before the shape.
// Companion to nui_gfx_fill_round_rect_with_shadow for non-rectangular shapes.
void nui_gfx_fill_polygon_shadow(NuiWindow* win, const float* xy, int n,
                                 float dx, float dy, int blur, uint32_t color);
// Open polyline through n points (xy as above), anti-aliased, thickness in
// px. dash: lengths in px alternating drawn, gap, drawn, gap... (an odd
// count is repeated, as in SVG); NULL or dash_count 0 = solid. The pattern
// runs on across vertices, starting dash_offset px into it. Each drawn
// piece is a round-capped segment, so joins are round; with a translucent
// color the overlap at a join is blended twice.
void nui_gfx_draw_polyline_aa(NuiWindow* win, const float* xy, int n, float thickness, uint32_t color,
                              const float* dash, int dash_count, float dash_offset);
// Anti-aliased cubic Bezier curve through (x0,y0)..(x3,y3) with optional dash
// pattern (same rules as nui_gfx_draw_polyline_aa).
void nui_gfx_draw_cubic_bezier_aa(NuiWindow* win, float x0, float y0, float x1, float y1,
                                  float x2, float y2, float x3, float y3,
                                  float thickness, uint32_t color,
                                  const float* dash, int dash_count, float dash_offset);
// Draws an image tinted: every pixel's RGB is replaced by tint's RGB and
// its alpha multiplied by tint's alpha (monochrome icons in any color).
void nui_gfx_draw_image_tinted(NuiWindow* win, NuiImage* img, int dx, int dy, int dw, int dh, uint32_t tint);

// Floating panel: a rounded rect filled with fill_color, a 1 px border in
// border_color along its inside edge (alpha 0 = no border) and a soft drop
// shadow, all composed in one signed-distance pass so each anti-aliased
// edge is blended once. The shadow is the same rounded rect moved by
// (shadow_dx, shadow_dy), at full shadow_color inside and fading out with
// a smoothstep over shadow_blur px (0 = hard edge); its alpha is the
// strength (e.g. 0x30000000). As with CSS box-shadow it is only drawn
// outside the rect, so a translucent fill does not show it. Honours the
// clip rect; radius is clamped to half the smaller side.
void nui_gfx_fill_round_rect_with_shadow(NuiWindow* win, int x, int y, int w, int h, int radius,
                                uint32_t fill_color, uint32_t border_color,
                                int shadow_blur, int shadow_dx, int shadow_dy, uint32_t shadow_color);


#ifdef __cplusplus
}
#endif

#endif // NUI_GFX_H
