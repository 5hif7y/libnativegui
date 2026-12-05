// nui_rhi Vulkan backend: fixed-function fragment stage,
// fragment = tint * vertex colour * texture. Untextured draws bind a 1x1
// white texture. Variant: AFFINE (must match the vertex stage).
#version 450

layout(push_constant) uniform PushConstants {
    mat4 mvp;
    vec4 tint;
} pc;

layout(set = 0, binding = 0) uniform sampler2D tex;

#ifdef AFFINE
layout(location = 0) noperspective in vec2 v_uv;
layout(location = 1) noperspective in vec4 v_color;
#else
layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
#endif

layout(location = 0) out vec4 o_color;

void main() {
    o_color = pc.tint * v_color * texture(tex, v_uv);
}
