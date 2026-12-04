// 2D_02 Hello Triangle: the same orange triangle drawn two ways (Space
// switches between them).
//
//  - Explicit API, the book's route: the vertices go once into a vertex
//    buffer (VBO), a pipeline fixes the vertex layout and state (the role of
//    the VAO + shader program), and every frame a command buffer records
//    "clear, bind, draw 3 vertices" and is submitted.
//  - 2D layer: Renderer_FillPolygon with three points in window pixels; the
//    layer tessellates and records the same kind of commands for us.
//
// Esc or closing the window quits.

#include "logl_common.h"

int main(int argc, char* argv[]) {
    LoglOptions opt = logl_parse_args(argc, argv);
    GW_Window* window = GW_CreateWindow("LearnOpenGL-style 2D_02 - Hello Triangle (explicit API, Space: 2D layer)", 800, 600);
    if (!window) return 1;
    IRenderer* renderer = logl_create_renderer(window, &opt);
    if (!renderer) {
        GW_DestroyWindow(window);
        return 1;
    }
    GW_ShowWindow(window, 1);

    // Normalized device coordinates, x y z + r g b a (orange).
    const float vertices[] = {
        -0.5f, -0.5f, 0.0f,   1.0f, 0.5f, 0.2f, 1.0f,
         0.5f, -0.5f, 0.0f,   1.0f, 0.5f, 0.2f, 1.0f,
         0.0f,  0.5f, 0.0f,   1.0f, 0.5f, 0.2f, 1.0f,
    };
    IRenderBuffer* vbo = Renderer_CreateBuffer(renderer, vertices, sizeof(vertices), GW_BUFFER_VERTEX);
    IRenderPipelineDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.layout = GW_VERTEX_LAYOUT_POS_COLOR;
    IRenderPipeline* pipeline = Renderer_CreatePipeline(renderer, &desc);
    IRenderCommandBuffer* cmd = Renderer_CreateCommandBuffer(renderer);

    RColor bg = { 51, 76, 76, 255 };
    RColor orange = { 255, 128, 51, 255 };
    int use_2d = 0;

    GW_Event ev;
    while (GW_WaitEvent(&ev)) {
        if (ev.type == GW_EVENT_QUIT) break;
        if (ev.type == GW_EVENT_KEY_DOWN && ev.key.keycode == GW_KEY_ESCAPE) break;
        if (ev.type == GW_EVENT_KEY_DOWN && ev.key.keycode == ' ') {
            use_2d = !use_2d;
            GW_SetWindowTitle(window, use_2d ? "LearnOpenGL-style 2D_02 - Hello Triangle (2D layer, Space: explicit API)"
                                             : "LearnOpenGL-style 2D_02 - Hello Triangle (explicit API, Space: 2D layer)");
        } else if (ev.type != GW_EVENT_WINDOW_EXPOSE && ev.type != GW_EVENT_WINDOW_RESIZE) {
            continue;
        }

        if (use_2d) {
            int w, h;
            Renderer_GetSize(renderer, &w, &h);
            // The same triangle in window pixels (NDC +-0.5 = a quarter of the size).
            RVec2 tri[3] = {
                { w * 0.25f, h * 0.75f },
                { w * 0.75f, h * 0.75f },
                { w * 0.50f, h * 0.25f },
            };
            Renderer_BeginFrame(renderer);
            Renderer_Clear(renderer, bg);
            Renderer_FillPolygon(renderer, tri, 3, orange);
            Renderer_EndFrame(renderer);
        } else {
            Cmd_BeginRecording(cmd);
            Cmd_BeginRenderPass(cmd, GW_CLEAR_COLOR, bg);
            Cmd_BindPipeline(cmd, pipeline);
            Cmd_BindVertexBuffer(cmd, vbo);
            Cmd_Draw(cmd, 3, 0);   // glDrawArrays(GL_TRIANGLES, 0, 3)
            Cmd_EndRenderPass(cmd);
            Cmd_EndRecording(cmd);
            Renderer_Submit(renderer, cmd);
            Renderer_Present(renderer);
        }
    }

    Renderer_DestroyCommandBuffer(renderer, cmd);
    Renderer_DestroyPipeline(renderer, pipeline);
    Renderer_DestroyBuffer(renderer, vbo);
    GW_DestroyRenderer(renderer);
    GW_DestroyWindow(window);
    return 0;
}
