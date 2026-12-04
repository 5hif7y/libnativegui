# learnopengl-style examples on nui_rhi

Small programs that follow the order of the first chapters of
[LearnOpenGL](https://learnopengl.com) (Joey de Vries), rebuilt on
libnativegui's rendering module nui_rhi (formerly IRenderer) instead of
GLFW + OpenGL. They exercise both levels of the API: the explicit one
(`include/nui_rhi.h`: device, buffers, pipelines, command buffers) and the
2D layer built on it (`include/nui_rhi2d.h`).

| Example | Shows |
|---|---|
| `2D_01_hello_window` | window + device, clear on expose/resize |
| `2D_02_hello_triangle` | vertex buffer + pipeline + command buffer; Space: the same with `nui_rhi2d_fill_polygon` |
| `2D_03_hello_rectangle` | index buffer (`nui_rhi_cmd_draw_indexed`); Space: `nui_rhi2d_fill_rect`; W: triangle outlines |
| `2D_04_breakout_level` | many rectangles batched by the 2D layer |
| `2D_05_breakout_paddle_ball` | real-time loop with delta time and an FPS cap |
| `3D_01_coordinate_systems` | model/view/projection, depth test (Z) and culling (C) |
| `3D_02_camera` | look-at camera: WASD, drag to look, wheel to zoom |
| `3D_03_textures_lowpoly` / `_truez` | textured cube, affine vs perspective-correct (P), nearest vs bilinear (L) |

Common options: `-opengl1` (Win32 with `NATIVEGUI_RENDERER_GL1=ON`; falls back
to software otherwise), `-software`, `-fps N`, `-vsync 0|1`. The animated
examples draw a status line when a font is found (`LOGL_FONT`, or the
platform default).

## Building

This directory is an example group: it builds with the other examples
(`NATIVEGUI_BUILD_EXAMPLES`, on when libnativegui is the top-level project)
as long as the renderer module is on (`NATIVEGUI_RENDERER`, default ON).
`-DNATIVEGUI_EXAMPLES_LEARNOPENGL=OFF` skips it.

```
cmake -S . -B build [-DNATIVEGUI_RENDERER_GL1=ON] [-DNATIVEGUI_CGLM_DIR=<cglm>]
cmake --build build
```

They build on Win32 and X11 (OpenGL 1 is Win32-only for now).

### Maths: cglm or the bundled fallback

The 3D examples use cglm's API (`glm_perspective`, `glm_lookat`,
`glm_rotate`...). No package manager or download is involved:

- `NATIVEGUI_CGLM_DIR=<path>`: a cglm checkout (or its `include/`). cglm is
  header-only for these calls, so nothing else is built or linked.
- empty (default): `common/logl_math.h` provides the dozen functions the
  examples call, with cglm's names, argument order and conventions
  (column-major, right-handed, OpenGL clip space). It is written for this
  repository, not copied from cglm, so no third-party code is vendored.

## Licensing

LearnOpenGL's text and code are licensed CC BY-NC 4.0, which is not
compatible with this MIT repository. These examples only borrow the chapter
structure: the code is an independent implementation on nui_rhi, and no
text, code, vertex tables or assets from the book are included. The cube is
generated (`logl_make_cube`), the cube positions of the camera example are
generated, and the texture is procedural (`logl_make_texture`); no image
file is loaded.

## Notes

`docs/` keeps the design notes written while these examples were first
made: the explicit pipeline and its normalisation across backends, the
affine ("low poly") vs perspective-correct ("true Z") mapping, and a
roadmap for the next chapters.
