#version 450
// The renderer's fragment shader for Vulkan, gfx.c's FS_SRC (HLSL, for Direct3D 12) the same in GLSL: see there for mode, view, the
// sun's rows (l0, l1, l2, lp, sn), the torches' lights (la, lc) and what a vertex's alpha says. SDL3's GPU API puts a fragment shader's samplers in set 2 and its
// uniform buffers in set 3. make.sh compiles it to SPIR-V, gfx_frag.h.
layout(set = 2, binding = 0) uniform sampler2D tex;
layout(set = 2, binding = 1) uniform sampler2D surf;
layout(set = 2, binding = 2) uniform sampler2DShadow shade;
layout(set = 2, binding = 3) uniform sampler2D under;
layout(set = 2, binding = 4) uniform sampler2D last;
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
    vec4 sc;
    vec4 wx;
    vec4 wy;
    vec4 wz;
    vec4 lq;
    vec4 skya;
    vec4 skyb;
};
layout(location = 0) centroid in vec2 v_uv;
layout(location = 1) centroid in vec4 v_col;
layout(location = 2) in vec3 v_at;
layout(location = 3) in vec4 v_nrm;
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
    // (what's far behind an arena is a painted sky: a mountain's shadow doesn't fall on it, nor its own)
    return mix(sum / 9.0, 1.0, smoothstep(10500.0, 13000.0, p.z));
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

// LIQUIDS: gfx.c's liquid_hlsl.h in GLSL (see there)
#define saturate(x) clamp(x, 0.0, 1.0)
#define X_AX normalize(wx.xyz)
#define Y_AX normalize(wy.xyz)
#define Z_AX normalize(wz.xyz)
float h1(vec2 p) { p = fract(p * vec2(0.1031, 0.1030)); p += dot(p, p.yx + 33.33); return fract((p.x + p.y) * p.x); }
vec2 h2(vec2 p) { vec3 q = fract(p.xyx * vec3(0.1031, 0.1030, 0.0973)); q += dot(q, q.yzx + 33.33); return fract((q.xx + q.yz) * q.zy); }
vec3 nz(vec2 p) {
  vec2 i = floor(p), f = p - i, u = f * f * (3.0 - 2.0 * f), d = 6.0 * f * (1.0 - f);
  float a = h1(i), b = h1(i + vec2(1.0, 0.0)), c = h1(i + vec2(0.0, 1.0)), e = h1(i + vec2(1.0, 1.0));
  float k = a - b - c + e;
  return vec3(a + (b - a) * u.x + (c - a) * u.y + k * u.x * u.y, d.x * (b - a + k * u.y), d.y * (c - a + k * u.x));
}
vec3 wave(vec2 q, vec2 dir, float len, float amp, float speed, float t) {
  float k = 6.2831853 / len, ph = dot(q, dir) * k + t * speed * sqrt(k * 90.0);
  float s = sin(ph) * 0.5 + 0.5, e = s * s;
  return vec3(amp * e, dir * (amp * k * s * cos(ph)));
}
vec3 sea(vec2 q, float t, float fine) {
  vec3 bend = nz(q / 1300.0 + 7.0);
  vec2 r = q + (bend.yz - 0.0) * 160.0;
  vec3 s = wave(r, vec2(0.80, 0.60), 1450.0, 26.0, 1.0, t) + wave(r, vec2(-0.55, 0.835), 930.0, 17.0, 1.05, t);
  s += wave(r, vec2(0.96, -0.28), 560.0, 9.0, 1.1, t) + wave(r, vec2(-0.94, -0.34), 370.0, 5.5, 1.15, t);
  vec3 a = nz(q / 150.0 + vec2(0.31, 0.22) * t) + nz(q / 118.0 - vec2(0.27, -0.30) * t), b = nz(q / 52.0 + vec2(-0.55, 0.42) * t) + nz(q / 43.0 + vec2(0.5, 0.38) * t);
  s += vec3(a.x * 5.0, a.yz * (9.0 / 134.0)) * fine;
  s.yz += b.yz * (2.6 / 47.0) * fine * fine;
  return s;
}
float caust(vec2 q, float t) {
  vec2 p = mod(abs(q), 6.2831853) - 250.0, i = p;
  float c = 1.0;
  for (int n = 0; n < 4; n++) {
    float tt = t * (1.0 - 3.5 / float(n + 1));
    i = p + vec2(cos(tt - i.x) + sin(tt + i.y), sin(tt - i.y) + cos(tt + i.x));
    c += 1.0 / length(vec2(p.x / (sin(i.x + tt) / 0.005), p.y / (cos(i.y + tt) / 0.005)));
  }
  c = 1.17 - pow(c / 4.0, 1.4);
  return saturate(pow(abs(c), 8.0));
}
float eyed(vec2 uv) {
  float d = textureLod(under, uv, 0.0).r * 64.0;
  if (d > 63.9995) return 1e9;
  float n = d >= 63.0 ? 512.0 : 128.0;
  return n / (1.0 - fract(d) * (65536.0 - n) / 65536.0);
}
vec2 seen(vec3 p) { return vec2((p.x / (view.y * p.z) + view.x + 1.0) * 0.5, (1.0 - view.z + p.y / (view.w * p.z)) * 0.5); }
// what's seen in it that way: the last picture, where the way meets what's in the world, or else the sky
vec3 mirrored(vec3 p, vec3 r, float up) {
  vec3 sky = mix(skya.rgb, skyb.rgb, saturate(up * 1.6));
  float len = 45.0, ago = 0.0;
  if (lq.y > 0.5)
    for (int k = 0; k < 18; k++) {
      ago += len;
      len *= 1.24;
      vec3 q = p + r * ago;
      if (q.z < 200.0) break;
      vec2 uv = seen(q);
      if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) break;
      float d = q.z - eyed(uv);
      if (d > 0.0 && d < len * 1.1 + 60.0) {
        vec3 a = p + r * (ago - len / 1.24), b = q;
        for (int j = 0; j < 4; j++) {
          vec3 m = (a + b) * 0.5;
          if (m.z > eyed(seen(m))) b = m; else a = m;
        }
        uv = seen(b);
        vec4 l = textureLod(last, uv, 0.0);
        vec2 e = min(uv, 1.0 - uv);
        return mix(sky, l.rgb, l.a * saturate(e.x * 12.0) * saturate(e.y * 12.0));
      }
    }
  return sky;
}
vec3 liquid(vec3 p, vec3 fn, vec3 tint, float kind, float lit) {
  vec3 w = vec3(dot(wx.xyz, p) + wx.w, dot(wy.xyz, p) + wy.w, dot(wz.xyz, p) + wz.w);
  vec3 v = normalize(-p);
  float t = lq.x, fine = saturate(1.35 - p.z / 13000.0);
  vec2 q = w.xz;
  vec3 X = X_AX, Y = Y_AX, Z = Z_AX;
  // how deep it is there: what's behind it, along the way it's seen
  vec2 uv = seen(p);
  float behind = lq.y > 0.5 ? eyed(uv) - p.z : 1e9;
  float deep = behind < 1e8 ? max(behind, 0.0) / p.z * length(p) * max(dot(v, Y), 0.05) : 1e5;
  vec3 sun3 = sc.rgb;
  if (kind > 2.5 && kind < 3.5) {
    // lava: plates of crust, drifting, with what's hot between them
    vec3 a = nz(q / 700.0 + vec2(0.02, 0.05) * t), b = nz(q / 260.0 - vec2(0.05, 0.03) * t);
    vec2 g = q / 330.0 + vec2(0.05, -0.035) * t + a.yz * 0.22 + b.yz * 0.07, i = floor(g), f = g - i;
    float f1 = 8.0, f2 = 8.0;
    vec2 at1 = vec2(0.0);
    float id = 0.0;
    for (int y = -1; y <= 1; y++)
      for (int x = -1; x <= 1; x++) {
        vec2 c = vec2(x, y), o = h2(i + c);
        o = 0.5 + 0.42 * sin(t * 0.35 + 6.2831 * o);
        vec2 d = c + o - f;
        float l = dot(d, d);
        if (l < f1) { f2 = f1; f1 = l; at1 = d; id = h1(i + c + 3.7); } else if (l < f2) f2 = l;
      }
    float gap = sqrt(f2) - sqrt(f1);
    float hot = 1.0 - smoothstep(0.02, 0.13 + 0.10 * b.x, gap);
    float glow = exp(-gap * 5.0) * (0.75 + 0.25 * sin(t * 1.3 + id * 6.28));
    float shore = exp(-deep / 26.0);
    hot = saturate(hot + shore * 0.55 + smoothstep(0.66, 0.95, a.x) * 0.35);
    float grain = nz(q / 46.0).x * 0.5 + nz(q / 19.0).x * 0.5 * fine;
    vec3 crust = mix(vec3(0.10, 0.045, 0.035), vec3(0.24, 0.13, 0.10), grain) * (0.6 + 0.5 * id);
    vec3 n = normalize(Y + (X * -at1.x + Z * -at1.y) * 0.25);
    crust *= 0.7 + 0.8 * saturate(dot(n, sn.xyz)) * lit;
    vec3 fire = mix(tint * vec3(0.90, 0.32, 0.12), tint * vec3(1.1, 1.12, 0.8), saturate(hot * hot * (0.35 + 0.8 * b.x)));
    return crust + tint * vec3(0.75, 0.22, 0.06) * glow * 0.85 + (fire * 1.1 - crust) * hot;
  }
  if (kind > 1.5 && kind < 2.5) {
    // goo: thick, folding over itself, with bubbles that swell and burst
    vec3 a = nz(q / 820.0 + vec2(0.035, 0.05) * t), b = nz(q / 300.0 + a.yz * 0.55 - vec2(0.06, 0.045) * t), c = nz(q / 120.0 + b.yz * 0.5 + vec2(0.05, -0.08) * t);
    float h = a.x * 0.45 + b.x * 0.40 + c.x * 0.15;
    vec2 slope = b.yz * 0.62 + c.yz * 0.30 * fine + a.yz * 0.3;
    float vein = pow(saturate(1.0 - abs(b.x - c.x) * 2.4), 5.0), bub = 0.0, film = 0.0;
    for (int m = 0; m < 2; m++) {
      float size = m == 0 ? 430.0 : 210.0;
      vec2 g = q / size + vec2(3.3, 7.1) * float(m), i = floor(g), f = g - i;
      for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) {
          vec2 cc = vec2(x, y), o = h2(i + cc + 11.0 * float(m));
          float k = h1(i + cc + 5.1), life = fract(t * (0.16 + 0.2 * k) + k * 7.0);
          if (k > 0.55) continue;
          float r = 0.21 * (0.5 + k) * smoothstep(0.0, 0.8, life);
          vec2 d = cc + 0.15 + 0.7 * o - f;
          float l = length(d);
          if (life < 0.9 && l < r) {
            float z = sqrt(max(r * r - l * l, 0.0)) / r;
            slope = -d / r * (1.6 / (z + 0.35)) * -1.0;
            bub = 1.0;
            film = 1.0 - z;
          } else if (life >= 0.9) {
            float ring = r * (1.0 + (life - 0.9) * 6.0);
            slope += d / max(l, 0.001) * exp(-pow((l - ring) * 22.0, 2.0)) * (1.0 - life) * 14.0;
          }
        }
    }
    vec3 n = normalize(Y - (X * slope.x + Z * slope.y) * 0.55);
    float ndl = saturate(dot(n, sn.xyz)), fr = pow(1.0 - saturate(dot(n, v)), 3.0);
    vec3 c0 = tint * mix(0.30, 0.95, smoothstep(0.25, 0.75, h)) + tint * vein * 0.35;
    c0 *= 0.75 + 0.45 * ndl * (0.4 + 0.6 * lit);
    c0 += tint * film * 0.7 + (tint * 0.6 + 0.12) * exp(-deep / 70.0);
    vec3 hv = normalize(sn.xyz + v);
    c0 += (tint * 0.5 + 0.5) * (pow(saturate(dot(n, hv)), 90.0) * 0.9 + fr * 0.10) * (0.35 + 0.65 * lit);
    return mix(c0, mirrored(p, reflect(-v, n), dot(reflect(-v, n), Y)), 0.06 + 0.22 * fr);
  }
  // water; and a whirlpool, whose water goes round its middle, faster the nearer
  vec3 s;
  vec3 base = Y;
  float foam2 = 0.0;
  bool pond = kind > 4.5;
  if (kind > 3.5 && !pond) {
    float r = max(length(q), 1.0), an = atan(q.y, q.x), sp = 0.30 + 900.0 / (r + 500.0);
    base = dot(fn, Y) < 0.0 ? -fn : fn;
    float n1 = 0.0, n2 = 0.0;
    vec2 g = vec2(0.0);
    for (int k = 0; k < 2; k++) {
      float ph = fract(t * 0.08 + 0.5 * float(k)), wgt = 1.0 - abs(2.0 * ph - 1.0);
      float aa = an + sp * (ph - 0.5) * 7.0 - log(r) * 1.6;
      vec2 u = vec2(aa * 2.546479, r / 420.0);
      vec3 e = nz(vec2(cos(aa), sin(aa)) * 3.2 + r / 520.0) * 0.6 + nz(vec2(cos(aa), sin(aa)) * (r / 170.0) + r / 90.0) * 0.4;
      n1 += e.x * wgt;
      g += e.yz * wgt;
    }
    s = vec3(n1 * 30.0, g * 0.16);
    float arm = sin(an * 5.0 + log(r) * 11.0 + t * 1.5 + n1 * 3.0) * 0.5 + 0.5;
    foam2 = smoothstep(0.50, 0.95, arm * arm * (0.35 + n1)) * 0.9;
    s.x += arm * 14.0;
  } else {
    s = sea(q, t, fine);
    if (pond) s = vec3(24.0 + (s.x - 24.0) * 0.3, s.yz * 0.42);
  }
  vec3 n = normalize(base - (X * s.y + Z * s.z));
  vec3 soft = normalize(base - (X * s.y + Z * s.z) * 0.45);
  float shore = exp(-deep / 170.0);
  float rough = nz(q / 95.0 + vec2(0.12, 0.09) * t).x * 0.6 + nz(q / 38.0 - vec2(0.15, 0.2) * t).x * 0.4;
  float lap = sin(deep / 34.0 - t * 1.7 + rough * 5.0) * 0.5 + 0.5;
  float foam = smoothstep(0.52, 0.72, shore * (0.62 + 0.38 * lap) + (rough - 0.5) * 0.55) * step(deep, 900.0);
  float crest = saturate((s.x - 27.0) / 26.0);
  if (pond) crest = 0.25;
  foam = max(foam, smoothstep(0.66, 1.0, crest * 0.75 + rough * 0.6 - 0.12) * (pond ? 0.0 : 0.38) * fine);
  foam = max(foam, foam2 * 0.55);
  vec3 deepc = tint * mix(0.62, 1.0, crest * 0.7 + 0.2), shal = saturate(tint * 1.55 + vec3(0.02, 0.10, 0.09));
  vec3 c = mix(deepc, shal, saturate(shore * 0.9 + crest * 0.25));
  float net = caust(q / 250.0 + s.yz * 0.9, t * 0.55);
  c += shal * net * (0.20 + 0.35 * shore) * fine;
  float ndl = saturate(dot(n, sn.xyz)), day = saturate(dot(sun3, vec3(0.33, 0.33, 0.33)));
  c *= (0.72 + 0.22 * day) + 0.5 * day * ndl * lit;
  float fr = 0.03 + 0.75 * pow(1.0 - saturate(dot(soft, v)), 4.0);
  vec3 r = reflect(-v, soft);
  if (dot(r, Y) < 0.02) r = normalize(r + Y * (0.02 - dot(r, Y)));
  c = mix(c, mirrored(p, r, dot(r, Y)), saturate(fr + 0.05));
  vec3 hv = normalize(sn.xyz + v);
  float glint = pow(saturate(dot(n, hv)), 260.0) * 2.4 + pow(saturate(dot(n, hv)), 36.0) * 0.16;
  c += (sun3 * 0.55 + 0.25) * glint * lit;
  vec3 white = mix(vec3(0.80, 0.90, 0.95), vec3(1.0, 1.0, 1.0), day) * (0.42 + 0.45 * day + 0.25 * day * lit) + tint * 0.15;
  return mix(c, white, foam * 0.88);
}
// LIQUIDS END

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
        float kind = round(-v_nrm.w * 127.0);
        if (kind > 0.5 && kind < 90.0) {
            if (lp.z > 2.5) {
                o = vec4(0.5, 1.0, 0.5, 1.0);
                return;
            }
            if (dot(v_nrm.xyz, v_nrm.xyz) > 0.05) {
                fn = normalize(v_nrm.xyz);
            }
            o = vec4(clamp(graded(liquid(p, fn, v_col.rgb, kind, lit) * (1.0 + 0.6 * torches(p, fn)), 1.12), 0.0, 1.0), 1.0);
            return;
        }
        if (lq.z > 0.0) {
            // the light that plays on what's under water
            vec3 wp = vec3(dot(wx.xyz, p) + wx.w, 0.0, dot(wz.xyz, p) + wz.w);
            float play = caust(wp.xz / 210.0, lq.x * 0.6) + 0.6 * caust(wp.zx / 330.0 + 2.0, lq.x * 0.45);
            c *= 1.0 + lq.z * (play * 1.6 - 0.12) * clamp(dot(fn, normalize(wy.xyz)) * 1.2, 0.0, 1.0) * clamp(1.5 - p.z / 11000.0, 0.0, 1.0);
        }
        if (v_col.a < 0.75) {
            vec3 n = fn;
            float gloss = 0.0, metal = 0.0;
            if (dot(v_nrm.xyz, v_nrm.xyz) > 0.05) {
                n = normalize(v_nrm.xyz);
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
            c = base * (1.0 + sc.rgb * (clamp(ndl, 0.0, 1.0) * lit) + (v_col.a < 0.45 ? vec3(0.0) : torches(p, n)));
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
