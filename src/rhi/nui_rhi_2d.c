// nui_rhi2d (nui_rhi2d.h): the 2D immediate layer, the canvas-style API of
// native-excalidraw's IRenderer.h, written against the explicit API only
// (buffers, pipeline, command buffer). Shapes are tessellated into
// screen-space triangles on the CPU and appended to one vertex stream per
// frame; consecutive shapes that use the same texture share one draw.
// nui_rhi2d_flush uploads the stream and submits the command buffer;
// nui_rhi2d_end_frame also presents.

#include "nui_rhi_internal.h"
#include "nui_rhi2d.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define V2D_FLOATS 9   // NUI_RHI_VERTEX_LAYOUT_POS_UV_COLOR

typedef struct {
    NuiRhiCmdBuffer* cmd;
    NuiRhiPipeline* pipe;
    NuiRhiBuffer* vb;
    float* verts;
    size_t nverts, cap;
    int batch_open;
    uint32_t batch_first;
    NuiRhiTexture* batch_tex;
    float ox, oy, zoom;
    int clip_set, clip_x, clip_y, clip_w, clip_h;
    int in_frame;
    NuiRhiTexture** transient;   // text textures, freed after the submit
    int ntransient, cap_transient;
} R2D;

static R2D* get_2d(NuiRhiDevice* r) {
    if (!r) return NULL;
    if (r->r2d) return (R2D*)r->r2d;
    R2D* d = (R2D*)calloc(1, sizeof(R2D));
    if (!d) return NULL;
    NuiRhiPipelineDesc pd;
    memset(&pd, 0, sizeof(pd));
    pd.layout = NUI_RHI_VERTEX_LAYOUT_POS_UV_COLOR;
    pd.blend = 1;
    d->cmd = nui_rhi_create_cmd_buffer(r);
    d->pipe = nui_rhi_create_pipeline(r, &pd);
    d->vb = nui_rhi_create_buffer(r, NULL, 0, NUI_RHI_BUFFER_VERTEX);
    d->zoom = 1.0f;
    if (!d->cmd || !d->pipe || !d->vb) {
        nui_rhi_destroy_cmd_buffer(r, d->cmd);
        nui_rhi_destroy_pipeline(r, d->pipe);
        nui_rhi_destroy_buffer(r, d->vb);
        free(d);
        return NULL;
    }
    r->r2d = d;
    return d;
}

static void free_transients(NuiRhiDevice* r, R2D* d) {
    for (int i = 0; i < d->ntransient; i++) nui_rhi_destroy_texture(r, d->transient[i]);
    d->ntransient = 0;
}

void nui__rhi2d_destroy(NuiRhiDevice* r) {
    R2D* d = (R2D*)r->r2d;
    if (!d) return;
    free_transients(r, d);
    free(d->transient);
    nui_rhi_destroy_cmd_buffer(r, d->cmd);
    nui_rhi_destroy_pipeline(r, d->pipe);
    nui_rhi_destroy_buffer(r, d->vb);
    free(d->verts);
    free(d);
    r->r2d = NULL;
}

// ---------------------------------------------------------------------------
// Frame and batching
// ---------------------------------------------------------------------------

static R2D* frame_2d(NuiRhiDevice* r) {
    R2D* d = r ? (R2D*)r->r2d : NULL;
    return (d && d->in_frame) ? d : NULL;
}

static void close_batch(R2D* d) {
    if (d->batch_open && d->nverts > d->batch_first) {
        nui_rhi_cmd_draw(d->cmd, (uint32_t)(d->nverts - d->batch_first), d->batch_first);
    }
    d->batch_open = 0;
}

static void use_texture(R2D* d, NuiRhiTexture* tex) {
    if (d->batch_open && d->batch_tex == tex) return;
    close_batch(d);
    nui_rhi_cmd_bind_texture(d->cmd, tex, 0);
    d->batch_open = 1;
    d->batch_tex = tex;
    d->batch_first = (uint32_t)d->nverts;
}

static float* reserve(R2D* d, size_t n) {
    if (d->nverts + n > d->cap) {
        size_t cap = d->cap ? d->cap : 1024;
        while (cap < d->nverts + n) cap *= 2;
        float* p = (float*)realloc(d->verts, cap * V2D_FLOATS * sizeof(float));
        if (!p) return NULL;
        d->verts = p;
        d->cap = cap;
    }
    float* out = d->verts + d->nverts * V2D_FLOATS;
    d->nverts += n;
    return out;
}

static inline void put_vertex(float* v, float x, float y, float u, float t, const float c[4]) {
    v[0] = x; v[1] = y; v[2] = 0.0f;
    v[3] = u; v[4] = t;
    v[5] = c[0]; v[6] = c[1]; v[7] = c[2]; v[8] = c[3];
}

static void color4(NuiRhiColor c, float out[4]) {
    out[0] = c.r / 255.0f;
    out[1] = c.g / 255.0f;
    out[2] = c.b / 255.0f;
    out[3] = c.a / 255.0f;
}

static void tri(R2D* d, float ax, float ay, float bx, float by, float cx, float cy, const float c[4]) {
    use_texture(d, NULL);
    float* v = reserve(d, 3);
    if (!v) return;
    put_vertex(v, ax, ay, 0, 0, c);
    put_vertex(v + V2D_FLOATS, bx, by, 0, 0, c);
    put_vertex(v + 2 * V2D_FLOATS, cx, cy, 0, 0, c);
}

// Quad a-b-c-d (in order around it) as two triangles.
static void quad(R2D* d, float ax, float ay, float bx, float by, float cx, float cy, float dx, float dy, const float c[4]) {
    tri(d, ax, ay, bx, by, cx, cy, c);
    tri(d, ax, ay, cx, cy, dx, dy, c);
}

static void rect(R2D* d, float x1, float y1, float x2, float y2, const float c[4]) {
    if (x2 <= x1 || y2 <= y1) return;
    quad(d, x1, y1, x2, y1, x2, y2, x1, y2, c);
}

static inline void xf(const R2D* d, float x, float y, float* sx, float* sy) {
    *sx = (x + d->ox) * d->zoom;
    *sy = (y + d->oy) * d->zoom;
}

static inline float stroke_px(const R2D* d, float w) {
    float t = w * d->zoom;
    return t < 1.0f ? 1.0f : t;
}

static int ellipse_segments(float rx, float ry) {
    float per = 2.0f * (float)M_PI * sqrtf((rx * rx + ry * ry) * 0.5f);
    int n = (int)(per / 3.0f);
    if (n < 16) n = 16;
    if (n > 512) n = 512;
    return n;
}

static void fill_ellipse_px(R2D* d, float cx, float cy, float rx, float ry, const float c[4]) {
    if (rx <= 0.0f || ry <= 0.0f) return;
    int n = ellipse_segments(rx, ry);
    float px = cx + rx, py = cy;
    for (int i = 1; i <= n; i++) {
        float th = 2.0f * (float)M_PI * i / n;
        float qx = cx + rx * cosf(th), qy = cy + ry * sinf(th);
        tri(d, cx, cy, px, py, qx, qy, c);
        px = qx;
        py = qy;
    }
}

static void line_px(R2D* d, float x1, float y1, float x2, float y2, float t, const float c[4]) {
    float dx = x2 - x1, dy = y2 - y1;
    float len = sqrtf(dx * dx + dy * dy);
    float h = t * 0.5f;
    if (len < 1e-6f) {
        rect(d, x1 - h, y1 - h, x1 + h, y1 + h, c);
        return;
    }
    float nx = -dy / len * h, ny = dx / len * h;
    quad(d, x1 + nx, y1 + ny, x2 + nx, y2 + ny, x2 - nx, y2 - ny, x1 - nx, y1 - ny, c);
}

void nui_rhi2d_begin_frame(NuiRhiDevice* r) {
    R2D* d = get_2d(r);
    if (!d || d->in_frame) return;
    int w = 0, h = 0;
    nui_rhi_get_size(r, &w, &h);
    if (w <= 0) w = 1;
    if (h <= 0) h = 1;
    NuiRhiPushConstants pc;
    memset(&pc, 0, sizeof(pc));
    // Window pixels (y down) to NDC (y up).
    pc.mvp[0] = 2.0f / w;
    pc.mvp[5] = -2.0f / h;
    pc.mvp[10] = 1.0f;
    pc.mvp[12] = -1.0f;
    pc.mvp[13] = 1.0f;
    pc.mvp[15] = 1.0f;
    pc.tint[0] = pc.tint[1] = pc.tint[2] = pc.tint[3] = 1.0f;
    NuiRhiColor none = { 0, 0, 0, 0 };
    nui_rhi_cmd_begin_recording(d->cmd);
    nui_rhi_cmd_begin_render_pass(d->cmd, 0, none);
    nui_rhi_cmd_bind_pipeline(d->cmd, d->pipe);
    nui_rhi_cmd_bind_vertex_buffer(d->cmd, d->vb);
    nui_rhi_cmd_push_constants(d->cmd, &pc, sizeof(pc));
    if (d->clip_set) nui_rhi_cmd_set_scissor(d->cmd, d->clip_x, d->clip_y, d->clip_w, d->clip_h);
    d->nverts = 0;
    d->batch_open = 0;
    d->in_frame = 1;
}

void nui_rhi2d_flush(NuiRhiDevice* r) {
    R2D* d = frame_2d(r);
    if (!d) return;
    close_batch(d);
    nui_rhi_cmd_end_render_pass(d->cmd);
    nui_rhi_cmd_end_recording(d->cmd);
    nui_rhi_update_buffer(r, d->vb, d->verts, d->nverts * V2D_FLOATS * sizeof(float));
    nui_rhi_submit(r, d->cmd);
    free_transients(r, d);
    d->in_frame = 0;
}

void nui_rhi2d_end_frame(NuiRhiDevice* r) {
    if (!r) return;
    nui_rhi2d_flush(r);
    nui_rhi_present(r);
}

void nui_rhi2d_clear(NuiRhiDevice* r, NuiRhiColor color) {
    R2D* d = frame_2d(r);
    if (!d) return;
    close_batch(d);
    nui_rhi_cmd_clear(d->cmd, NUI_RHI_CLEAR_COLOR | NUI_RHI_CLEAR_DEPTH, color);
}

void nui_rhi2d_set_transform(NuiRhiDevice* r, float offset_x, float offset_y, float zoom) {
    R2D* d = get_2d(r);
    if (!d) return;
    d->ox = offset_x;
    d->oy = offset_y;
    d->zoom = zoom <= 0.05f ? 0.05f : zoom;
}

void nui_rhi2d_get_transform(NuiRhiDevice* r, float* offset_x, float* offset_y, float* zoom) {
    R2D* d = get_2d(r);
    if (offset_x) *offset_x = d ? d->ox : 0.0f;
    if (offset_y) *offset_y = d ? d->oy : 0.0f;
    if (zoom) *zoom = d ? d->zoom : 1.0f;
}

void nui_rhi2d_set_clip_rect(NuiRhiDevice* r, int x, int y, int w, int h) {
    R2D* d = get_2d(r);
    if (!d) return;
    d->clip_set = 1;
    d->clip_x = x;
    d->clip_y = y;
    d->clip_w = w;
    d->clip_h = h;
    if (d->in_frame) {
        close_batch(d);
        nui_rhi_cmd_set_scissor(d->cmd, x, y, w, h);
    }
}

void nui_rhi2d_reset_clip_rect(NuiRhiDevice* r) {
    R2D* d = get_2d(r);
    if (!d) return;
    d->clip_set = 0;
    if (d->in_frame) {
        close_batch(d);
        nui_rhi_cmd_reset_scissor(d->cmd);
    }
}

// ---------------------------------------------------------------------------
// Shapes
// ---------------------------------------------------------------------------

void nui_rhi2d_fill_rect(NuiRhiDevice* r, float x, float y, float w, float h, NuiRhiColor color) {
    R2D* d = frame_2d(r);
    if (!d) return;
    float c[4], x1, y1, x2, y2;
    color4(color, c);
    xf(d, x, y, &x1, &y1);
    xf(d, x + w, y + h, &x2, &y2);
    rect(d, fminf(x1, x2), fminf(y1, y2), fmaxf(x1, x2), fmaxf(y1, y2), c);
}

void nui_rhi2d_draw_rect(NuiRhiDevice* r, float x, float y, float w, float h, NuiRhiColor color, float stroke_width) {
    R2D* d = frame_2d(r);
    if (!d) return;
    float c[4], ax, ay, bx, by;
    color4(color, c);
    xf(d, x, y, &ax, &ay);
    xf(d, x + w, y + h, &bx, &by);
    float x1 = fminf(ax, bx), y1 = fminf(ay, by), x2 = fmaxf(ax, bx), y2 = fmaxf(ay, by);
    float t = stroke_px(d, stroke_width);
    if (2.0f * t >= x2 - x1 || 2.0f * t >= y2 - y1) {
        rect(d, x1, y1, x2, y2, c);
        return;
    }
    // Four bands that do not overlap (translucent outlines blend once).
    rect(d, x1, y1, x2, y1 + t, c);
    rect(d, x1, y2 - t, x2, y2, c);
    rect(d, x1, y1 + t, x1 + t, y2 - t, c);
    rect(d, x2 - t, y1 + t, x2, y2 - t, c);
}

void nui_rhi2d_draw_line(NuiRhiDevice* r, NuiRhiVec2 p1, NuiRhiVec2 p2, NuiRhiColor color, float stroke_width) {
    R2D* d = frame_2d(r);
    if (!d) return;
    float c[4], x1, y1, x2, y2;
    color4(color, c);
    xf(d, p1.x, p1.y, &x1, &y1);
    xf(d, p2.x, p2.y, &x2, &y2);
    line_px(d, x1, y1, x2, y2, stroke_px(d, stroke_width), c);
}

void nui_rhi2d_draw_polyline(NuiRhiDevice* r, const NuiRhiVec2* points, size_t count, NuiRhiColor color, float stroke_width) {
    R2D* d = frame_2d(r);
    if (!d || !points || count < 2) return;
    float c[4];
    color4(color, c);
    float t = stroke_px(d, stroke_width);
    float px, py;
    xf(d, points[0].x, points[0].y, &px, &py);
    for (size_t i = 1; i < count; i++) {
        float qx, qy;
        xf(d, points[i].x, points[i].y, &qx, &qy);
        line_px(d, px, py, qx, qy, t, c);
        // Round joins fill the notch between thick segments.
        if (t >= 3.0f && i + 1 < count) fill_ellipse_px(d, qx, qy, t * 0.5f, t * 0.5f, c);
        px = qx;
        py = qy;
    }
}

void nui_rhi2d_fill_ellipse(NuiRhiDevice* r, float cx, float cy, float rx, float ry, NuiRhiColor color) {
    R2D* d = frame_2d(r);
    if (!d) return;
    float c[4], sx, sy;
    color4(color, c);
    xf(d, cx, cy, &sx, &sy);
    fill_ellipse_px(d, sx, sy, fabsf(rx) * d->zoom, fabsf(ry) * d->zoom, c);
}

void nui_rhi2d_draw_ellipse(NuiRhiDevice* r, float cx, float cy, float rx, float ry, NuiRhiColor color, float stroke_width) {
    R2D* d = frame_2d(r);
    if (!d) return;
    float c[4], sx, sy;
    color4(color, c);
    xf(d, cx, cy, &sx, &sy);
    float srx = fabsf(rx) * d->zoom, sry = fabsf(ry) * d->zoom;
    float h = stroke_px(d, stroke_width) * 0.5f;
    float orx = srx + h, ory = sry + h, irx = srx - h, iry = sry - h;
    if (irx <= 0.0f || iry <= 0.0f) {
        fill_ellipse_px(d, sx, sy, orx, ory, c);
        return;
    }
    int n = ellipse_segments(orx, ory);
    float ox0 = sx + orx, oy0 = sy, ix0 = sx + irx, iy0 = sy;
    for (int i = 1; i <= n; i++) {
        float th = 2.0f * (float)M_PI * i / n, ct = cosf(th), st = sinf(th);
        float ox1 = sx + orx * ct, oy1 = sy + ory * st, ix1 = sx + irx * ct, iy1 = sy + iry * st;
        quad(d, ox0, oy0, ox1, oy1, ix1, iy1, ix0, iy0, c);
        ox0 = ox1; oy0 = oy1; ix0 = ix1; iy0 = iy1;
    }
}

// Convex and simple (one loop): every turn has the same sign and the edge
// directions change sign at most twice per axis.
static int is_convex(const float* xy, size_t n) {
    int turn = 0, xch = 0, ych = 0, first_sx = 0, first_sy = 0, last_sx = 0, last_sy = 0;
    for (size_t i = 0; i < n; i++) {
        size_t j = (i + 1) % n, k = (i + 2) % n;
        float e1x = xy[2 * j] - xy[2 * i], e1y = xy[2 * j + 1] - xy[2 * i + 1];
        float e2x = xy[2 * k] - xy[2 * j], e2y = xy[2 * k + 1] - xy[2 * j + 1];
        float cr = e1x * e2y - e1y * e2x;
        if (cr != 0.0f) {
            int s = cr > 0.0f ? 1 : -1;
            if (turn && s != turn) return 0;
            turn = s;
        } else if (e1x * e2x + e1y * e2y < 0.0f) {
            return 0; // folds back on itself
        }
        int sx = e1x > 0.0f ? 1 : (e1x < 0.0f ? -1 : 0);
        int sy = e1y > 0.0f ? 1 : (e1y < 0.0f ? -1 : 0);
        if (sx) {
            if (!first_sx) first_sx = sx;
            else if (sx != last_sx) xch++;
            last_sx = sx;
        }
        if (sy) {
            if (!first_sy) first_sy = sy;
            else if (sy != last_sy) ych++;
            last_sy = sy;
        }
    }
    if (first_sx && last_sx != first_sx) xch++;
    if (first_sy && last_sy != first_sy) ych++;
    return turn != 0 && xch <= 2 && ych <= 2;
}

typedef struct { float x; int dir; } Crossing;

static int cmp_crossing(const void* a, const void* b) {
    float d = ((const Crossing*)a)->x - ((const Crossing*)b)->x;
    return d < 0.0f ? -1 : (d > 0.0f ? 1 : 0);
}

// Non-zero winding fill as one-pixel-high spans, sampled at the row centre.
static void fill_spans(NuiRhiDevice* r, R2D* d, const float* xy, size_t n, const float c[4]) {
    float miny = xy[1], maxy = xy[1];
    for (size_t i = 1; i < n; i++) {
        if (xy[2 * i + 1] < miny) miny = xy[2 * i + 1];
        if (xy[2 * i + 1] > maxy) maxy = xy[2 * i + 1];
    }
    int tw = 0, th = 0;
    nui_rhi_get_size(r, &tw, &th);
    int y0 = (int)floorf(miny), y1 = (int)ceilf(maxy);
    if (y0 < 0) y0 = 0;
    if (y1 > th) y1 = th;
    Crossing* cr = (Crossing*)malloc(n * sizeof(Crossing));
    if (!cr) return;
    for (int y = y0; y < y1; y++) {
        float yc = y + 0.5f;
        int m = 0;
        for (size_t i = 0; i < n; i++) {
            size_t j = (i + 1) % n;
            float ax = xy[2 * i], ay = xy[2 * i + 1], bx = xy[2 * j], by = xy[2 * j + 1];
            if (ay == by) continue;
            int down = by > ay;
            float lo = down ? ay : by, hi = down ? by : ay;
            if (yc < lo || yc >= hi) continue;
            cr[m].x = ax + (yc - ay) * (bx - ax) / (by - ay);
            cr[m].dir = down ? 1 : -1;
            m++;
        }
        if (m < 2) continue;
        qsort(cr, (size_t)m, sizeof(Crossing), cmp_crossing);
        int wind = 0;
        float xs = 0.0f;
        for (int i = 0; i < m; i++) {
            int before = wind;
            wind += cr[i].dir;
            if (before == 0 && wind != 0) xs = cr[i].x;
            else if (before != 0 && wind == 0) rect(d, xs, (float)y, cr[i].x, (float)(y + 1), c);
        }
    }
    free(cr);
}

void nui_rhi2d_fill_polygon(NuiRhiDevice* r, const NuiRhiVec2* points, size_t count, NuiRhiColor color) {
    R2D* d = frame_2d(r);
    if (!d || !points || count < 3) return;
    float c[4];
    color4(color, c);
    float stack[2 * 64];
    float* xy = count <= 64 ? stack : (float*)malloc(count * 2 * sizeof(float));
    if (!xy) return;
    size_t n = 0;
    for (size_t i = 0; i < count; i++) {
        float sx, sy;
        xf(d, points[i].x, points[i].y, &sx, &sy);
        if (n && sx == xy[2 * (n - 1)] && sy == xy[2 * (n - 1) + 1]) continue; // repeated point
        xy[2 * n] = sx;
        xy[2 * n + 1] = sy;
        n++;
    }
    if (n > 1 && xy[0] == xy[2 * (n - 1)] && xy[1] == xy[2 * (n - 1) + 1]) n--; // explicitly closed
    if (n >= 3) {
        if (is_convex(xy, n)) {
            for (size_t i = 1; i + 1 < n; i++) {
                tri(d, xy[0], xy[1], xy[2 * i], xy[2 * i + 1], xy[2 * i + 2], xy[2 * i + 3], c);
            }
        } else {
            fill_spans(r, d, xy, n, c);
        }
    }
    if (xy != stack) free(xy);
}

// ---------------------------------------------------------------------------
// Textures and text
// ---------------------------------------------------------------------------

static void textured_quad(R2D* d, NuiRhiTexture* tex, float x1, float y1, float x2, float y2, const float c[4]) {
    use_texture(d, tex);
    float* v = reserve(d, 6);
    if (!v) return;
    put_vertex(v + 0 * V2D_FLOATS, x1, y1, 0, 0, c);
    put_vertex(v + 1 * V2D_FLOATS, x2, y1, 1, 0, c);
    put_vertex(v + 2 * V2D_FLOATS, x2, y2, 1, 1, c);
    put_vertex(v + 3 * V2D_FLOATS, x1, y1, 0, 0, c);
    put_vertex(v + 4 * V2D_FLOATS, x2, y2, 1, 1, c);
    put_vertex(v + 5 * V2D_FLOATS, x1, y2, 0, 1, c);
}

void nui_rhi2d_draw_texture(NuiRhiDevice* r, NuiRhiTexture* tex, float x, float y, float w, float h, NuiRhiColor tint) {
    R2D* d = frame_2d(r);
    if (!d || !tex) return;
    float c[4], x1, y1, x2, y2;
    color4(tint, c);
    xf(d, x, y, &x1, &y1);
    xf(d, x + w, y + h, &x2, &y2);
    textured_quad(d, tex, x1, y1, x2, y2, c);
}

void nui_rhi2d_draw_texture_rotated(NuiRhiDevice* r, NuiRhiTexture* tex, float x, float y, float w, float h, float angle_rad, NuiRhiColor tint) {
    if (angle_rad == 0.0f) {
        nui_rhi2d_draw_texture(r, tex, x, y, w, h, tint);
        return;
    }
    R2D* d = frame_2d(r);
    if (!d || !tex || !isfinite(angle_rad)) return;
    float c[4];
    color4(tint, c);
    float cx = x + w * 0.5f;
    float cy = y + h * 0.5f;
    float hw = w * 0.5f;
    float hh = h * 0.5f;
    float cs = cosf(angle_rad);
    float sn = sinf(angle_rad);
    float lx[4] = { -hw,  hw,  hw, -hw };
    float ly[4] = { -hh, -hh,  hh,  hh };
    float sx[4], sy[4];
    for (int i = 0; i < 4; i++) {
        float wx = cx + lx[i] * cs - ly[i] * sn;
        float wy = cy + lx[i] * sn + ly[i] * cs;
        xf(d, wx, wy, &sx[i], &sy[i]);
    }
    use_texture(d, tex);
    float* v = reserve(d, 6);
    if (!v) return;
    put_vertex(v + 0 * V2D_FLOATS, sx[0], sy[0], 0, 0, c);
    put_vertex(v + 1 * V2D_FLOATS, sx[1], sy[1], 1, 0, c);
    put_vertex(v + 2 * V2D_FLOATS, sx[2], sy[2], 1, 1, c);
    put_vertex(v + 3 * V2D_FLOATS, sx[0], sy[0], 0, 0, c);
    put_vertex(v + 4 * V2D_FLOATS, sx[2], sy[2], 1, 1, c);
    put_vertex(v + 5 * V2D_FLOATS, sx[3], sy[3], 0, 1, c);
}

void nui_rhi2d_draw_text(NuiRhiDevice* r, NuiFont* font, const char* utf8, float x, float y, NuiRhiColor color) {
    R2D* d = frame_2d(r);
    if (!d || !font || !utf8 || !*utf8) return;
    int tw = 0, th = 0;
    NuiRhiTexture* tex = nui_rhi_create_text_texture(r, font, utf8, &tw, &th);
    if (!tex) return;
    if (d->ntransient == d->cap_transient) {
        int cap = d->cap_transient ? d->cap_transient * 2 : 16;
        NuiRhiTexture** p = (NuiRhiTexture**)realloc(d->transient, (size_t)cap * sizeof(NuiRhiTexture*));
        if (!p) {
            nui_rhi_destroy_texture(r, tex);
            return;
        }
        d->transient = p;
        d->cap_transient = cap;
    }
    d->transient[d->ntransient++] = tex;
    float c[4], sx, sy;
    color4(color, c);
    xf(d, x, y, &sx, &sy);
    sx -= NUI__RHI_TEXT_PAD * d->zoom;
    textured_quad(d, tex, sx, sy, sx + tw * d->zoom, sy + th * d->zoom, c);
}
