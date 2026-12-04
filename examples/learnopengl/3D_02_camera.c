// 3D_02 Camera: a free-moving camera over a field of cubes.
//
// The view matrix comes from a look-at built from the camera position, its
// front vector (yaw/pitch) and the world up vector. One vertex buffer holds
// the cube; each cube is one push-constants + draw pair in the same command
// buffer (a single Submit per frame).
//
// Keys: W/A/S/D move (held), drag with the left button to look around, the
// wheel zooms (field of view), Esc quits. Command line: see logl_common.h.

#include <math.h>
#include "logl_common.h"
#include "logl_math.h"

#define NUM_CUBES 12

typedef struct {
    int running;
    int fwd, back, left, right;   // keys held
    int dragging, last_x, last_y;
    float yaw, pitch, fov;
    vec3 pos, front, up;
} Camera;

static void update_front(Camera* c) {
    vec3 f;
    f[0] = cosf(glm_rad(c->yaw)) * cosf(glm_rad(c->pitch));
    f[1] = sinf(glm_rad(c->pitch));
    f[2] = sinf(glm_rad(c->yaw)) * cosf(glm_rad(c->pitch));
    glm_vec3_normalize_to(f, c->front);
}

static void handle(Camera* c, const NuiEvent* ev) {
    switch (ev->type) {
        case NUI_EVT_TYPE_QUIT:
            c->running = 0;
            break;
        case NUI_EVT_TYPE_KEY_DOWN:
        case NUI_EVT_TYPE_KEY_UP: {
            int down = ev->type == NUI_EVT_TYPE_KEY_DOWN;
            int k = ev->key.keycode;
            if (down && k == NUI_EVT_KEY_ESCAPE) c->running = 0;
            if (k == 'W' || k == NUI_EVT_KEY_UP) c->fwd = down;
            if (k == 'S' || k == NUI_EVT_KEY_DOWN) c->back = down;
            if (k == 'A' || k == NUI_EVT_KEY_LEFT) c->left = down;
            if (k == 'D' || k == NUI_EVT_KEY_RIGHT) c->right = down;
            break;
        }
        case NUI_EVT_TYPE_FOCUS_LOST:
            c->fwd = c->back = c->left = c->right = 0;
            c->dragging = 0;
            break;
        case NUI_EVT_TYPE_MOUSE_BUTTON_DOWN:
            if (ev->mouse_button.button == 1) {
                c->dragging = 1;
                c->last_x = ev->mouse_button.x;
                c->last_y = ev->mouse_button.y;
            }
            break;
        case NUI_EVT_TYPE_MOUSE_BUTTON_UP:
            if (ev->mouse_button.button == 1) c->dragging = 0;
            break;
        case NUI_EVT_TYPE_MOUSE_MOTION:
            if (c->dragging) {
                float sens = 0.15f;
                c->yaw += (ev->mouse_motion.x - c->last_x) * sens;
                c->pitch -= (ev->mouse_motion.y - c->last_y) * sens;   // screen y grows downwards
                if (c->pitch > 89.0f) c->pitch = 89.0f;
                if (c->pitch < -89.0f) c->pitch = -89.0f;
                c->last_x = ev->mouse_motion.x;
                c->last_y = ev->mouse_motion.y;
                update_front(c);
            }
            break;
        case NUI_EVT_TYPE_MOUSE_WHEEL:
            c->fov -= ev->wheel.delta / 120.0f * 2.0f;
            if (c->fov < 10.0f) c->fov = 10.0f;
            if (c->fov > 75.0f) c->fov = 75.0f;
            break;
        default:
            break;
    }
}

static void move(Camera* c, float dt) {
    float speed = 2.5f * dt;   // units per second
    vec3 step, right;
    glm_vec3_cross(c->front, c->up, right);
    glm_vec3_normalize(right);
    if (c->fwd) { glm_vec3_scale(c->front, speed, step); glm_vec3_add(c->pos, step, c->pos); }
    if (c->back) { glm_vec3_scale(c->front, speed, step); glm_vec3_sub(c->pos, step, c->pos); }
    if (c->right) { glm_vec3_scale(right, speed, step); glm_vec3_add(c->pos, step, c->pos); }
    if (c->left) { glm_vec3_scale(right, speed, step); glm_vec3_sub(c->pos, step, c->pos); }
}

int main(int argc, char* argv[]) {
    LoglOptions opt = logl_parse_args(argc, argv);
    NuiWindow* window = nui_wsi_create_window("LearnOpenGL-style 3D_02 - Camera", 800, 600);
    if (!window) return 1;
    NuiRhiDevice* renderer = logl_create_renderer(window, &opt);
    if (!renderer) {
        nui_wsi_destroy_window(window);
        return 1;
    }
    nui_evt_set_wheel_mode(window, NUI_EVT_WHEEL_EVENTS);
    nui_wsi_show_window(window, 1);
    NuiFont* font = logl_load_font(16.0f);

    float cube[LOGL_CUBE_VERTICES * 7];
    logl_make_cube(cube, 0, 1);
    NuiRhiBuffer* vbo = nui_rhi_create_buffer(renderer, cube, sizeof(cube), NUI_RHI_BUFFER_VERTEX);
    NuiRhiPipelineDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.layout = NUI_RHI_VERTEX_LAYOUT_POS_COLOR;
    desc.depth_test = 1;
    desc.cull_back_faces = 1;
    desc.front_face = NUI_RHI_FRONT_FACE_CCW;
    NuiRhiPipeline* pipeline = nui_rhi_create_pipeline(renderer, &desc);
    NuiRhiCmdBuffer* cmd = nui_rhi_create_cmd_buffer(renderer);

    // Cubes on a rising spiral in front of the camera (generated).
    vec3 positions[NUM_CUBES];
    for (int i = 0; i < NUM_CUBES; i++) {
        float t = i * 0.85f;
        positions[i][0] = (1.0f + 0.35f * i) * cosf(t);
        positions[i][1] = -1.5f + 0.3f * i;
        positions[i][2] = -1.0f - 1.1f * i + (1.0f + 0.35f * i) * sinf(t) * 0.5f;
    }

    Camera cam;
    memset(&cam, 0, sizeof(cam));
    cam.running = 1;
    cam.yaw = -90.0f;   // looking down -z
    cam.fov = 45.0f;
    cam.pos[2] = 4.0f;
    cam.up[1] = 1.0f;
    update_front(&cam);

    NuiRhiColor bg = { 51, 76, 76, 255 };
    float elapsed = 0.0f;
    LoglClock clock;
    logl_clock_init(&clock, opt.max_fps);

    while (cam.running) {
        NuiEvent ev;
        while (cam.running && nui_evt_poll(&ev)) handle(&cam, &ev);
        if (!cam.running) break;

        int w, h;
        nui_rhi_get_size(renderer, &w, &h);
        float dt = logl_clock_tick(&clock);
        elapsed += dt;
        move(&cam, dt);

        mat4 view, projection, pv;
        vec3 center;
        glm_vec3_add(cam.pos, cam.front, center);
        glm_lookat(cam.pos, center, cam.up, view);
        glm_perspective(glm_rad(cam.fov), (float)w / (float)(h > 0 ? h : 1), 0.1f, 100.0f, projection);
        glm_mat4_mul(projection, view, pv);

        nui_rhi_cmd_begin_recording(cmd);
        nui_rhi_cmd_begin_render_pass(cmd, NUI_RHI_CLEAR_COLOR | NUI_RHI_CLEAR_DEPTH, bg);
        nui_rhi_cmd_bind_pipeline(cmd, pipeline);
        nui_rhi_cmd_bind_vertex_buffer(cmd, vbo);
        for (int i = 0; i < NUM_CUBES; i++) {
            mat4 model, mvp;
            glm_mat4_identity(model);
            glm_translate(model, positions[i]);
            glm_rotate(model, glm_rad(25.0f * i) + elapsed * 0.3f * (i % 3), (vec3){ 0.4f, 1.0f, 0.2f });
            glm_mat4_mul(pv, model, mvp);
            nui_rhi_cmd_push_constants(cmd, mvp, sizeof(mat4));
            nui_rhi_cmd_draw(cmd, LOGL_CUBE_VERTICES, 0);
        }
        nui_rhi_cmd_end_render_pass(cmd);
        nui_rhi_cmd_end_recording(cmd);
        nui_rhi_submit(renderer, cmd);

        char info[160];
        snprintf(info, sizeof(info), "%s  %d fps  pos %.1f %.1f %.1f  fov %.0f  (WASD, drag to look, wheel)",
                 nui_rhi_get_backend_name(renderer), clock.fps, cam.pos[0], cam.pos[1], cam.pos[2], cam.fov);
        logl_overlay(renderer, font, info);
        nui_rhi_present(renderer);

        if (logl_clock_wait(&clock, &ev)) handle(&cam, &ev);
    }

    nui_rhi_destroy_cmd_buffer(renderer, cmd);
    nui_rhi_destroy_pipeline(renderer, pipeline);
    nui_rhi_destroy_buffer(renderer, vbo);
    if (font) nui_gfx_free_font(font);
    nui_rhi_destroy_device(renderer);
    nui_wsi_destroy_window(window);
    return 0;
}
