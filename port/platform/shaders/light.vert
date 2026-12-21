#version 450
// The world's depths from the eye, for the remaster's light on the whole picture: its vertex shader for Vulkan, gfx.c's EYE_VS_SRC
// (HLSL, for Direct3D 12) the same in GLSL. The picture's own vertices where they're drawn, but only the world's (a vertex alpha
// over 0.45), the rest put where nothing's drawn. Its fragment shader is the sun's map's (shadow.frag). make.sh compiles it to
// SPIR-V, light_vert.h.
layout(location = 0) in vec4 pos;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec4 col;
layout(location = 0) out vec2 v_uv;

void main() {
    gl_Position = col.a > 0.45 ? pos : vec4(4.0, 4.0, 4.0, 1.0);
    v_uv = uv;
}
