#ifndef LOGL_COMMON_H
#define LOGL_COMMON_H

// Shared helpers of the learnopengl examples: backend choice from the
// command line, a frame clock with an optional FPS cap (portable: nui_wsi
// ticks and nui_evt_wait_timeout), a generated cube, a procedural texture
// and a small text overlay drawn with the 2D layer (nui_rhi2d).
//
// Command line (every example):
//   -software        software backend (default)
//   -opengl1         OpenGL 1 backend (Win32, NATIVEGUI_RENDERER_GL1=ON);
//                    falls back to software when it is not available
//   -fps N           frame cap for the animated examples (default 60, 0 = none)
//   -vsync 0|1       OpenGL swap interval (default 1)
// Overlay font: $LOGL_FONT, else a platform default; no overlay without one.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui.h"
#include "nui_rhi.h"
#include "nui_rhi2d.h"

typedef struct {
    NuiRhiBackend backend;
    int max_fps;
    int vsync;
} LoglOptions;

static inline LoglOptions logl_parse_args(int argc, char** argv) {
    LoglOptions o;
    o.backend = NUI_RHI_BACKEND_SOFTWARE;
    o.max_fps = 60;
    o.vsync = 1;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-opengl1") == 0) o.backend = NUI_RHI_BACKEND_OPENGL1;
        else if (strcmp(argv[i], "-software") == 0) o.backend = NUI_RHI_BACKEND_SOFTWARE;
        else if (strcmp(argv[i], "-fps") == 0 && i + 1 < argc) o.max_fps = atoi(argv[++i]);
        else if (strcmp(argv[i], "-vsync") == 0 && i + 1 < argc) o.vsync = atoi(argv[++i]);
    }
    return o;
}

// Creates a device for the requested backend, or a software one when it
// fails (the API itself never falls back silently).
static inline NuiRhiDevice* logl_create_renderer(NuiWindow* win, const LoglOptions* o) {
    NuiRhiDevice* r = nui_rhi_create_device(win, o->backend);
    if (!r && o->backend != NUI_RHI_BACKEND_SOFTWARE) {
        printf("Backend %d not available, using the software renderer.\n", (int)o->backend);
        r = nui_rhi_create_device(win, NUI_RHI_BACKEND_SOFTWARE);
    }
    if (r) {
        printf("Renderer: %s\n", nui_rhi_get_backend_name(r));
        nui_rhi_set_vsync(r, o->vsync);
    }
    fflush(stdout);
    return r;
}

// ---------------------------------------------------------------------------
// Frame clock: delta time and an FPS cap that keeps handling events while
// it waits (nui_evt_wait_timeout instead of a blind sleep).
// ---------------------------------------------------------------------------

typedef struct {
    uint64_t last;        // ms, previous tick
    uint64_t frame_start; // ms
    int max_fps;
    int frames;
    uint64_t fps_since;
    int fps;              // frames counted in the last full second
} LoglClock;

static inline void logl_clock_init(LoglClock* c, int max_fps) {
    memset(c, 0, sizeof(*c));
    c->last = c->frame_start = c->fps_since = nui_wsi_get_ticks();
    c->max_fps = max_fps;
}

// Seconds since the previous call (clamped to 0.1 s after a stall).
static inline float logl_clock_tick(LoglClock* c) {
    uint64_t now = nui_wsi_get_ticks();
    float dt = (float)(now - c->last) / 1000.0f;
    c->last = c->frame_start = now;
    if (dt > 0.1f) dt = 0.1f;
    c->frames++;
    if (now - c->fps_since >= 1000) {
        c->fps = c->frames;
        c->frames = 0;
        c->fps_since = now;
    }
    return dt;
}

// Waits for the rest of the frame. Returns 1 with *ev filled when an event
// arrived meanwhile (handle it like the polled ones).
static inline int logl_clock_wait(LoglClock* c, NuiEvent* ev) {
    memset(ev, 0, sizeof(*ev));
    if (c->max_fps <= 0) return 0;
    uint64_t end = c->frame_start + (uint64_t)(1000 / c->max_fps);
    uint64_t now = nui_wsi_get_ticks();
    if (now >= end) return 0;
    nui_evt_wait_timeout(ev, (int)(end - now));
    return ev->type != NUI_EVT_TYPE_NONE;
}

// ---------------------------------------------------------------------------
// Overlay text (nui_rhi2d layer over whatever the frame drew)
// ---------------------------------------------------------------------------

static inline NuiFont* logl_load_font(float size) {
    const char* env = getenv("LOGL_FONT");
    const char* paths[] = {
        env,
#ifdef _WIN32
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "C:\\Windows\\Fonts\\arial.ttf",
#else
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf",
#endif
    };
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        if (!paths[i] || !*paths[i]) continue;
        NuiFont* f = nui_gfx_load_font(paths[i], size);
        if (f) return f;
    }
    return NULL;
}

// Draws one line of text with a translucent backdrop in the top-left corner,
// on top of what was submitted already. Call before nui_rhi_present.
static inline void logl_overlay(NuiRhiDevice* r, NuiFont* font, const char* text) {
    if (!font || !text) return;
    int tw = 0, th = 0;
    nui_gfx_measure_text_utf8(font, text, &tw, &th);
    NuiRhiColor shade = { 0, 0, 0, 150 };
    NuiRhiColor white = { 255, 255, 255, 255 };
    nui_rhi2d_begin_frame(r);
    nui_rhi2d_fill_rect(r, 0, 0, (float)tw + 16, (float)th + 8, shade);
    nui_rhi2d_draw_text(r, font, text, 8, 4, white);
    nui_rhi2d_flush(r);
}

// ---------------------------------------------------------------------------
// Geometry and textures, generated (no data tables or assets from the book)
// ---------------------------------------------------------------------------

#define LOGL_CUBE_VERTICES 36

// Unit cube centred on the origin, 6 faces x 2 triangles, counter-clockwise
// seen from outside (so back faces can be culled). Per vertex: x y z, then
// u v when with_uv, then r g b a when with_color (one colour per face,
// darker towards one corner to show the interpolation). Returns the number
// of floats per vertex.
static inline int logl_make_cube(float* out, int with_uv, int with_color) {
    // normal, u axis, v axis with u x v = normal
    static const float faces[6][3][3] = {
        { { 1, 0, 0 }, { 0, 0, -1 }, { 0, 1, 0 } },
        { { -1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } },
        { { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, -1 } },
        { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } },
        { { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } },
        { { 0, 0, -1 }, { -1, 0, 0 }, { 0, 1, 0 } },
    };
    static const float colors[6][3] = {
        { 0.90f, 0.30f, 0.25f }, { 0.25f, 0.75f, 0.35f }, { 0.25f, 0.45f, 0.90f },
        { 0.95f, 0.80f, 0.25f }, { 0.75f, 0.35f, 0.85f }, { 0.25f, 0.80f, 0.85f },
    };
    static const float corner[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    static const int order[6] = { 0, 1, 2, 0, 2, 3 };
    int stride = 3 + (with_uv ? 2 : 0) + (with_color ? 4 : 0);
    float* p = out;
    for (int f = 0; f < 6; f++) {
        const float* n = faces[f][0];
        const float* u = faces[f][1];
        const float* v = faces[f][2];
        for (int k = 0; k < 6; k++) {
            float s = corner[order[k]][0], t = corner[order[k]][1];
            for (int a = 0; a < 3; a++) p[a] = 0.5f * (n[a] + s * u[a] + t * v[a]);
            int o = 3;
            if (with_uv) {
                p[o++] = (s + 1.0f) * 0.5f;
                p[o++] = 1.0f - (t + 1.0f) * 0.5f;   // texture row 0 at the top
            }
            if (with_color) {
                float shade = (s < 0 && t < 0) ? 0.55f : 1.0f;
                p[o++] = colors[f][0] * shade;
                p[o++] = colors[f][1] * shade;
                p[o++] = colors[f][2] * shade;
                p[o++] = 1.0f;
            }
            p += stride;
        }
    }
    return stride;
}

// RGB texture: 8x8 coloured checker inside a darker frame, with a diagonal
// stripe, so that the affine vs perspective-correct difference is visible.
static inline unsigned char* logl_make_texture(int size) {
    unsigned char* px = (unsigned char*)malloc((size_t)size * size * 3);
    if (!px) return NULL;
    int border = size / 16, cell = size / 8;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            unsigned char* p = px + ((size_t)y * size + x) * 3;
            int r, g, b;
            if (x < border || y < border || x >= size - border || y >= size - border) {
                r = 90; g = 60; b = 35;
            } else if (abs(x - y) < size / 32) {
                r = 240; g = 240; b = 240;
            } else if (((x / cell) + (y / cell)) & 1) {
                r = 200; g = 140; b = 60;
            } else {
                r = 60; g = 110; b = 170;
            }
            p[0] = (unsigned char)r;
            p[1] = (unsigned char)g;
            p[2] = (unsigned char)b;
        }
    }
    return px;
}

#endif // LOGL_COMMON_H
