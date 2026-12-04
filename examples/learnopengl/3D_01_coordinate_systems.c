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

static void handle(State* s, const GW_Event* ev) {
    if (ev->type == GW_EVENT_QUIT) s->running = 0;
    if (ev->type == GW_EVENT_KEY_DOWN) {
        if (ev->key.keycode == GW_KEY_ESCAPE) s->running = 0;
        if (ev->key.keycode == 'Z') s->depth = !s->depth;
        if (ev->key.keycode == 'C') s->cull = !s->cull;
    }
}

int main(int argc, char* argv[]) {
    LoglOptions opt = logl_parse_args(argc, argv);
    GW_Window* window = GW_CreateWindow("LearnOpenGL-style 3D_01 - Coordinate systems", 800, 600);
    if (!window) return 1;
    IRenderer* renderer = logl_create_renderer(window, &opt);
    if (!renderer) {
        GW_DestroyWindow(window);
        return 1;
    }
    GW_ShowWindow(window, 1);
    GW_Font* font = logl_load_font(16.0f);

    // Resources are created once, up front.
    float cube[LOGL_CUBE_VERTICES * 7];
    logl_make_cube(cube, 0, 1);
    IRenderBuffer* vbo = Renderer_CreateBuffer(renderer, cube, sizeof(cube), GW_BUFFER_VERTEX);
    IRenderPipeline* pipelines[2][2]; // [depth test][culling]
    for (int d = 0; d < 2; d++) {
        for (int c = 0; c < 2; c++) {
            IRenderPipelineDesc desc;
            memset(&desc, 0, sizeof(desc));
            desc.layout = GW_VERTEX_LAYOUT_POS_COLOR;
            desc.depth_test = d;
            desc.cull_back_faces = c;
            desc.front_face = GW_FRONT_FACE_CCW;
            pipelines[d][c] = Renderer_CreatePipeline(renderer, &desc);
        }
    }
    IRenderCommandBuffer* cmd = Renderer_CreateCommandBuffer(renderer);

    State s = { 1, 1, 1 };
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
        angle += dt;   // about one radian per second

        mat4 model, view, projection, mvp;
        glm_mat4_identity(model);
        glm_rotate(model, angle, (vec3){ 0.5f, 1.0f, 0.0f });
        glm_mat4_identity(view);
        glm_translate(view, (vec3){ 0.0f, 0.0f, -3.0f });
        glm_perspective(glm_rad(45.0f), (float)w / (float)(h > 0 ? h : 1), 0.1f, 100.0f, projection);
        glm_mat4_mul(projection, view, mvp);
        glm_mat4_mul(mvp, model, mvp);

        Cmd_BeginRecording(cmd);
        Cmd_BeginRenderPass(cmd, GW_CLEAR_COLOR | GW_CLEAR_DEPTH, bg);
        Cmd_BindPipeline(cmd, pipelines[s.depth][s.cull]);
        Cmd_BindVertexBuffer(cmd, vbo);
        Cmd_PushConstants(cmd, mvp, sizeof(mat4));
        Cmd_Draw(cmd, LOGL_CUBE_VERTICES, 0);
        Cmd_EndRenderPass(cmd);
        Cmd_EndRecording(cmd);
        Renderer_Submit(renderer, cmd);

        char info[128];
        snprintf(info, sizeof(info), "%s  %d fps  depth test %s (Z)  culling %s (C)", Renderer_GetBackendName(renderer),
                 clock.fps, s.depth ? "on" : "off", s.cull ? "on" : "off");
        logl_overlay(renderer, font, info);
        Renderer_Present(renderer);

        if (logl_clock_wait(&clock, &ev)) handle(&s, &ev);
    }

    Renderer_DestroyCommandBuffer(renderer, cmd);
    for (int d = 0; d < 2; d++) {
        for (int c = 0; c < 2; c++) Renderer_DestroyPipeline(renderer, pipelines[d][c]);
    }
    Renderer_DestroyBuffer(renderer, vbo);
    if (font) GW_FreeFont(font);
    GW_DestroyRenderer(renderer);
    GW_DestroyWindow(window);
    return 0;
}
