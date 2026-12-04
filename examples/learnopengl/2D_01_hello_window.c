// 2D_01 Hello Window: open a window, create a renderer, clear every frame.
//
// LearnOpenGL's first chapter initialises GLFW + GLAD and clears with
// glClearColor/glClear. Here: GW_CreateWindow + GW_CreateRenderer, and the
// IRenderer 2D layer's Renderer_Clear. The loop is event driven: it redraws
// when the window is exposed or resized (the renderer follows the window
// size on its own). Esc or closing the window quits.

#include "logl_common.h"

int main(int argc, char* argv[]) {
    LoglOptions opt = logl_parse_args(argc, argv);
    GW_Window* window = GW_CreateWindow("LearnOpenGL-style 2D_01 - Hello Window", 800, 600);
    if (!window) {
        printf("Failed to create the window\n");
        return 1;
    }
    IRenderer* renderer = logl_create_renderer(window, &opt);
    if (!renderer) {
        printf("Failed to create the renderer\n");
        GW_DestroyWindow(window);
        return 1;
    }
    GW_ShowWindow(window, 1);

    RColor clear_color = { 51, 76, 76, 255 }; // (0.2, 0.3, 0.3)
    GW_Event ev;
    while (GW_WaitEvent(&ev)) {
        if (ev.type == GW_EVENT_QUIT) break;
        if (ev.type == GW_EVENT_KEY_DOWN && ev.key.keycode == GW_KEY_ESCAPE) break;
        if (ev.type != GW_EVENT_WINDOW_EXPOSE && ev.type != GW_EVENT_WINDOW_RESIZE) continue;

        Renderer_BeginFrame(renderer);
        Renderer_Clear(renderer, clear_color);
        Renderer_EndFrame(renderer);   // submit + present (glfwSwapBuffers)
    }

    GW_DestroyRenderer(renderer);
    GW_DestroyWindow(window);
    return 0;
}
