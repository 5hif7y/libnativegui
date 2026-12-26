// Platform-independent extensions (feat/portmaster-ui): clip rect, memory
// release, wheel mode and anti-aliased shapes. Shapes use a signed distance
// per pixel center for the coverage (1 px soft edge); interior spans skip
// the distance math.
#include "nui_internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

void nui_wsi_free(void* ptr) {
    free(ptr);
}

int nui_wsi_show_message_box_utf8(NuiWindow* parent, const char* title, const char* text, const char** buttons, int num_buttons) {
    if (!text) text = "";
    size_t tcap = strlen(text) + 1;
    wchar_t* wtext = (wchar_t*)calloc(tcap, sizeof(wchar_t));
    if (!wtext) return -1;
    nui_wsi_utf8_to_wide(text, wtext, (int)tcap);
    wchar_t** wbtns = NULL;
    if (buttons && num_buttons > 0) {
        wbtns = (wchar_t**)calloc((size_t)num_buttons, sizeof(wchar_t*));
        for (int i = 0; wbtns && i < num_buttons; i++) {
            const char* b = buttons[i] ? buttons[i] : "";
            size_t bcap = strlen(b) + 1;
            wbtns[i] = (wchar_t*)calloc(bcap, sizeof(wchar_t));
            if (wbtns[i]) nui_wsi_utf8_to_wide(b, wbtns[i], (int)bcap);
        }
    }
    int r = nui_wsi_show_message_box(parent, title, wtext, (const wchar_t**)wbtns, num_buttons);
    if (wbtns) {
        for (int i = 0; i < num_buttons; i++) free(wbtns[i]);
        free(wbtns);
    }
    free(wtext);
    return r;
}

void nui_evt_set_wheel_mode(NuiWindow* win, int mode) {
    if (win) win->wheel_mode = mode;
}

void nui_gfx_set_clip_rect(NuiWindow* win, int x, int y, int w, int h) {
    if (!win) return;
    if (w < 0) w = 0;
    if (h < 0) h = 0;
    win->clip_set = 1;
    win->clip_x = x;
    win->clip_y = y;
    win->clip_w = w;
    win->clip_h = h;
}

void nui_gfx_reset_clip_rect(NuiWindow* win) {
    if (win) win->clip_set = 0;
}

void nui_gfx_get_clip_rect(NuiWindow* win, int* x, int* y, int* w, int* h) {
    int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    if (win && !nui__gfx_draw_bounds(win, &x1, &y1, &x2, &y2)) { x2 = x1; y2 = y1; }
    if (x) *x = x1;
    if (y) *y = y1;
    if (w) *w = x2 - x1;
    if (h) *h = y2 - y1;
}

static int clamp_span(const NuiWindow* win, int x, int y, int w, int h, int* x1, int* y1, int* x2, int* y2) {
    int bx1, by1, bx2, by2;
    if (!nui__gfx_draw_bounds(win, &bx1, &by1, &bx2, &by2)) return 0;
    *x1 = x < bx1 ? bx1 : x;
    *y1 = y < by1 ? by1 : y;
    *x2 = x + w > bx2 ? bx2 : x + w;
    *y2 = y + h > by2 ? by2 : y + h;
    return *x1 < *x2 && *y1 < *y2;
}

static unsigned coverage(float d) {
    // d = signed distance from the pixel center to the edge (< 0 inside).
    float c = 0.5f - d;
    if (c <= 0.0f) return 0;
    if (c >= 1.0f) return 255;
    return (unsigned)(c * 255.0f + 0.5f);
}

void nui_gfx_fill_rect_blend(NuiWindow* win, int x, int y, int w, int h, uint32_t color) {
    if (!win || !win->backbuffer || w <= 0 || h <= 0) return;
    unsigned alpha = (color >> 24) & 0xFF;
    if (alpha == 0) return;
    int x1, y1, x2, y2;
    if (!clamp_span(win, x, y, w, h, &x1, &y1, &x2, &y2)) return;
    if (alpha == 255) {
        uint32_t opq = 0xFF000000u | (color & 0x00FFFFFFu);
        for (int cy = y1; cy < y2; cy++) {
            uint32_t* row = win->backbuffer + (size_t)cy * win->width;
            for (int cx = x1; cx < x2; cx++) row[cx] = opq;
        }
        return;
    }
    for (int cy = y1; cy < y2; cy++) {
        uint32_t* row = win->backbuffer + (size_t)cy * win->width;
        for (int cx = x1; cx < x2; cx++) nui__gfx_blend_pixel(&row[cx], color, 255);
    }
}

static uint32_t lerp_argb(uint32_t a, uint32_t b, unsigned t) {
    unsigned ia = 255 - t;
    unsigned oa = (((a >> 24) & 0xFF) * ia + ((b >> 24) & 0xFF) * t + 127) / 255;
    unsigned or_ = (((a >> 16) & 0xFF) * ia + ((b >> 16) & 0xFF) * t + 127) / 255;
    unsigned og = (((a >> 8) & 0xFF) * ia + ((b >> 8) & 0xFF) * t + 127) / 255;
    unsigned ob = ((a & 0xFF) * ia + (b & 0xFF) * t + 127) / 255;
    return (oa << 24) | (or_ << 16) | (og << 8) | ob;
}

void nui_gfx_fill_rect_gradient(NuiWindow* win, int x, int y, int w, int h, uint32_t c0, uint32_t c1, int horizontal) {
    if (!win || !win->backbuffer || w <= 0 || h <= 0) return;
    unsigned a0 = (c0 >> 24) & 0xFF, a1 = (c1 >> 24) & 0xFF;
    if (a0 == 0 && a1 == 0) return;
    int x1, y1, x2, y2;
    if (!clamp_span(win, x, y, w, h, &x1, &y1, &x2, &y2)) return;
    int opaque = (a0 == 255 && a1 == 255);
    if (horizontal) {
        int denom = w > 1 ? (w - 1) : 1;
        int span = x2 - x1;
        uint32_t stack_strip[512];
        uint32_t* strip = span <= 512 ? stack_strip : (uint32_t*)malloc((size_t)span * sizeof(uint32_t));
        if (strip) {
            for (int i = 0; i < span; i++) {
                unsigned t = (unsigned)((x1 + i - x) * 255 / denom);
                strip[i] = lerp_argb(c0, c1, t);
            }
            for (int cy = y1; cy < y2; cy++) {
                uint32_t* row = win->backbuffer + (size_t)cy * win->width + x1;
                if (opaque) {
                    memcpy(row, strip, (size_t)span * sizeof(uint32_t));
                } else {
                    for (int i = 0; i < span; i++) nui__gfx_blend_pixel(&row[i], strip[i], 255);
                }
            }
            if (strip != stack_strip) free(strip);
        } else {
            for (int cy = y1; cy < y2; cy++) {
                uint32_t* row = win->backbuffer + (size_t)cy * win->width;
                for (int cx = x1; cx < x2; cx++) {
                    unsigned t = (unsigned)((cx - x) * 255 / denom);
                    nui__gfx_blend_pixel(&row[cx], lerp_argb(c0, c1, t), 255);
                }
            }
        }
    } else {
        int denom = h > 1 ? (h - 1) : 1;
        for (int cy = y1; cy < y2; cy++) {
            unsigned t = (unsigned)((cy - y) * 255 / denom);
            uint32_t c = lerp_argb(c0, c1, t);
            uint32_t* row = win->backbuffer + (size_t)cy * win->width;
            if (opaque) {
                uint32_t opq = 0xFF000000u | (c & 0x00FFFFFFu);
                for (int cx = x1; cx < x2; cx++) row[cx] = opq;
            } else {
                for (int cx = x1; cx < x2; cx++) nui__gfx_blend_pixel(&row[cx], c, 255);
            }
        }
    }
}

// Signed distance from (px, py) to a rounded rect given by its center,
// half extents and radius.
static float sd_round_rect(float px, float py, float cx, float cy, float hw, float hh, float r) {
    float qx = fabsf(px - cx) - (hw - r);
    float qy = fabsf(py - cy) - (hh - r);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    float outside = sqrtf(ox * ox + oy * oy);
    float m = qx > qy ? qx : qy;
    float inside = m < 0 ? m : 0;
    return outside + inside - r;
}

static void round_rect_impl(NuiWindow* win, int x, int y, int w, int h, int radius, int thickness, uint32_t color) {
    if (!win || !win->backbuffer || w <= 0 || h <= 0) return;
    unsigned alpha = (color >> 24) & 0xFF;
    if (alpha == 0) return;
    int max_r = (w < h ? w : h) / 2;
    if (radius > max_r) radius = max_r;
    if (radius < 0) radius = 0;
    int x1, y1, x2, y2;
    if (!clamp_span(win, x, y, w, h, &x1, &y1, &x2, &y2)) return;
    int opaque = (alpha == 255);
    uint32_t opq = 0xFF000000u | (color & 0x00FFFFFFu);
    if (thickness <= 0 && radius == 0) {
        for (int py = y1; py < y2; py++) {
            uint32_t* row = win->backbuffer + (size_t)py * win->width;
            if (opaque) { for (int px = x1; px < x2; px++) row[px] = opq; }
            else { for (int px = x1; px < x2; px++) nui__gfx_blend_pixel(&row[px], color, 255); }
        }
        return;
    }
    float cx = x + w * 0.5f, cy = y + h * 0.5f, hw = w * 0.5f, hh = h * 0.5f, r = (float)radius;
    // Band near the border where the distance has to be computed: the
    // corners for a fill, the whole outline for a stroke.
    int band = thickness > 0 ? thickness + 1 : radius + 1;
    int mid_x1 = x + band; if (mid_x1 < x1) mid_x1 = x1;
    int mid_x2 = x + w - band; if (mid_x2 > x2) mid_x2 = x2;
    for (int py = y1; py < y2; py++) {
        uint32_t* row = win->backbuffer + (size_t)py * win->width;
        int near_y = (py < y + band) || (py >= y + h - band);
        if (thickness <= 0 && !near_y) {
            if (opaque) { for (int px = x1; px < x2; px++) row[px] = opq; }
            else { for (int px = x1; px < x2; px++) nui__gfx_blend_pixel(&row[px], color, 255); }
            continue;
        }
        if (thickness > 0 && !near_y) {
            // Stroke: skip the hollow middle span directly instead of branching per pixel.
            for (int px = x1; px < mid_x1 && px < x2; px++) {
                float d = sd_round_rect(px + 0.5f, py + 0.5f, cx, cy, hw, hh, r);
                unsigned cov = coverage(d);
                unsigned inner = coverage(d + (float)thickness);
                cov = cov > inner ? cov - inner : 0;
                if (cov) nui__gfx_blend_pixel(&row[px], color, cov);
            }
            int rx = mid_x2 > x1 ? mid_x2 : x1;
            if (rx < mid_x1) rx = mid_x1;
            for (int px = rx; px < x2; px++) {
                float d = sd_round_rect(px + 0.5f, py + 0.5f, cx, cy, hw, hh, r);
                unsigned cov = coverage(d);
                unsigned inner = coverage(d + (float)thickness);
                cov = cov > inner ? cov - inner : 0;
                if (cov) nui__gfx_blend_pixel(&row[px], color, cov);
            }
            continue;
        }
        for (int px = x1; px < x2; px++) {
            int near_x = (px < x + band) || (px >= x + w - band);
            if (thickness <= 0 && !near_x) {
                if (opaque) row[px] = opq;
                else nui__gfx_blend_pixel(&row[px], color, 255);
                continue;
            }
            float d = sd_round_rect(px + 0.5f, py + 0.5f, cx, cy, hw, hh, r);
            unsigned cov = coverage(d);
            if (thickness > 0) {
                unsigned inner = coverage(d + (float)thickness);
                cov = cov > inner ? cov - inner : 0;
            }
            if (cov) nui__gfx_blend_pixel(&row[px], color, cov);
        }
    }
}

void nui_gfx_fill_round_rect(NuiWindow* win, int x, int y, int w, int h, int radius, uint32_t color) {
    round_rect_impl(win, x, y, w, h, radius, 0, color);
}

void nui_gfx_draw_round_rect(NuiWindow* win, int x, int y, int w, int h, int radius, int thickness, uint32_t color) {
    if (thickness <= 0) thickness = 1;
    round_rect_impl(win, x, y, w, h, radius, thickness, color);
}

// Opacity (0..1) of a drop shadow at signed distance sd from its shape:
// full inside, then a smoothstep fade to 0 over blur px; blur 0 is a hard
// edge with the usual 1 px anti-aliasing.
static float shadow_falloff(float sd, float blur) {
    if (blur <= 0.0f) return (float)coverage(sd) / 255.0f;
    if (sd <= 0.0f) return 1.0f;
    if (sd >= blur) return 0.0f;
    float t = 1.0f - sd / blur;
    return t * t * (3.0f - 2.0f * t);
}

// Mix of two 0xAARRGGBB colors, t/255 of b, with premultiplied alpha so a
// transparent end does not tint the other one.
static uint32_t mix_color(uint32_t a, uint32_t b, unsigned t) {
    unsigned wa = ((a >> 24) & 0xFF) * (255 - t), wb = ((b >> 24) & 0xFF) * t;
    unsigned sum = wa + wb;
    if (sum == 0) return 0;
    uint32_t out = (uint32_t)((sum + 127) / 255) << 24;
    for (int sh = 0; sh <= 16; sh += 8) {
        unsigned c = (((a >> sh) & 0xFF) * wa + ((b >> sh) & 0xFF) * wb + sum / 2) / sum;
        out |= (uint32_t)c << sh;
    }
    return out;
}

// Rounded rect + 1 px border + drop shadow in one pass (ported from
// native-excalidraw's toolbar panels). Per pixel: c = the rect's coverage,
// body = the fill mixed with the border by the part of the pixel within
// 1 px of the edge, s = the shadow's opacity. The shadow only shows on the
// uncovered part of the pixel: blending it with s(1 - c) / (1 - A c) (A =
// body alpha) and then the body with c gives exactly
// c * body + (1 - c) * (dst under the shadow), for any fill alpha.
void nui_gfx_fill_round_rect_with_shadow(NuiWindow* win, int x, int y, int w, int h, int radius,
                                uint32_t fill_color, uint32_t border_color,
                                int shadow_blur, int shadow_dx, int shadow_dy, uint32_t shadow_color) {
    if (!win || !win->backbuffer || w <= 0 || h <= 0) return;
    unsigned fill_a = (fill_color >> 24) & 0xFF, border_a = (border_color >> 24) & 0xFF;
    unsigned shadow_a = (shadow_color >> 24) & 0xFF;
    if (!fill_a && !border_a && !shadow_a) return;
    if (shadow_blur < 0) shadow_blur = 0;
    int max_r = (w < h ? w : h) / 2;
    if (radius > max_r) radius = max_r;
    if (radius < 0) radius = 0;
    // Bounds: the rect, plus the shadow rect grown by the blur.
    int bx1 = x - 1, by1 = y - 1, bx2 = x + w + 1, by2 = y + h + 1;
    if (shadow_a) {
        int g = shadow_blur + 1;
        if (x + shadow_dx - g < bx1) bx1 = x + shadow_dx - g;
        if (y + shadow_dy - g < by1) by1 = y + shadow_dy - g;
        if (x + shadow_dx + w + g > bx2) bx2 = x + shadow_dx + w + g;
        if (y + shadow_dy + h + g > by2) by2 = y + shadow_dy + h + g;
    }
    int x1, y1, x2, y2;
    if (!clamp_span(win, bx1, by1, bx2 - bx1, by2 - by1, &x1, &y1, &x2, &y2)) return;
    float hw = w * 0.5f, hh = h * 0.5f, r = (float)radius, blur = (float)shadow_blur;
    float cx = x + hw, cy = y + hh, scx = cx + (float)shadow_dx, scy = cy + (float)shadow_dy;
    // Pixels at least `deep` px inside every edge are plain fill: past the
    // corner arcs and the 1 px border, and fully covered (no shadow).
    int deep = radius + 2;
    for (int py = y1; py < y2; py++) {
        uint32_t* row = win->backbuffer + (size_t)py * win->width;
        int deep_y = py >= y + deep && py < y + h - deep;
        for (int px = x1; px < x2; px++) {
            if (deep_y && px >= x + deep && px < x + w - deep) {
                if (fill_a) nui__gfx_blend_pixel(&row[px], fill_color, 255);
                continue;
            }
            float fx = px + 0.5f, fy = py + 0.5f;
            float d = sd_round_rect(fx, fy, cx, cy, hw, hh, r);
            unsigned cov = coverage(d);
            uint32_t body = fill_color;
            if (cov && border_a) {
                unsigned t = 255 - coverage(d + 1.0f); // part of the pixel in the border
                if (t) body = mix_color(fill_color, border_color, t);
            }
            if (shadow_a && cov < 255) {
                float s = shadow_falloff(sd_round_rect(fx, fy, scx, scy, hw, hh, r), blur);
                float c = (float)cov / 255.0f, ac = c * (float)((body >> 24) & 0xFF) / 255.0f;
                float wgt = s * (1.0f - c) / (1.0f - ac);
                unsigned sc = wgt >= 1.0f ? 255u : (unsigned)(wgt * 255.0f + 0.5f);
                if (sc) nui__gfx_blend_pixel(&row[px], shadow_color, sc);
            }
            if (cov) nui__gfx_blend_pixel(&row[px], body, cov);
        }
    }
}

void nui_gfx_fill_circle(NuiWindow* win, int cx, int cy, int radius, uint32_t color) {
    if (!win || !win->backbuffer || radius <= 0) return;
    if (((color >> 24) & 0xFF) == 0) return;
    int x1, y1, x2, y2;
    if (!clamp_span(win, cx - radius - 1, cy - radius - 1, 2 * radius + 3, 2 * radius + 3, &x1, &y1, &x2, &y2)) return;
    float fcx = (float)cx, fcy = (float)cy, r = (float)radius;
    for (int py = y1; py < y2; py++) {
        uint32_t* row = win->backbuffer + (size_t)py * win->width;
        float dy = py + 0.5f - fcy;
        for (int px = x1; px < x2; px++) {
            float dx = px + 0.5f - fcx;
            unsigned cov = coverage(sqrtf(dx * dx + dy * dy) - r);
            if (cov) nui__gfx_blend_pixel(&row[px], color, cov);
        }
    }
}

void nui_gfx_draw_line_aa(NuiWindow* win, float x1f, float y1f, float x2f, float y2f, float thickness, uint32_t color) {
    if (!win || !win->backbuffer) return;
    if (((color >> 24) & 0xFF) == 0) return;
    if (thickness <= 0) thickness = 1.0f;
    float hr = thickness * 0.5f;
    int minx = (int)floorf((x1f < x2f ? x1f : x2f) - hr - 1);
    int maxx = (int)ceilf((x1f > x2f ? x1f : x2f) + hr + 1);
    int miny = (int)floorf((y1f < y2f ? y1f : y2f) - hr - 1);
    int maxy = (int)ceilf((y1f > y2f ? y1f : y2f) + hr + 1);
    int bx1, by1, bx2, by2;
    if (!clamp_span(win, minx, miny, maxx - minx, maxy - miny, &bx1, &by1, &bx2, &by2)) return;
    float vx = x2f - x1f, vy = y2f - y1f;
    float len2 = vx * vx + vy * vy;
    for (int py = by1; py < by2; py++) {
        uint32_t* row = win->backbuffer + (size_t)py * win->width;
        for (int px = bx1; px < bx2; px++) {
            float wx = px + 0.5f - x1f, wy = py + 0.5f - y1f;
            float t = len2 > 0 ? (wx * vx + wy * vy) / len2 : 0;
            if (t < 0) t = 0;
            if (t > 1) t = 1;
            float ex = wx - t * vx, ey = wy - t * vy;
            unsigned cov = coverage(sqrtf(ex * ex + ey * ey) - hr);
            if (cov) nui__gfx_blend_pixel(&row[px], color, cov);
        }
    }
}

void nui_gfx_draw_polyline_aa(NuiWindow* win, const float* xy, int n, float thickness, uint32_t color,
                              const float* dash, int dash_count, float dash_offset) {
    if (!win || !win->backbuffer || !xy || n < 2 || ((color >> 24) & 0xFF) == 0) return;
    // Pattern: odd counts repeat (SVG); a pattern summing to ~0 means solid.
    float pat[32];
    int np = 0;
    float total = 0;
    if (dash && dash_count > 0) {
        int reps = (dash_count % 2) ? 2 : 1;
        for (int r = 0; r < reps; r++)
            for (int i = 0; i < dash_count && np < 32; i++) {
                float d = dash[i] > 0 ? dash[i] : 0;
                pat[np++] = d;
                total += d;
            }
        if (np % 2) np--; // keep on/off pairs after truncation
    }
    if (np == 0 || total < 0.01f) {
        for (int i = 0; i + 1 < n; i++)
            nui_gfx_draw_line_aa(win, xy[2 * i], xy[2 * i + 1], xy[2 * i + 2], xy[2 * i + 3], thickness, color);
        return;
    }
    // Where the pattern starts: element k with `left` px remaining.
    float off = fmodf(dash_offset, total);
    if (off < 0) off += total;
    int k = 0;
    while (off > 0 && off >= pat[k]) { off -= pat[k]; k = (k + 1) % np; }
    float left = pat[k] - off;
    for (int i = 0; i + 1 < n; i++) {
        float ax = xy[2 * i], ay = xy[2 * i + 1], bx = xy[2 * i + 2], by = xy[2 * i + 3];
        float len = sqrtf((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
        float pos = 0;
        while (pos < len) {
            float step = left < len - pos ? left : len - pos;
            if (k % 2 == 0 && pat[k] == 0) { // zero-length dash: a round dot
                float t = pos / len;
                nui_gfx_draw_line_aa(win, ax + (bx - ax) * t, ay + (by - ay) * t,
                                     ax + (bx - ax) * t, ay + (by - ay) * t, thickness, color);
            } else if (k % 2 == 0 && step > 0) {
                float t0 = pos / len, t1 = (pos + step) / len;
                nui_gfx_draw_line_aa(win, ax + (bx - ax) * t0, ay + (by - ay) * t0,
                                     ax + (bx - ax) * t1, ay + (by - ay) * t1, thickness, color);
            }
            pos += step;
            left -= step;
            if (left <= 1e-4f) { k = (k + 1) % np; left = pat[k]; }
        }
    }
}

void nui_gfx_draw_cubic_bezier_aa(NuiWindow* win, float x0, float y0, float x1, float y1,
                                  float x2, float y2, float x3, float y3,
                                  float thickness, uint32_t color,
                                  const float* dash, int dash_count, float dash_offset) {
    if (!win || !win->backbuffer || ((color >> 24) & 0xFF) == 0) return;
    float d01 = hypotf(x1 - x0, y1 - y0);
    float d12 = hypotf(x2 - x1, y2 - y1);
    float d23 = hypotf(x3 - x2, y3 - y2);
    float approx_len = d01 + d12 + d23;
    int steps = (int)(approx_len / 3.0f) + 1;
    if (steps < 8) steps = 8;
    if (steps > 64) steps = 64;
    float pts[65 * 2];
    for (int i = 0; i <= steps; i++) {
        float t = (float)i / (float)steps;
        float u = 1.0f - t;
        float b0 = u * u * u;
        float b1 = 3.0f * u * u * t;
        float b2 = 3.0f * u * t * t;
        float b3 = t * t * t;
        pts[2 * i]     = b0 * x0 + b1 * x1 + b2 * x2 + b3 * x3;
        pts[2 * i + 1] = b0 * y0 + b1 * y1 + b2 * y2 + b3 * y3;
    }
    nui_gfx_draw_polyline_aa(win, pts, steps + 1, thickness, color, dash, dash_count, dash_offset);
}

// Even-odd fill of a polygon given as n points (xy = x0, y0, x1, y1, ...;
// closed implicitly), anti-aliased: 4 sub-scanlines per row and fractional
// span ends give each pixel its covered fraction. Honours the clip rect.
// A NaN or infinite vertex slips past the `<`/`>` span clamps below (every
// comparison with NaN is false), and floorf/ceilf of it indexes the coverage
// buffers out of bounds; a huge-but-finite coordinate overflows the int cast.
// Reject such polygons up front so the fillers never write out of range
// (libnativegui LNG-D-04, shared by fill_polygon / _gradient / _shadow).
static int nui__gfx_poly_coords_ok(const float* xy, int n) {
    for (int i = 0; i < 2 * n; i++) {
        float v = xy[i];
        if (!(v > -1e15f && v < 1e15f)) return 0; // also false for NaN / inf
    }
    return 1;
}

void nui_gfx_fill_polygon(NuiWindow* win, const float* xy, int n, uint32_t color) {
    if (!win || !win->backbuffer || !xy || n < 3 || ((color >> 24) & 0xFF) == 0) return;
    if (!nui__gfx_poly_coords_ok(xy, n)) return;
    int bx1, by1, bx2, by2;
    if (!nui__gfx_draw_bounds(win, &bx1, &by1, &bx2, &by2)) return;
    float miny = xy[1], maxy = xy[1];
    for (int i = 1; i < n; i++) {
        if (xy[2 * i + 1] < miny) miny = xy[2 * i + 1];
        if (xy[2 * i + 1] > maxy) maxy = xy[2 * i + 1];
    }
    int y0 = (int)floorf(miny), y1 = (int)ceilf(maxy);
    if (y0 < by1) y0 = by1;
    if (y1 > by2) y1 = by2;
    if (y0 >= y1) return;
    int W = bx2 - bx1;
    float* cov = (float*)malloc((size_t)(W + 1) * sizeof(float));
    float* xs = (float*)malloc((size_t)n * sizeof(float));
    if (!cov || !xs) { free(cov); free(xs); return; }
    for (int y = y0; y < y1; y++) {
        for (int i = 0; i <= W; i++) cov[i] = 0;
        int any = 0;
        for (int s = 0; s < 4; s++) {
            float sy = (float)y + ((float)s + 0.5f) / 4.0f;
            int k = 0;
            for (int i = 0; i < n; i++) {
                int j = (i + 1) % n;
                float ax = xy[2 * i], ay = xy[2 * i + 1], bx = xy[2 * j], by = xy[2 * j + 1];
                if ((ay <= sy && by > sy) || (by <= sy && ay > sy))
                    xs[k++] = ax + (sy - ay) * (bx - ax) / (by - ay);
            }
            for (int i = 1; i < k; i++) { // insertion sort: few crossings per line
                float v = xs[i];
                int j = i - 1;
                while (j >= 0 && xs[j] > v) { xs[j + 1] = xs[j]; j--; }
                xs[j + 1] = v;
            }
            for (int p = 0; p + 1 < k; p += 2) {
                float xa = xs[p], xb = xs[p + 1];
                if (xa < (float)bx1) xa = (float)bx1;
                if (xb > (float)bx2) xb = (float)bx2;
                if (xa >= xb) continue;
                any = 1;
                int ia = (int)floorf(xa), ib = (int)floorf(xb);
                if (ia == ib) { cov[ia - bx1] += 0.25f * (xb - xa); continue; }
                cov[ia - bx1] += 0.25f * ((float)(ia + 1) - xa);
                for (int q = ia + 1; q < ib; q++) cov[q - bx1] += 0.25f;
                if (ib < bx2) cov[ib - bx1] += 0.25f * (xb - (float)ib);
            }
        }
        if (!any) continue;
        uint32_t* row = win->backbuffer + (size_t)y * win->width;
        for (int x = bx1; x < bx2; x++) {
            float c = cov[x - bx1];
            if (c <= 0.002f) continue;
            // blend_pixel multiplies by the colour's own alpha, so a translucent
            // fill colour already blends correctly; pass coverage as the weight.
            unsigned a = c >= 1.0f ? 255u : (unsigned)(c * 255.0f + 0.5f);
            nui__gfx_blend_pixel(&row[x], color, a);
        }
    }
    free(cov);
    free(xs);
}

// Look up a gradient colour at parameter t (clamped to [0,1]) in parallel
// stop arrays, interpolating per channel in sRGB.
static uint32_t nui__gfx_gradient_at(float t, const float* offsets, const uint32_t* colors, int nstops) {
    if (t <= offsets[0]) return colors[0];
    if (t >= offsets[nstops - 1]) return colors[nstops - 1];
    int i = 0;
    while (i + 1 < nstops && t > offsets[i + 1]) i++;
    float o0 = offsets[i], o1 = offsets[i + 1];
    float f = (o1 > o0) ? (t - o0) / (o1 - o0) : 0.0f;
    uint32_t c0 = colors[i], c1 = colors[i + 1];
    unsigned out = 0;
    for (int s = 0; s < 32; s += 8) {
        int ch0 = (int)((c0 >> s) & 0xFF), ch1 = (int)((c1 >> s) & 0xFF);
        int ch = (int)((float)ch0 + (float)(ch1 - ch0) * f + 0.5f);
        if (ch < 0) ch = 0; else if (ch > 255) ch = 255;
        out |= ((unsigned)ch & 0xFF) << s;
    }
    return out;
}

void nui_gfx_fill_polygon_gradient(NuiWindow* win, const float* xy, int n,
                                   float gx0, float gy0, float gx1, float gy1,
                                   const float* offsets, const uint32_t* colors, int nstops) {
    if (!win || !win->backbuffer || !xy || n < 3 || nstops < 1) return;
    if (!nui__gfx_poly_coords_ok(xy, n)) return;
    float ax = gx1 - gx0, ay = gy1 - gy0;
    float axis2 = ax * ax + ay * ay;
    if (axis2 < 1e-9f) { // degenerate axis: solid fill of the first stop
        nui_gfx_fill_polygon(win, xy, n, colors[0]);
        return;
    }
    int bx1, by1, bx2, by2;
    if (!nui__gfx_draw_bounds(win, &bx1, &by1, &bx2, &by2)) return;
    float miny = xy[1], maxy = xy[1];
    for (int i = 1; i < n; i++) {
        if (xy[2 * i + 1] < miny) miny = xy[2 * i + 1];
        if (xy[2 * i + 1] > maxy) maxy = xy[2 * i + 1];
    }
    int y0 = (int)floorf(miny), y1 = (int)ceilf(maxy);
    if (y0 < by1) y0 = by1;
    if (y1 > by2) y1 = by2;
    if (y0 >= y1) return;
    int W = bx2 - bx1;
    float* cov = (float*)malloc((size_t)(W + 1) * sizeof(float));
    float* xs = (float*)malloc((size_t)n * sizeof(float));
    if (!cov || !xs) { free(cov); free(xs); return; }
    for (int y = y0; y < y1; y++) {
        for (int i = 0; i <= W; i++) cov[i] = 0;
        int any = 0;
        for (int s = 0; s < 4; s++) {
            float sy = (float)y + ((float)s + 0.5f) / 4.0f;
            int k = 0;
            for (int i = 0; i < n; i++) {
                int j = (i + 1) % n;
                float ptax = xy[2 * i], ptay = xy[2 * i + 1], ptbx = xy[2 * j], ptby = xy[2 * j + 1];
                if ((ptay <= sy && ptby > sy) || (ptby <= sy && ptay > sy))
                    xs[k++] = ptax + (sy - ptay) * (ptbx - ptax) / (ptby - ptay);
            }
            for (int i = 1; i < k; i++) {
                float v = xs[i];
                int j = i - 1;
                while (j >= 0 && xs[j] > v) { xs[j + 1] = xs[j]; j--; }
                xs[j + 1] = v;
            }
            for (int p = 0; p + 1 < k; p += 2) {
                float xa = xs[p], xb = xs[p + 1];
                if (xa < (float)bx1) xa = (float)bx1;
                if (xb > (float)bx2) xb = (float)bx2;
                if (xa >= xb) continue;
                any = 1;
                int ia = (int)floorf(xa), ib = (int)floorf(xb);
                if (ia == ib) { cov[ia - bx1] += 0.25f * (xb - xa); continue; }
                cov[ia - bx1] += 0.25f * ((float)(ia + 1) - xa);
                for (int q = ia + 1; q < ib; q++) cov[q - bx1] += 0.25f;
                if (ib < bx2) cov[ib - bx1] += 0.25f * (xb - (float)ib);
            }
        }
        if (!any) continue;
        uint32_t* row = win->backbuffer + (size_t)y * win->width;
        for (int x = bx1; x < bx2; x++) {
            float c = cov[x - bx1];
            if (c <= 0.002f) continue;
            float t = ((((float)x + 0.5f) - gx0) * ax + (((float)y + 0.5f) - gy0) * ay) / axis2;
            uint32_t gc = nui__gfx_gradient_at(t, offsets, colors, nstops);
            unsigned ga = (gc >> 24) & 0xFF;
            unsigned a = c >= 1.0f ? ga : (unsigned)(c * (float)ga + 0.5f);
            if (a == 0) continue;
            nui__gfx_blend_pixel(&row[x], gc, a);
        }
    }
    free(cov);
    free(xs);
}

// Separable box blur (one pass, radius r) of an 8-bit mask, using a scratch
// buffer `tmp` of the same size. Three passes approximate a Gaussian.
static void nui__gfx_box_blur(unsigned char* m, int w, int h, int r, unsigned char* tmp) {
    if (r < 1) return;
    int win = 2 * r + 1;
    for (int y = 0; y < h; y++) {
        unsigned char* row = m + (size_t)y * w;
        unsigned char* out = tmp + (size_t)y * w;
        int sum = 0;
        for (int x = -r; x <= r; x++) sum += row[x < 0 ? 0 : (x >= w ? w - 1 : x)];
        for (int x = 0; x < w; x++) {
            out[x] = (unsigned char)(sum / win);
            int add = x + r + 1, sub = x - r;
            sum += row[add >= w ? w - 1 : add] - row[sub < 0 ? 0 : sub];
        }
    }
    for (int x = 0; x < w; x++) {
        int sum = 0;
        for (int y = -r; y <= r; y++) sum += tmp[(size_t)(y < 0 ? 0 : (y >= h ? h - 1 : y)) * w + x];
        for (int y = 0; y < h; y++) {
            m[(size_t)y * w + x] = (unsigned char)(sum / win);
            int add = y + r + 1, sub = y - r;
            sum += tmp[(size_t)(add >= h ? h - 1 : add) * w + x] - tmp[(size_t)(sub < 0 ? 0 : sub) * w + x];
        }
    }
}

// Draw a soft drop shadow of an arbitrary polygon: the polygon's coverage is
// rasterized to a mask, Gaussian-blurred by `blur` px (0 = hard), offset by
// (dx,dy), and composited at `color` (its alpha scales the shadow strength).
// Draw this before the shape itself. Companion to fill_round_rect_with_shadow
// for non-rectangular shapes.
void nui_gfx_fill_polygon_shadow(NuiWindow* win, const float* xy, int n,
                                 float dx, float dy, int blur, uint32_t color) {
    if (!win || !win->backbuffer || !xy || n < 3) return;
    if (!nui__gfx_poly_coords_ok(xy, n)) return;
    unsigned ca = (color >> 24) & 0xFF;
    if (ca == 0) return;
    if (blur < 0) blur = 0;

    float minx = xy[0], maxx = xy[0], miny = xy[1], maxy = xy[1];
    for (int i = 1; i < n; i++) {
        float x = xy[2 * i], y = xy[2 * i + 1];
        if (x < minx) minx = x; if (x > maxx) maxx = x;
        if (y < miny) miny = y; if (y > maxy) maxy = y;
    }
    int pad = blur + 2;
    int mx0 = (int)floorf(minx) - pad, my0 = (int)floorf(miny) - pad;
    int mw = (int)ceilf(maxx) - mx0 + pad + 1;
    int mh = (int)ceilf(maxy) - my0 + pad + 1;
    if (mw <= 0 || mh <= 0 || (long long)mw * mh > 16000000) return;
    unsigned char* mask = (unsigned char*)calloc((size_t)mw * mh, 1);
    float* xs = (float*)malloc((size_t)n * sizeof(float));
    float* accum = (float*)malloc((size_t)mw * sizeof(float));
    if (!mask || !xs || !accum) { free(mask); free(xs); free(accum); return; }

    for (int y = 0; y < mh; y++) {
        for (int i = 0; i < mw; i++) accum[i] = 0;
        for (int s = 0; s < 4; s++) {
            float sy = (float)(my0 + y) + ((float)s + 0.5f) / 4.0f;
            int k = 0;
            for (int i = 0; i < n; i++) {
                int j = (i + 1) % n;
                float ay = xy[2 * i + 1], by = xy[2 * j + 1];
                if ((ay <= sy && by > sy) || (by <= sy && ay > sy)) {
                    float axx = xy[2 * i], bxx = xy[2 * j];
                    xs[k++] = axx + (sy - ay) * (bxx - axx) / (by - ay);
                }
            }
            for (int i = 1; i < k; i++) { float v = xs[i]; int j = i - 1; while (j >= 0 && xs[j] > v) { xs[j + 1] = xs[j]; j--; } xs[j + 1] = v; }
            for (int p = 0; p + 1 < k; p += 2) {
                float xa = xs[p] - mx0, xb = xs[p + 1] - mx0;
                if (xa < 0) xa = 0; if (xb > mw) xb = mw;
                if (xa >= xb) continue;
                int ia = (int)floorf(xa), ib = (int)floorf(xb);
                if (ia == ib) { accum[ia] += 0.25f * (xb - xa); continue; }
                accum[ia] += 0.25f * ((float)(ia + 1) - xa);
                for (int q = ia + 1; q < ib; q++) accum[q] += 0.25f;
                if (ib < mw) accum[ib] += 0.25f * (xb - (float)ib);
            }
        }
        unsigned char* mrow = mask + (size_t)y * mw;
        for (int x = 0; x < mw; x++) {
            float c = accum[x]; if (c > 1.0f) c = 1.0f;
            mrow[x] = (unsigned char)(c * 255.0f + 0.5f);
        }
    }

    if (blur > 0) {
        unsigned char* tmp = (unsigned char*)malloc((size_t)mw * mh);
        if (tmp) {
            int r = blur / 2; if (r < 1) r = 1;
            for (int pass = 0; pass < 3; pass++) nui__gfx_box_blur(mask, mw, mh, r, tmp);
            free(tmp);
        }
    }

    int bx1, by1, bx2, by2;
    if (nui__gfx_draw_bounds(win, &bx1, &by1, &bx2, &by2)) {
        int ox = (int)(dx + 0.5f), oy = (int)(dy + 0.5f);
        for (int y = 0; y < mh; y++) {
            int dsty = my0 + y + oy;
            if (dsty < by1 || dsty >= by2) continue;
            unsigned char* mrow = mask + (size_t)y * mw;
            uint32_t* drow = win->backbuffer + (size_t)dsty * win->width;
            for (int x = 0; x < mw; x++) {
                unsigned mv = mrow[x];
                if (mv == 0) continue;
                int dstx = mx0 + x + ox;
                if (dstx < bx1 || dstx >= bx2) continue;
                // blend_pixel applies the colour's alpha; pass the mask coverage.
                nui__gfx_blend_pixel(&drow[dstx], color, mv);
            }
        }
    }
    free(mask);
    free(xs);
    free(accum);
}
