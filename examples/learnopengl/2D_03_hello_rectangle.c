// 2D_03 Hello Rectangle: a rectangle from 4 vertices and 6 indices (two
// triangles sharing an edge), the element buffer (EBO) chapter.
//
//  - Explicit API: a vertex buffer with the 4 corners, an index buffer with
//    { 0, 1, 3, 1, 2, 3 } and nui_rhi_cmd_draw_indexed(6).
//  - 2D layer (Space): nui_rhi2d_fill_rect, which builds the two triangles
//    itself.
//  - W toggles an outline of the two triangles, drawn with the 2D layer on
//    top of the frame (what glPolygonMode(GL_LINE) shows in the book).
//
// Esc or closing the window quits.

#include "logl_common.h"

int main(int argc, char* argv[]) {
    LoglOptions opt = logl_parse_args(argc, argv);
    NuiWindow* window = nui_wsi_create_window("LearnOpenGL-style 2D_03 - Hello Rectangle (indexed; Space: 2D layer, W: triangles)", 800, 600);
    if (!window) return 1;
    NuiRhiDevice* renderer = logl_create_renderer(window, &opt);
    if (!renderer) {
        nui_wsi_destroy_window(window);
        return 1;
    }
    nui_wsi_show_window(window, 1);

    const float vertices[] = {
         0.5f,  0.5f, 0.0f,   1.0f, 0.5f, 0.2f, 1.0f,   // top right
         0.5f, -0.5f, 0.0f,   1.0f, 0.5f, 0.2f, 1.0f,   // bottom right
        -0.5f, -0.5f, 0.0f,   1.0f, 0.5f, 0.2f, 1.0f,   // bottom left
        -0.5f,  0.5f, 0.0f,   1.0f, 0.5f, 0.2f, 1.0f,   // top left
    };
    const uint32_t indices[] = { 0, 1, 3, 1, 2, 3 };
    NuiRhiBuffer* vbo = nui_rhi_create_buffer(renderer, vertices, sizeof(vertices), NUI_RHI_BUFFER_VERTEX);
    NuiRhiBuffer* ebo = nui_rhi_create_buffer(renderer, indices, sizeof(indices), NUI_RHI_BUFFER_INDEX);
    NuiRhiPipelineDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.layout = NUI_RHI_VERTEX_LAYOUT_POS_COLOR;
    NuiRhiPipeline* pipeline = nui_rhi_create_pipeline(renderer, &desc);
    NuiRhiCmdBuffer* cmd = nui_rhi_create_cmd_buffer(renderer);

    NuiRhiColor bg = { 51, 76, 76, 255 };
    NuiRhiColor orange = { 255, 128, 51, 255 };
    NuiRhiColor line = { 255, 255, 255, 255 };
    int use_2d = 0, show_triangles = 0;

    NuiEvent ev;
    while (nui_evt_wait(&ev)) {
        if (ev.type == NUI_EVT_TYPE_QUIT) break;
        if (ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == NUI_EVT_KEY_ESCAPE) break;
        if (ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == ' ') use_2d = !use_2d;
        else if (ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == 'W') show_triangles = !show_triangles;
        else if (ev.type != NUI_EVT_TYPE_WINDOW_EXPOSE && ev.type != NUI_EVT_TYPE_WINDOW_RESIZE) continue;

        int w, h;
        nui_rhi_get_size(renderer, &w, &h);
        // Corners in window pixels (NDC +-0.5).
        float x1 = w * 0.25f, x2 = w * 0.75f, y1 = h * 0.25f, y2 = h * 0.75f;

        if (use_2d) {
            nui_rhi2d_begin_frame(renderer);
            nui_rhi2d_clear(renderer, bg);
            nui_rhi2d_fill_rect(renderer, x1, y1, x2 - x1, y2 - y1, orange);
            nui_rhi2d_flush(renderer);
        } else {
            nui_rhi_cmd_begin_recording(cmd);
            nui_rhi_cmd_begin_render_pass(cmd, NUI_RHI_CLEAR_COLOR, bg);
            nui_rhi_cmd_bind_pipeline(cmd, pipeline);
            nui_rhi_cmd_bind_vertex_buffer(cmd, vbo);
            nui_rhi_cmd_bind_index_buffer(cmd, ebo);
            nui_rhi_cmd_draw_indexed(cmd, 6, 0);   // glDrawElements(GL_TRIANGLES, 6, ...)
            nui_rhi_cmd_end_render_pass(cmd);
            nui_rhi_cmd_end_recording(cmd);
            nui_rhi_submit(renderer, cmd);
        }
        if (show_triangles) {
            // Triangle 0-1-3 and 1-2-3: the diagonal 1-3 is shared.
            NuiRhiVec2 t0[4] = { { x2, y1 }, { x2, y2 }, { x1, y1 }, { x2, y1 } };
            NuiRhiVec2 t1[4] = { { x2, y2 }, { x1, y2 }, { x1, y1 }, { x2, y2 } };
            nui_rhi2d_begin_frame(renderer);
            nui_rhi2d_draw_polyline(renderer, t0, 4, line, 2.0f);
            nui_rhi2d_draw_polyline(renderer, t1, 4, line, 2.0f);
            nui_rhi2d_flush(renderer);
        }
        nui_rhi_present(renderer);
    }

    nui_rhi_destroy_cmd_buffer(renderer, cmd);
    nui_rhi_destroy_pipeline(renderer, pipeline);
    nui_rhi_destroy_buffer(renderer, ebo);
    nui_rhi_destroy_buffer(renderer, vbo);
    nui_rhi_destroy_device(renderer);
    nui_wsi_destroy_window(window);
    return 0;
}
