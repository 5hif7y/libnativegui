#ifndef NUI_RHI2D_H
#define NUI_RHI2D_H

// nui_rhi2d: 2D immediate layer of nui_rhi (same CMake target, nui_rhi).
// The canvas-style API of native-excalidraw, written only against the
// explicit API of nui_rhi.h: shapes are tessellated into triangles on the
// CPU, batched into one vertex buffer and one command buffer per frame, and
// submitted at nui_rhi2d_flush / nui_rhi2d_end_frame. Every backend
// therefore draws 2D with the same code path. The layer's state lives in
// the device (created on first use, freed by nui_rhi_destroy_device).
//
// Coordinates are world units; screen = (world + offset) * zoom (see
// nui_rhi2d_set_transform). Stroke widths are in world units too (at least
// 1 pixel). Lines are quads with butt caps; thick polylines get round
// joins; shapes that overlap inside one call (polyline joins) blend twice
// when the colour is translucent.

#include "nui_rhi.h"

#ifdef __cplusplus
extern "C" {
#endif

void nui_rhi2d_begin_frame(NuiRhiDevice* r);   // does not clear (see nui_rhi2d_clear)
void nui_rhi2d_flush(NuiRhiDevice* r);         // submits the frame without presenting
void nui_rhi2d_end_frame(NuiRhiDevice* r);     // flush + nui_rhi_present
void nui_rhi2d_clear(NuiRhiDevice* r, NuiRhiColor color);
void nui_rhi2d_draw_line(NuiRhiDevice* r, NuiRhiVec2 p1, NuiRhiVec2 p2, NuiRhiColor color, float stroke_width);
void nui_rhi2d_draw_polyline(NuiRhiDevice* r, const NuiRhiVec2* points, size_t count, NuiRhiColor color, float stroke_width);
// Non-zero winding: concave and self-intersecting outlines are filled.
void nui_rhi2d_fill_polygon(NuiRhiDevice* r, const NuiRhiVec2* points, size_t count, NuiRhiColor color);
// Outline inside the rectangle.
void nui_rhi2d_draw_rect(NuiRhiDevice* r, float x, float y, float w, float h, NuiRhiColor color, float stroke_width);
void nui_rhi2d_fill_rect(NuiRhiDevice* r, float x, float y, float w, float h, NuiRhiColor color);
// Outline centred on the ellipse.
void nui_rhi2d_draw_ellipse(NuiRhiDevice* r, float cx, float cy, float rx, float ry, NuiRhiColor color, float stroke_width);
void nui_rhi2d_fill_ellipse(NuiRhiDevice* r, float cx, float cy, float rx, float ry, NuiRhiColor color);
// (x, y) is the top left of the line box, as in nui_gfx_draw_text_utf8.
void nui_rhi2d_draw_text(NuiRhiDevice* r, NuiFont* font, const char* utf8, float x, float y, NuiRhiColor color);
void nui_rhi2d_draw_texture(NuiRhiDevice* r, NuiRhiTexture* tex, float x, float y, float w, float h, NuiRhiColor tint);
// Draws a texture rotated clockwise by angle_rad radians around the rectangle's center.
void nui_rhi2d_draw_texture_rotated(NuiRhiDevice* r, NuiRhiTexture* tex, float x, float y, float w, float h, float angle_rad, NuiRhiColor tint);
void nui_rhi2d_set_transform(NuiRhiDevice* r, float offset_x, float offset_y, float zoom);
void nui_rhi2d_get_transform(NuiRhiDevice* r, float* offset_x, float* offset_y, float* zoom);
// Clip rectangle in window pixels (not transformed).
void nui_rhi2d_set_clip_rect(NuiRhiDevice* r, int x, int y, int w, int h);
void nui_rhi2d_reset_clip_rect(NuiRhiDevice* r);

#ifdef __cplusplus
}
#endif

#endif // NUI_RHI2D_H
