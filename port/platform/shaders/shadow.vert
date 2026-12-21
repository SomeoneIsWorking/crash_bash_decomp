#version 450
// The sun's map's vertex shader for Vulkan, gfx.c's SHADOW_VS_SRC (HLSL, for Direct3D 12) the same in GLSL: the picture's own
// vertices, each put where the sun sees it. SDL3's GPU API puts a vertex shader's uniform buffers in set 1. make.sh compiles it to
// SPIR-V, shadow_vert.h.
layout(set = 1, binding = 0) uniform U {
    vec4 view;
    vec4 l0;
    vec4 l1;
    vec4 l2;
};
layout(location = 0) in vec4 pos;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec4 col;
layout(location = 0) out vec2 v_uv;

void main() {
    float w = pos.w;
    vec3 p = vec3((pos.x - view.x * w) * view.y, (view.z * w - pos.y) * view.w, w);
    vec3 s = vec3(dot(l0.xyz, p) + l0.w, dot(l1.xyz, p) + l1.w, dot(l2.xyz, p) + l2.w);
    gl_Position = col.a > 0.1 && (col.a < 0.3 || col.a > 0.45) ? vec4(s.x * 2.0 - 1.0, 1.0 - s.y * 2.0, s.z, 1.0) : vec4(4.0, 4.0, 4.0, 1.0);
    v_uv = uv;
}
