#ifndef NUI_RHI_H
#define NUI_RHI_H

// nui_rhi: render hardware interface, an optional rendering module of
// libnativegui (CMake target nui_rhi; the core library does not depend on
// it). Formerly IRenderer.
//
// One API, two levels:
//
//  1. Explicit API (this header, design doc 12): resources are created up
//     front on a device (NuiRhiDevice: buffers, textures, pipelines),
//     drawing is *recorded* into command buffers (nui_rhi_cmd_*) and
//     executed by nui_rhi_submit; nui_rhi_present shows the frame. Backends
//     are interpreters of the recorded commands.
//
//  2. 2D immediate layer (nui_rhi2d.h: nui_rhi2d_begin_frame ...
//     nui_rhi2d_fill_rect ... nui_rhi2d_end_frame): the canvas-style API of
//     native-excalidraw, written only against this explicit API, so every
//     backend draws 2D with the same code path.
//
// Backends:
//   NUI_RHI_BACKEND_SOFTWARE  CPU rasterizer. Always built, the reference
//                             backend. Renders into a NuiWindow's
//                             backbuffer (Present = nui_wsi_present) or into an
//                             offscreen buffer
//                             (nui_rhi_create_offscreen_device).
//   NUI_RHI_BACKEND_OPENGL1   Fixed-function OpenGL 1.1 (client vertex
//                             arrays, no shaders), built with
//                             -DNATIVEGUI_RENDERER_GL1=ON; otherwise
//                             nui_rhi_create_device returns NULL for it.
//                             Window targets only: WGL on Win32, GLX on X11
//                             (on the window's own visual; libGL.so.1 is
//                             opened at run time, so without it, or without
//                             GLX on the X server, the device is NULL).
//                             nui_rhi_create_offscreen_device returns NULL
//                             for it.
//   NUI_RHI_BACKEND_VULKAN    Vulkan 1.0, built with
//                             -DNATIVEGUI_RENDERER_VULKAN=ON (needs the
//                             Vulkan headers; the loader is opened at run
//                             time, so without a Vulkan driver the device
//                             is simply NULL). Window targets work on Win32
//                             (VK_KHR_win32_surface) and X11
//                             (VK_KHR_xlib_surface); offscreen devices work
//                             anywhere. Renders into its own image and copies
//                             it to the swapchain on Present.
//                             NUI_RHI_VULKAN_VALIDATION=1 enables the Khronos
//                             validation layer if installed.
//
// Conventions shared by all backends:
//   - Clip space is OpenGL's: x, y, z in [-w, w]; NDC y points up. cglm
//     matrices (column-major) can be pushed as they are. Triangles are
//     clipped against the near and far planes (and a guard band).
//   - Window coordinates (scissor, 2D layer, nui_rhi_read_pixels): origin at the top
//     left, y down, pixel (i, j) covers [i, i+1) x [j, j+1); coverage is
//     sampled at pixel centres with a top-left fill rule (no anti-aliasing).
//   - Depth: NDC z mapped to [0, 1], cleared to 1, test LESS + write.
//   - Fixed-function shading: fragment = tint * vertex colour * texture
//     (each factor 1 when absent). Blending, when enabled, is source alpha
//     over destination; the target stays opaque (alpha 255).
//   - Pixels are 0xAARRGGBB, rows top-down, like nui_wsi_get_backbuffer.
//   - Resources must be destroyed before their device.

#include <stddef.h>
#include <stdint.h>
#include "nui.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NuiRhiDevice NuiRhiDevice;
typedef struct NuiRhiBuffer NuiRhiBuffer;
typedef struct NuiRhiTexture NuiRhiTexture;
typedef struct NuiRhiPipeline NuiRhiPipeline;
typedef struct NuiRhiCmdBuffer NuiRhiCmdBuffer;

typedef struct { float x, y; } NuiRhiVec2;
typedef struct { uint8_t r, g, b, a; } NuiRhiColor;

typedef enum {
    NUI_RHI_BACKEND_SOFTWARE = 0,
    NUI_RHI_BACKEND_OPENGL1  = 1,
    NUI_RHI_BACKEND_VULKAN   = 2
} NuiRhiBackend;

// ---------------------------------------------------------------------------
// Device lifetime
// ---------------------------------------------------------------------------

// Device drawing into a window. NULL if the backend is not available
// (not built, or no OpenGL on this system); no silent fallback: try
// another backend yourself.
NuiRhiDevice* nui_rhi_create_device(NuiWindow* win, NuiRhiBackend backend);
// Device drawing into its own pixel buffer (no window):
// NUI_RHI_BACKEND_SOFTWARE and NUI_RHI_BACKEND_VULKAN; NULL for OpenGL 1.
NuiRhiDevice* nui_rhi_create_offscreen_device(NuiRhiBackend backend, int width, int height);
void nui_rhi_destroy_device(NuiRhiDevice* r);

NuiRhiBackend nui_rhi_get_backend(NuiRhiDevice* r);
const char* nui_rhi_get_backend_name(NuiRhiDevice* r);   // "software", "opengl1", "vulkan"
// Current target size. Window targets follow the window (no call needed
// after a resize); nui_rhi_resize only resizes offscreen targets.
void nui_rhi_get_size(NuiRhiDevice* r, int* width, int* height);
int  nui_rhi_resize(NuiRhiDevice* r, int width, int height);
// Hardware backends: wait for vertical blank on Present. Software: no-op
// (pace the loop yourself, e.g. nui_evt_wait_timeout).
void nui_rhi_set_vsync(NuiRhiDevice* r, int on);
// Copies the target (width*height pixels, 0xAARRGGBB, top-down) into dst.
// Call after Submit and before Present (OpenGL's back buffer is undefined
// after a swap). Returns 0 on failure.
int  nui_rhi_read_pixels(NuiRhiDevice* r, uint32_t* dst);
// Shows the frame: nui_wsi_present for software window targets, SwapBuffers for
// OpenGL, a swapchain present for Vulkan, nothing for offscreen targets.
void nui_rhi_present(NuiRhiDevice* r);

// ---------------------------------------------------------------------------
// Explicit API: resources
// ---------------------------------------------------------------------------

typedef enum {
    NUI_RHI_BUFFER_VERTEX = 0,
    NUI_RHI_BUFFER_INDEX  = 1   // uint32_t indices
} NuiRhiBufferType;

// Copies size bytes from data (data may be NULL: zero-filled).
NuiRhiBuffer* nui_rhi_create_buffer(NuiRhiDevice* r, const void* data, size_t size, NuiRhiBufferType type);
// Replaces the whole contents; the buffer grows if needed. Command buffers
// that reference it see the new contents at their next Submit.
int  nui_rhi_update_buffer(NuiRhiDevice* r, NuiRhiBuffer* buf, const void* data, size_t size);
void nui_rhi_destroy_buffer(NuiRhiDevice* r, NuiRhiBuffer* buf);

#define NUI_RHI_TEXTURE_NEAREST 0u
#define NUI_RHI_TEXTURE_LINEAR  1u   // bilinear filtering
#define NUI_RHI_TEXTURE_CLAMP   0u
#define NUI_RHI_TEXTURE_REPEAT  2u   // wrap u, v outside [0, 1]

// pixels: width*height*channels bytes, rows top-down; channels 4 = RGBA,
// 3 = RGB, 1 = alpha (colour white, for masks such as text). v = 0 is the
// first row. flags: NUI_RHI_TEXTURE_*.
NuiRhiTexture* nui_rhi_create_texture(NuiRhiDevice* r, const void* pixels, int width, int height, int channels, unsigned flags);
// From a NuiImage (0xAARRGGBB; current frame of an animated image).
NuiRhiTexture* nui_rhi_create_texture_from_image(NuiRhiDevice* r, const NuiImage* img, unsigned flags);
// A white-on-transparent text mask (alpha = coverage) of one line of UTF-8
// text, rendered with nui_gfx_draw_text_utf8; tint it when drawing. Optional
// width/height receive its size. Cache it for text that does not change.
NuiRhiTexture* nui_rhi_create_text_texture(NuiRhiDevice* r, NuiFont* font, const char* utf8, int* width, int* height);
// Replaces a rectangle of the texture: width*height pixels (0xAARRGGBB, rows
// top-down, `stride` pixels apart; 0 = width) at (x, y). The size does not
// change. Command buffers that use the texture see the new pixels at their
// next Submit. Returns 0 if the rectangle does not fit in the texture.
int nui_rhi_update_texture(NuiRhiDevice* r, NuiRhiTexture* tex, int x, int y, int width, int height,
                           const uint32_t* pixels, int stride);
void nui_rhi_get_texture_size(NuiRhiTexture* tex, int* width, int* height);
void nui_rhi_destroy_texture(NuiRhiDevice* r, NuiRhiTexture* tex);

typedef enum {
    NUI_RHI_VERTEX_LAYOUT_POS          = 0,  // x y z                 (3 floats)
    NUI_RHI_VERTEX_LAYOUT_POS_UV       = 1,  // x y z u v             (5 floats)
    NUI_RHI_VERTEX_LAYOUT_POS_COLOR    = 2,  // x y z r g b a         (7 floats, colour 0..1)
    NUI_RHI_VERTEX_LAYOUT_POS_UV_COLOR = 3   // x y z u v r g b a     (9 floats)
} NuiRhiVertexLayout;

typedef enum {
    NUI_RHI_FRONT_FACE_CCW = 0,   // counter-clockwise in NDC (y up), like OpenGL
    NUI_RHI_FRONT_FACE_CW  = 1
} NuiRhiFrontFace;

// Pipeline state, fixed at creation (zero-initialise, then set fields).
// Topology is always a triangle list.
typedef struct {
    NuiRhiVertexLayout layout;
    int blend;               // source alpha over destination
    int depth_test;          // LESS against the depth buffer, and write
    int cull_back_faces;
    NuiRhiFrontFace front_face;
    // Software backend: interpolate texture coordinates and colours
    // linearly in screen space (affine, the "low poly" look) instead of
    // perspective-correct. OpenGL is always perspective-correct.
    int affine;
    // Reserved for programmable backends. Software and OpenGL 1 implement
    // the fixed-function shading described at the top and ignore them.
    const char* vertex_shader;
    const char* fragment_shader;
} NuiRhiPipelineDesc;

NuiRhiPipeline* nui_rhi_create_pipeline(NuiRhiDevice* r, const NuiRhiPipelineDesc* desc);
void nui_rhi_destroy_pipeline(NuiRhiDevice* r, NuiRhiPipeline* pipeline);

// Push-constant block of the fixed-function pipeline. nui_rhi_cmd_push_constants
// writes `size` bytes at offset 0: 64 bytes set only the matrix, 80 also the
// tint. Each Submit starts with an identity matrix and a white tint.
typedef struct {
    float mvp[16];   // column-major; clip = mvp * (x, y, z, 1)
    float tint[4];   // RGBA, 0..1
} NuiRhiPushConstants;

// ---------------------------------------------------------------------------
// Explicit API: command buffers
// ---------------------------------------------------------------------------

NuiRhiCmdBuffer* nui_rhi_create_cmd_buffer(NuiRhiDevice* r);
void nui_rhi_destroy_cmd_buffer(NuiRhiDevice* r, NuiRhiCmdBuffer* cmd);
// Executes the recorded commands on the target. The command buffer can be
// submitted again, or re-recorded after nui_rhi_cmd_begin_recording.
void nui_rhi_submit(NuiRhiDevice* r, NuiRhiCmdBuffer* cmd);

#define NUI_RHI_CLEAR_COLOR 1u
#define NUI_RHI_CLEAR_DEPTH 2u

void nui_rhi_cmd_begin_recording(NuiRhiCmdBuffer* cmd);   // discards previous commands
void nui_rhi_cmd_end_recording(NuiRhiCmdBuffer* cmd);
// Starts a pass; clear_flags 0 keeps the target's contents. Clears always
// cover the whole target (the scissor is reset at the start of a pass).
void nui_rhi_cmd_begin_render_pass(NuiRhiCmdBuffer* cmd, unsigned clear_flags, NuiRhiColor clear_color);
void nui_rhi_cmd_end_render_pass(NuiRhiCmdBuffer* cmd);
void nui_rhi_cmd_clear(NuiRhiCmdBuffer* cmd, unsigned clear_flags, NuiRhiColor clear_color);
void nui_rhi_cmd_bind_pipeline(NuiRhiCmdBuffer* cmd, NuiRhiPipeline* pipeline);
void nui_rhi_cmd_bind_vertex_buffer(NuiRhiCmdBuffer* cmd, NuiRhiBuffer* buffer);
void nui_rhi_cmd_bind_index_buffer(NuiRhiCmdBuffer* cmd, NuiRhiBuffer* buffer);
// Only slot 0 exists (fixed function); NULL unbinds.
void nui_rhi_cmd_bind_texture(NuiRhiCmdBuffer* cmd, NuiRhiTexture* texture, uint32_t slot);
void nui_rhi_cmd_push_constants(NuiRhiCmdBuffer* cmd, const void* data, size_t size);
// Scissor in window coordinates (top-left origin).
void nui_rhi_cmd_set_scissor(NuiRhiCmdBuffer* cmd, int x, int y, int w, int h);
void nui_rhi_cmd_reset_scissor(NuiRhiCmdBuffer* cmd);
// Draws are skipped when they would read past the bound buffers.
void nui_rhi_cmd_draw(NuiRhiCmdBuffer* cmd, uint32_t vertex_count, uint32_t first_vertex);
void nui_rhi_cmd_draw_indexed(NuiRhiCmdBuffer* cmd, uint32_t index_count, uint32_t first_index);

#ifdef __cplusplus
}
#endif

#endif // NUI_RHI_H
