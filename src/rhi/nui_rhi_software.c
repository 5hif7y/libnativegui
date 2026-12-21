// nui_rhi software backend: interprets the recorded commands with a CPU
// rasterizer. Target: a NuiWindow's backbuffer (Present = nui_wsi_present) or an
// own pixel buffer (offscreen).
//
// Pipeline per triangle: vertex fetch -> clip = mvp * pos -> clipping
// against the near/far planes and an x/y guard band (Sutherland-Hodgman in
// clip space) -> perspective divide -> 24.8 fixed-point edge functions with
// a top-left fill rule (watertight: shared edges are drawn once) -> depth
// test -> fixed-function shading (tint * vertex colour * texture) -> blend.
//
// Derived from the rasterizers of recreating-learnopengl-book
// (renderer_explicit_software.c: barycentric edge functions, affine vs
// perspective-correct interpolation) and native-excalidraw
// (renderer_software.c), without their demo-specific face colours, depth
// shading and wireframe overlay.

#include "nui_rhi_internal.h"
#include "nui_internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    NuiWindow* win;      // window target, or NULL
    uint32_t* own;       // offscreen colour buffer
    int own_w, own_h;
    float* depth;
    int depth_w, depth_h;
} SwState;

// ---------------------------------------------------------------------------
// Target
// ---------------------------------------------------------------------------

static uint32_t* sw_color(NuiRhiDevice* r, int* w, int* h) {
    SwState* s = (SwState*)r->state;
    if (s->win) return nui_wsi_get_backbuffer(s->win, w, h);
    *w = s->own_w;
    *h = s->own_h;
    return s->own;
}

static float* sw_depth(SwState* s, int w, int h) {
    if (!s->depth || s->depth_w != w || s->depth_h != h) {
        free(s->depth);
        s->depth = (float*)malloc((size_t)w * h * sizeof(float));
        s->depth_w = s->depth ? w : 0;
        s->depth_h = s->depth ? h : 0;
        if (s->depth) {
            for (size_t i = 0; i < (size_t)w * h; i++) s->depth[i] = 1.0f;
        }
    }
    return s->depth;
}

static void sw_get_size(NuiRhiDevice* r, int* w, int* h) {
    sw_color(r, w, h);
}

static int sw_resize(NuiRhiDevice* r, int w, int h) {
    SwState* s = (SwState*)r->state;
    uint32_t* p = (uint32_t*)malloc((size_t)w * h * sizeof(uint32_t));
    if (!p) return 0;
    for (size_t i = 0; i < (size_t)w * h; i++) p[i] = 0xFF000000u;
    free(s->own);
    s->own = p;
    s->own_w = w;
    s->own_h = h;
    return 1;
}

static void sw_present(NuiRhiDevice* r) {
    SwState* s = (SwState*)r->state;
    if (s->win) nui_wsi_present(s->win);
}

static int sw_read_pixels(NuiRhiDevice* r, uint32_t* dst) {
    int w = 0, h = 0;
    uint32_t* src = sw_color(r, &w, &h);
    if (!src) return 0;
    for (size_t i = 0; i < (size_t)w * h; i++) dst[i] = src[i] | 0xFF000000u;
    return 1;
}

static void sw_destroy(NuiRhiDevice* r) {
    SwState* s = (SwState*)r->state;
    if (!s) return;
    free(s->own);
    free(s->depth);
    free(s);
    r->state = NULL;
}

// ---------------------------------------------------------------------------
// Rasterizer
// ---------------------------------------------------------------------------

#define SUB 256          // sub-pixel steps (24.8 fixed point)
#define GUARD 16.0f      // x/y guard band, in NDC units
#define NATTR 6          // u v r g b a

typedef struct {
    float x, y, z, w;
    float a[NATTR];
} ClipVert;

typedef struct {
    int64_t X, Y;        // fixed-point window position
    float z;             // depth 0..1
    float iw;            // 1 / w
    float a[NATTR];      // attributes (times iw when perspective-correct)
} ScreenVert;

typedef struct {
    uint32_t* color;
    float* depth;
    int w, h;
    int sx1, sy1, sx2, sy2;             // drawable area: target and scissor
    const NuiRhiPipelineDesc* pd;
    const NuiRhiBuffer* vb;
    const NuiRhiBuffer* ib;
    const NuiRhiTexture* tex;
    NuiRhiPushConstants pc;
    // per triangle
    int textured;
    int flat;
    int perspective;
    float flat_rgba[4];
} SwCtx;

static const NuiRhiPipelineDesc k_default_pipeline = {
    NUI_RHI_VERTEX_LAYOUT_POS, 0, 0, 0, NUI_RHI_FRONT_FACE_CCW, 0, NULL, NULL
};

static int64_t floordiv(int64_t a, int64_t b) {
    int64_t q = a / b;
    if ((a % b) != 0 && ((a < 0) != (b < 0))) q--;
    return q;
}

static inline uint8_t to_u8(float v) {
    if (v <= 0.0f) return 0;
    if (v >= 1.0f) return 255;
    return (uint8_t)(v * 255.0f + 0.5f);
}

static inline uint32_t texel_at(const NuiRhiTexture* t, int x, int y) {
    if (t->flags & NUI_RHI_TEXTURE_REPEAT) {
        x %= t->width;
        if (x < 0) x += t->width;
        y %= t->height;
        if (y < 0) y += t->height;
    } else {
        if (x < 0) x = 0; else if (x >= t->width) x = t->width - 1;
        if (y < 0) y = 0; else if (y >= t->height) y = t->height - 1;
    }
    return t->pixels[(size_t)y * t->width + x];
}

static void sample(const NuiRhiTexture* t, float u, float v, float out[4]) {
    if (!(t->flags & NUI_RHI_TEXTURE_LINEAR)) {
        uint32_t p = texel_at(t, (int)floorf(u * t->width), (int)floorf(v * t->height));
        out[0] = ((p >> 16) & 0xFF) * (1.0f / 255.0f);
        out[1] = ((p >> 8) & 0xFF) * (1.0f / 255.0f);
        out[2] = (p & 0xFF) * (1.0f / 255.0f);
        out[3] = ((p >> 24) & 0xFF) * (1.0f / 255.0f);
        return;
    }
    float fx = u * t->width - 0.5f, fy = v * t->height - 0.5f;
    float x0f = floorf(fx), y0f = floorf(fy);
    float ax = fx - x0f, ay = fy - y0f;
    int x0 = (int)x0f, y0 = (int)y0f;
    uint32_t p00 = texel_at(t, x0, y0), p10 = texel_at(t, x0 + 1, y0);
    uint32_t p01 = texel_at(t, x0, y0 + 1), p11 = texel_at(t, x0 + 1, y0 + 1);
    static const int shift[4] = { 16, 8, 0, 24 };
    for (int k = 0; k < 4; k++) {
        int sh = shift[k];
        float c00 = (float)((p00 >> sh) & 0xFF), c10 = (float)((p10 >> sh) & 0xFF);
        float c01 = (float)((p01 >> sh) & 0xFF), c11 = (float)((p11 >> sh) & 0xFF);
        float top = c00 + (c10 - c00) * ax, bot = c01 + (c11 - c01) * ax;
        out[k] = (top + (bot - top) * ay) * (1.0f / 255.0f);
    }
}

static inline void put_pixel(SwCtx* c, uint32_t* dst, const float rgba[4]) {
    uint32_t rgb = ((uint32_t)to_u8(rgba[0]) << 16) | ((uint32_t)to_u8(rgba[1]) << 8) | to_u8(rgba[2]);
    if (c->pd->blend) {
        nui__gfx_blend_pixel(dst, ((uint32_t)to_u8(rgba[3]) << 24) | rgb, 255);
    } else {
        *dst = 0xFF000000u | rgb;
    }
}

typedef struct {
    int64_t A, B;   // dy, dx of the edge p -> q
    int64_t bias;   // 0 on top/left edges, -1 otherwise
    int64_t px, py; // p
} Edge;

static void edge_setup(Edge* e, const ScreenVert* p, const ScreenVert* q) {
    e->A = q->Y - p->Y;
    e->B = q->X - p->X;
    e->px = p->X;
    e->py = p->Y;
    // Clockwise on screen (y down): left edges go up, top edges go right.
    int top_left = (e->A < 0) || (e->A == 0 && e->B > 0);
    e->bias = top_left ? 0 : -1;
}

static inline int64_t edge_eval(const Edge* e, int64_t X, int64_t Y) {
    return e->B * (Y - e->py) - e->A * (X - e->px);
}

static void raster_tri(SwCtx* c, const ScreenVert* v0, const ScreenVert* v1, const ScreenVert* v2) {
    int64_t area = (v1->X - v0->X) * (v2->Y - v0->Y) - (v1->Y - v0->Y) * (v2->X - v0->X);
    if (area == 0) return;
    if (c->pd->cull_back_faces) {
        // area < 0 is counter-clockwise in NDC (y up).
        int front = c->pd->front_face == NUI_RHI_FRONT_FACE_CCW ? (area < 0) : (area > 0);
        if (!front) return;
    }
    if (area < 0) {
        const ScreenVert* t = v1;
        v1 = v2;
        v2 = t;
        area = -area;
    }

    int64_t minX = v0->X, maxX = v0->X, minY = v0->Y, maxY = v0->Y;
    if (v1->X < minX) minX = v1->X;
    if (v2->X < minX) minX = v2->X;
    if (v1->X > maxX) maxX = v1->X;
    if (v2->X > maxX) maxX = v2->X;
    if (v1->Y < minY) minY = v1->Y;
    if (v2->Y < minY) minY = v2->Y;
    if (v1->Y > maxY) maxY = v1->Y;
    if (v2->Y > maxY) maxY = v2->Y;
    // Pixels whose centre (i * SUB + SUB/2) lies in the bounding box.
    int64_t x0 = -floordiv(-(minX - SUB / 2), SUB), x1 = floordiv(maxX - SUB / 2, SUB);
    int64_t y0 = -floordiv(-(minY - SUB / 2), SUB), y1 = floordiv(maxY - SUB / 2, SUB);
    if (x0 < c->sx1) x0 = c->sx1;
    if (y0 < c->sy1) y0 = c->sy1;
    if (x1 > c->sx2 - 1) x1 = c->sx2 - 1;
    if (y1 > c->sy2 - 1) y1 = c->sy2 - 1;
    if (x0 > x1 || y0 > y1) return;

    Edge e0, e1, e2; // e0 weighs v0 (edge v1 -> v2), e1 weighs v1, e2 weighs v2
    edge_setup(&e0, v1, v2);
    edge_setup(&e1, v2, v0);
    edge_setup(&e2, v0, v1);
    float inv_area = 1.0f / (float)area;
    int depth_test = c->pd->depth_test;
    int need_attr = !c->flat;

    for (int64_t y = y0; y <= y1; y++) {
        int64_t PY = y * SUB + SUB / 2, PX = x0 * SUB + SUB / 2;
        int64_t w0 = edge_eval(&e0, PX, PY), w1 = edge_eval(&e1, PX, PY), w2 = edge_eval(&e2, PX, PY);
        int64_t s0 = -e0.A * SUB, s1 = -e1.A * SUB, s2 = -e2.A * SUB;
        uint32_t* row = c->color + (size_t)y * c->w;
        float* drow = c->depth + (size_t)y * c->w;
        for (int64_t x = x0; x <= x1; x++, w0 += s0, w1 += s1, w2 += s2) {
            if (((w0 + e0.bias) | (w1 + e1.bias) | (w2 + e2.bias)) < 0) continue;
            float l0 = (float)w0 * inv_area, l1 = (float)w1 * inv_area, l2 = (float)w2 * inv_area;
            if (depth_test) {
                float z = l0 * v0->z + l1 * v1->z + l2 * v2->z;
                if (!(z < drow[x])) continue;
                drow[x] = z;
            }
            if (!need_attr) {
                put_pixel(c, &row[x], c->flat_rgba);
                continue;
            }
            float a[NATTR];
            if (c->perspective) {
                float iw = l0 * v0->iw + l1 * v1->iw + l2 * v2->iw;
                float k = iw != 0.0f ? 1.0f / iw : 0.0f;
                for (int i = 0; i < NATTR; i++) a[i] = (l0 * v0->a[i] + l1 * v1->a[i] + l2 * v2->a[i]) * k;
            } else {
                for (int i = 0; i < NATTR; i++) a[i] = l0 * v0->a[i] + l1 * v1->a[i] + l2 * v2->a[i];
            }
            float rgba[4] = {
                c->pc.tint[0] * a[2], c->pc.tint[1] * a[3], c->pc.tint[2] * a[4], c->pc.tint[3] * a[5]
            };
            if (c->textured) {
                float t[4];
                sample(c->tex, a[0], a[1], t);
                rgba[0] *= t[0];
                rgba[1] *= t[1];
                rgba[2] *= t[2];
                rgba[3] *= t[3];
            }
            put_pixel(c, &row[x], rgba);
        }
    }
}

// Clip-space planes: dot(plane, (x, y, z, w)) >= 0 is inside.
static const float k_planes[6][4] = {
    { 0, 0, 1, 1 },        // near   z >= -w
    { 0, 0, -1, 1 },       // far    z <= w
    { 1, 0, 0, GUARD },    // left
    { -1, 0, 0, GUARD },   // right
    { 0, 1, 0, GUARD },    // bottom
    { 0, -1, 0, GUARD },   // top
};

static inline float plane_dist(int p, const ClipVert* v) {
    return k_planes[p][0] * v->x + k_planes[p][1] * v->y + k_planes[p][2] * v->z + k_planes[p][3] * v->w;
}

static void lerp_vert(ClipVert* o, const ClipVert* a, const ClipVert* b, float t) {
    o->x = a->x + (b->x - a->x) * t;
    o->y = a->y + (b->y - a->y) * t;
    o->z = a->z + (b->z - a->z) * t;
    o->w = a->w + (b->w - a->w) * t;
    for (int i = 0; i < NATTR; i++) o->a[i] = a->a[i] + (b->a[i] - a->a[i]) * t;
}

static void to_screen(const SwCtx* c, const ClipVert* v, ScreenVert* s) {
    float iw = 1.0f / v->w;
    float nx = v->x * iw, ny = v->y * iw, nz = v->z * iw;
    double sx = (nx + 1.0) * 0.5 * c->w, sy = (1.0 - ny) * 0.5 * c->h;
    s->X = (int64_t)floor(sx * SUB + 0.5);
    s->Y = (int64_t)floor(sy * SUB + 0.5);
    float z = nz * 0.5f + 0.5f;
    s->z = z < 0.0f ? 0.0f : (z > 1.0f ? 1.0f : z);
    s->iw = iw;
    for (int i = 0; i < NATTR; i++) s->a[i] = c->perspective ? v->a[i] * iw : v->a[i];
}

static void draw_triangle(SwCtx* c, const ClipVert* in) {
    // Outcodes: skip clipping when every vertex is inside every plane.
    int all_in = 1;
    for (int p = 0; p < 6 && all_in; p++) {
        for (int k = 0; k < 3; k++) {
            if (plane_dist(p, &in[k]) < 0.0f) { all_in = 0; break; }
        }
    }
    ClipVert buf_a[12], buf_b[12];
    ClipVert* poly = buf_a;
    int n = 3;
    memcpy(buf_a, in, 3 * sizeof(ClipVert));
    if (!all_in) {
        ClipVert* out = buf_b;
        for (int p = 0; p < 6 && n > 0; p++) {
            int m = 0;
            for (int i = 0; i < n; i++) {
                const ClipVert* a = &poly[i];
                const ClipVert* b = &poly[(i + 1) % n];
                float da = plane_dist(p, a), db = plane_dist(p, b);
                if (da >= 0.0f) out[m++] = *a;
                if ((da >= 0.0f) != (db >= 0.0f)) lerp_vert(&out[m++], a, b, da / (da - db));
            }
            ClipVert* t = poly;
            poly = out;
            out = t;
            n = m;
        }
        if (n < 3) return;
    }
    ScreenVert sv[12];
    for (int i = 0; i < n; i++) {
        if (!(poly[i].w > 1e-20f)) return;
        to_screen(c, &poly[i], &sv[i]);
    }
    for (int i = 1; i + 1 < n; i++) raster_tri(c, &sv[0], &sv[i], &sv[i + 1]);
}

static void fetch(const SwCtx* c, uint32_t index, int stride, int uv_off, int col_off, ClipVert* v) {
    const float* f = (const float*)c->vb->data + (size_t)index * stride;
    const float* m = c->pc.mvp;
    float x = f[0], y = f[1], z = f[2];
    v->x = m[0] * x + m[4] * y + m[8] * z + m[12];
    v->y = m[1] * x + m[5] * y + m[9] * z + m[13];
    v->z = m[2] * x + m[6] * y + m[10] * z + m[14];
    v->w = m[3] * x + m[7] * y + m[11] * z + m[15];
    v->a[0] = uv_off >= 0 ? f[uv_off] : 0.0f;
    v->a[1] = uv_off >= 0 ? f[uv_off + 1] : 0.0f;
    for (int k = 0; k < 4; k++) v->a[2 + k] = col_off >= 0 ? f[col_off + k] : 1.0f;
}

static void draw(SwCtx* c, int indexed, uint32_t count, uint32_t first) {
    NuiRhiVertexLayout layout = c->pd->layout;
    int stride = nui__rhi_layout_floats(layout);
    if (!nui__rhi_draw_in_range(c->vb, c->ib, stride, indexed, count, first)) return;
    int uv_off = nui__rhi_layout_uv(layout), col_off = nui__rhi_layout_color(layout);
    c->textured = uv_off >= 0 && c->tex != NULL;
    c->perspective = !c->pd->affine;
    const uint32_t* idx = indexed ? (const uint32_t*)c->ib->data + first : NULL;
    for (uint32_t t = 0; t + 3 <= count; t += 3) {
        ClipVert v[3];
        for (int k = 0; k < 3; k++) {
            uint32_t i = indexed ? idx[t + k] : first + t + k;
            fetch(c, i, stride, uv_off, col_off, &v[k]);
        }
        // Flat: no texture and one colour for the whole triangle.
        c->flat = !c->textured;
        if (c->flat && col_off >= 0) {
            for (int k = 2; k < 6 && c->flat; k++) {
                c->flat = v[0].a[k] == v[1].a[k] && v[0].a[k] == v[2].a[k];
            }
        }
        if (c->flat) {
            for (int k = 0; k < 4; k++) c->flat_rgba[k] = c->pc.tint[k] * v[0].a[2 + k];
        }
        draw_triangle(c, v);
    }
}

static void clear(SwCtx* c, unsigned flags, NuiRhiColor col) {
    size_t n = (size_t)c->w * c->h;
    if (flags & NUI_RHI_CLEAR_COLOR) {
        uint32_t px = 0xFF000000u | ((uint32_t)col.r << 16) | ((uint32_t)col.g << 8) | col.b;
        for (size_t i = 0; i < n; i++) c->color[i] = px;
    }
    if (flags & NUI_RHI_CLEAR_DEPTH) {
        for (size_t i = 0; i < n; i++) c->depth[i] = 1.0f;
    }
}

static void reset_push(NuiRhiPushConstants* pc) {
    memset(pc, 0, sizeof(*pc));
    pc->mvp[0] = pc->mvp[5] = pc->mvp[10] = pc->mvp[15] = 1.0f;
    pc->tint[0] = pc->tint[1] = pc->tint[2] = pc->tint[3] = 1.0f;
}

static void sw_submit(NuiRhiDevice* r, const NuiRhiCmdBuffer* cmd) {
    SwState* s = (SwState*)r->state;
    SwCtx c;
    memset(&c, 0, sizeof(c));
    c.color = sw_color(r, &c.w, &c.h);
    if (!c.color || c.w <= 0 || c.h <= 0) return;
    c.depth = sw_depth(s, c.w, c.h);
    if (!c.depth) return;
    c.sx2 = c.w;
    c.sy2 = c.h;
    c.pd = &k_default_pipeline;
    reset_push(&c.pc);

    for (int i = 0; i < cmd->count; i++) {
        const NuiRhiCmd* k = &cmd->cmds[i];
        switch (k->type) {
            case NUI__RHI_CMD_BEGIN_PASS:
                c.sx1 = c.sy1 = 0;
                c.sx2 = c.w;
                c.sy2 = c.h;
                clear(&c, k->u.clear.flags, k->u.clear.color);
                break;
            case NUI__RHI_CMD_END_PASS:
                break;
            case NUI__RHI_CMD_CLEAR:
                clear(&c, k->u.clear.flags, k->u.clear.color);
                break;
            case NUI__RHI_CMD_BIND_PIPELINE:
                c.pd = k->u.pipeline ? &k->u.pipeline->desc : &k_default_pipeline;
                break;
            case NUI__RHI_CMD_BIND_VERTEX_BUFFER:
                c.vb = k->u.buffer;
                break;
            case NUI__RHI_CMD_BIND_INDEX_BUFFER:
                c.ib = k->u.buffer;
                break;
            case NUI__RHI_CMD_BIND_TEXTURE:
                c.tex = k->u.texture;
                break;
            case NUI__RHI_CMD_PUSH_CONSTANTS:
                memcpy(&c.pc, k->u.push.data, k->u.push.size);
                break;
            case NUI__RHI_CMD_SET_SCISSOR: {
                int x1 = k->u.scissor.x, y1 = k->u.scissor.y;
                int x2 = x1 + k->u.scissor.w, y2 = y1 + k->u.scissor.h;
                c.sx1 = x1 < 0 ? 0 : x1;
                c.sy1 = y1 < 0 ? 0 : y1;
                c.sx2 = x2 > c.w ? c.w : x2;
                c.sy2 = y2 > c.h ? c.h : y2;
                break;
            }
            case NUI__RHI_CMD_RESET_SCISSOR:
                c.sx1 = c.sy1 = 0;
                c.sx2 = c.w;
                c.sy2 = c.h;
                break;
            case NUI__RHI_CMD_DRAW:
                draw(&c, 0, k->u.draw.count, k->u.draw.first);
                break;
            case NUI__RHI_CMD_DRAW_INDEXED:
                draw(&c, 1, k->u.draw.count, k->u.draw.first);
                break;
        }
    }
}

static const NuiRhiBackendOps k_sw_ops = {
    "software",
    sw_destroy,
    sw_get_size,
    sw_resize,
    NULL,           // textures stay in CPU memory
    NULL,
    sw_submit,
    sw_present,
    sw_read_pixels,
    NULL,           // no vsync
    NULL,           // texture_updated: the pixels are read where they are
    NULL            // buffer_destroyed: buffers stay in CPU memory
};

int nui__rhi_software_init_window(NuiRhiDevice* r, NuiWindow* win) {
    SwState* s = (SwState*)calloc(1, sizeof(SwState));
    if (!s) return 0;
    s->win = win;
    r->ops = &k_sw_ops;
    r->state = s;
    return 1;
}

int nui__rhi_software_init_offscreen(NuiRhiDevice* r, int w, int h) {
    SwState* s = (SwState*)calloc(1, sizeof(SwState));
    if (!s) return 0;
    r->ops = &k_sw_ops;
    r->state = s;
    if (!sw_resize(r, w, h)) {
        free(s);
        r->state = NULL;
        return 0;
    }
    return 1;
}
