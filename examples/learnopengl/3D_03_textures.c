// 3D_03 Textures: a textured cube, affine ("low poly") or perspective-
// correct ("true Z") texture mapping.
//
// The vertex layout now carries texture coordinates (x y z u v). The
// texture is generated in code (a framed checker with a diagonal stripe);
// no image file is loaded. Two pipelines differ only in `affine`: the
// software backend then interpolates u, v linearly in screen space, which
// bends the stripe along each triangle's diagonal (the PS1 look), or
// divides by w per pixel. OpenGL is always perspective-correct.
//
// Built twice: 3D_03_textures_lowpoly (LOGL_AFFINE=1, starts affine) and
// 3D_03_textures_truez (starts perspective-correct); see
// docs/DIFFERENCES_LowPoly_vs_TrueZ.md.
//
// Keys: P toggles affine / perspective-correct, L toggles nearest /
// bilinear filtering, Esc quits. Command line: see logl_common.h.

#include "logl_common.h"
#include "logl_math.h"

#ifndef LOGL_AFFINE
#define LOGL_AFFINE 0
#endif

#define TEX_SIZE 128

typedef struct {
    int running, affine, linear;
} State;

static void handle(State* s, const GW_Event* ev) {
    if (ev->type == GW_EVENT_QUIT) s->running = 0;
    if (ev->type == GW_EVENT_KEY_DOWN) {
        if (ev->key.keycode == GW_KEY_ESCAPE) s->running = 0;
        if (ev->key.keycode == 'P') s->affine = !s->affine;
        if (ev->key.keycode == 'L') s->linear = !s->linear;
    }
}

int main(int argc, char* argv[]) {
    LoglOptions opt = logl_parse_args(argc, argv);
    GW_Window* window = GW_CreateWindow(LOGL_AFFINE ? "LearnOpenGL-style 3D_03 - Textures (low poly)"
                                                    : "LearnOpenGL-style 3D_03 - Textures (true Z)", 800, 600);
    if (!window) return 1;
    IRenderer* renderer = logl_create_renderer(window, &opt);
    if (!renderer) {
        GW_DestroyWindow(window);
        return 1;
    }
    GW_ShowWindow(window, 1);
    GW_Font* font = logl_load_font(16.0f);

    float cube[LOGL_CUBE_VERTICES * 5];
    logl_make_cube(cube, 1, 0);
    IRenderBuffer* vbo = Renderer_CreateBuffer(renderer, cube, sizeof(cube), GW_BUFFER_VERTEX);

    unsigned char* pixels = logl_make_texture(TEX_SIZE);
    IRenderTexture* textures[2] = {
        Renderer_CreateTexture(renderer, pixels, TEX_SIZE, TEX_SIZE, 3, GW_TEXTURE_NEAREST),
        Renderer_CreateTexture(renderer, pixels, TEX_SIZE, TEX_SIZE, 3, GW_TEXTURE_LINEAR),
    };
    free(pixels);   // the renderer keeps its own copy

    IRenderPipeline* pipelines[2]; // [affine]
    for (int a = 0; a < 2; a++) {
        IRenderPipelineDesc desc;
        memset(&desc, 0, sizeof(desc));
        desc.layout = GW_VERTEX_LAYOUT_POS_UV;
        desc.depth_test = 1;
        desc.cull_back_faces = 1;
        desc.front_face = GW_FRONT_FACE_CCW;
        desc.affine = a;
        pipelines[a] = Renderer_CreatePipeline(renderer, &desc);
    }
    IRenderCommandBuffer* cmd = Renderer_CreateCommandBuffer(renderer);

    State s = { 1, LOGL_AFFINE, 0 };
    float angle = 0.0f;
    RColor bg = { 51, 76, 76, 255 };
    LoglClock clock;
    logl_clock_init(&clock, opt.max_fps);

    while (s.running) {
        GW_Event ev;
        while (s.running && GW_PollEvent(&ev)) handle(&s, &ev);
        if (!s.running) break;

        int w, h;
        Renderer_GetSize(renderer, &w, &h);
        float dt = logl_clock_tick(&clock);
        angle += 0.8f * dt;

        mat4 model, view, projection, mvp;
        glm_mat4_identity(model);
        glm_rotate(model, angle, (vec3){ 0.5f, 1.0f, 0.0f });
        glm_mat4_identity(view);
        glm_translate(view, (vec3){ 0.0f, 0.0f, -2.2f });   // close: strong perspective
        glm_perspective(glm_rad(45.0f), (float)w / (float)(h > 0 ? h : 1), 0.1f, 100.0f, projection);
        glm_mat4_mul(projection, view, mvp);
        glm_mat4_mul(mvp, model, mvp);

        Cmd_BeginRecording(cmd);
        Cmd_BeginRenderPass(cmd, GW_CLEAR_COLOR | GW_CLEAR_DEPTH, bg);
        Cmd_BindPipeline(cmd, pipelines[s.affine]);
        Cmd_BindVertexBuffer(cmd, vbo);
        Cmd_BindTexture(cmd, textures[s.linear], 0);
        Cmd_PushConstants(cmd, mvp, sizeof(mat4));
        Cmd_Draw(cmd, LOGL_CUBE_VERTICES, 0);
        Cmd_EndRenderPass(cmd);
        Cmd_EndRecording(cmd);
        Renderer_Submit(renderer, cmd);

        char info[160];
        snprintf(info, sizeof(info), "%s  %d fps  %s (P)  %s (L)", Renderer_GetBackendName(renderer), clock.fps,
                 s.affine ? (Renderer_GetBackend(renderer) == GW_RENDERER_SOFTWARE ? "affine / low poly" : "affine (ignored by OpenGL)")
                          : "perspective-correct / true Z",
                 s.linear ? "bilinear" : "nearest");
        logl_overlay(renderer, font, info);
        Renderer_Present(renderer);

        if (logl_clock_wait(&clock, &ev)) handle(&s, &ev);
    }

    Renderer_DestroyCommandBuffer(renderer, cmd);
    Renderer_DestroyPipeline(renderer, pipelines[0]);
    Renderer_DestroyPipeline(renderer, pipelines[1]);
    Renderer_DestroyTexture(renderer, textures[0]);
    Renderer_DestroyTexture(renderer, textures[1]);
    Renderer_DestroyBuffer(renderer, vbo);
    if (font) GW_FreeFont(font);
    GW_DestroyRenderer(renderer);
    GW_DestroyWindow(window);
    return 0;
}
