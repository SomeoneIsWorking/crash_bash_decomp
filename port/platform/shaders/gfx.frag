#version 450
// The renderer's fragment shader for Vulkan, gfx.c's FS_SRC (HLSL, for Direct3D 12) the same in GLSL: see there for mode and view.
// SDL3's GPU API puts a fragment shader's samplers in set 2 and its uniform buffers in set 3. make.sh compiles it to SPIR-V,
// gfx_frag.h.
layout(set = 2, binding = 0) uniform sampler2D tex;
layout(set = 3, binding = 0) uniform U {
    vec4 mode;
    vec4 view;
};
layout(location = 0) centroid in vec2 v_uv;
layout(location = 1) centroid in vec4 v_col;
layout(location = 2) in vec3 v_at;
layout(location = 0) out vec4 o;

// The remaster's light on the game's own faces: each face's way from its slope in the view, a sun from above, the side towards it a
// little warm and the side away a little cool. The game's own colours stay under it.
vec3 relit(vec3 c, vec3 n) {
    const vec3 sun = vec3(-0.36, -0.78, -0.51);
    float wrap = clamp(dot(n, sun) * 0.5 + 0.5, 0.0, 1.0);
    return c * mix(0.72, 1.22, wrap) * mix(vec3(0.86, 0.92, 1.08), vec3(1.07, 1.01, 0.92), wrap);
}

// And over that, and over the remaster's own models, lit already: colours a little richer
vec3 graded(vec3 c) {
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    c = clamp(mix(vec3(l), c, 1.12), 0.0, 1.0);
    return mix(c, c * c * (3.0 - 2.0 * c), 0.25);
}

void main() {
    // the point in the view, and its face's way, before anything's discarded (a slope needs the pixels round it)
    vec3 p = vec3((v_at.x - view.x * v_at.z) * view.y, (view.z * v_at.z - v_at.y) * view.w, v_at.z);
    vec3 n = cross(dFdx(p), dFdy(p));
    if (mode.y > 3.5) {
        o = vec4(texture(tex, v_uv).rgb, 1.0);
        return;
    }
    vec3 c = v_col.rgb;
    if (mode.y > 0.5) {
        vec4 t = texture(tex, v_uv);
        if (t.a < 0.25) {
            discard;
        }
        if (mode.y > 1.5 && mode.y < 2.5 && t.a < 0.75) {
            discard;
        }
        if (mode.y > 2.5 && t.a > 0.75) {
            discard;
        }
        c = clamp(c * t.rgb * 2.0, 0.0, 1.0);
    }
    if (mode.z > 0.5 && v_col.a > 0.25) {
        if (v_col.a > 0.75 && dot(n, n) > 0.0) {
            n = normalize(n);
            c = relit(c, dot(n, p) > 0.0 ? -n : n);
        }
        c = graded(c);
    }
    o = vec4(c, mode.x);
}
