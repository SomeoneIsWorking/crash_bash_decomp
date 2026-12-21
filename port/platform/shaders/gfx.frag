#version 450
// The renderer's fragment shader for Vulkan, gfx.c's FS_SRC (HLSL, for Direct3D 12) the same in GLSL: see there for mode, view, the
// sun's rows (l0, l1, l2, lp, sn), the torches' lights (la, lc) and what a vertex's alpha says. SDL3's GPU API puts a fragment shader's samplers in set 2 and its
// uniform buffers in set 3. make.sh compiles it to SPIR-V, gfx_frag.h.
layout(set = 2, binding = 0) uniform sampler2D tex;
layout(set = 2, binding = 1) uniform sampler2D surf;
layout(set = 2, binding = 2) uniform sampler2DShadow shade;
layout(set = 3, binding = 0) uniform U {
    vec4 mode;
    vec4 view;
    vec4 l0;
    vec4 l1;
    vec4 l2;
    vec4 lp;
    vec4 sn;
    vec4 la[6];
    vec4 lc[6];
};
layout(location = 0) centroid in vec2 v_uv;
layout(location = 1) centroid in vec4 v_col;
layout(location = 2) in vec3 v_at;
layout(location = 3) in vec3 v_nrm;
layout(location = 0) out vec4 o;

// The remaster's light on the game's own faces: each face's way from its slope in the view, the side towards the sun a little warm
// and the side away a little cool. The game's own colours stay under it.
vec3 relit(vec3 c, vec3 n) {
    float wrap = clamp(dot(n, sn.xyz) * 0.5 + 0.5, 0.0, 1.0);
    return c * mix(0.8, 1.15, wrap) * mix(vec3(0.9, 0.95, 1.06), vec3(1.05, 1.01, 0.94), wrap);
}

// And over that, colours a little richer: k of 1 as they are
vec3 graded(vec3 c, float k) {
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    // (and what's past 0.7 eases up to white, so a bright face keeps its colour and its shape)
    c = max(mix(vec3(l), c, k), 0.0);
    return mix(c, 1.0 - 0.3 * exp((0.7 - c) / 0.3), step(0.7, c));
}

// How much of the sun reaches a point of the view with that normal: 1 all of it, by nine reads of the sun's map round it
float sunlit(vec3 p, vec3 n, float ndl) {
    if (lp.z < 0.5) {
        return 1.0;
    }
    vec3 q = p + n * (lp.y * (1.0 + 3.0 * (1.0 - clamp(ndl, 0.0, 1.0))));
    vec3 s = vec3(dot(l0.xyz, q) + l0.w, dot(l1.xyz, q) + l1.w, dot(l2.xyz, q) + l2.w - lp.w);
    if (s.x < 0.002 || s.x > 0.998 || s.y < 0.002 || s.y > 0.998) {
        return 1.0;
    }
    float sum = 0.0;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            sum += textureLod(shade, vec3(s.xy + vec2(x, y) * (lp.x * 1.25), s.z), 0.0);
        }
    }
    return sum / 9.0;
}

// The remaster's lights (a torch's fire) on a point of the view with that normal: each where la says, as far as its last number
// lets it (1 over its reach's square), in lc's colour
vec3 torches(vec3 p, vec3 n) {
    vec3 sum = vec3(0.0);
    for (int k = 0; k < 6; k++) {
        vec3 d = la[k].xyz - p;
        float dd = dot(d, d), q = dd * la[k].w;
        if (q < 1.0) {
            float f = (1.0 - q) * (1.0 - q) / (1.0 + 8.0 * q);
            sum += lc[k].rgb * (f * (0.3 + 0.7 * clamp(dot(n, d) * inversesqrt(dd + 1.0), 0.0, 1.0)));
        }
    }
    return sum;
}

void main() {
    // the point in the view, and its face's way, before anything's discarded (a slope needs the pixels round it)
    vec3 p = vec3((v_at.x - view.x * v_at.z) * view.y, (view.z * v_at.z - v_at.y) * view.w, v_at.z);
    vec3 px = dFdx(p), py = dFdy(p);
    vec2 ux = dFdx(v_uv), uy = dFdy(v_uv);
    vec3 fn = cross(px, py);
    gl_SampleMask[0] = -1;
    if (mode.y > 3.5) {
        o = texture(tex, v_uv);
        return;
    }
    vec3 c = v_col.rgb;
    if (mode.y > 0.5) {
        vec4 t = texture(tex, v_uv);
        // a cut-out picture of the remaster's is tested at each of the pixel's samples (gfx.c's PS_SRC)
        if (mode.z > 0.5 && mode.y < 1.5 && v_col.a > 0.3 && v_col.a < 0.75 && t.a > 0.004 && t.a < 0.996) {
            const vec2 at[8] = vec2[8](vec2(0.0625, -0.1875), vec2(-0.0625, 0.1875), vec2(0.3125, 0.0625), vec2(-0.1875, -0.3125),
                                       vec2(-0.3125, 0.3125), vec2(-0.4375, -0.0625), vec2(0.1875, 0.4375), vec2(0.4375, -0.4375));
            int m = 0;
            for (int k = 0; k < 8; k++) {
                if (textureLod(tex, v_uv + ux * at[k].x + uy * at[k].y, 0.0).a >= 0.4) {
                    m |= 1 << k;
                }
            }
            if (m == 0) {
                discard;
            }
            gl_SampleMask[0] = m;
        } else if (t.a < 0.25) {
            discard;
        }
        if (mode.y > 1.5 && mode.y < 2.5 && t.a < 0.75) {
            discard;
        }
        if (mode.y > 2.5 && t.a > 0.75) {
            discard;
        }
        c = c * t.rgb * 2.0;
    }
    if (mode.z > 0.5 && v_col.a > 0.25 && dot(fn, fn) > 0.0) {
        fn = normalize(fn);
        if (dot(fn, p) > 0.0) {
            fn = -fn;
        }
        float lit = v_col.a < 0.45 ? 1.0 : sunlit(p, fn, dot(fn, sn.xyz));
        if (lp.z > 1.5 && lp.z < 2.5) {
            o = vec4(lit, lit, lit, 1.0);
            return;
        }
        if (v_col.a < 0.75) {
            vec3 n = fn;
            float gloss = 0.0, metal = 0.0;
            if (dot(v_nrm, v_nrm) > 0.05) {
                n = normalize(v_nrm);
                if (dot(n, fn) < 0.0) {
                    n = -n;
                }
            }
            if (mode.y > 0.5) {
                vec4 s = texture(surf, v_uv);
                vec2 xy = (s.xy * 255.0 - 128.0) / 127.0;
                vec3 a = cross(py, n), b = cross(n, px);
                vec3 T = a * ux.x + b * uy.x, B = a * ux.y + b * uy.y;
                float m = max(dot(T, T), dot(B, B));
                float side = dot(n, cross(px, py)) < 0.0 ? -1.0 : 1.0;
                if (m > 0.0) {
                    n = normalize((T * xy.x - B * xy.y) * (side * inversesqrt(m)) + n * sqrt(clamp(1.0 - dot(xy, xy), 0.0, 1.0)));
                }
                gloss = s.z;
                metal = s.w;
                if (lp.z > 3.5) {
                    o = vec4(s.xyz, 1.0);
                    return;
                }
            }
            if (lp.z > 2.5) {
                o = vec4(n.x * 0.5 + 0.5, 0.5 - n.y * 0.5, 0.5 - n.z * 0.5, 1.0);
                return;
            }
            float ndl = dot(n, sn.xyz);
            vec3 base = c;
            vec3 h = normalize(sn.xyz - normalize(p));
            float spot = pow(clamp(dot(n, h), 0.0, 1.0), 8.0 + gloss * gloss * 120.0) * lit * step(0.0, ndl);
            c = base * (1.0 + vec3(1.5, 1.15, 0.65) * (clamp(ndl, 0.0, 1.0) * lit) + (v_col.a < 0.45 ? vec3(0.0) : torches(p, n)));
            c += spot * mix(vec3(0.3) * gloss, base * 2.5, metal);
            c = graded(c * 1.15, 1.3);
        } else {
            float sh = min(lit, smoothstep(-0.1, 0.25, dot(fn, sn.xyz)));
            c = graded(relit(clamp(c, 0.0, 1.0), fn) * mix(0.62, 1.0, sh) + clamp(c, 0.0, 1.0) * torches(p, fn), 1.1);
        }
    }
    // (with the remaster's look, a solid face's alpha says whether it's the world's: only that glows, post.frag)
    o = vec4(clamp(c, 0.0, 1.0), mode.z > 0.5 ? (v_col.a > 0.45 ? 1.0 : 0.0) : mode.x);
}
