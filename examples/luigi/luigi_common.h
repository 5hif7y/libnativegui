// Helpers shared by the luigi-inspired demos (examples/luigi): font
// lookup, HSV <-> RGB, and the two widgets nui_ui does not have (a slider
// and an HSV color picker), built on nui_ui_interact.
#ifndef LUIGI_COMMON_H
#define LUIGI_COMMON_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "nui.h"
#include "nui_ui.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// Font: $NUI_FONT (a .ttf path), else a sans-serif font in the usual places,
// else nui_gfx_load_font's own fallback list.
static inline NuiFont* demo_load_font(float size) {
    static const char* candidates[] = {
#ifdef _WIN32
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "C:\\Windows\\Fonts\\arial.ttf",
#else
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
#endif
    };
    const char* env = getenv("NUI_FONT");
    if (!env || !*env) env = getenv("GW_FONT"); // the name before nui_
    if (env && *env) {
        NuiFont* f = nui_gfx_load_font(env, size);
        if (f) return f;
    }
    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
        FILE* fp = fopen(candidates[i], "rb"); // nui_gfx_load_font falls back silently: check first
        if (!fp) continue;
        fclose(fp);
        NuiFont* f = nui_gfx_load_font(candidates[i], size);
        if (f) return f;
    }
    return nui_gfx_load_font(NULL, size);
}

static inline float demo_clamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }
static inline uint32_t demo_byte(float x) { return (uint32_t)(demo_clamp01(x) * 255.0f + 0.5f); }

// h, s, v in [0, 1]; result is opaque 0xFFRRGGBB.
static inline uint32_t demo_hsv_to_rgb(float h, float s, float v) {
    float r, g, b;
    if (s <= 0.0f) {
        r = g = b = v;
    } else {
        float hh = (h - floorf(h)) * 6.0f;
        int i = (int)hh;
        float f = hh - (float)i;
        float p = v * (1.0f - s), q = v * (1.0f - s * f), t = v * (1.0f - s * (1.0f - f));
        switch (i % 6) {
            case 0:  r = v; g = t; b = p; break;
            case 1:  r = q; g = v; b = p; break;
            case 2:  r = p; g = v; b = t; break;
            case 3:  r = p; g = q; b = v; break;
            case 4:  r = t; g = p; b = v; break;
            default: r = v; g = p; b = q; break;
        }
    }
    return 0xFF000000u | (demo_byte(r) << 16) | (demo_byte(g) << 8) | demo_byte(b);
}

static inline void demo_rgb_to_hsv(uint32_t rgb, float* h, float* s, float* v) {
    float r = ((rgb >> 16) & 0xFF) / 255.0f;
    float g = ((rgb >> 8) & 0xFF) / 255.0f;
    float b = (rgb & 0xFF) / 255.0f;
    float mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    float mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    float d = mx - mn;
    *v = mx;
    *s = mx > 0.0f ? d / mx : 0.0f;
    if (d <= 0.0f) {
        *h = 0.0f;
    } else {
        if (mx == r)      *h = (g - b) / d + (g < b ? 6.0f : 0.0f);
        else if (mx == g) *h = (b - r) / d + 2.0f;
        else              *h = (r - g) / d + 4.0f;
        *h /= 6.0f;
    }
}

// Horizontal slider in the next layout cell (*value in [0, 1]). Returns 1
// when the value changed this frame (click or drag; the drag keeps going
// outside the cell).
static inline int demo_slider(NuiUiContext* ui, const char* id, float* value) {
    const NuiUiTheme* t = nui_ui_get_theme(ui);
    NuiWindow* win = nui_ui_get_window(ui);
    NuiUiRect r = nui_ui_next_rect(ui);
    int hovered = 0, held = 0;
    nui_ui_interact(ui, nui_ui_get_id(ui, id), r, &hovered, &held);
    int knob = 7; // radius
    int x0 = r.x + knob, span = r.w - 2 * knob;
    if (span < 1) span = 1;
    int changed = 0;
    if (held) {
        int mx, my;
        nui_ui_mouse_pos(ui, &mx, &my);
        float nv = demo_clamp01((float)(mx - x0) / (float)span);
        if (nv != *value) { *value = nv; changed = 1; }
    }
    int cy = r.y + r.h / 2;
    int kx = x0 + (int)(demo_clamp01(*value) * span + 0.5f);
    nui_gfx_fill_round_rect(win, x0, cy - 2, span, 4, 2, t->panel_alt);
    if (kx > x0) nui_gfx_fill_round_rect(win, x0, cy - 2, kx - x0, 4, 2, t->accent);
    nui_gfx_fill_circle(win, kx, cy, knob, held ? t->accent : t->text);
    if (hovered && !held) nui_gfx_fill_circle(win, kx, cy, knob, t->hover);
    return changed;
}

typedef struct { float h, s, v; } DemoHSV;

// HSV color picker in r: a hue/saturation wheel and a value bar on its
// right, like luigi's UIColorPicker. Returns 1 when *c changed.
static inline int demo_color_picker(NuiUiContext* ui, const char* id, NuiUiRect r, DemoHSV* c) {
    NuiWindow* win = nui_ui_get_window(ui);
    const NuiUiTheme* t = nui_ui_get_theme(ui);
    int bar_w = 22, gap = 14;
    int d = r.h < r.w - bar_w - gap ? r.h : r.w - bar_w - gap;
    if (d < 8) return 0;
    int radius = d / 2;
    int x = r.x + (r.w - (d + gap + bar_w)) / 2;
    int cx = x + radius, cy = r.y + r.h / 2;
    NuiUiRect wheel = { cx - radius, cy - radius, d, d };
    NuiUiRect bar = { x + d + gap, cy - radius, bar_w, d };
    NuiUiId base = nui_ui_get_id(ui, id);
    DemoHSV old = *c;
    int held = 0, mx, my;
    nui_ui_mouse_pos(ui, &mx, &my);

    nui_ui_interact(ui, base ^ 0x1111u, wheel, NULL, &held);
    if (held) {
        float dx = (float)(mx - cx), dy = (float)(my - cy);
        float dist = sqrtf(dx * dx + dy * dy);
        float a = atan2f(dy, dx);
        if (a < 0) a += 2.0f * (float)M_PI;
        c->h = a / (2.0f * (float)M_PI);
        c->s = demo_clamp01(dist / (float)radius);
    }
    nui_ui_interact(ui, base ^ 0x2222u, bar, NULL, &held);
    if (held) c->v = demo_clamp01(1.0f - (float)(my - bar.y) / (float)bar.h);
    int changed = c->h != old.h || c->s != old.s || c->v != old.v;

    // Wheel: hue around, saturation outwards, at the current value.
    for (int j = -radius; j <= radius; j++) {
        for (int i = -radius; i <= radius; i++) {
            float dist = sqrtf((float)(i * i + j * j));
            if (dist > (float)radius) continue;
            float a = atan2f((float)j, (float)i);
            if (a < 0) a += 2.0f * (float)M_PI;
            nui_gfx_draw_pixel(win, cx + i, cy + j, demo_hsv_to_rgb(a / (2.0f * (float)M_PI), dist / (float)radius, c->v));
        }
    }
    int px = cx + (int)(cosf(c->h * 2.0f * (float)M_PI) * c->s * radius);
    int py = cy + (int)(sinf(c->h * 2.0f * (float)M_PI) * c->s * radius);
    nui_gfx_draw_round_rect(win, px - 6, py - 6, 12, 12, 6, 2, 0xFF000000);
    nui_gfx_draw_round_rect(win, px - 5, py - 5, 10, 10, 5, 1, 0xFFFFFFFF);

    // Value bar: the current hue and saturation from bright to dark.
    for (int j = 0; j < bar.h; j++)
        nui_gfx_fill_rect(win, bar.x, bar.y + j, bar.w, 1, demo_hsv_to_rgb(c->h, c->s, 1.0f - (float)j / (float)bar.h));
    nui_gfx_draw_rect(win, bar.x, bar.y, bar.w, bar.h, t->border);
    int ty = bar.y + (int)((1.0f - c->v) * (bar.h - 1));
    nui_gfx_fill_rect(win, bar.x - 3, ty - 1, bar.w + 6, 3, 0xFF000000);
    nui_gfx_fill_rect(win, bar.x - 2, ty, bar.w + 4, 1, 0xFFFFFFFF);
    if (changed) nui_ui_request_frame(ui); // widgets drawn earlier may show the color
    return changed;
}

#endif // LUIGI_COMMON_H
