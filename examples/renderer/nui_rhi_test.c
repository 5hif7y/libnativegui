// Automated checks for the nui_rhi module (include/nui_rhi.h, nui_rhi2d.h),
// Win32 and X11. Renders known primitives and compares pixels:
//   - the software backend into an offscreen buffer (two sizes);
//   - the software backend into a NuiWindow's backbuffer (never shown),
//     mixed with nui_gfx drawing, and text against nui_gfx_draw_text_utf8;
//   - the OpenGL 1 backend (WGL or GLX, when built with NATIVEGUI_RENDERER_GL1
//     and an OpenGL driver answers): the same scene, read back with
//     nui_rhi_read_pixels (interior pixels only: edge rules may differ);
//   - the Vulkan backend (when built with NATIVEGUI_RENDERER_VULKAN and a
//     Vulkan driver answers): offscreen and on the never-shown window, plus
//     one scene rendered by software and by Vulkan and compared pixel by
//     pixel. With NUI_RHI_VULKAN_VALIDATION=1 the validation layer checks
//     every call.
// Font: $NUI_TEST_FONT (or the old $GW_TEST_FONT) or the platform default
// (test_font); without one the
// text checks are skipped.
//
// Build: example group examples/renderer (CMake target nui_rhi_test,
// registered with CTest), built with the other examples.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui.h"
#include "nui_rhi.h"
#include "nui_rhi2d.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>   // resizing the hidden test window (no nui_wsi call for it)
#else
#include <X11/Xlib.h>  // same, on X11
#include <time.h>
#include "nui_internal.h"
#endif

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char* test_font(void) {
    const char* f = getenv("NUI_TEST_FONT");
    if (!f || !*f) f = getenv("GW_TEST_FONT"); // the name before nui_
    if (f && *f) return f;
#ifdef _WIN32
    return "C:\\Windows\\Fonts\\segoeui.ttf";
#else
    return "/usr/share/fonts/TTF/DejaVuSans.ttf";
#endif
}

static const NuiRhiColor BLACK = { 0, 0, 0, 255 };
static const NuiRhiColor RED = { 255, 0, 0, 255 };
static const NuiRhiColor GREEN = { 0, 255, 0, 255 };
static const NuiRhiColor BLUE = { 0, 0, 255, 255 };
static const NuiRhiColor WHITE = { 255, 255, 255, 255 };

// Current target, read back after each frame.
static NuiRhiDevice* R;
static int W, H;
static uint32_t* pix;
static const char* tag;

static void readback(void) {
    CHECK(nui_rhi_read_pixels(R, pix), "[%s] read_pixels", tag);
}

static uint32_t px(int x, int y) {
    if (x < 0 || y < 0 || x >= W || y >= H) return 0xDEADBEEF;
    return pix[(size_t)y * W + x] & 0x00FFFFFFu;
}

static int near_rgb(uint32_t c, int r, int g, int b, int tol) {
    int cr = (c >> 16) & 0xFF, cg = (c >> 8) & 0xFF, cb = c & 0xFF;
    return abs(cr - r) <= tol && abs(cg - g) <= tol && abs(cb - b) <= tol;
}

static int ndc_x(float x) { return (int)((x + 1.0f) * 0.5f * W); }
static int ndc_y(float y) { return (int)((1.0f - y) * 0.5f * H); }

static void frame_clear(NuiRhiColor c) {
    nui_rhi2d_begin_frame(R);
    nui_rhi2d_clear(R, c);
}

static void frame_end(void) {
    nui_rhi2d_flush(R);   // no Present: OpenGL's back buffer is read below
    readback();
}

// ---------------------------------------------------------------------------
// 2D layer
// ---------------------------------------------------------------------------

static void test_2d(int exact_edges) {
    // Clear
    frame_clear(RED);
    frame_end();
    CHECK(px(0, 0) == 0xFF0000 && px(W - 1, H - 1) == 0xFF0000, "[%s] clear: %06X %06X", tag, px(0, 0), px(W - 1, H - 1));

    // FillRect covers [10, 30) x [10, 30)
    frame_clear(BLACK);
    nui_rhi2d_fill_rect(R, 10, 10, 20, 20, GREEN);
    frame_end();
    CHECK(px(10, 10) == 0x00FF00 && px(29, 29) == 0x00FF00 && px(20, 15) == 0x00FF00, "[%s] fill rect inside", tag);
    if (exact_edges) {
        CHECK(px(30, 29) == 0 && px(29, 30) == 0 && px(9, 10) == 0 && px(10, 9) == 0,
              "[%s] fill rect edges: %06X %06X %06X %06X", tag, px(30, 29), px(29, 30), px(9, 10), px(10, 9));
    }

    // Alpha blending over black
    frame_clear(BLACK);
    NuiRhiColor half = { 255, 255, 255, 128 };
    nui_rhi2d_fill_rect(R, 0, 0, 8, 8, half);
    frame_end();
    CHECK(near_rgb(px(4, 4), 128, 128, 128, 2), "[%s] blend: %06X", tag, px(4, 4));

    // DrawRect: one-pixel outline inside the rectangle
    frame_clear(BLACK);
    nui_rhi2d_draw_rect(R, 10, 10, 20, 20, BLUE, 1.0f);
    frame_end();
    CHECK(px(10, 10) == 0x0000FF && px(29, 10) == 0x0000FF && px(10, 29) == 0x0000FF && px(29, 29) == 0x0000FF && px(20, 10) == 0x0000FF,
          "[%s] draw rect border", tag);
    CHECK(px(11, 11) == 0 && px(20, 20) == 0 && px(30, 10) == 0, "[%s] draw rect inside/outside: %06X %06X %06X", tag, px(11, 11), px(20, 20), px(30, 10));

    // DrawLine: 1 px horizontal line on row 40, x in [5, 25)
    frame_clear(BLACK);
    NuiRhiVec2 a = { 5.0f, 40.5f }, b = { 25.0f, 40.5f };
    nui_rhi2d_draw_line(R, a, b, WHITE, 1.0f);
    frame_end();
    CHECK(px(5, 40) == 0xFFFFFF && px(15, 40) == 0xFFFFFF && px(24, 40) == 0xFFFFFF, "[%s] line pixels", tag);
    CHECK(px(15, 39) == 0 && px(15, 41) == 0, "[%s] line is one pixel thick", tag);
    if (exact_edges) CHECK(px(4, 40) == 0 && px(25, 40) == 0, "[%s] line ends: %06X %06X", tag, px(4, 40), px(25, 40));

    // Thick polyline with a join
    frame_clear(BLACK);
    NuiRhiVec2 pl[3] = { { 5, 5 }, { 40, 5 }, { 40, 40 } };
    nui_rhi2d_draw_polyline(R, pl, 3, GREEN, 4.0f);
    frame_end();
    CHECK(px(20, 5) == 0x00FF00 && px(40, 20) == 0x00FF00 && px(41, 6) == 0x00FF00, "[%s] polyline", tag);
    CHECK(px(20, 20) == 0, "[%s] polyline inside corner empty", tag);

    // Convex polygon (triangle)
    frame_clear(BLACK);
    NuiRhiVec2 tri[3] = { { 32, 2 }, { 62, 62 }, { 2, 62 } };
    nui_rhi2d_fill_polygon(R, tri, 3, WHITE);
    frame_end();
    CHECK(px(32, 40) == 0xFFFFFF && px(2, 2) == 0 && px(60, 10) == 0, "[%s] triangle", tag);

    // Concave L shape: the notch stays empty
    frame_clear(BLACK);
    NuiRhiVec2 L[6] = { { 10, 10 }, { 50, 10 }, { 50, 20 }, { 20, 20 }, { 20, 50 }, { 10, 50 } };
    nui_rhi2d_fill_polygon(R, L, 6, WHITE);
    frame_end();
    CHECK(px(15, 15) == 0xFFFFFF && px(45, 15) == 0xFFFFFF && px(15, 45) == 0xFFFFFF && px(30, 15) == 0xFFFFFF, "[%s] concave fill", tag);
    CHECK(px(35, 35) == 0 && px(25, 25) == 0, "[%s] concave notch: %06X %06X", tag, px(35, 35), px(25, 25));

    // Pentagram: non-zero winding fills the centre (even-odd would not)
    frame_clear(BLACK);
    NuiRhiVec2 star[5];
    for (int i = 0; i < 5; i++) {
        double th = (-90.0 + i * 144.0) * 3.14159265358979 / 180.0;
        star[i].x = (float)(32.0 + 28.0 * cos(th));
        star[i].y = (float)(32.0 + 28.0 * sin(th));
    }
    nui_rhi2d_fill_polygon(R, star, 5, WHITE);
    frame_end();
    CHECK(px(32, 32) == 0xFFFFFF, "[%s] star centre (non-zero): %06X", tag, px(32, 32));
    CHECK(px(32, 8) == 0xFFFFFF && px(2, 2) == 0 && px(32, 58) == 0, "[%s] star tip / outside", tag);

    // Ellipses
    frame_clear(BLACK);
    nui_rhi2d_fill_ellipse(R, 32, 32, 20, 10, WHITE);
    frame_end();
    CHECK(px(32, 32) == 0xFFFFFF && px(50, 32) == 0xFFFFFF && px(32, 20) == 0 && px(12, 22) == 0, "[%s] fill ellipse", tag);
    frame_clear(BLACK);
    nui_rhi2d_draw_ellipse(R, 32, 32, 20, 20, WHITE, 2.0f);
    frame_end();
    CHECK(px(51, 32) == 0xFFFFFF && px(32, 12) == 0xFFFFFF && px(32, 32) == 0 && px(58, 32) == 0, "[%s] draw ellipse", tag);

    // Transform: screen = (world + offset) * zoom
    frame_clear(BLACK);
    nui_rhi2d_set_transform(R, 5, 5, 2);
    nui_rhi2d_fill_rect(R, 0, 0, 5, 5, WHITE);
    float ox, oy, z;
    nui_rhi2d_get_transform(R, &ox, &oy, &z);
    nui_rhi2d_set_transform(R, 0, 0, 1);
    frame_end();
    CHECK(ox == 5 && oy == 5 && z == 2, "[%s] get transform", tag);
    CHECK(px(10, 10) == 0xFFFFFF && px(19, 19) == 0xFFFFFF, "[%s] transformed rect", tag);
    if (exact_edges) CHECK(px(20, 20) == 0 && px(9, 9) == 0, "[%s] transformed rect edges", tag);

    // Clip rectangle
    frame_clear(BLACK);
    nui_rhi2d_set_clip_rect(R, 0, 0, 16, 16);
    nui_rhi2d_fill_rect(R, 0, 0, (float)W, (float)H, WHITE);
    nui_rhi2d_reset_clip_rect(R);
    nui_rhi2d_fill_rect(R, 40, 40, 4, 4, GREEN);
    frame_end();
    CHECK(px(15, 15) == 0xFFFFFF && px(16, 16) == 0 && px(40, 5) == 0, "[%s] clip: %06X %06X %06X", tag, px(15, 15), px(16, 16), px(40, 5));
    CHECK(px(41, 41) == 0x00FF00, "[%s] after reset_clip_rect", tag);

    // Many shapes (the vertex stream grows): the last one is on top
    frame_clear(BLACK);
    for (int i = 0; i < 5000; i++) {
        nui_rhi2d_fill_rect(R, (float)(i % 50), (float)((i / 50) % 50), 3, 3, (i & 1) ? RED : BLUE);
    }
    nui_rhi2d_fill_rect(R, 55, 55, 4, 4, GREEN);
    frame_end();
    CHECK(px(56, 56) == 0x00FF00 && (px(10, 10) == 0xFF0000 || px(10, 10) == 0x0000FF), "[%s] 5000 rects", tag);

    // Image texture through the 2D layer: 2x2 NuiImage scaled to 20x20
    uint32_t img_px[4] = { 0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu, 0xFFFFFFFFu };
    NuiImage* img = nui_gfx_create_image(2, 2, img_px);
    NuiRhiTexture* itex = nui_rhi_create_texture_from_image(R, img, NUI_RHI_TEXTURE_NEAREST);
    CHECK(itex != NULL, "[%s] texture from NuiImage", tag);
    frame_clear(BLACK);
    nui_rhi2d_draw_texture(R, itex, 10, 10, 20, 20, WHITE);
    frame_end();
    CHECK(px(12, 12) == 0xFF0000 && px(27, 12) == 0x00FF00 && px(12, 27) == 0x0000FF && px(27, 27) == 0xFFFFFF,
          "[%s] draw_texture quadrants: %06X %06X %06X %06X", tag, px(12, 12), px(27, 12), px(12, 27), px(27, 27));
    // 90 deg clockwise around center: TL(red)->TR, TR(green)->BR, BR(white)->BL, BL(blue)->TL
    frame_clear(BLACK);
    nui_rhi2d_draw_texture_rotated(R, itex, 10, 10, 20, 20, 1.57079632679f, WHITE);
    frame_end();
    CHECK(px(27, 12) == 0xFF0000 && px(27, 27) == 0x00FF00 && px(12, 27) == 0xFFFFFF && px(12, 12) == 0x0000FF,
          "[%s] draw_texture_rotated 90deg: %06X %06X %06X %06X", tag, px(12, 12), px(27, 12), px(12, 27), px(27, 27));
    // 0 rad matches axis-aligned draw_texture
    frame_clear(BLACK);
    nui_rhi2d_draw_texture_rotated(R, itex, 10, 10, 20, 20, 0.0f, WHITE);
    frame_end();
    CHECK(px(12, 12) == 0xFF0000 && px(27, 12) == 0x00FF00 && px(12, 27) == 0x0000FF && px(27, 27) == 0xFFFFFF,
          "[%s] draw_texture_rotated 0deg: %06X %06X %06X %06X", tag, px(12, 12), px(27, 12), px(12, 27), px(27, 27));
    nui_rhi_destroy_texture(R, itex);
    nui_gfx_free_image(img);
}

// ---------------------------------------------------------------------------
// Explicit API
// ---------------------------------------------------------------------------

static void identity(float* m) {
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

// Perspective: fovy 90 degrees, aspect 1, near 0.1, far 100 (column-major).
static void perspective(float* m) {
    float n = 0.1f, f = 100.0f;
    memset(m, 0, 16 * sizeof(float));
    m[0] = 1.0f;
    m[5] = 1.0f;
    m[10] = (f + n) / (n - f);
    m[11] = -1.0f;
    m[14] = 2.0f * f * n / (n - f);
}

typedef struct {
    NuiRhiCmdBuffer* cmd;
} Ctx;

static NuiRhiPipeline* pipe(NuiRhiVertexLayout layout, int depth, int cull, NuiRhiFrontFace ff, int affine) {
    NuiRhiPipelineDesc d;
    memset(&d, 0, sizeof(d));
    d.layout = layout;
    d.depth_test = depth;
    d.cull_back_faces = cull;
    d.front_face = ff;
    d.affine = affine;
    return nui_rhi_create_pipeline(R, &d);
}

static void begin(NuiRhiCmdBuffer* cmd, NuiRhiColor clear) {
    nui_rhi_cmd_begin_recording(cmd);
    nui_rhi_cmd_begin_render_pass(cmd, NUI_RHI_CLEAR_COLOR | NUI_RHI_CLEAR_DEPTH, clear);
}

static void submit(NuiRhiCmdBuffer* cmd) {
    nui_rhi_cmd_end_render_pass(cmd);
    nui_rhi_cmd_end_recording(cmd);
    nui_rhi_submit(R, cmd);
    readback();
}

static void test_explicit(void) {
    NuiRhiCmdBuffer* cmd = nui_rhi_create_cmd_buffer(R);
    CHECK(cmd != NULL, "[%s] command buffer", tag);

    // Coloured triangle, identity matrix, CCW in NDC
    float tri_red[] = {
        -1, -1, 0, 1, 0, 0, 1,
         1, -1, 0, 1, 0, 0, 1,
         0,  1, 0, 1, 0, 0, 1,
    };
    float tri_rgb[] = {
        -1, -1, 0, 1, 0, 0, 1,
         1, -1, 0, 0, 1, 0, 1,
         0,  1, 0, 0, 0, 1, 1,
    };
    float tri_cw[] = {
        -1, -1, 0, 1, 1, 1, 1,
         0,  1, 0, 1, 1, 1, 1,
         1, -1, 0, 1, 1, 1, 1,
    };
    NuiRhiBuffer* vb_red = nui_rhi_create_buffer(R, tri_red, sizeof(tri_red), NUI_RHI_BUFFER_VERTEX);
    NuiRhiBuffer* vb_rgb = nui_rhi_create_buffer(R, tri_rgb, sizeof(tri_rgb), NUI_RHI_BUFFER_VERTEX);
    NuiRhiBuffer* vb_cw = nui_rhi_create_buffer(R, tri_cw, sizeof(tri_cw), NUI_RHI_BUFFER_VERTEX);
    NuiRhiPipeline* p_col = pipe(NUI_RHI_VERTEX_LAYOUT_POS_COLOR, 0, 0, NUI_RHI_FRONT_FACE_CCW, 0);
    NuiRhiPipeline* p_cull_ccw = pipe(NUI_RHI_VERTEX_LAYOUT_POS_COLOR, 0, 1, NUI_RHI_FRONT_FACE_CCW, 0);
    NuiRhiPipeline* p_cull_cw = pipe(NUI_RHI_VERTEX_LAYOUT_POS_COLOR, 0, 1, NUI_RHI_FRONT_FACE_CW, 0);

    begin(cmd, BLACK);
    nui_rhi_cmd_bind_pipeline(cmd, p_col);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb_red);
    nui_rhi_cmd_draw(cmd, 3, 0);
    submit(cmd);
    CHECK(px(W / 2, ndc_y(-0.25f)) == 0xFF0000 && px(2, 2) == 0, "[%s] explicit triangle: %06X", tag, px(W / 2, ndc_y(-0.25f)));

    // Interpolated colours: about a third of each at the centroid
    begin(cmd, BLACK);
    nui_rhi_cmd_bind_pipeline(cmd, p_col);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb_rgb);
    nui_rhi_cmd_draw(cmd, 3, 0);
    submit(cmd);
    uint32_t c = px(W / 2, ndc_y(-1.0f / 3.0f));
    CHECK(near_rgb(c, 85, 85, 85, 25), "[%s] colour interpolation at centroid: %06X", tag, c);

    // Culling: CCW triangle kept with front = CCW, dropped with front = CW
    begin(cmd, BLACK);
    nui_rhi_cmd_bind_pipeline(cmd, p_cull_ccw);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb_red);
    nui_rhi_cmd_draw(cmd, 3, 0);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb_cw);   // clockwise: back face, culled
    nui_rhi_cmd_draw(cmd, 3, 0);
    submit(cmd);
    CHECK(px(W / 2, ndc_y(-0.25f)) == 0xFF0000, "[%s] cull: front kept, back dropped: %06X", tag, px(W / 2, ndc_y(-0.25f)));
    begin(cmd, BLACK);
    nui_rhi_cmd_bind_pipeline(cmd, p_cull_cw);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb_red);
    nui_rhi_cmd_draw(cmd, 3, 0);
    submit(cmd);
    CHECK(px(W / 2, ndc_y(-0.25f)) == 0, "[%s] cull: CCW dropped when front = CW", tag);

    // Depth test: the nearer quad (z = -0.5) wins in either order
    float quad_far[6 * 7], quad_near[6 * 7];
    static const float qxy[6][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { -1, 1 } };
    for (int i = 0; i < 6; i++) {
        float* f = &quad_far[i * 7];
        float* n = &quad_near[i * 7];
        f[0] = n[0] = qxy[i][0];
        f[1] = n[1] = qxy[i][1];
        f[2] = 0.5f;
        n[2] = -0.5f;
        f[3] = 1; f[4] = 0; f[5] = 0; f[6] = 1;   // far: red
        n[3] = 0; n[4] = 0; n[5] = 1; n[6] = 1;   // near: blue
    }
    NuiRhiBuffer* vb_far = nui_rhi_create_buffer(R, quad_far, sizeof(quad_far), NUI_RHI_BUFFER_VERTEX);
    NuiRhiBuffer* vb_near = nui_rhi_create_buffer(R, quad_near, sizeof(quad_near), NUI_RHI_BUFFER_VERTEX);
    NuiRhiPipeline* p_depth = pipe(NUI_RHI_VERTEX_LAYOUT_POS_COLOR, 1, 0, NUI_RHI_FRONT_FACE_CCW, 0);
    for (int order = 0; order < 2; order++) {
        begin(cmd, BLACK);
        nui_rhi_cmd_bind_pipeline(cmd, p_depth);
        nui_rhi_cmd_bind_vertex_buffer(cmd, order ? vb_near : vb_far);
        nui_rhi_cmd_draw(cmd, 6, 0);
        nui_rhi_cmd_bind_vertex_buffer(cmd, order ? vb_far : vb_near);
        nui_rhi_cmd_draw(cmd, 6, 0);
        submit(cmd);
        CHECK(px(W / 2, H / 2) == 0x0000FF, "[%s] depth test, order %d: %06X", tag, order, px(W / 2, H / 2));
    }
    begin(cmd, BLACK);
    nui_rhi_cmd_bind_pipeline(cmd, p_col);   // no depth test: last one wins
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb_near);
    nui_rhi_cmd_draw(cmd, 6, 0);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb_far);
    nui_rhi_cmd_draw(cmd, 6, 0);
    submit(cmd);
    CHECK(px(W / 2, H / 2) == 0xFF0000, "[%s] no depth test: %06X", tag, px(W / 2, H / 2));

    // Indexed quad; an out-of-range index skips the draw
    float quad4[] = {
        -0.5f, -0.5f, 0, 0, 1, 0, 1,
         0.5f, -0.5f, 0, 0, 1, 0, 1,
         0.5f,  0.5f, 0, 0, 1, 0, 1,
        -0.5f,  0.5f, 0, 0, 1, 0, 1,
    };
    uint32_t idx[6] = { 0, 1, 2, 0, 2, 3 };
    uint32_t bad[3] = { 0, 1, 7 };
    NuiRhiBuffer* vb4 = nui_rhi_create_buffer(R, quad4, sizeof(quad4), NUI_RHI_BUFFER_VERTEX);
    NuiRhiBuffer* ib = nui_rhi_create_buffer(R, idx, sizeof(idx), NUI_RHI_BUFFER_INDEX);
    NuiRhiBuffer* ib_bad = nui_rhi_create_buffer(R, bad, sizeof(bad), NUI_RHI_BUFFER_INDEX);
    begin(cmd, BLACK);
    nui_rhi_cmd_bind_pipeline(cmd, p_col);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb4);
    nui_rhi_cmd_bind_index_buffer(cmd, ib);
    nui_rhi_cmd_draw_indexed(cmd, 6, 0);
    submit(cmd);
    CHECK(px(W / 2, H / 2) == 0x00FF00 && px(ndc_x(-0.25f), ndc_y(0.25f)) == 0x00FF00 && px(2, 2) == 0, "[%s] indexed quad", tag);
    begin(cmd, BLACK);
    nui_rhi_cmd_bind_pipeline(cmd, p_col);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb4);
    nui_rhi_cmd_bind_index_buffer(cmd, ib_bad);
    nui_rhi_cmd_draw_indexed(cmd, 3, 0);
    nui_rhi_cmd_draw(cmd, 30, 0);   // past the end of the vertex buffer
    submit(cmd);
    CHECK(px(W / 2, H / 2) == 0, "[%s] out-of-range draws skipped", tag);

    // Texture (nearest) on a full-screen quad, then a tint by push constants
    uint8_t tex4[16] = { 255, 0, 0, 255,   0, 255, 0, 255,
                         0, 0, 255, 255,   255, 255, 255, 255 };
    NuiRhiTexture* tex = nui_rhi_create_texture(R, tex4, 2, 2, 4, NUI_RHI_TEXTURE_NEAREST);
    float tq[6 * 5];
    static const float quv[6][2] = { { 0, 1 }, { 1, 1 }, { 1, 0 }, { 0, 1 }, { 1, 0 }, { 0, 0 } };
    for (int i = 0; i < 6; i++) {
        tq[i * 5 + 0] = qxy[i][0];
        tq[i * 5 + 1] = qxy[i][1];
        tq[i * 5 + 2] = 0;
        tq[i * 5 + 3] = quv[i][0];
        tq[i * 5 + 4] = quv[i][1];
    }
    NuiRhiBuffer* vb_tq = nui_rhi_create_buffer(R, tq, sizeof(tq), NUI_RHI_BUFFER_VERTEX);
    NuiRhiPipeline* p_tex = pipe(NUI_RHI_VERTEX_LAYOUT_POS_UV, 0, 0, NUI_RHI_FRONT_FACE_CCW, 0);
    begin(cmd, BLACK);
    nui_rhi_cmd_bind_pipeline(cmd, p_tex);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb_tq);
    nui_rhi_cmd_bind_texture(cmd, tex, 0);
    nui_rhi_cmd_draw(cmd, 6, 0);
    submit(cmd);
    CHECK(px(W / 4, H / 4) == 0xFF0000 && px(3 * W / 4, H / 4) == 0x00FF00 && px(W / 4, 3 * H / 4) == 0x0000FF && px(3 * W / 4, 3 * H / 4) == 0xFFFFFF,
          "[%s] texture quadrants: %06X %06X %06X %06X", tag, px(W / 4, H / 4), px(3 * W / 4, H / 4), px(W / 4, 3 * H / 4), px(3 * W / 4, 3 * H / 4));
    NuiRhiPushConstants pc;
    identity(pc.mvp);
    pc.tint[0] = 1.0f;
    pc.tint[1] = 0.5f;
    pc.tint[2] = 0.5f;
    pc.tint[3] = 1.0f;
    begin(cmd, BLACK);
    nui_rhi_cmd_bind_pipeline(cmd, p_tex);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb_tq);
    nui_rhi_cmd_bind_texture(cmd, tex, 0);
    nui_rhi_cmd_push_constants(cmd, &pc, sizeof(pc));
    nui_rhi_cmd_draw(cmd, 6, 0);
    submit(cmd);
    CHECK(near_rgb(px(3 * W / 4, 3 * H / 4), 255, 128, 128, 1), "[%s] tint: %06X", tag, px(3 * W / 4, 3 * H / 4));

    // Bilinear filtering: black|white texture, the middle is grey
    uint8_t bw[8] = { 0, 0, 0, 255, 255, 255, 255, 255 };
    NuiRhiTexture* tex_lin = nui_rhi_create_texture(R, bw, 2, 1, 4, NUI_RHI_TEXTURE_LINEAR);
    begin(cmd, BLACK);
    nui_rhi_cmd_bind_pipeline(cmd, p_tex);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb_tq);
    nui_rhi_cmd_bind_texture(cmd, tex_lin, 0);
    nui_rhi_cmd_draw(cmd, 6, 0);
    submit(cmd);
    c = px(W / 2, H / 2);
    CHECK(near_rgb(c, 128, 128, 128, 40) && px(1, H / 2) == 0 && px(W - 2, H / 2) == 0xFFFFFF, "[%s] linear filter: %06X", tag, c);

    // Perspective-correct vs affine texture mapping on a receding quad: the
    // texture's u = 0.5 line projects to NDC x = 0.25, the screen midpoint of
    // the quad is NDC x = 0. A pixel between them is black (u < 0.5) when
    // perspective-correct and white (u > 0.5) when affine.
    float persp_quad[] = {
        -1, -1, -2, 0, 1,
         3, -3, -6, 1, 1,
         3,  3, -6, 1, 0,
        -1, -1, -2, 0, 1,
         3,  3, -6, 1, 0,
        -1,  1, -2, 0, 0,
    };
    uint8_t split[8] = { 0, 0, 0, 255, 255, 255, 255, 255 };
    NuiRhiTexture* tex_split = nui_rhi_create_texture(R, split, 2, 1, 4, NUI_RHI_TEXTURE_NEAREST);
    NuiRhiBuffer* vb_pq = nui_rhi_create_buffer(R, persp_quad, sizeof(persp_quad), NUI_RHI_BUFFER_VERTEX);
    NuiRhiPipeline* p_persp = pipe(NUI_RHI_VERTEX_LAYOUT_POS_UV, 1, 0, NUI_RHI_FRONT_FACE_CCW, 0);
    NuiRhiPipeline* p_affine = pipe(NUI_RHI_VERTEX_LAYOUT_POS_UV, 1, 0, NUI_RHI_FRONT_FACE_CCW, 1);
    perspective(pc.mvp);
    pc.tint[0] = pc.tint[1] = pc.tint[2] = pc.tint[3] = 1.0f;
    int sx = (int)(0.5625f * W), sy = H / 2;
    for (int affine = 0; affine < 2; affine++) {
        begin(cmd, RED);
        nui_rhi_cmd_bind_pipeline(cmd, affine ? p_affine : p_persp);
        nui_rhi_cmd_bind_vertex_buffer(cmd, vb_pq);
        nui_rhi_cmd_bind_texture(cmd, tex_split, 0);
        nui_rhi_cmd_push_constants(cmd, &pc, sizeof(pc));
        nui_rhi_cmd_draw(cmd, 6, 0);
        submit(cmd);
        if (!affine) {
            CHECK(px(sx, sy) == 0, "[%s] perspective-correct mapping: %06X", tag, px(sx, sy));
        } else if (nui_rhi_get_backend(R) != NUI_RHI_BACKEND_OPENGL1) {   // OpenGL 1 is always perspective-correct
            CHECK(px(sx, sy) == 0xFFFFFF, "[%s] affine mapping: %06X", tag, px(sx, sy));
        }
        CHECK(px(ndc_x(-0.75f), sy) == 0xFF0000 && px(ndc_x(-0.4f), sy) == 0 && px(ndc_x(0.4f), sy) == 0xFFFFFF,
              "[%s] receding quad extent (affine %d)", tag, affine);
    }

    // Near-plane clipping: one vertex behind the camera; the visible part
    // is still drawn (it used to be dropped whole).
    float behind[] = {
        -1, -1, -2, 1, 1, 1, 1,
         1, -1, -2, 1, 1, 1, 1,
         0,  0,  1, 1, 1, 1, 1,
    };
    NuiRhiBuffer* vb_behind = nui_rhi_create_buffer(R, behind, sizeof(behind), NUI_RHI_BUFFER_VERTEX);
    NuiRhiPipeline* p_col_depth = pipe(NUI_RHI_VERTEX_LAYOUT_POS_COLOR, 1, 0, NUI_RHI_FRONT_FACE_CCW, 0);
    begin(cmd, BLACK);
    nui_rhi_cmd_bind_pipeline(cmd, p_col_depth);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb_behind);
    nui_rhi_cmd_push_constants(cmd, pc.mvp, 64);   // matrix only
    nui_rhi_cmd_draw(cmd, 3, 0);
    submit(cmd);
    CHECK(px(W / 2, ndc_y(-0.7f)) == 0xFFFFFF && px(W / 2, ndc_y(0.6f)) == 0,
          "[%s] near-plane clipping: %06X %06X", tag, px(W / 2, ndc_y(-0.7f)), px(W / 2, ndc_y(0.6f)));

    // Long command buffer (more than the old fixed 1024 commands)
    begin(cmd, BLACK);
    for (int i = 0; i < 3000; i++) nui_rhi_cmd_bind_pipeline(cmd, (i & 1) ? p_tex : p_col);
    nui_rhi_cmd_bind_pipeline(cmd, p_col);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb_red);
    nui_rhi_cmd_draw(cmd, 3, 0);
    submit(cmd);
    CHECK(px(W / 2, ndc_y(-0.25f)) == 0xFF0000, "[%s] 3000+ commands", tag);

    // Resubmitting a command buffer and updating a buffer it references
    float tri_blue[sizeof(tri_red) / sizeof(float)];
    memcpy(tri_blue, tri_red, sizeof(tri_red));
    for (int i = 0; i < 3; i++) { tri_blue[i * 7 + 3] = 0; tri_blue[i * 7 + 5] = 1; }
    begin(cmd, BLACK);
    nui_rhi_cmd_bind_pipeline(cmd, p_col);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb_red);
    nui_rhi_cmd_draw(cmd, 3, 0);
    nui_rhi_cmd_end_render_pass(cmd);
    nui_rhi_cmd_end_recording(cmd);
    CHECK(nui_rhi_update_buffer(R, vb_red, tri_blue, sizeof(tri_blue)), "[%s] update_buffer", tag);
    nui_rhi_submit(R, cmd);
    readback();
    CHECK(px(W / 2, ndc_y(-0.25f)) == 0x0000FF, "[%s] resubmit sees updated buffer: %06X", tag, px(W / 2, ndc_y(-0.25f)));

    nui_rhi_destroy_texture(R, tex);
    nui_rhi_destroy_texture(R, tex_lin);
    nui_rhi_destroy_texture(R, tex_split);
    NuiRhiBuffer* bufs[] = { vb_red, vb_rgb, vb_cw, vb_far, vb_near, vb4, ib, ib_bad, vb_tq, vb_pq, vb_behind };
    for (size_t i = 0; i < sizeof(bufs) / sizeof(bufs[0]); i++) nui_rhi_destroy_buffer(R, bufs[i]);
    NuiRhiPipeline* pipes[] = { p_col, p_cull_ccw, p_cull_cw, p_depth, p_tex, p_persp, p_affine, p_col_depth };
    for (size_t i = 0; i < sizeof(pipes) / sizeof(pipes[0]); i++) nui_rhi_destroy_pipeline(R, pipes[i]);
    nui_rhi_destroy_cmd_buffer(R, cmd);
}

// Scissor (top-left origin, clamped to the target, reset), clears inside a
// pass (they cover the whole target, scissor or not), texture size, and
// end_frame / present.
static void draw_quad(NuiRhiCmdBuffer* cmd, NuiRhiPipeline* p, NuiRhiBuffer* vb) {
    nui_rhi_cmd_bind_pipeline(cmd, p);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb);
    nui_rhi_cmd_draw(cmd, 6, 0);
}

static void test_scissor_clear(void) {
    NuiRhiCmdBuffer* cmd = nui_rhi_create_cmd_buffer(R);
    float quad[] = {   // the whole target, red
        -1, -1, 0, 1, 0, 0, 1,   1, -1, 0, 1, 0, 0, 1,   1, 1, 0, 1, 0, 0, 1,
        -1, -1, 0, 1, 0, 0, 1,   1,  1, 0, 1, 0, 0, 1,  -1, 1, 0, 1, 0, 0, 1,
    };
    NuiRhiBuffer* vb = nui_rhi_create_buffer(R, quad, sizeof(quad), NUI_RHI_BUFFER_VERTEX);
    NuiRhiPipeline* p = pipe(NUI_RHI_VERTEX_LAYOUT_POS_COLOR, 0, 0, NUI_RHI_FRONT_FACE_CCW, 0);
    CHECK(cmd && vb && p, "[%s] scissor: resources", tag);
    if (cmd && vb && p) {
        int x0 = W / 4, y0 = H / 4, sw = W / 2, sh = H / 2;
        begin(cmd, BLACK);
        nui_rhi_cmd_set_scissor(cmd, x0, y0, sw, sh);
        draw_quad(cmd, p, vb);
        submit(cmd);
        CHECK(px(W / 2, H / 2) == 0xFF0000 && px(x0, y0) == 0xFF0000 && px(x0 + sw - 1, y0 + sh - 1) == 0xFF0000,
              "[%s] scissor: inside drawn", tag);
        CHECK(px(x0 - 1, H / 2) == 0 && px(x0 + sw, H / 2) == 0 && px(W / 2, y0 - 1) == 0 && px(W / 2, y0 + sh) == 0,
              "[%s] scissor: outside untouched", tag);

        begin(cmd, BLACK);
        nui_rhi_cmd_set_scissor(cmd, 0, 0, W, H / 4);
        draw_quad(cmd, p, vb);
        submit(cmd);
        CHECK(px(W / 2, 1) == 0xFF0000 && px(W / 2, H - 2) == 0, "[%s] scissor: origin at the top-left corner", tag);

        begin(cmd, BLACK);
        nui_rhi_cmd_set_scissor(cmd, -W, -H, W + W / 2, H + H / 2);
        draw_quad(cmd, p, vb);
        submit(cmd);
        CHECK(px(1, 1) == 0xFF0000 && px(W / 2 - 1, H / 2 - 1) == 0xFF0000 && px(W - 2, H - 2) == 0,
              "[%s] scissor: negative origin clamped", tag);

        begin(cmd, BLACK);
        nui_rhi_cmd_set_scissor(cmd, W + 10, H + 10, 50, 50);
        draw_quad(cmd, p, vb);
        nui_rhi_cmd_set_scissor(cmd, 5, 5, -3, 10);
        draw_quad(cmd, p, vb);
        submit(cmd);
        CHECK(px(W / 2, H / 2) == 0 && px(1, 1) == 0 && px(6, 6) == 0, "[%s] scissor outside or with w < 0: nothing drawn", tag);

        begin(cmd, BLACK);
        nui_rhi_cmd_set_scissor(cmd, 0, 0, 1, 1);
        nui_rhi_cmd_reset_scissor(cmd);
        draw_quad(cmd, p, vb);
        submit(cmd);
        CHECK(px(1, 1) == 0xFF0000 && px(W - 2, H - 2) == 0xFF0000, "[%s] reset_scissor: the whole target again", tag);

        begin(cmd, BLACK);
        draw_quad(cmd, p, vb);
        nui_rhi_cmd_set_scissor(cmd, x0, y0, sw, sh);
        nui_rhi_cmd_clear(cmd, NUI_RHI_CLEAR_COLOR, BLUE);
        submit(cmd);
        CHECK(px(1, 1) == 0x0000FF && px(W / 2, H / 2) == 0x0000FF, "[%s] cmd_clear covers the whole target, scissor or not", tag);

        begin(cmd, BLACK);
        draw_quad(cmd, p, vb);
        nui_rhi_cmd_clear(cmd, 0, BLUE);
        submit(cmd);
        CHECK(px(W / 2, H / 2) == 0xFF0000, "[%s] cmd_clear without flags does nothing", tag);
    }
    nui_rhi_destroy_pipeline(R, p);
    nui_rhi_destroy_buffer(R, vb);
    nui_rhi_destroy_cmd_buffer(R, cmd);

    uint32_t tp[6] = { 0 };
    NuiRhiTexture* t = nui_rhi_create_texture(R, tp, 3, 2, 4, 0);
    int tw = -1, th = -1;
    nui_rhi_get_texture_size(t, &tw, &th);
    CHECK(t && tw == 3 && th == 2, "[%s] get_texture_size: %dx%d", tag, tw, th);
    nui_rhi_get_texture_size(t, NULL, NULL);
    nui_rhi_get_texture_size(NULL, &tw, &th);
    CHECK(tw == 0 && th == 0, "[%s] get_texture_size(NULL): 0x0", tag);
    nui_rhi_destroy_texture(R, t);

    // end_frame = flush + present. OpenGL's back buffer is undefined after a
    // swap; software and Vulkan keep their target, so they are checked.
    nui_rhi2d_begin_frame(R);
    nui_rhi2d_clear(R, GREEN);
    nui_rhi2d_end_frame(R);
    if (nui_rhi_get_backend(R) != NUI_RHI_BACKEND_OPENGL1) {
        readback();
        CHECK(px(W / 2, H / 2) == 0x00FF00, "[%s] end_frame submitted the frame (%06X)", tag, px(W / 2, H / 2));
    }
    nui_rhi_present(R);
    nui_rhi_present(NULL);
}

// nui_rhi_update_texture: a 4x4 blue texture over the whole target
// (nearest), then rectangles of it replaced.
static void test_update_texture(void) {
    uint8_t blue[4 * 4 * 4];
    for (int i = 0; i < 16; i++) {
        blue[i * 4 + 0] = 0;
        blue[i * 4 + 1] = 0;
        blue[i * 4 + 2] = 255;
        blue[i * 4 + 3] = 255;
    }
    NuiRhiTexture* t = nui_rhi_create_texture(R, blue, 4, 4, 4, NUI_RHI_TEXTURE_NEAREST);
    float quad[] = {
        -1, -1, 0, 0, 1,   1, -1, 0, 1, 1,   1, 1, 0, 1, 0,
        -1, -1, 0, 0, 1,   1,  1, 0, 1, 0,  -1, 1, 0, 0, 0,
    };
    NuiRhiBuffer* vb = nui_rhi_create_buffer(R, quad, sizeof(quad), NUI_RHI_BUFFER_VERTEX);
    NuiRhiPipeline* p = pipe(NUI_RHI_VERTEX_LAYOUT_POS_UV, 0, 0, NUI_RHI_FRONT_FACE_CCW, 0);
    NuiRhiCmdBuffer* cmd = nui_rhi_create_cmd_buffer(R);
    CHECK(t && vb && p && cmd, "[%s] update_texture: resources", tag);
    if (t && vb && p && cmd) {
        const uint32_t green[4] = { 0xFF00FF00u, 0xFF00FF00u, 0xFF00FF00u, 0xFF00FF00u };
        const uint32_t red_col[4] = { 0xFFFF0000u, 0xDEADBEEFu, 0xFFFF0000u, 0xDEADBEEFu };   // stride 2
        CHECK(nui_rhi_update_texture(R, t, 0, 0, 2, 2, green, 0), "[%s] update_texture 2x2", tag);
        CHECK(nui_rhi_update_texture(R, t, 3, 2, 1, 2, red_col, 2), "[%s] update_texture 1x2, stride 2", tag);
        CHECK(!nui_rhi_update_texture(R, t, 3, 0, 2, 1, green, 0) && !nui_rhi_update_texture(R, t, 0, -1, 1, 1, green, 0) &&
              !nui_rhi_update_texture(R, t, 0, 0, 2, 2, NULL, 0) && !nui_rhi_update_texture(R, t, 0, 0, 2, 1, green, 1) &&
              !nui_rhi_update_texture(NULL, t, 0, 0, 1, 1, green, 0) && !nui_rhi_update_texture(R, NULL, 0, 0, 1, 1, green, 0),
              "[%s] update_texture refuses bad rectangles", tag);
        begin(cmd, BLACK);
        nui_rhi_cmd_bind_pipeline(cmd, p);
        nui_rhi_cmd_bind_vertex_buffer(cmd, vb);
        nui_rhi_cmd_bind_texture(cmd, t, 0);
        nui_rhi_cmd_draw(cmd, 6, 0);
        submit(cmd);
        CHECK(px(W / 8, H / 8) == 0x00FF00 && px(3 * W / 8, 3 * H / 8) == 0x00FF00, "[%s] updated texels: %06X", tag, px(W / 8, H / 8));
        CHECK(px(7 * W / 8, H / 8) == 0x0000FF && px(W / 8, 7 * H / 8) == 0x0000FF, "[%s] untouched texels: %06X", tag, px(7 * W / 8, H / 8));
        CHECK(px(7 * W / 8, 5 * H / 8) == 0xFF0000 && px(7 * W / 8, 7 * H / 8) == 0xFF0000 && px(5 * W / 8, 5 * H / 8) == 0x0000FF,
              "[%s] strided update: %06X %06X", tag, px(7 * W / 8, 5 * H / 8), px(7 * W / 8, 7 * H / 8));
        // A second update of the same texels after a submit is seen too.
        const uint32_t white[4] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
        nui_rhi_update_texture(R, t, 0, 0, 2, 2, white, 0);
        nui_rhi_submit(R, cmd);
        readback();
        CHECK(px(W / 8, H / 8) == 0xFFFFFF, "[%s] update after a submit: %06X", tag, px(W / 8, H / 8));
    }
    nui_rhi_destroy_cmd_buffer(R, cmd);
    nui_rhi_destroy_pipeline(R, p);
    nui_rhi_destroy_buffer(R, vb);
    nui_rhi_destroy_texture(R, t);
}

static void run_suite(NuiRhiDevice* r, const char* name, int exact_edges) {
    R = r;
    tag = name;
    nui_rhi_get_size(r, &W, &H);
    pix = (uint32_t*)malloc((size_t)W * H * sizeof(uint32_t));
    test_2d(exact_edges);
    test_explicit();
    test_scissor_clear();
    test_update_texture();
    free(pix);
    pix = NULL;
}

// ---------------------------------------------------------------------------

// One scene (2D layer, a linearly filtered texture, translucent shapes, a
// clip rectangle, a perspective-projected textured quad with depth) on a
// device; the software and Vulkan pictures must agree.
static void draw_scene(NuiRhiDevice* d, int w, int h) {
    uint8_t grad[4 * 4 * 4];
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            uint8_t* q = &grad[(y * 4 + x) * 4];
            q[0] = (uint8_t)(x * 85);
            q[1] = (uint8_t)(y * 85);
            q[2] = (uint8_t)(255 - x * 60);
            q[3] = 255;
        }
    }
    NuiRhiTexture* lin = nui_rhi_create_texture(d, grad, 4, 4, 4, NUI_RHI_TEXTURE_LINEAR);
    NuiRhiTexture* rep = nui_rhi_create_texture(d, grad, 4, 4, 4, NUI_RHI_TEXTURE_NEAREST | NUI_RHI_TEXTURE_REPEAT);
    NuiRhiColor bg = { 30, 30, 40, 255 }, half_red = { 255, 0, 0, 128 }, cyan = { 0, 200, 200, 255 };
    NuiRhiColor half_white = { 255, 255, 255, 96 }, white = { 255, 255, 255, 255 };
    nui_rhi2d_begin_frame(d);
    nui_rhi2d_clear(d, bg);
    nui_rhi2d_draw_texture(d, lin, 4.0f, 4.0f, (float)w / 2 - 8, (float)h / 2 - 8, white);
    nui_rhi2d_fill_ellipse(d, w * 0.65f, h * 0.3f, w * 0.2f, h * 0.2f, cyan);
    nui_rhi2d_fill_rect(d, w * 0.3f, h * 0.2f, w * 0.5f, h * 0.3f, half_red);
    NuiRhiVec2 star[5] = { { w * 0.1f, h * 0.9f }, { w * 0.3f, h * 0.55f }, { w * 0.5f, h * 0.9f },
                           { w * 0.05f, h * 0.68f }, { w * 0.55f, h * 0.68f } };
    nui_rhi2d_fill_polygon(d, star, 5, half_white);
    nui_rhi2d_set_clip_rect(d, w / 2, h / 2, w / 4, h / 4);
    nui_rhi2d_fill_ellipse(d, w * 0.6f, h * 0.6f, w * 0.2f, h * 0.2f, half_red);
    nui_rhi2d_reset_clip_rect(d);
    NuiRhiVec2 line[4] = { { 2, h - 3.0f }, { w * 0.4f, h * 0.6f }, { w * 0.7f, h - 3.0f }, { w - 3.0f, h * 0.55f } };
    nui_rhi2d_draw_polyline(d, line, 4, cyan, 3.0f);
    nui_rhi2d_flush(d);

    // Explicit API: textured quad (repeat), perspective and depth.
    float quad[] = {
        -1, -1, -2, 0, 3,   3, -3, -6, 3, 3,   3, 3, -6, 3, 0,
        -1, -1, -2, 0, 3,   3,  3, -6, 3, 0,  -1, 1, -2, 0, 0,
    };
    NuiRhiBuffer* vb = nui_rhi_create_buffer(d, quad, sizeof(quad), NUI_RHI_BUFFER_VERTEX);
    NuiRhiPipelineDesc pd;
    memset(&pd, 0, sizeof(pd));
    pd.layout = NUI_RHI_VERTEX_LAYOUT_POS_UV;
    pd.depth_test = 1;
    pd.blend = 1;
    NuiRhiPipeline* p = nui_rhi_create_pipeline(d, &pd);
    NuiRhiCmdBuffer* cmd = nui_rhi_create_cmd_buffer(d);
    NuiRhiPushConstants pc;
    memset(&pc, 0, sizeof(pc));
    perspective(pc.mvp);
    pc.tint[0] = pc.tint[1] = pc.tint[2] = 1.0f;
    pc.tint[3] = 0.75f;
    nui_rhi_cmd_begin_recording(cmd);
    nui_rhi_cmd_begin_render_pass(cmd, NUI_RHI_CLEAR_DEPTH, bg);   // keep the 2D picture
    nui_rhi_cmd_set_scissor(cmd, w / 2, 0, w / 2, h);
    nui_rhi_cmd_bind_pipeline(cmd, p);
    nui_rhi_cmd_bind_vertex_buffer(cmd, vb);
    nui_rhi_cmd_bind_texture(cmd, rep, 0);
    nui_rhi_cmd_push_constants(cmd, &pc, sizeof(pc));
    nui_rhi_cmd_draw(cmd, 6, 0);
    nui_rhi_cmd_end_render_pass(cmd);
    nui_rhi_cmd_end_recording(cmd);
    nui_rhi_submit(d, cmd);
    nui_rhi_destroy_cmd_buffer(d, cmd);
    nui_rhi_destroy_pipeline(d, p);
    nui_rhi_destroy_buffer(d, vb);
    nui_rhi_destroy_texture(d, lin);
    nui_rhi_destroy_texture(d, rep);
}

static void compare_backends(void) {
    const int w = 160, h = 120;
    NuiRhiDevice* sw = nui_rhi_create_offscreen_device(NUI_RHI_BACKEND_SOFTWARE, w, h);
    NuiRhiDevice* vk = nui_rhi_create_offscreen_device(NUI_RHI_BACKEND_VULKAN, w, h);
    if (!sw || !vk) {
        nui_rhi_destroy_device(sw);
        nui_rhi_destroy_device(vk);
        return;
    }
    uint32_t* a = (uint32_t*)malloc((size_t)w * h * sizeof(uint32_t));
    uint32_t* b = (uint32_t*)malloc((size_t)w * h * sizeof(uint32_t));
    draw_scene(sw, w, h);
    draw_scene(vk, w, h);
    int ok = a && b && nui_rhi_read_pixels(sw, a) && nui_rhi_read_pixels(vk, b);
    CHECK(ok, "compare: read back both");
    if (ok) {
        int off = 0, far_off = 0, maxd = 0;
        for (int i = 0; i < w * h; i++) {
            int d = 0;
            for (int s = 0; s < 24; s += 8) {
                int c = abs((int)((a[i] >> s) & 0xFF) - (int)((b[i] >> s) & 0xFF));
                if (c > d) d = c;
            }
            if (d > maxd) maxd = d;
            if (d > 2) off++;
            if (d > 64) far_off++;
        }
        printf("software vs vulkan: %d of %d pixels differ by more than 2 (%d by more than 64), max %d\n",
               off, w * h, far_off, maxd);
        // Rounding of blends and filters differs by a unit or two; edge
        // pixels of shapes and texel boundaries may land on the other side.
        CHECK(off * 100 <= w * h && far_off * 400 <= w * h, "software and vulkan pictures agree (%d pixels off, %d far off)", off, far_off);
    }
    free(a);
    free(b);
    nui_rhi_destroy_device(sw);
    nui_rhi_destroy_device(vk);
}

int main(void) {
    // Software, offscreen
    CHECK(nui_rhi_create_offscreen_device(NUI_RHI_BACKEND_OPENGL1, 64, 64) == NULL, "offscreen OpenGL refused");
    CHECK(nui_rhi_create_device(NULL, NUI_RHI_BACKEND_SOFTWARE) == NULL, "NULL window refused");
    NuiRhiDevice* off = nui_rhi_create_offscreen_device(NUI_RHI_BACKEND_SOFTWARE, 64, 64);
    CHECK(off != NULL, "offscreen renderer");
    if (off) {
        CHECK(strcmp(nui_rhi_get_backend_name(off), "software") == 0, "backend name");
        run_suite(off, "sw 64x64", 1);
        CHECK(nui_rhi_resize(off, 160, 120), "resize offscreen");
        int w, h;
        nui_rhi_get_size(off, &w, &h);
        CHECK(w == 160 && h == 120, "size after resize %dx%d", w, h);
        run_suite(off, "sw 160x120", 1);
        nui_rhi_destroy_device(off);
    }

    // Vulkan, offscreen
    NuiRhiDevice* voff = nui_rhi_create_offscreen_device(NUI_RHI_BACKEND_VULKAN, 64, 64);
    if (!voff) {
        printf("Vulkan backend not available (not built or no driver): offscreen skipped\n");
    } else {
        printf("Vulkan backend: running offscreen\n");
        CHECK(strcmp(nui_rhi_get_backend_name(voff), "vulkan") == 0, "vulkan backend name");
        CHECK(nui_rhi_get_backend(voff) == NUI_RHI_BACKEND_VULKAN, "vulkan backend id");
        run_suite(voff, "vk 64x64", 1);
        CHECK(nui_rhi_resize(voff, 160, 120), "resize vulkan offscreen");
        int w, h;
        nui_rhi_get_size(voff, &w, &h);
        CHECK(w == 160 && h == 120, "vulkan size after resize %dx%d", w, h);
        run_suite(voff, "vk 160x120", 1);
        nui_rhi_destroy_device(voff);
        compare_backends();
    }

    // Software, window target (never shown), mixed with nui_gfx drawing
    NuiWindow* win = nui_wsi_create_window("nui_rhi_test", 160, 120);
    if (!win) {
        printf("no window (no display?): window checks skipped\n");
    } else {
        NuiRhiDevice* sw = nui_rhi_create_device(win, NUI_RHI_BACKEND_SOFTWARE);
        CHECK(sw != NULL, "window renderer");
        int bw, bh, rw, rh;
        nui_wsi_get_backbuffer(win, &bw, &bh);
        nui_rhi_get_size(sw, &rw, &rh);
        CHECK(bw == rw && bh == rh, "renderer size = backbuffer size (%dx%d, %dx%d)", rw, rh, bw, bh);
        nui_gfx_fill_rect(win, 0, 0, bw, bh, 0xFF404040u);
        nui_rhi2d_begin_frame(sw);   // no clear: nui_gfx's pixels stay
        nui_rhi2d_fill_rect(sw, 10, 10, 10, 10, RED);
        nui_rhi2d_flush(sw);
        uint32_t* bb = nui_wsi_get_backbuffer(win, &bw, &bh);
        CHECK((bb[15 * bw + 15] & 0xFFFFFF) == 0xFF0000 && (bb[50 * bw + 50] & 0xFFFFFF) == 0x404040, "renderer over nui_gfx drawing");

        NuiFont* font = nui_gfx_load_font(test_font(), 20.0f);
        if (!font) {
            printf("font %s not found: text checks skipped (set NUI_TEST_FONT)\n", test_font());
        } else {
            // nui_rhi2d_draw_text must match nui_gfx_draw_text_utf8 pixel for pixel.
            const char* text = "Hg \xc3\xa9\xe2\x82\xac";
            nui_gfx_clear(win, 0xFF000000u);
            nui_gfx_draw_text_utf8(win, font, 4, 4, text, 0xFFFFFFFFu);
            uint32_t* ref = (uint32_t*)malloc((size_t)bw * bh * sizeof(uint32_t));
            memcpy(ref, bb, (size_t)bw * bh * sizeof(uint32_t));
            nui_rhi2d_begin_frame(sw);
            nui_rhi2d_clear(sw, BLACK);
            nui_rhi2d_draw_text(sw, font, text, 4, 4, WHITE);
            nui_rhi2d_flush(sw);
            int diff = 0, lit = 0;
            for (int i = 0; i < bw * bh; i++) {
                if ((ref[i] & 0xFFFFFF) != (bb[i] & 0xFFFFFF)) diff++;
                if (bb[i] & 0xFFFFFF) lit++;
            }
            CHECK(diff == 0 && lit > 20, "draw_text = nui_gfx_draw_text_utf8 (%d differing, %d lit)", diff, lit);
            int tw = 0, th = 0;
            NuiRhiTexture* tt = nui_rhi_create_text_texture(sw, font, "abc", &tw, &th);
            int mw = 0, mh = 0;
            nui_gfx_measure_text_utf8(font, "abc", &mw, &mh);
            CHECK(tt && tw >= mw && th >= mh, "text texture %dx%d for %dx%d", tw, th, mw, mh);
            nui_rhi_destroy_texture(sw, tt);
            free(ref);
            nui_gfx_free_font(font);
        }
        run_suite(sw, "sw window", 1);
        nui_rhi_destroy_device(sw);

        // OpenGL 1 (WGL or GLX, NATIVEGUI_RENDERER_GL1)
        NuiRhiDevice* gl = nui_rhi_create_device(win, NUI_RHI_BACKEND_OPENGL1);
        if (!gl) {
            printf("OpenGL 1 backend not available: skipped\n");
        } else {
            printf("OpenGL 1 backend: running\n");
            CHECK(strcmp(nui_rhi_get_backend_name(gl), "opengl1") == 0, "gl backend name");
            nui_rhi_set_vsync(gl, 0);
            run_suite(gl, "gl1 window", 0);
            nui_rhi_destroy_device(gl);
        }
        // Vulkan on the window (never shown): swapchain + Present
        NuiRhiDevice* vk = nui_rhi_create_device(win, NUI_RHI_BACKEND_VULKAN);
        if (!vk) {
            printf("Vulkan window backend not available: skipped\n");
        } else {
            printf("Vulkan backend: running on the window\n");
            nui_rhi_set_vsync(vk, 0);
            run_suite(vk, "vk window", 1);
            int ww0 = 0, wh0 = 0;
            nui_wsi_get_window_size(win, &ww0, &wh0);
            for (int i = 0; i < 3; i++) {   // a few presents, with a resize in between
                nui_rhi2d_begin_frame(vk);
                nui_rhi2d_clear(vk, i == 1 ? RED : BLUE);
                nui_rhi2d_end_frame(vk);
#ifdef _WIN32
                if (i == 0) {
                    HWND hwnd = FindWindowA(NULL, "nui_rhi_test");
                    if (hwnd) SetWindowPos(hwnd, NULL, 0, 0, 260, 210, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                }
#else
                if (i == 0) {
                    // The window stays unmapped; the server still resizes it
                    // and sends ConfigureNotify, which nui_evt_poll turns into
                    // the new window size.
                    XResizeWindow((Display*)win->dpy, (Window)win->win, 260, 210);
                    XSync((Display*)win->dpy, False);
                    for (int t = 0; t < 200 && (win->width != 260 || win->height != 210); t++) {
                        NuiEvent ev;
                        while (nui_evt_poll(&ev)) {}
                        struct timespec ts = { 0, 5 * 1000 * 1000 };
                        nanosleep(&ts, NULL);
                    }
                }
#endif
            }
            int vw = 0, vh = 0, ww = 0, wh = 0;
            nui_rhi_get_size(vk, &vw, &vh);
            nui_wsi_get_window_size(win, &ww, &wh);
            CHECK(vw == ww && vh == wh && (ww != ww0 || wh != wh0), "vulkan window target follows the window: %dx%d (window %dx%d, was %dx%d)",
                  vw, vh, ww, wh, ww0, wh0);
            uint32_t* p2 = (uint32_t*)malloc((size_t)vw * vh * sizeof(uint32_t));
            CHECK(p2 && nui_rhi_read_pixels(vk, p2) && (p2[(size_t)(vh / 2) * vw + vw / 2] & 0xFFFFFF) == 0x0000FF,
                  "vulkan window: last frame kept after Present");
            free(p2);
            nui_rhi_destroy_device(vk);
        }
        CHECK(!nui_wsi_is_window_visible(win), "never shown");
        nui_wsi_destroy_window(win);
    }

    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
