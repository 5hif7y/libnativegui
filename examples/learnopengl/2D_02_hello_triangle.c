// 2D_02 Hello Triangle: the same orange triangle drawn two ways (Space
// switches between them).
//
//  - Explicit API, the book's route: the vertices go once into a vertex
//    buffer (VBO), a pipeline fixes the vertex layout and state (the role of
//    the VAO + shader program), and every frame a command buffer records
//    "clear, bind, draw 3 vertices" and is submitted.
//  - 2D layer: nui_rhi2d_fill_polygon with three points in window pixels; the
//    layer tessellates and records the same kind of commands for us.
//
// Esc or closing the window quits.

#include "logl_common.h"

int main(int argc, char* argv[]) {
    LoglOptions opt = logl_parse_args(argc, argv);
    NuiWindow* window = nui_wsi_create_window("LearnOpenGL-style 2D_02 - Hello Triangle (explicit API, Space: 2D layer)", 800, 600);
    if (!window) return 1;
    NuiRhiDevice* renderer = logl_create_renderer(window, &opt);
    if (!renderer) {
        nui_wsi_destroy_window(window);
        return 1;
    }
    nui_wsi_show_window(window, 1);

    // Normalized device coordinates, x y z + r g b a (orange).
    const float vertices[] = {
        -0.5f, -0.5f, 0.0f,   1.0f, 0.5f, 0.2f, 1.0f,
         0.5f, -0.5f, 0.0f,   1.0f, 0.5f, 0.2f, 1.0f,
         0.0f,  0.5f, 0.0f,   1.0f, 0.5f, 0.2f, 1.0f,
    };
    NuiRhiBuffer* vbo = nui_rhi_create_buffer(renderer, vertices, sizeof(vertices), NUI_RHI_BUFFER_VERTEX);
    NuiRhiPipelineDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.layout = NUI_RHI_VERTEX_LAYOUT_POS_COLOR;
    NuiRhiPipeline* pipeline = nui_rhi_create_pipeline(renderer, &desc);
    NuiRhiCmdBuffer* cmd = nui_rhi_create_cmd_buffer(renderer);

    NuiRhiColor bg = { 51, 76, 76, 255 };
    NuiRhiColor orange = { 255, 128, 51, 255 };
    int use_2d = 0;

    NuiEvent ev;
    while (nui_evt_wait(&ev)) {
        if (ev.type == NUI_EVT_TYPE_QUIT) break;
        if (ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == NUI_EVT_KEY_ESCAPE) break;
        if (ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == ' ') {
            use_2d = !use_2d;
            nui_wsi_set_window_title(window, use_2d ? "LearnOpenGL-style 2D_02 - Hello Triangle (2D layer, Space: explicit API)"
                                             : "LearnOpenGL-style 2D_02 - Hello Triangle (explicit API, Space: 2D layer)");
        } else if (ev.type != NUI_EVT_TYPE_WINDOW_EXPOSE && ev.type != NUI_EVT_TYPE_WINDOW_RESIZE) {
            continue;
        }

        if (use_2d) {
            int w, h;
            nui_rhi_get_size(renderer, &w, &h);
            // The same triangle in window pixels (NDC +-0.5 = a quarter of the size).
            NuiRhiVec2 tri[3] = {
                { w * 0.25f, h * 0.75f },
                { w * 0.75f, h * 0.75f },
                { w * 0.50f, h * 0.25f },
            };
            nui_rhi2d_begin_frame(renderer);
            nui_rhi2d_clear(renderer, bg);
            nui_rhi2d_fill_polygon(renderer, tri, 3, orange);
            nui_rhi2d_end_frame(renderer);
        } else {
            nui_rhi_cmd_begin_recording(cmd);
            nui_rhi_cmd_begin_render_pass(cmd, NUI_RHI_CLEAR_COLOR, bg);
            nui_rhi_cmd_bind_pipeline(cmd, pipeline);
            nui_rhi_cmd_bind_vertex_buffer(cmd, vbo);
            nui_rhi_cmd_draw(cmd, 3, 0);   // glDrawArrays(GL_TRIANGLES, 0, 3)
            nui_rhi_cmd_end_render_pass(cmd);
            nui_rhi_cmd_end_recording(cmd);
            nui_rhi_submit(renderer, cmd);
            nui_rhi_present(renderer);
        }
    }

    nui_rhi_destroy_cmd_buffer(renderer, cmd);
    nui_rhi_destroy_pipeline(renderer, pipeline);
    nui_rhi_destroy_buffer(renderer, vbo);
    nui_rhi_destroy_device(renderer);
    nui_wsi_destroy_window(window);
    return 0;
}
