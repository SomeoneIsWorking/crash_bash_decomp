#version 450
// The renderer's vertex shader for Vulkan (gfx.c's VS_SRC, its HLSL, is the Direct3D 12 one): the positions come in clip space.
// A vertex alpha of 0.19 is a face that only casts a shadow (gfx_own_light): it's put where nothing's drawn.
// make.sh compiles it to SPIR-V, gfx_vert.h.
layout(location = 0) in vec4 pos;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec4 col;
layout(location = 3) in vec4 nrm;
layout(location = 0) centroid out vec2 v_uv;
layout(location = 1) centroid out vec4 v_col;
layout(location = 2) out vec3 v_at;
layout(location = 3) out vec3 v_nrm;

void main() {
    gl_Position = col.a > 0.1 && col.a < 0.25 ? vec4(4.0, 4.0, 4.0, 1.0) : pos;
    v_uv = uv;
    v_col = col;
    v_at = pos.xyw;
    v_nrm = nrm.xyz;
}
