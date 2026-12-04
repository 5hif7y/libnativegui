// 3D_01 Coordinate systems: model, view and projection matrices.
//
// A cube (36 generated vertices, one colour per face) spins in front of the
// camera. Every frame: model = rotation over time, view = move the world 3
// units away, projection = 45 degree perspective; their product
// P * V * M goes to the pipeline as push constants and the cube is drawn
// with the depth test on.
//
// Keys: Z toggles the depth test, C toggles back-face culling (turn both
// off to see why the depth buffer is needed), Esc quits. Command line: see
// logl_common.h (-opengl1, -fps N, -vsync 0|1).

#include "logl_common.h"
#include "logl_math.h"

typedef struct {
    int running, depth, cull;
} State;

static void handle(State* s, const NuiEvent* ev) {
    if (ev->type == NUI_EVT_TYPE_QUIT) s->running = 0;
    if (ev->type == NUI_EVT_TYPE_KEY_DOWN) {
        if (ev->key.keycode == NUI_EVT_KEY_ESCAPE) s->running = 0;
        if (ev->key.keycode == 'Z') s->depth = !s->depth;
        if (ev->key.keycode == 'C') s->cull = !s->cull;
    }
}

int main(int argc, char* argv[]) {
    LoglOptions opt = logl_parse_args(argc, argv);
    NuiWindow* window = nui_wsi_create_window("LearnOpenGL-style 3D_01 - Coordinate systems", 800, 600);
    if (!window) return 1;
    NuiRhiDevice* renderer = logl_create_renderer(window, &opt);
    if (!renderer) {
        nui_wsi_destroy_window(window);
        return 1;
    }
    nui_wsi_show_window(window, 1);
    NuiFont* font = logl_load_font(16.0f);

    // Resources are created once, up front.
    float cube[LOGL_CUBE_VERTICES * 7];
    logl_make_cube(cube, 0, 1);
    NuiRhiBuffer* vbo = nui_rhi_create_buffer(renderer, cube, sizeof(cube), NUI_RHI_BUFFER_VERTEX);
    NuiRhiPipeline* pipelines[2][2]; // [depth test][culling]
    for (int d = 0; d < 2; d++) {
        for (int c = 0; c < 2; c++) {
            NuiRhiPipelineDesc desc;
            memset(&desc, 0, sizeof(desc));
            desc.layout = NUI_RHI_VERTEX_LAYOUT_POS_COLOR;
            desc.depth_test = d;
            desc.cull_back_faces = c;
            desc.front_face = NUI_RHI_FRONT_FACE_CCW;
            pipelines[d][c] = nui_rhi_create_pipeline(renderer, &desc);
        }
    }
    NuiRhiCmdBuffer* cmd = nui_rhi_create_cmd_buffer(renderer);

    State s = { 1, 1, 1 };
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
        angle += dt;   // about one radian per second

        mat4 model, view, projection, mvp;
        glm_mat4_identity(model);
        glm_rotate(model, angle, (vec3){ 0.5f, 1.0f, 0.0f });
        glm_mat4_identity(view);
        glm_translate(view, (vec3){ 0.0f, 0.0f, -3.0f });
        glm_perspective(glm_rad(45.0f), (float)w / (float)(h > 0 ? h : 1), 0.1f, 100.0f, projection);
        glm_mat4_mul(projection, view, mvp);
        glm_mat4_mul(mvp, model, mvp);

        nui_rhi_cmd_begin_recording(cmd);
        nui_rhi_cmd_begin_render_pass(cmd, NUI_RHI_CLEAR_COLOR | NUI_RHI_CLEAR_DEPTH, bg);
        nui_rhi_cmd_bind_pipeline(cmd, pipelines[s.depth][s.cull]);
        nui_rhi_cmd_bind_vertex_buffer(cmd, vbo);
        nui_rhi_cmd_push_constants(cmd, mvp, sizeof(mat4));
        nui_rhi_cmd_draw(cmd, LOGL_CUBE_VERTICES, 0);
        nui_rhi_cmd_end_render_pass(cmd);
        nui_rhi_cmd_end_recording(cmd);
        nui_rhi_submit(renderer, cmd);

        char info[128];
        snprintf(info, sizeof(info), "%s  %d fps  depth test %s (Z)  culling %s (C)", nui_rhi_get_backend_name(renderer),
                 clock.fps, s.depth ? "on" : "off", s.cull ? "on" : "off");
        logl_overlay(renderer, font, info);
        nui_rhi_present(renderer);

        if (logl_clock_wait(&clock, &ev)) handle(&s, &ev);
    }

    nui_rhi_destroy_cmd_buffer(renderer, cmd);
    for (int d = 0; d < 2; d++) {
        for (int c = 0; c < 2; c++) nui_rhi_destroy_pipeline(renderer, pipelines[d][c]);
    }
    nui_rhi_destroy_buffer(renderer, vbo);
    if (font) nui_gfx_free_font(font);
    nui_rhi_destroy_device(renderer);
    nui_wsi_destroy_window(window);
    return 0;
}
