#version 450
// The renderer's vertex shader for Vulkan (gfx.c's VS_SRC, its HLSL, is the Direct3D 12 one): the positions come in clip space.
// A vertex alpha of 0.19 is a face that only casts a shadow (gfx_own_light): it's put where nothing's drawn.
// make.sh compiles it to SPIR-V, gfx_vert.h.
layout(set = 1, binding = 0) uniform U {
    vec4 wind;
};
layout(location = 0) in vec4 pos;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec4 col;
layout(location = 3) in vec4 nrm;
layout(location = 0) centroid out vec2 v_uv;
layout(location = 1) centroid out vec4 v_col;
layout(location = 2) out vec3 v_at;
layout(location = 3) out vec4 v_nrm;

// Wind (gfx.c's VS_SRC): how much a vertex sways (nrm.w) moves it across and a little up and down, each a little out of step.
vec4 swayed(vec4 p, float s, vec4 wind) {
    if (s < 0.0) {
        // (a liquid stays; what floats bobs, the more the further below nought)
        if (s < -0.75) {
            p.y += (-s * 127.0 - 99.0) / 28.0 * wind.z * 3.4 * sin(wind.x * 0.75 + p.x / max(p.w, 1.0) * 2.3 + p.w * 0.0011);
        }
        return p;
    }
    float ph = p.x / max(p.w, 1.0) * 6.0 + p.w * 0.003;
    float d = s * (0.6 + 0.4 * sin(wind.x * 0.31 + ph * 0.5)) * (sin(wind.x + ph) + 0.35 * sin(wind.x * 2.7 + ph * 1.9));
    return vec4(p.x + d * wind.y, p.y + d * wind.z, p.z, p.w);
}

void main() {
    gl_Position = col.a > 0.1 && col.a < 0.25 ? vec4(4.0, 4.0, 4.0, 1.0) : swayed(pos, nrm.w, wind);
    v_uv = uv;
    v_col = col;
    v_at = pos.xyw;
    v_nrm = nrm;
}
