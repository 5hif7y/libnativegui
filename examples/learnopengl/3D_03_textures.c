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

static void handle(State* s, const NuiEvent* ev) {
    if (ev->type == NUI_EVT_TYPE_QUIT) s->running = 0;
    if (ev->type == NUI_EVT_TYPE_KEY_DOWN) {
        if (ev->key.keycode == NUI_EVT_KEY_ESCAPE) s->running = 0;
        if (ev->key.keycode == 'P') s->affine = !s->affine;
        if (ev->key.keycode == 'L') s->linear = !s->linear;
    }
}

int main(int argc, char* argv[]) {
    LoglOptions opt = logl_parse_args(argc, argv);
    NuiWindow* window = nui_wsi_create_window(LOGL_AFFINE ? "LearnOpenGL-style 3D_03 - Textures (low poly)"
                                                    : "LearnOpenGL-style 3D_03 - Textures (true Z)", 800, 600);
    if (!window) return 1;
    NuiRhiDevice* renderer = logl_create_renderer(window, &opt);
    if (!renderer) {
        nui_wsi_destroy_window(window);
        return 1;
    }
    nui_wsi_show_window(window, 1);
    NuiFont* font = logl_load_font(16.0f);

    float cube[LOGL_CUBE_VERTICES * 5];
    logl_make_cube(cube, 1, 0);
    NuiRhiBuffer* vbo = nui_rhi_create_buffer(renderer, cube, sizeof(cube), NUI_RHI_BUFFER_VERTEX);

    unsigned char* pixels = logl_make_texture(TEX_SIZE);
    NuiRhiTexture* textures[2] = {
        nui_rhi_create_texture(renderer, pixels, TEX_SIZE, TEX_SIZE, 3, NUI_RHI_TEXTURE_NEAREST),
        nui_rhi_create_texture(renderer, pixels, TEX_SIZE, TEX_SIZE, 3, NUI_RHI_TEXTURE_LINEAR),
    };
    free(pixels);   // the device keeps its own copy

    NuiRhiPipeline* pipelines[2]; // [affine]
    for (int a = 0; a < 2; a++) {
        NuiRhiPipelineDesc desc;
        memset(&desc, 0, sizeof(desc));
        desc.layout = NUI_RHI_VERTEX_LAYOUT_POS_UV;
        desc.depth_test = 1;
        desc.cull_back_faces = 1;
        desc.front_face = NUI_RHI_FRONT_FACE_CCW;
        desc.affine = a;
        pipelines[a] = nui_rhi_create_pipeline(renderer, &desc);
    }
    NuiRhiCmdBuffer* cmd = nui_rhi_create_cmd_buffer(renderer);

    State s = { 1, LOGL_AFFINE, 0 };
    float angle = 0.0f;
    NuiRhiColor bg = { 51, 76, 76, 255 };
    LoglClock clock;
    logl_clock_init(&clock, opt.max_fps);

    while (s.running) {
        NuiEvent ev;
        while (s.running && nui_evt_poll(&ev)) handle(&s, &ev);
        if (!s.running) break;

        int w, h;
        nui_rhi_get_size(renderer, &w, &h);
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

        nui_rhi_cmd_begin_recording(cmd);
        nui_rhi_cmd_begin_render_pass(cmd, NUI_RHI_CLEAR_COLOR | NUI_RHI_CLEAR_DEPTH, bg);
        nui_rhi_cmd_bind_pipeline(cmd, pipelines[s.affine]);
        nui_rhi_cmd_bind_vertex_buffer(cmd, vbo);
        nui_rhi_cmd_bind_texture(cmd, textures[s.linear], 0);
        nui_rhi_cmd_push_constants(cmd, mvp, sizeof(mat4));
        nui_rhi_cmd_draw(cmd, LOGL_CUBE_VERTICES, 0);
        nui_rhi_cmd_end_render_pass(cmd);
        nui_rhi_cmd_end_recording(cmd);
        nui_rhi_submit(renderer, cmd);

        char info[160];
        snprintf(info, sizeof(info), "%s  %d fps  %s (P)  %s (L)", nui_rhi_get_backend_name(renderer), clock.fps,
                 s.affine ? (nui_rhi_get_backend(renderer) == NUI_RHI_BACKEND_SOFTWARE ? "affine / low poly" : "affine (ignored by OpenGL)")
                          : "perspective-correct / true Z",
                 s.linear ? "bilinear" : "nearest");
        logl_overlay(renderer, font, info);
        nui_rhi_present(renderer);

        if (logl_clock_wait(&clock, &ev)) handle(&s, &ev);
    }

    nui_rhi_destroy_cmd_buffer(renderer, cmd);
    nui_rhi_destroy_pipeline(renderer, pipelines[0]);
    nui_rhi_destroy_pipeline(renderer, pipelines[1]);
    nui_rhi_destroy_texture(renderer, textures[0]);
    nui_rhi_destroy_texture(renderer, textures[1]);
    nui_rhi_destroy_buffer(renderer, vbo);
    if (font) nui_gfx_free_font(font);
    nui_rhi_destroy_device(renderer);
    nui_wsi_destroy_window(window);
    return 0;
}
