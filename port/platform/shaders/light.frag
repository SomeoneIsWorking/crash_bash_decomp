#version 450
// The remaster's light on the whole picture: its fragment shader for Vulkan, gfx.c's LIGHT_FS_SRC (HLSL, for Direct3D 12) the same
// in GLSL: see there for mode's steps and the rest. It's drawn with post.vert. SDL3's GPU API puts a fragment shader's samplers in
// set 2 and its uniform buffers in set 3. make.sh compiles it to SPIR-V, light_frag.h.
layout(set = 2, binding = 0) uniform sampler2D a;
layout(set = 2, binding = 1) uniform sampler2D b;
layout(set = 2, binding = 2) uniform sampler2D c;
layout(set = 2, binding = 3) uniform sampler2D o;
layout(set = 2, binding = 4) uniform sampler2D z;
layout(set = 3, binding = 0) uniform U {
    vec4 mode;
    vec4 view;
    vec4 dz;
    vec4 ao;
    vec4 haze;
    vec4 hazec;
    vec4 look;
};
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 res;

// How far from the eye the world is at a point of the picture, from its depth there: a layer and how far in it (gfx.c, put_vert)
float eye(vec2 uv) {
    float d = textureLod(z, uv, 0.0).r * 64.0;
    if (d > 63.9995) {
        return 1e9;
    }
    float n = d >= 63.0 ? 512.0 : dz.x;
    return n / (1.0 - fract(d) * (dz.y - n) / dz.y);
}

// And where that is in the game's view
vec3 at(vec2 uv, float w) {
    return vec3((uv.x * 2.0 - 1.0 - view.x) * view.y, (view.z - 1.0 + uv.y * 2.0) * view.w, 1.0) * w;
}

void main() {
    vec2 uv = v_uv;
    float w0 = eye(uv);
    if (mode.x < 0.5) {
        // how open the point is to the sky, from ten points round it
        if (w0 > 1e8) {
            res = vec4(1.0);
            return;
        }
        vec3 p = at(uv, w0);
        vec2 tx = vec2(dz.z, 0.0), ty = vec2(0.0, dz.w);
        float wl = eye(uv - tx), wr = eye(uv + tx), wu = eye(uv - ty), wd = eye(uv + ty);
        vec3 dx = abs(wl - w0) < abs(wr - w0) ? p - at(uv - tx, wl) : at(uv + tx, wr) - p;
        vec3 dy = abs(wu - w0) < abs(wd - w0) ? p - at(uv - ty, wu) : at(uv + ty, wd) - p;
        vec3 n = cross(dx, dy);
        if (dot(n, n) <= 0.0) {
            res = vec4(1.0);
            return;
        }
        n = normalize(n);
        if (dot(n, p) > 0.0) {
            n = -n;
        }
        vec2 r = min(vec2(ao.x / (w0 * view.y), ao.x / (w0 * view.w)) * 0.5, vec2(ao.z, ao.z * dz.w / dz.z));
        vec2 px = uv / dz.zw;
        float turn = fract(52.9829189 * fract(dot(px, vec2(0.06711056, 0.00583715)))) * 6.2831853;
        float reach = 1.0 / (ao.x * ao.x * 2.25);
        float sum = 0.0;
        for (int k = 0; k < 10; k++) {
            float an = turn + float(k) * 2.3999632;
            vec2 q = uv + vec2(cos(an), sin(an)) * (sqrt((float(k) + 0.5) / 10.0) * r);
            vec3 v = at(q, eye(q)) - p;
            float dd = dot(v, v);
            sum += clamp(dot(v, n) * inversesqrt(dd + 1.0) - 0.12, 0.0, 1.0) * clamp(1.0 - dd * reach, 0.0, 1.0);
        }
        res = vec4(vec3(clamp(1.0 - ao.y * sum / 8.8 * (1.0 - smoothstep(9000.0, 12500.0, w0)), 0.0, 1.0)), 1.0);
        return;
    }
    if (mode.x < 1.5) {
        // that blurred along mode.yz, but not across a step in depth
        float sum = 0.0, all = 0.0;
        for (int k = -3; k <= 3; k++) {
            vec2 q = uv + mode.yz * float(k);
            float g = exp(-float(k * k) / 6.0) * clamp(1.0 - abs(eye(q) - w0) / (0.012 * w0), 0.0, 1.0) + 0.0001;
            sum += textureLod(a, q, 0.0).r * g;
            all += g;
        }
        res = vec4(vec3(sum / all), 1.0);
        return;
    }
    // the picture with all of it
    vec4 t = texture(a, uv);
    float open = texture(o, uv).r;
    if (ao.w > 0.5) {
        res = vec4(vec3(open), 1.0);
        return;
    }
    vec3 col = t.rgb;
    float l = dot(col, vec3(0.2126, 0.7152, 0.0722));
    col *= 1.0 - (1.0 - open) * t.a * (1.0 - 0.2 * clamp(l * 1.3, 0.0, 1.0)) * vec3(0.92, 0.86, 0.72);
    float f = w0 > 1e8 ? 0.0 : clamp((w0 - haze.x) * haze.y, 0.0, 1.0);
    col = mix(col, hazec.rgb, f * f * (3.0 - 2.0 * f) * haze.z * t.a);
    vec3 g = texture(b, uv).rgb * mode.y + texture(c, uv).rgb * mode.z;
    col = 1.0 - (1.0 - col) * (1.0 - clamp(g, 0.0, 1.0));
    vec3 gr = mix(col, col * col * (3.0 - 2.0 * col), look.y);
    l = dot(gr, vec3(0.2126, 0.7152, 0.0722));
    gr += mix(vec3(-0.012, 0.0, 0.022), vec3(0.02, 0.008, -0.022), l);
    vec2 d = uv - 0.5;
    gr *= 1.0 - look.x * smoothstep(0.3, 2.0, dot(d, d) * 4.0);
    res = vec4(mix(col, clamp(gr, 0.0, 1.0), t.a), 1.0);
}
