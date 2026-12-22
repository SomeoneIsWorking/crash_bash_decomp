#version 450
// The world's depths from the eye, for the remaster's light on the whole picture: its vertex shader for Vulkan, gfx.c's EYE_VS_SRC
// (HLSL, for Direct3D 12) the same in GLSL. The picture's own vertices where they're drawn, but only the world's (a vertex alpha
// over 0.45), the rest put where nothing's drawn. Its fragment shader is the sun's map's (shadow.frag). make.sh compiles it to
// SPIR-V, light_vert.h.
layout(set = 1, binding = 0) uniform U {
    vec4 wind;
};
layout(location = 0) in vec4 pos;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec4 col;
layout(location = 3) in vec4 nrm;
layout(location = 0) out vec2 v_uv;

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
    // (wind.w: the depths without the liquids)
    bool wet = nrm.w < -0.001 && nrm.w > -0.75;
    gl_Position = col.a > 0.45 && !(wet && wind.w > 0.5) ? swayed(pos, nrm.w, wind) : vec4(4.0, 4.0, 4.0, 1.0);
    v_uv = uv;
}
