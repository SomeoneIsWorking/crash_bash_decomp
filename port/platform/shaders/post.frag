#version 450
// The remaster's glow's fragment shader for Vulkan, gfx.c's POST_FS_SRC (HLSL, for Direct3D 12) the same in GLSL: see there for
// mode's steps. SDL3's GPU API puts a fragment shader's samplers in set 2 and its uniform buffers in set 3. make.sh compiles it to
// SPIR-V, post_frag.h.
layout(set = 2, binding = 0) uniform sampler2D a;
layout(set = 2, binding = 1) uniform sampler2D b;
layout(set = 2, binding = 2) uniform sampler2D c;
layout(set = 3, binding = 0) uniform U {
    vec4 mode;
};
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o;

void main() {
    if (mode.x < 0.5 || (mode.x > 1.5 && mode.x < 2.5)) {
        // a quarter the size: four reads, each the mean of four texels; for the first step, only the world's bright parts
        vec3 sum = vec3(0.0);
        for (int y = 0; y < 2; y++) {
            for (int x = 0; x < 2; x++) {
                vec4 t = texture(a, v_uv + (vec2(x, y) * 2.0 - 1.0) * mode.yz);
                float k = clamp((max(t.r, max(t.g, t.b)) - mode.w) / (1.0 - mode.w), 0.0, 1.0);
                sum += mode.x < 0.5 ? t.rgb * (k * k * t.a) : t.rgb;
            }
        }
        o = vec4(sum * 0.25, 1.0);
        return;
    }
    if (mode.x < 1.5) {
        // blurred along mode.yz: nine texels' worth in five reads
        vec3 sum = texture(a, v_uv).rgb * 0.227027;
        sum += (texture(a, v_uv + mode.yz * 1.3846).rgb + texture(a, v_uv - mode.yz * 1.3846).rgb) * 0.3162162;
        sum += (texture(a, v_uv + mode.yz * 3.2308).rgb + texture(a, v_uv - mode.yz * 3.2308).rgb) * 0.0702703;
        o = vec4(sum, 1.0);
        return;
    }
    // the picture with the two blurred ones over it: brighter, never past white
    vec3 t = texture(a, v_uv).rgb;
    vec3 g = texture(b, v_uv).rgb * mode.y + texture(c, v_uv).rgb * mode.z;
    o = vec4(1.0 - (1.0 - t) * (1.0 - clamp(g, 0.0, 1.0)), 1.0);
}
