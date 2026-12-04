// 2D_03 Hello Rectangle: a rectangle from 4 vertices and 6 indices (two
// triangles sharing an edge), the element buffer (EBO) chapter.
//
//  - Explicit API: a vertex buffer with the 4 corners, an index buffer with
//    { 0, 1, 3, 1, 2, 3 } and Cmd_DrawIndexed(6).
//  - 2D layer (Space): Renderer_FillRect, which builds the two triangles
//    itself.
//  - W toggles an outline of the two triangles, drawn with the 2D layer on
//    top of the frame (what glPolygonMode(GL_LINE) shows in the book).
//
// Esc or closing the window quits.

#include "logl_common.h"

int main(int argc, char* argv[]) {
    LoglOptions opt = logl_parse_args(argc, argv);
    GW_Window* window = GW_CreateWindow("LearnOpenGL-style 2D_03 - Hello Rectangle (indexed; Space: 2D layer, W: triangles)", 800, 600);
    if (!window) return 1;
    IRenderer* renderer = logl_create_renderer(window, &opt);
    if (!renderer) {
        GW_DestroyWindow(window);
        return 1;
    }
    GW_ShowWindow(window, 1);

    const float vertices[] = {
         0.5f,  0.5f, 0.0f,   1.0f, 0.5f, 0.2f, 1.0f,   // top right
         0.5f, -0.5f, 0.0f,   1.0f, 0.5f, 0.2f, 1.0f,   // bottom right
        -0.5f, -0.5f, 0.0f,   1.0f, 0.5f, 0.2f, 1.0f,   // bottom left
        -0.5f,  0.5f, 0.0f,   1.0f, 0.5f, 0.2f, 1.0f,   // top left
    };
    const uint32_t indices[] = { 0, 1, 3, 1, 2, 3 };
    IRenderBuffer* vbo = Renderer_CreateBuffer(renderer, vertices, sizeof(vertices), GW_BUFFER_VERTEX);
    IRenderBuffer* ebo = Renderer_CreateBuffer(renderer, indices, sizeof(indices), GW_BUFFER_INDEX);
    IRenderPipelineDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.layout = GW_VERTEX_LAYOUT_POS_COLOR;
    IRenderPipeline* pipeline = Renderer_CreatePipeline(renderer, &desc);
    IRenderCommandBuffer* cmd = Renderer_CreateCommandBuffer(renderer);

    RColor bg = { 51, 76, 76, 255 };
    RColor orange = { 255, 128, 51, 255 };
    RColor line = { 255, 255, 255, 255 };
    int use_2d = 0, show_triangles = 0;

    GW_Event ev;
    while (GW_WaitEvent(&ev)) {
        if (ev.type == GW_EVENT_QUIT) break;
        if (ev.type == GW_EVENT_KEY_DOWN && ev.key.keycode == GW_KEY_ESCAPE) break;
        if (ev.type == GW_EVENT_KEY_DOWN && ev.key.keycode == ' ') use_2d = !use_2d;
        else if (ev.type == GW_EVENT_KEY_DOWN && ev.key.keycode == 'W') show_triangles = !show_triangles;
        else if (ev.type != GW_EVENT_WINDOW_EXPOSE && ev.type != GW_EVENT_WINDOW_RESIZE) continue;

        int w, h;
        Renderer_GetSize(renderer, &w, &h);
        // Corners in window pixels (NDC +-0.5).
        float x1 = w * 0.25f, x2 = w * 0.75f, y1 = h * 0.25f, y2 = h * 0.75f;

        if (use_2d) {
            Renderer_BeginFrame(renderer);
            Renderer_Clear(renderer, bg);
            Renderer_FillRect(renderer, x1, y1, x2 - x1, y2 - y1, orange);
            Renderer_Flush(renderer);
        } else {
            Cmd_BeginRecording(cmd);
            Cmd_BeginRenderPass(cmd, GW_CLEAR_COLOR, bg);
            Cmd_BindPipeline(cmd, pipeline);
            Cmd_BindVertexBuffer(cmd, vbo);
            Cmd_BindIndexBuffer(cmd, ebo);
            Cmd_DrawIndexed(cmd, 6, 0);   // glDrawElements(GL_TRIANGLES, 6, ...)
            Cmd_EndRenderPass(cmd);
            Cmd_EndRecording(cmd);
            Renderer_Submit(renderer, cmd);
        }
        if (show_triangles) {
            // Triangle 0-1-3 and 1-2-3: the diagonal 1-3 is shared.
            RVec2 t0[4] = { { x2, y1 }, { x2, y2 }, { x1, y1 }, { x2, y1 } };
            RVec2 t1[4] = { { x2, y2 }, { x1, y2 }, { x1, y1 }, { x2, y2 } };
            Renderer_BeginFrame(renderer);
            Renderer_DrawPolyline(renderer, t0, 4, line, 2.0f);
            Renderer_DrawPolyline(renderer, t1, 4, line, 2.0f);
            Renderer_Flush(renderer);
        }
        Renderer_Present(renderer);
    }

    Renderer_DestroyCommandBuffer(renderer, cmd);
    Renderer_DestroyPipeline(renderer, pipeline);
    Renderer_DestroyBuffer(renderer, ebo);
    Renderer_DestroyBuffer(renderer, vbo);
    GW_DestroyRenderer(renderer);
    GW_DestroyWindow(window);
    return 0;
}
