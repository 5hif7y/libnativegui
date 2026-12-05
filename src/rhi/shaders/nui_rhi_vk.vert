// nui_rhi Vulkan backend: fixed-function vertex stage (see nui_rhi.h).
// Variants (compile-time defines): HAS_UV, HAS_COLOR (vertex layout) and
// AFFINE (screen-space interpolation, the software backend's "low poly" look).
#version 450

layout(push_constant) uniform PushConstants {
    mat4 mvp;    // column-major, OpenGL clip space
    vec4 tint;
} pc;

layout(location = 0) in vec3 in_pos;
#ifdef HAS_UV
layout(location = 1) in vec2 in_uv;
#endif
#ifdef HAS_COLOR
layout(location = 2) in vec4 in_color;
#endif

#ifdef AFFINE
layout(location = 0) noperspective out vec2 v_uv;
layout(location = 1) noperspective out vec4 v_color;
#else
layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;
#endif

void main() {
    vec4 p = pc.mvp * vec4(in_pos, 1.0);
    // OpenGL clip space -> Vulkan: y down, z from [-w, w] to [0, w].
    gl_Position = vec4(p.x, -p.y, 0.5 * (p.z + p.w), p.w);
#ifdef HAS_UV
    v_uv = in_uv;
#else
    v_uv = vec2(0.0);
#endif
#ifdef HAS_COLOR
    v_color = in_color;
#else
    v_color = vec4(1.0);
#endif
}
