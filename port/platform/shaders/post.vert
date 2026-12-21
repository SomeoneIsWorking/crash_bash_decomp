#version 450
// The remaster's glow's vertex shader for Vulkan, gfx.c's POST_VS_SRC (HLSL, for Direct3D 12) the same in GLSL: a picture drawn over
// the whole of another, from its three corners' numbers alone (no vertices). make.sh compiles it to SPIR-V, post_vert.h.
layout(location = 0) out vec2 v_uv;

void main() {
    v_uv = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    gl_Position = vec4(v_uv.x * 2.0 - 1.0, 1.0 - v_uv.y * 2.0, 0.0, 1.0);
}
