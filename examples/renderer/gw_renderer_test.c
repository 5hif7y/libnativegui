// Automated checks for the IRenderer module (include/IRenderer.h), Win32
// and X11. Renders known primitives and compares pixels:
//   - the software backend into an offscreen buffer (two sizes);
//   - the software backend into a GW_Window's backbuffer (never shown),
//     mixed with LibGW drawing, and text against GW_DrawTextUTF8;
//   - the OpenGL 1 backend (Win32, when built with NATIVEGUI_RENDERER_GL1
//     and an OpenGL driver answers): the same scene, read back with
//     Renderer_ReadPixels (interior pixels only: edge rules may differ).
// Font: $GW_TEST_FONT or the platform default (test_font); without one the
// text checks are skipped.
//
// Build: example group examples/renderer (CMake target gw_renderer_test,
// registered with CTest), built with the other examples.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gw.h"
#include "IRenderer.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char* test_font(void) {
    const char* f = getenv("GW_TEST_FONT");
    if (f && *f) return f;
#ifdef _WIN32
    return "C:\\Windows\\Fonts\\segoeui.ttf";
#else
    return "/usr/share/fonts/TTF/DejaVuSans.ttf";
#endif
}

static const RColor BLACK = { 0, 0, 0, 255 };
static const RColor RED = { 255, 0, 0, 255 };
static const RColor GREEN = { 0, 255, 0, 255 };
static const RColor BLUE = { 0, 0, 255, 255 };
static const RColor WHITE = { 255, 255, 255, 255 };

// Current target, read back after each frame.
static IRenderer* R;
static int W, H;
static uint32_t* pix;
static const char* tag;

static void readback(void) {
    CHECK(Renderer_ReadPixels(R, pix), "[%s] ReadPixels", tag);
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

static void frame_clear(RColor c) {
    Renderer_BeginFrame(R);
    Renderer_Clear(R, c);
}

static void frame_end(void) {
    Renderer_Flush(R);   // no Present: OpenGL's back buffer is read below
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
    Renderer_FillRect(R, 10, 10, 20, 20, GREEN);
    frame_end();
    CHECK(px(10, 10) == 0x00FF00 && px(29, 29) == 0x00FF00 && px(20, 15) == 0x00FF00, "[%s] fill rect inside", tag);
    if (exact_edges) {
        CHECK(px(30, 29) == 0 && px(29, 30) == 0 && px(9, 10) == 0 && px(10, 9) == 0,
              "[%s] fill rect edges: %06X %06X %06X %06X", tag, px(30, 29), px(29, 30), px(9, 10), px(10, 9));
    }

    // Alpha blending over black
    frame_clear(BLACK);
    RColor half = { 255, 255, 255, 128 };
    Renderer_FillRect(R, 0, 0, 8, 8, half);
    frame_end();
    CHECK(near_rgb(px(4, 4), 128, 128, 128, 2), "[%s] blend: %06X", tag, px(4, 4));

    // DrawRect: one-pixel outline inside the rectangle
    frame_clear(BLACK);
    Renderer_DrawRect(R, 10, 10, 20, 20, BLUE, 1.0f);
    frame_end();
    CHECK(px(10, 10) == 0x0000FF && px(29, 10) == 0x0000FF && px(10, 29) == 0x0000FF && px(29, 29) == 0x0000FF && px(20, 10) == 0x0000FF,
          "[%s] draw rect border", tag);
    CHECK(px(11, 11) == 0 && px(20, 20) == 0 && px(30, 10) == 0, "[%s] draw rect inside/outside: %06X %06X %06X", tag, px(11, 11), px(20, 20), px(30, 10));

    // DrawLine: 1 px horizontal line on row 40, x in [5, 25)
    frame_clear(BLACK);
    RVec2 a = { 5.0f, 40.5f }, b = { 25.0f, 40.5f };
    Renderer_DrawLine(R, a, b, WHITE, 1.0f);
    frame_end();
    CHECK(px(5, 40) == 0xFFFFFF && px(15, 40) == 0xFFFFFF && px(24, 40) == 0xFFFFFF, "[%s] line pixels", tag);
    CHECK(px(15, 39) == 0 && px(15, 41) == 0, "[%s] line is one pixel thick", tag);
    if (exact_edges) CHECK(px(4, 40) == 0 && px(25, 40) == 0, "[%s] line ends: %06X %06X", tag, px(4, 40), px(25, 40));

    // Thick polyline with a join
    frame_clear(BLACK);
    RVec2 pl[3] = { { 5, 5 }, { 40, 5 }, { 40, 40 } };
    Renderer_DrawPolyline(R, pl, 3, GREEN, 4.0f);
    frame_end();
    CHECK(px(20, 5) == 0x00FF00 && px(40, 20) == 0x00FF00 && px(41, 6) == 0x00FF00, "[%s] polyline", tag);
    CHECK(px(20, 20) == 0, "[%s] polyline inside corner empty", tag);

    // Convex polygon (triangle)
    frame_clear(BLACK);
    RVec2 tri[3] = { { 32, 2 }, { 62, 62 }, { 2, 62 } };
    Renderer_FillPolygon(R, tri, 3, WHITE);
    frame_end();
    CHECK(px(32, 40) == 0xFFFFFF && px(2, 2) == 0 && px(60, 10) == 0, "[%s] triangle", tag);

    // Concave L shape: the notch stays empty
    frame_clear(BLACK);
    RVec2 L[6] = { { 10, 10 }, { 50, 10 }, { 50, 20 }, { 20, 20 }, { 20, 50 }, { 10, 50 } };
    Renderer_FillPolygon(R, L, 6, WHITE);
    frame_end();
    CHECK(px(15, 15) == 0xFFFFFF && px(45, 15) == 0xFFFFFF && px(15, 45) == 0xFFFFFF && px(30, 15) == 0xFFFFFF, "[%s] concave fill", tag);
    CHECK(px(35, 35) == 0 && px(25, 25) == 0, "[%s] concave notch: %06X %06X", tag, px(35, 35), px(25, 25));

    // Pentagram: non-zero winding fills the centre (even-odd would not)
    frame_clear(BLACK);
    RVec2 star[5];
    for (int i = 0; i < 5; i++) {
        double th = (-90.0 + i * 144.0) * 3.14159265358979 / 180.0;
        star[i].x = (float)(32.0 + 28.0 * cos(th));
        star[i].y = (float)(32.0 + 28.0 * sin(th));
    }
    Renderer_FillPolygon(R, star, 5, WHITE);
    frame_end();
    CHECK(px(32, 32) == 0xFFFFFF, "[%s] star centre (non-zero): %06X", tag, px(32, 32));
    CHECK(px(32, 8) == 0xFFFFFF && px(2, 2) == 0 && px(32, 58) == 0, "[%s] star tip / outside", tag);

    // Ellipses
    frame_clear(BLACK);
    Renderer_FillEllipse(R, 32, 32, 20, 10, WHITE);
    frame_end();
    CHECK(px(32, 32) == 0xFFFFFF && px(50, 32) == 0xFFFFFF && px(32, 20) == 0 && px(12, 22) == 0, "[%s] fill ellipse", tag);
    frame_clear(BLACK);
    Renderer_DrawEllipse(R, 32, 32, 20, 20, WHITE, 2.0f);
    frame_end();
    CHECK(px(51, 32) == 0xFFFFFF && px(32, 12) == 0xFFFFFF && px(32, 32) == 0 && px(58, 32) == 0, "[%s] draw ellipse", tag);

    // Transform: screen = (world + offset) * zoom
    frame_clear(BLACK);
    Renderer_SetTransform(R, 5, 5, 2);
    Renderer_FillRect(R, 0, 0, 5, 5, WHITE);
    float ox, oy, z;
    Renderer_GetTransform(R, &ox, &oy, &z);
    Renderer_SetTransform(R, 0, 0, 1);
    frame_end();
    CHECK(ox == 5 && oy == 5 && z == 2, "[%s] get transform", tag);
    CHECK(px(10, 10) == 0xFFFFFF && px(19, 19) == 0xFFFFFF, "[%s] transformed rect", tag);
    if (exact_edges) CHECK(px(20, 20) == 0 && px(9, 9) == 0, "[%s] transformed rect edges", tag);

    // Clip rectangle
    frame_clear(BLACK);
    Renderer_SetClipRect(R, 0, 0, 16, 16);
    Renderer_FillRect(R, 0, 0, (float)W, (float)H, WHITE);
    Renderer_ResetClipRect(R);
    Renderer_FillRect(R, 40, 40, 4, 4, GREEN);
    frame_end();
    CHECK(px(15, 15) == 0xFFFFFF && px(16, 16) == 0 && px(40, 5) == 0, "[%s] clip: %06X %06X %06X", tag, px(15, 15), px(16, 16), px(40, 5));
    CHECK(px(41, 41) == 0x00FF00, "[%s] after ResetClipRect", tag);

    // Many shapes (the vertex stream grows): the last one is on top
    frame_clear(BLACK);
    for (int i = 0; i < 5000; i++) {
        Renderer_FillRect(R, (float)(i % 50), (float)((i / 50) % 50), 3, 3, (i & 1) ? RED : BLUE);
    }
    Renderer_FillRect(R, 55, 55, 4, 4, GREEN);
    frame_end();
    CHECK(px(56, 56) == 0x00FF00 && (px(10, 10) == 0xFF0000 || px(10, 10) == 0x0000FF), "[%s] 5000 rects", tag);

    // Image texture through the 2D layer: 2x2 GW_Image scaled to 20x20
    uint32_t img_px[4] = { 0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu, 0xFFFFFFFFu };
    GW_Image* img = GW_CreateImage(2, 2, img_px);
    IRenderTexture* itex = Renderer_CreateTextureFromImage(R, img, GW_TEXTURE_NEAREST);
    CHECK(itex != NULL, "[%s] texture from GW_Image", tag);
    frame_clear(BLACK);
    Renderer_DrawTexture(R, itex, 10, 10, 20, 20, WHITE);
    frame_end();
    CHECK(px(12, 12) == 0xFF0000 && px(27, 12) == 0x00FF00 && px(12, 27) == 0x0000FF && px(27, 27) == 0xFFFFFF,
          "[%s] DrawTexture quadrants: %06X %06X %06X %06X", tag, px(12, 12), px(27, 12), px(12, 27), px(27, 27));
    Renderer_DestroyTexture(R, itex);
    GW_FreeImage(img);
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
    IRenderCommandBuffer* cmd;
} Ctx;

static IRenderPipeline* pipe(GW_VertexLayout layout, int depth, int cull, GW_FrontFace ff, int affine) {
    IRenderPipelineDesc d;
    memset(&d, 0, sizeof(d));
    d.layout = layout;
    d.depth_test = depth;
    d.cull_back_faces = cull;
    d.front_face = ff;
    d.affine = affine;
    return Renderer_CreatePipeline(R, &d);
}

static void begin(IRenderCommandBuffer* cmd, RColor clear) {
    Cmd_BeginRecording(cmd);
    Cmd_BeginRenderPass(cmd, GW_CLEAR_COLOR | GW_CLEAR_DEPTH, clear);
}

static void submit(IRenderCommandBuffer* cmd) {
    Cmd_EndRenderPass(cmd);
    Cmd_EndRecording(cmd);
    Renderer_Submit(R, cmd);
    readback();
}

static void test_explicit(void) {
    IRenderCommandBuffer* cmd = Renderer_CreateCommandBuffer(R);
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
    IRenderBuffer* vb_red = Renderer_CreateBuffer(R, tri_red, sizeof(tri_red), GW_BUFFER_VERTEX);
    IRenderBuffer* vb_rgb = Renderer_CreateBuffer(R, tri_rgb, sizeof(tri_rgb), GW_BUFFER_VERTEX);
    IRenderBuffer* vb_cw = Renderer_CreateBuffer(R, tri_cw, sizeof(tri_cw), GW_BUFFER_VERTEX);
    IRenderPipeline* p_col = pipe(GW_VERTEX_LAYOUT_POS_COLOR, 0, 0, GW_FRONT_FACE_CCW, 0);
    IRenderPipeline* p_cull_ccw = pipe(GW_VERTEX_LAYOUT_POS_COLOR, 0, 1, GW_FRONT_FACE_CCW, 0);
    IRenderPipeline* p_cull_cw = pipe(GW_VERTEX_LAYOUT_POS_COLOR, 0, 1, GW_FRONT_FACE_CW, 0);

    begin(cmd, BLACK);
    Cmd_BindPipeline(cmd, p_col);
    Cmd_BindVertexBuffer(cmd, vb_red);
    Cmd_Draw(cmd, 3, 0);
    submit(cmd);
    CHECK(px(W / 2, ndc_y(-0.25f)) == 0xFF0000 && px(2, 2) == 0, "[%s] explicit triangle: %06X", tag, px(W / 2, ndc_y(-0.25f)));

    // Interpolated colours: about a third of each at the centroid
    begin(cmd, BLACK);
    Cmd_BindPipeline(cmd, p_col);
    Cmd_BindVertexBuffer(cmd, vb_rgb);
    Cmd_Draw(cmd, 3, 0);
    submit(cmd);
    uint32_t c = px(W / 2, ndc_y(-1.0f / 3.0f));
    CHECK(near_rgb(c, 85, 85, 85, 25), "[%s] colour interpolation at centroid: %06X", tag, c);

    // Culling: CCW triangle kept with front = CCW, dropped with front = CW
    begin(cmd, BLACK);
    Cmd_BindPipeline(cmd, p_cull_ccw);
    Cmd_BindVertexBuffer(cmd, vb_red);
    Cmd_Draw(cmd, 3, 0);
    Cmd_BindVertexBuffer(cmd, vb_cw);   // clockwise: back face, culled
    Cmd_Draw(cmd, 3, 0);
    submit(cmd);
    CHECK(px(W / 2, ndc_y(-0.25f)) == 0xFF0000, "[%s] cull: front kept, back dropped: %06X", tag, px(W / 2, ndc_y(-0.25f)));
    begin(cmd, BLACK);
    Cmd_BindPipeline(cmd, p_cull_cw);
    Cmd_BindVertexBuffer(cmd, vb_red);
    Cmd_Draw(cmd, 3, 0);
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
    IRenderBuffer* vb_far = Renderer_CreateBuffer(R, quad_far, sizeof(quad_far), GW_BUFFER_VERTEX);
    IRenderBuffer* vb_near = Renderer_CreateBuffer(R, quad_near, sizeof(quad_near), GW_BUFFER_VERTEX);
    IRenderPipeline* p_depth = pipe(GW_VERTEX_LAYOUT_POS_COLOR, 1, 0, GW_FRONT_FACE_CCW, 0);
    for (int order = 0; order < 2; order++) {
        begin(cmd, BLACK);
        Cmd_BindPipeline(cmd, p_depth);
        Cmd_BindVertexBuffer(cmd, order ? vb_near : vb_far);
        Cmd_Draw(cmd, 6, 0);
        Cmd_BindVertexBuffer(cmd, order ? vb_far : vb_near);
        Cmd_Draw(cmd, 6, 0);
        submit(cmd);
        CHECK(px(W / 2, H / 2) == 0x0000FF, "[%s] depth test, order %d: %06X", tag, order, px(W / 2, H / 2));
    }
    begin(cmd, BLACK);
    Cmd_BindPipeline(cmd, p_col);   // no depth test: last one wins
    Cmd_BindVertexBuffer(cmd, vb_near);
    Cmd_Draw(cmd, 6, 0);
    Cmd_BindVertexBuffer(cmd, vb_far);
    Cmd_Draw(cmd, 6, 0);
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
    IRenderBuffer* vb4 = Renderer_CreateBuffer(R, quad4, sizeof(quad4), GW_BUFFER_VERTEX);
    IRenderBuffer* ib = Renderer_CreateBuffer(R, idx, sizeof(idx), GW_BUFFER_INDEX);
    IRenderBuffer* ib_bad = Renderer_CreateBuffer(R, bad, sizeof(bad), GW_BUFFER_INDEX);
    begin(cmd, BLACK);
    Cmd_BindPipeline(cmd, p_col);
    Cmd_BindVertexBuffer(cmd, vb4);
    Cmd_BindIndexBuffer(cmd, ib);
    Cmd_DrawIndexed(cmd, 6, 0);
    submit(cmd);
    CHECK(px(W / 2, H / 2) == 0x00FF00 && px(ndc_x(-0.25f), ndc_y(0.25f)) == 0x00FF00 && px(2, 2) == 0, "[%s] indexed quad", tag);
    begin(cmd, BLACK);
    Cmd_BindPipeline(cmd, p_col);
    Cmd_BindVertexBuffer(cmd, vb4);
    Cmd_BindIndexBuffer(cmd, ib_bad);
    Cmd_DrawIndexed(cmd, 3, 0);
    Cmd_Draw(cmd, 30, 0);   // past the end of the vertex buffer
    submit(cmd);
    CHECK(px(W / 2, H / 2) == 0, "[%s] out-of-range draws skipped", tag);

    // Texture (nearest) on a full-screen quad, then a tint by push constants
    uint8_t tex4[16] = { 255, 0, 0, 255,   0, 255, 0, 255,
                         0, 0, 255, 255,   255, 255, 255, 255 };
    IRenderTexture* tex = Renderer_CreateTexture(R, tex4, 2, 2, 4, GW_TEXTURE_NEAREST);
    float tq[6 * 5];
    static const float quv[6][2] = { { 0, 1 }, { 1, 1 }, { 1, 0 }, { 0, 1 }, { 1, 0 }, { 0, 0 } };
    for (int i = 0; i < 6; i++) {
        tq[i * 5 + 0] = qxy[i][0];
        tq[i * 5 + 1] = qxy[i][1];
        tq[i * 5 + 2] = 0;
        tq[i * 5 + 3] = quv[i][0];
        tq[i * 5 + 4] = quv[i][1];
    }
    IRenderBuffer* vb_tq = Renderer_CreateBuffer(R, tq, sizeof(tq), GW_BUFFER_VERTEX);
    IRenderPipeline* p_tex = pipe(GW_VERTEX_LAYOUT_POS_UV, 0, 0, GW_FRONT_FACE_CCW, 0);
    begin(cmd, BLACK);
    Cmd_BindPipeline(cmd, p_tex);
    Cmd_BindVertexBuffer(cmd, vb_tq);
    Cmd_BindTexture(cmd, tex, 0);
    Cmd_Draw(cmd, 6, 0);
    submit(cmd);
    CHECK(px(W / 4, H / 4) == 0xFF0000 && px(3 * W / 4, H / 4) == 0x00FF00 && px(W / 4, 3 * H / 4) == 0x0000FF && px(3 * W / 4, 3 * H / 4) == 0xFFFFFF,
          "[%s] texture quadrants: %06X %06X %06X %06X", tag, px(W / 4, H / 4), px(3 * W / 4, H / 4), px(W / 4, 3 * H / 4), px(3 * W / 4, 3 * H / 4));
    IRenderPushConstants pc;
    identity(pc.mvp);
    pc.tint[0] = 1.0f;
    pc.tint[1] = 0.5f;
    pc.tint[2] = 0.5f;
    pc.tint[3] = 1.0f;
    begin(cmd, BLACK);
    Cmd_BindPipeline(cmd, p_tex);
    Cmd_BindVertexBuffer(cmd, vb_tq);
    Cmd_BindTexture(cmd, tex, 0);
    Cmd_PushConstants(cmd, &pc, sizeof(pc));
    Cmd_Draw(cmd, 6, 0);
    submit(cmd);
    CHECK(near_rgb(px(3 * W / 4, 3 * H / 4), 255, 128, 128, 1), "[%s] tint: %06X", tag, px(3 * W / 4, 3 * H / 4));

    // Bilinear filtering: black|white texture, the middle is grey
    uint8_t bw[8] = { 0, 0, 0, 255, 255, 255, 255, 255 };
    IRenderTexture* tex_lin = Renderer_CreateTexture(R, bw, 2, 1, 4, GW_TEXTURE_LINEAR);
    begin(cmd, BLACK);
    Cmd_BindPipeline(cmd, p_tex);
    Cmd_BindVertexBuffer(cmd, vb_tq);
    Cmd_BindTexture(cmd, tex_lin, 0);
    Cmd_Draw(cmd, 6, 0);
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
    IRenderTexture* tex_split = Renderer_CreateTexture(R, split, 2, 1, 4, GW_TEXTURE_NEAREST);
    IRenderBuffer* vb_pq = Renderer_CreateBuffer(R, persp_quad, sizeof(persp_quad), GW_BUFFER_VERTEX);
    IRenderPipeline* p_persp = pipe(GW_VERTEX_LAYOUT_POS_UV, 1, 0, GW_FRONT_FACE_CCW, 0);
    IRenderPipeline* p_affine = pipe(GW_VERTEX_LAYOUT_POS_UV, 1, 0, GW_FRONT_FACE_CCW, 1);
    perspective(pc.mvp);
    pc.tint[0] = pc.tint[1] = pc.tint[2] = pc.tint[3] = 1.0f;
    int sx = (int)(0.5625f * W), sy = H / 2;
    for (int affine = 0; affine < 2; affine++) {
        begin(cmd, RED);
        Cmd_BindPipeline(cmd, affine ? p_affine : p_persp);
        Cmd_BindVertexBuffer(cmd, vb_pq);
        Cmd_BindTexture(cmd, tex_split, 0);
        Cmd_PushConstants(cmd, &pc, sizeof(pc));
        Cmd_Draw(cmd, 6, 0);
        submit(cmd);
        if (!affine) {
            CHECK(px(sx, sy) == 0, "[%s] perspective-correct mapping: %06X", tag, px(sx, sy));
        } else if (Renderer_GetBackend(R) == GW_RENDERER_SOFTWARE) {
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
    IRenderBuffer* vb_behind = Renderer_CreateBuffer(R, behind, sizeof(behind), GW_BUFFER_VERTEX);
    IRenderPipeline* p_col_depth = pipe(GW_VERTEX_LAYOUT_POS_COLOR, 1, 0, GW_FRONT_FACE_CCW, 0);
    begin(cmd, BLACK);
    Cmd_BindPipeline(cmd, p_col_depth);
    Cmd_BindVertexBuffer(cmd, vb_behind);
    Cmd_PushConstants(cmd, pc.mvp, 64);   // matrix only
    Cmd_Draw(cmd, 3, 0);
    submit(cmd);
    CHECK(px(W / 2, ndc_y(-0.7f)) == 0xFFFFFF && px(W / 2, ndc_y(0.6f)) == 0,
          "[%s] near-plane clipping: %06X %06X", tag, px(W / 2, ndc_y(-0.7f)), px(W / 2, ndc_y(0.6f)));

    // Long command buffer (more than the old fixed 1024 commands)
    begin(cmd, BLACK);
    for (int i = 0; i < 3000; i++) Cmd_BindPipeline(cmd, (i & 1) ? p_tex : p_col);
    Cmd_BindPipeline(cmd, p_col);
    Cmd_BindVertexBuffer(cmd, vb_red);
    Cmd_Draw(cmd, 3, 0);
    submit(cmd);
    CHECK(px(W / 2, ndc_y(-0.25f)) == 0xFF0000, "[%s] 3000+ commands", tag);

    // Resubmitting a command buffer and updating a buffer it references
    float tri_blue[sizeof(tri_red) / sizeof(float)];
    memcpy(tri_blue, tri_red, sizeof(tri_red));
    for (int i = 0; i < 3; i++) { tri_blue[i * 7 + 3] = 0; tri_blue[i * 7 + 5] = 1; }
    begin(cmd, BLACK);
    Cmd_BindPipeline(cmd, p_col);
    Cmd_BindVertexBuffer(cmd, vb_red);
    Cmd_Draw(cmd, 3, 0);
    Cmd_EndRenderPass(cmd);
    Cmd_EndRecording(cmd);
    CHECK(Renderer_UpdateBuffer(R, vb_red, tri_blue, sizeof(tri_blue)), "[%s] UpdateBuffer", tag);
    Renderer_Submit(R, cmd);
    readback();
    CHECK(px(W / 2, ndc_y(-0.25f)) == 0x0000FF, "[%s] resubmit sees updated buffer: %06X", tag, px(W / 2, ndc_y(-0.25f)));

    Renderer_DestroyTexture(R, tex);
    Renderer_DestroyTexture(R, tex_lin);
    Renderer_DestroyTexture(R, tex_split);
    IRenderBuffer* bufs[] = { vb_red, vb_rgb, vb_cw, vb_far, vb_near, vb4, ib, ib_bad, vb_tq, vb_pq, vb_behind };
    for (size_t i = 0; i < sizeof(bufs) / sizeof(bufs[0]); i++) Renderer_DestroyBuffer(R, bufs[i]);
    IRenderPipeline* pipes[] = { p_col, p_cull_ccw, p_cull_cw, p_depth, p_tex, p_persp, p_affine, p_col_depth };
    for (size_t i = 0; i < sizeof(pipes) / sizeof(pipes[0]); i++) Renderer_DestroyPipeline(R, pipes[i]);
    Renderer_DestroyCommandBuffer(R, cmd);
}

static void run_suite(IRenderer* r, const char* name, int exact_edges) {
    R = r;
    tag = name;
    Renderer_GetSize(r, &W, &H);
    pix = (uint32_t*)malloc((size_t)W * H * sizeof(uint32_t));
    test_2d(exact_edges);
    test_explicit();
    free(pix);
    pix = NULL;
}

// ---------------------------------------------------------------------------

int main(void) {
    // Software, offscreen
    CHECK(GW_CreateOffscreenRenderer(GW_RENDERER_OPENGL1, 64, 64) == NULL, "offscreen OpenGL refused");
    CHECK(GW_CreateRenderer(NULL, GW_RENDERER_SOFTWARE) == NULL, "NULL window refused");
    IRenderer* off = GW_CreateOffscreenRenderer(GW_RENDERER_SOFTWARE, 64, 64);
    CHECK(off != NULL, "offscreen renderer");
    if (off) {
        CHECK(strcmp(Renderer_GetBackendName(off), "software") == 0, "backend name");
        run_suite(off, "sw 64x64", 1);
        CHECK(Renderer_Resize(off, 160, 120), "resize offscreen");
        int w, h;
        Renderer_GetSize(off, &w, &h);
        CHECK(w == 160 && h == 120, "size after resize %dx%d", w, h);
        run_suite(off, "sw 160x120", 1);
        GW_DestroyRenderer(off);
    }

    // Software, window target (never shown), mixed with LibGW drawing
    GW_Window* win = GW_CreateWindow("gw_renderer_test", 160, 120);
    if (!win) {
        printf("no window (no display?): window checks skipped\n");
    } else {
        IRenderer* sw = GW_CreateRenderer(win, GW_RENDERER_SOFTWARE);
        CHECK(sw != NULL, "window renderer");
        int bw, bh, rw, rh;
        GW_GetBackbuffer(win, &bw, &bh);
        Renderer_GetSize(sw, &rw, &rh);
        CHECK(bw == rw && bh == rh, "renderer size = backbuffer size (%dx%d, %dx%d)", rw, rh, bw, bh);
        GW_FillRect(win, 0, 0, bw, bh, 0xFF404040u);
        Renderer_BeginFrame(sw);   // no clear: LibGW's pixels stay
        Renderer_FillRect(sw, 10, 10, 10, 10, RED);
        Renderer_Flush(sw);
        uint32_t* bb = GW_GetBackbuffer(win, &bw, &bh);
        CHECK((bb[15 * bw + 15] & 0xFFFFFF) == 0xFF0000 && (bb[50 * bw + 50] & 0xFFFFFF) == 0x404040, "renderer over LibGW drawing");

        GW_Font* font = GW_LoadFont(test_font(), 20.0f);
        if (!font) {
            printf("font %s not found: text checks skipped (set GW_TEST_FONT)\n", test_font());
        } else {
            // Renderer_DrawText must match GW_DrawTextUTF8 pixel for pixel.
            const char* text = "Hg \xc3\xa9\xe2\x82\xac";
            GW_Clear(win, 0xFF000000u);
            GW_DrawTextUTF8(win, font, 4, 4, text, 0xFFFFFFFFu);
            uint32_t* ref = (uint32_t*)malloc((size_t)bw * bh * sizeof(uint32_t));
            memcpy(ref, bb, (size_t)bw * bh * sizeof(uint32_t));
            Renderer_BeginFrame(sw);
            Renderer_Clear(sw, BLACK);
            Renderer_DrawText(sw, font, text, 4, 4, WHITE);
            Renderer_Flush(sw);
            int diff = 0, lit = 0;
            for (int i = 0; i < bw * bh; i++) {
                if ((ref[i] & 0xFFFFFF) != (bb[i] & 0xFFFFFF)) diff++;
                if (bb[i] & 0xFFFFFF) lit++;
            }
            CHECK(diff == 0 && lit > 20, "DrawText = GW_DrawTextUTF8 (%d differing, %d lit)", diff, lit);
            int tw = 0, th = 0;
            IRenderTexture* tt = Renderer_CreateTextTexture(sw, font, "abc", &tw, &th);
            int mw = 0, mh = 0;
            GW_MeasureTextUTF8(font, "abc", &mw, &mh);
            CHECK(tt && tw >= mw && th >= mh, "text texture %dx%d for %dx%d", tw, th, mw, mh);
            Renderer_DestroyTexture(sw, tt);
            free(ref);
            GW_FreeFont(font);
        }
        run_suite(sw, "sw window", 1);
        GW_DestroyRenderer(sw);

        // OpenGL 1 (Win32 + NATIVEGUI_RENDERER_GL1)
        IRenderer* gl = GW_CreateRenderer(win, GW_RENDERER_OPENGL1);
        if (!gl) {
            printf("OpenGL 1 backend not available: skipped\n");
        } else {
            printf("OpenGL 1 backend: running\n");
            CHECK(strcmp(Renderer_GetBackendName(gl), "opengl1") == 0, "gl backend name");
            Renderer_SetVSync(gl, 0);
            run_suite(gl, "gl1 window", 0);
            GW_DestroyRenderer(gl);
        }
        CHECK(!GW_IsWindowVisible(win), "never shown");
        GW_DestroyWindow(win);
    }

    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
