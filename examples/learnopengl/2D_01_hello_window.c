// 2D_01 Hello Window: open a window, create a device, clear every frame.
//
// LearnOpenGL's first chapter initialises GLFW + GLAD and clears with
// glClearColor/glClear. Here: nui_wsi_create_window + nui_rhi_create_device, and
// the 2D layer's nui_rhi2d_clear. The loop is event driven: it redraws when
// the window is exposed or resized (the device follows the window size on
// its own). Esc or closing the window quits.

#include "logl_common.h"

int main(int argc, char* argv[]) {
    LoglOptions opt = logl_parse_args(argc, argv);
    NuiWindow* window = nui_wsi_create_window("LearnOpenGL-style 2D_01 - Hello Window", 800, 600);
    if (!window) {
        printf("Failed to create the window\n");
        return 1;
    }
    NuiRhiDevice* renderer = logl_create_renderer(window, &opt);
    if (!renderer) {
        printf("Failed to create the device\n");
        nui_wsi_destroy_window(window);
        return 1;
    }
    nui_wsi_show_window(window, 1);

    NuiRhiColor clear_color = { 51, 76, 76, 255 }; // (0.2, 0.3, 0.3)
    NuiEvent ev;
    while (nui_evt_wait(&ev)) {
        if (ev.type == NUI_EVT_TYPE_QUIT) break;
        if (ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == NUI_EVT_KEY_ESCAPE) break;
        if (ev.type != NUI_EVT_TYPE_WINDOW_EXPOSE && ev.type != NUI_EVT_TYPE_WINDOW_RESIZE) continue;

        nui_rhi2d_begin_frame(renderer);
        nui_rhi2d_clear(renderer, clear_color);
        nui_rhi2d_end_frame(renderer);   // submit + present (glfwSwapBuffers)
    }

    nui_rhi_destroy_device(renderer);
    nui_wsi_destroy_window(window);
    return 0;
}
