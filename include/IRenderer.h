#ifndef IRENDERER_H
#define IRENDERER_H

// IRenderer: optional rendering module of libnativegui (CMake target
// nativegui_renderer; the core library does not depend on it).
//
// One API, two levels:
//
//  1. Explicit API (design doc 12): resources are created up front
//     (buffers, textures, pipelines), drawing is *recorded* into command
//     buffers (Cmd_*) and executed by Renderer_Submit; Renderer_Present
//     shows the frame. Backends are interpreters of the recorded commands.
//
//  2. 2D immediate layer (Renderer_BeginFrame ... Renderer_FillRect ...
//     Renderer_EndFrame): the canvas-style API of native-excalidraw. It is
//     a thin layer written only against the explicit API: it tessellates
//     shapes into triangles on the CPU, batches them into one vertex buffer
//     and one command buffer per frame, and submits them at EndFrame. Every
//     backend therefore draws 2D with the same code path.
//
// Backends:
//   GW_RENDERER_SOFTWARE  CPU rasterizer. Always built, the reference
//                         backend. Renders into a GW_Window's backbuffer
//                         (Present = GW_Present) or into an offscreen
//                         buffer (GW_CreateOffscreenRenderer).
//   GW_RENDERER_OPENGL1   Fixed-function OpenGL 1.1 (client vertex arrays,
//                         no shaders). Win32 (WGL) only, and only when built
//                         with -DNATIVEGUI_RENDERER_GL1=ON; otherwise
//                         GW_CreateRenderer returns NULL for it. On X11 there
//                         is no GLX implementation yet: GW_CreateRenderer
//                         returns NULL (use the software backend).
//   Vulkan                Not provided. The archived Vulkan "backends" were
//                         stubs (instance creation only, or a software
//                         fallback under a Vulkan name); a real one needs a
//                         swapchain, SPIR-V for the fixed-function shading
//                         below, descriptor sets and staging uploads.
//
// Conventions shared by all backends:
//   - Clip space is OpenGL's: x, y, z in [-w, w]; NDC y points up. cglm
//     matrices (column-major) can be pushed as they are. Triangles are
//     clipped against the near and far planes (and a guard band).
//   - Window coordinates (scissor, 2D layer, ReadPixels): origin at the top
//     left, y down, pixel (i, j) covers [i, i+1) x [j, j+1); coverage is
//     sampled at pixel centres with a top-left fill rule (no anti-aliasing).
//   - Depth: NDC z mapped to [0, 1], cleared to 1, test LESS + write.
//   - Fixed-function shading: fragment = tint * vertex colour * texture
//     (each factor 1 when absent). Blending, when enabled, is source alpha
//     over destination; the target stays opaque (alpha 255).
//   - Pixels are 0xAARRGGBB, rows top-down, like GW_GetBackbuffer.
//   - Resources must be destroyed before their renderer.

#include <stddef.h>
#include <stdint.h>
#include "gw.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct IRenderer IRenderer;
typedef struct IRenderBuffer IRenderBuffer;
typedef struct IRenderTexture IRenderTexture;
typedef struct IRenderPipeline IRenderPipeline;
typedef struct IRenderCommandBuffer IRenderCommandBuffer;

typedef struct { float x, y; } RVec2;
typedef struct { uint8_t r, g, b, a; } RColor;

typedef enum {
    GW_RENDERER_SOFTWARE = 0,
    GW_RENDERER_OPENGL1  = 1
} GW_RendererBackend;

// ---------------------------------------------------------------------------
// Renderer lifetime
// ---------------------------------------------------------------------------

// Renderer drawing into a window. NULL if the backend is not available
// (not built, or no OpenGL on this system); no silent fallback: try
// another backend yourself.
IRenderer* GW_CreateRenderer(GW_Window* win, GW_RendererBackend backend);
// Renderer drawing into its own pixel buffer (no window). Only
// GW_RENDERER_SOFTWARE; NULL for other backends.
IRenderer* GW_CreateOffscreenRenderer(GW_RendererBackend backend, int width, int height);
void GW_DestroyRenderer(IRenderer* r);

GW_RendererBackend Renderer_GetBackend(IRenderer* r);
const char* Renderer_GetBackendName(IRenderer* r);   // "software", "opengl1"
// Current target size. Window targets follow the window (no call needed
// after a resize); Renderer_Resize only resizes offscreen targets.
void Renderer_GetSize(IRenderer* r, int* width, int* height);
int  Renderer_Resize(IRenderer* r, int width, int height);
// Hardware backends: wait for vertical blank on Present. Software: no-op
// (pace the loop yourself, e.g. GW_WaitEventTimeout).
void Renderer_SetVSync(IRenderer* r, int on);
// Copies the target (width*height pixels, 0xAARRGGBB, top-down) into dst.
// Call after Submit and before Present (OpenGL's back buffer is undefined
// after a swap). Returns 0 on failure.
int  Renderer_ReadPixels(IRenderer* r, uint32_t* dst);
// Shows the frame: GW_Present for software window targets, SwapBuffers for
// OpenGL, nothing for offscreen targets.
void Renderer_Present(IRenderer* r);

// ---------------------------------------------------------------------------
// Explicit API: resources
// ---------------------------------------------------------------------------

typedef enum {
    GW_BUFFER_VERTEX = 0,
    GW_BUFFER_INDEX  = 1   // uint32_t indices
} GW_BufferType;

// Copies size bytes from data (data may be NULL: zero-filled).
IRenderBuffer* Renderer_CreateBuffer(IRenderer* r, const void* data, size_t size, GW_BufferType type);
// Replaces the whole contents; the buffer grows if needed. Command buffers
// that reference it see the new contents at their next Submit.
int  Renderer_UpdateBuffer(IRenderer* r, IRenderBuffer* buf, const void* data, size_t size);
void Renderer_DestroyBuffer(IRenderer* r, IRenderBuffer* buf);

#define GW_TEXTURE_NEAREST 0u
#define GW_TEXTURE_LINEAR  1u   // bilinear filtering
#define GW_TEXTURE_CLAMP   0u
#define GW_TEXTURE_REPEAT  2u   // wrap u, v outside [0, 1]

// pixels: width*height*channels bytes, rows top-down; channels 4 = RGBA,
// 3 = RGB, 1 = alpha (colour white, for masks such as text). v = 0 is the
// first row. flags: GW_TEXTURE_*.
IRenderTexture* Renderer_CreateTexture(IRenderer* r, const void* pixels, int width, int height, int channels, unsigned flags);
// From a GW_Image (0xAARRGGBB; current frame of an animated image).
IRenderTexture* Renderer_CreateTextureFromImage(IRenderer* r, const GW_Image* img, unsigned flags);
// A white-on-transparent text mask (alpha = coverage) of one line of UTF-8
// text, rendered with GW_DrawTextUTF8; tint it when drawing. Optional
// width/height receive its size. Cache it for text that does not change.
IRenderTexture* Renderer_CreateTextTexture(IRenderer* r, GW_Font* font, const char* utf8, int* width, int* height);
void Renderer_GetTextureSize(IRenderTexture* tex, int* width, int* height);
void Renderer_DestroyTexture(IRenderer* r, IRenderTexture* tex);

typedef enum {
    GW_VERTEX_LAYOUT_POS          = 0,  // x y z                 (3 floats)
    GW_VERTEX_LAYOUT_POS_UV       = 1,  // x y z u v             (5 floats)
    GW_VERTEX_LAYOUT_POS_COLOR    = 2,  // x y z r g b a         (7 floats, colour 0..1)
    GW_VERTEX_LAYOUT_POS_UV_COLOR = 3   // x y z u v r g b a     (9 floats)
} GW_VertexLayout;

typedef enum {
    GW_FRONT_FACE_CCW = 0,   // counter-clockwise in NDC (y up), like OpenGL
    GW_FRONT_FACE_CW  = 1
} GW_FrontFace;

// Pipeline state, fixed at creation (zero-initialise, then set fields).
// Topology is always a triangle list.
typedef struct {
    GW_VertexLayout layout;
    int blend;               // source alpha over destination
    int depth_test;          // LESS against the depth buffer, and write
    int cull_back_faces;
    GW_FrontFace front_face;
    // Software backend: interpolate texture coordinates and colours
    // linearly in screen space (affine, the "low poly" look) instead of
    // perspective-correct. OpenGL is always perspective-correct.
    int affine;
    // Reserved for programmable backends. Software and OpenGL 1 implement
    // the fixed-function shading described at the top and ignore them.
    const char* vertex_shader;
    const char* fragment_shader;
} IRenderPipelineDesc;

IRenderPipeline* Renderer_CreatePipeline(IRenderer* r, const IRenderPipelineDesc* desc);
void Renderer_DestroyPipeline(IRenderer* r, IRenderPipeline* pipeline);

// Push-constant block of the fixed-function pipeline. Cmd_PushConstants
// writes `size` bytes at offset 0: 64 bytes set only the matrix, 80 also the
// tint. Each Submit starts with an identity matrix and a white tint.
typedef struct {
    float mvp[16];   // column-major; clip = mvp * (x, y, z, 1)
    float tint[4];   // RGBA, 0..1
} IRenderPushConstants;

// ---------------------------------------------------------------------------
// Explicit API: command buffers
// ---------------------------------------------------------------------------

IRenderCommandBuffer* Renderer_CreateCommandBuffer(IRenderer* r);
void Renderer_DestroyCommandBuffer(IRenderer* r, IRenderCommandBuffer* cmd);
// Executes the recorded commands on the target. The command buffer can be
// submitted again, or re-recorded after Cmd_BeginRecording.
void Renderer_Submit(IRenderer* r, IRenderCommandBuffer* cmd);

#define GW_CLEAR_COLOR 1u
#define GW_CLEAR_DEPTH 2u

void Cmd_BeginRecording(IRenderCommandBuffer* cmd);   // discards previous commands
void Cmd_EndRecording(IRenderCommandBuffer* cmd);
// Starts a pass; clear_flags 0 keeps the target's contents. Clears always
// cover the whole target (the scissor is reset at the start of a pass).
void Cmd_BeginRenderPass(IRenderCommandBuffer* cmd, unsigned clear_flags, RColor clear_color);
void Cmd_EndRenderPass(IRenderCommandBuffer* cmd);
void Cmd_Clear(IRenderCommandBuffer* cmd, unsigned clear_flags, RColor clear_color);
void Cmd_BindPipeline(IRenderCommandBuffer* cmd, IRenderPipeline* pipeline);
void Cmd_BindVertexBuffer(IRenderCommandBuffer* cmd, IRenderBuffer* buffer);
void Cmd_BindIndexBuffer(IRenderCommandBuffer* cmd, IRenderBuffer* buffer);
// Only slot 0 exists (fixed function); NULL unbinds.
void Cmd_BindTexture(IRenderCommandBuffer* cmd, IRenderTexture* texture, uint32_t slot);
void Cmd_PushConstants(IRenderCommandBuffer* cmd, const void* data, size_t size);
// Scissor in window coordinates (top-left origin).
void Cmd_SetScissor(IRenderCommandBuffer* cmd, int x, int y, int w, int h);
void Cmd_ResetScissor(IRenderCommandBuffer* cmd);
// Draws are skipped when they would read past the bound buffers.
void Cmd_Draw(IRenderCommandBuffer* cmd, uint32_t vertex_count, uint32_t first_vertex);
void Cmd_DrawIndexed(IRenderCommandBuffer* cmd, uint32_t index_count, uint32_t first_index);

// ---------------------------------------------------------------------------
// 2D immediate layer (over the explicit API)
// ---------------------------------------------------------------------------
// Coordinates are world units; screen = (world + offset) * zoom (see
// SetTransform). Stroke widths are in world units too (at least 1 pixel).
// Lines are quads with butt caps; thick polylines get round joins; shapes
// that overlap inside one call (polyline joins) blend twice when the colour
// is translucent.

void Renderer_BeginFrame(IRenderer* r);   // does not clear (see Renderer_Clear)
void Renderer_Flush(IRenderer* r);        // submits the frame without presenting
void Renderer_EndFrame(IRenderer* r);     // Flush + Present
void Renderer_Clear(IRenderer* r, RColor color);
void Renderer_DrawLine(IRenderer* r, RVec2 p1, RVec2 p2, RColor color, float stroke_width);
void Renderer_DrawPolyline(IRenderer* r, const RVec2* points, size_t count, RColor color, float stroke_width);
// Non-zero winding: concave and self-intersecting outlines are filled.
void Renderer_FillPolygon(IRenderer* r, const RVec2* points, size_t count, RColor color);
// Outline inside the rectangle.
void Renderer_DrawRect(IRenderer* r, float x, float y, float w, float h, RColor color, float stroke_width);
void Renderer_FillRect(IRenderer* r, float x, float y, float w, float h, RColor color);
// Outline centred on the ellipse.
void Renderer_DrawEllipse(IRenderer* r, float cx, float cy, float rx, float ry, RColor color, float stroke_width);
void Renderer_FillEllipse(IRenderer* r, float cx, float cy, float rx, float ry, RColor color);
// (x, y) is the top left of the line box, as in GW_DrawTextUTF8.
void Renderer_DrawText(IRenderer* r, GW_Font* font, const char* utf8, float x, float y, RColor color);
void Renderer_DrawTexture(IRenderer* r, IRenderTexture* tex, float x, float y, float w, float h, RColor tint);
void Renderer_SetTransform(IRenderer* r, float offset_x, float offset_y, float zoom);
void Renderer_GetTransform(IRenderer* r, float* offset_x, float* offset_y, float* zoom);
// Clip rectangle in window pixels (not transformed).
void Renderer_SetClipRect(IRenderer* r, int x, int y, int w, int h);
void Renderer_ResetClipRect(IRenderer* r);

#ifdef __cplusplus
}
#endif

#endif // IRENDERER_H
