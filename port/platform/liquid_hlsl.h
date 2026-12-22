/* The liquids of the remaster's look in HLSL, for gfx.c's fragment shader (FS_SRC): water with waves, what's about it seen in it and
   foam where it meets something, goo that folds and bubbles, lava's drifting crust, and a whirlpool. shaders/gfx.frag has the same in GLSL.
   liquid(): p the point in the view, fn its face's way up, tint its colour, kind 1 water, 2 goo, 3 lava, 4 a whirlpool, 5 still water, lit how much of
   the sun reaches it. wx, wy, wz take a point of the view to a place in the arena (across, up, away; gfx_liquid), so waves stay
   put as the view moves. lq: the time, 1 if there are the depths under the liquids (under) and the last picture (last) to be seen in them,
   and how much light plays on what's under water. skya and skyb: the sky they show, at the horizon and above. */
#define LIQUID_SRC \
    "#define X_AX normalize(wx.xyz)\n" \
    "#define Y_AX normalize(wy.xyz)\n" \
    "#define Z_AX normalize(wz.xyz)\n" \
    "float h1(float2 p) { p = frac(p * float2(0.1031, 0.1030)); p += dot(p, p.yx + 33.33); return frac((p.x + p.y) * p.x); }\n" \
    "float2 h2(float2 p) { float3 q = frac(p.xyx * float3(0.1031, 0.1030, 0.0973)); q += dot(q, q.yzx + 33.33); return frac((q.xx + q.yz) * q.zy); }\n" \
    "float3 nz(float2 p) {\n" \
    "  float2 i = floor(p), f = p - i, u = f * f * (3.0 - 2.0 * f), d = 6.0 * f * (1.0 - f);\n" \
    "  float a = h1(i), b = h1(i + float2(1.0, 0.0)), c = h1(i + float2(0.0, 1.0)), e = h1(i + float2(1.0, 1.0));\n" \
    "  float k = a - b - c + e;\n" \
    "  return float3(a + (b - a) * u.x + (c - a) * u.y + k * u.x * u.y, d.x * (b - a + k * u.y), d.y * (c - a + k * u.x));\n" \
    "}\n" \
    "float3 wave(float2 q, float2 dir, float len, float amp, float speed, float t) {\n" \
    "  float k = 6.2831853 / len, ph = dot(q, dir) * k + t * speed * sqrt(k * 90.0);\n" \
    "  float s = sin(ph) * 0.5 + 0.5, e = s * s;\n" \
    "  return float3(amp * e, dir * (amp * k * s * cos(ph)));\n" \
    "}\n" \
    "float3 sea(float2 q, float t, float fine) {\n" \
    "  float3 bend = nz(q / 1300.0 + 7.0);\n" \
    "  float2 r = q + (bend.yz - 0.0) * 160.0;\n" \
    "  float3 s = wave(r, float2(0.80, 0.60), 1450.0, 26.0, 1.0, t) + wave(r, float2(-0.55, 0.835), 930.0, 17.0, 1.05, t);\n" \
    "  s += wave(r, float2(0.96, -0.28), 560.0, 9.0, 1.1, t) + wave(r, float2(-0.94, -0.34), 370.0, 5.5, 1.15, t);\n" \
    "  float3 a = nz(q / 150.0 + float2(0.31, 0.22) * t) + nz(q / 118.0 - float2(0.27, -0.30) * t), b = nz(q / 52.0 + float2(-0.55, 0.42) * t) + nz(q / 43.0 + float2(0.5, 0.38) * t);\n" \
    "  s += float3(a.x * 5.0, a.yz * (9.0 / 134.0)) * fine;\n" \
    "  s.yz += b.yz * (2.6 / 47.0) * fine * fine;\n" \
    "  return s;\n" \
    "}\n" \
    "float caust(float2 q, float t) {\n" \
    "  float2 p = fmod(abs(q), 6.2831853) - 250.0, i = p;\n" \
    "  float c = 1.0;\n" \
    "  for (int n = 0; n < 4; n++) {\n" \
    "    float tt = t * (1.0 - 3.5 / float(n + 1));\n" \
    "    i = p + float2(cos(tt - i.x) + sin(tt + i.y), sin(tt - i.y) + cos(tt + i.x));\n" \
    "    c += 1.0 / length(float2(p.x / (sin(i.x + tt) / 0.005), p.y / (cos(i.y + tt) / 0.005)));\n" \
    "  }\n" \
    "  c = 1.17 - pow(c / 4.0, 1.4);\n" \
    "  return saturate(pow(abs(c), 8.0));\n" \
    "}\n" \
    "float eyed(float2 uv) {\n" \
    "  float d = under.SampleLevel(smp3, uv, 0.0) * 64.0;\n" \
    "  if (d > 63.9995) return 1e9;\n" \
    "  float n = d >= 63.0 ? 512.0 : 128.0;\n" \
    "  return n / (1.0 - frac(d) * (65536.0 - n) / 65536.0);\n" \
    "}\n" \
    "float2 seen(float3 p) { return float2((p.x / (view.y * p.z) + view.x + 1.0) * 0.5, (1.0 - view.z + p.y / (view.w * p.z)) * 0.5); }\n" \
    "/* what's seen in it that way: the last picture, where the way meets what's in the world, or else the sky */\n" \
    "float3 mirrored(float3 p, float3 r, float up) {\n" \
    "  float3 sky = lerp(skya.rgb, skyb.rgb, saturate(up * 1.6));\n" \
    "  float len = 45.0, ago = 0.0;\n" \
    "  if (lq.y > 0.5)\n" \
    "    for (int k = 0; k < 18; k++) {\n" \
    "      ago += len;\n" \
    "      len *= 1.24;\n" \
    "      float3 q = p + r * ago;\n" \
    "      if (q.z < 200.0) break;\n" \
    "      float2 uv = seen(q);\n" \
    "      if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) break;\n" \
    "      float d = q.z - eyed(uv);\n" \
    "      if (d > 0.0 && d < len * 1.1 + 60.0) {\n" \
    "        float3 a = p + r * (ago - len / 1.24), b = q;\n" \
    "        for (int j = 0; j < 4; j++) {\n" \
    "          float3 m = (a + b) * 0.5;\n" \
    "          if (m.z > eyed(seen(m))) b = m; else a = m;\n" \
    "        }\n" \
    "        uv = seen(b);\n" \
    "        float4 l = last.SampleLevel(smp4, uv, 0.0);\n" \
    "        float2 e = min(uv, 1.0 - uv);\n" \
    "        return lerp(sky, l.rgb, l.a * saturate(e.x * 12.0) * saturate(e.y * 12.0));\n" \
    "      }\n" \
    "    }\n" \
    "  return sky;\n" \
    "}\n" \
    "float3 liquid(float3 p, float3 fn, float3 tint, float kind, float lit) {\n" \
    "  float3 w = float3(dot(wx.xyz, p) + wx.w, dot(wy.xyz, p) + wy.w, dot(wz.xyz, p) + wz.w);\n" \
    "  float3 v = normalize(-p);\n" \
    "  float t = lq.x, fine = saturate(1.35 - p.z / 13000.0);\n" \
    "  float2 q = w.xz;\n" \
    "  float3 X = X_AX, Y = Y_AX, Z = Z_AX;\n" \
    "  /* how deep it is there: what's behind it, along the way it's seen */\n" \
    "  float2 uv = seen(p);\n" \
    "  float behind = lq.y > 0.5 ? eyed(uv) - p.z : 1e9;\n" \
    "  float deep = behind < 1e8 ? max(behind, 0.0) / p.z * length(p) * max(dot(v, Y), 0.05) : 1e5;\n" \
    "  float3 sun3 = sc.rgb;\n" \
    "  if (kind > 2.5 && kind < 3.5) {\n" \
    "    /* lava: plates of crust, drifting, with what's hot between them */\n" \
    "    float3 a = nz(q / 700.0 + float2(0.02, 0.05) * t), b = nz(q / 260.0 - float2(0.05, 0.03) * t);\n" \
    "    float2 g = q / 330.0 + float2(0.05, -0.035) * t + a.yz * 0.22 + b.yz * 0.07, i = floor(g), f = g - i;\n" \
    "    float f1 = 8.0, f2 = 8.0;\n" \
    "    float2 at1 = 0.0;\n" \
    "    float id = 0.0;\n" \
    "    for (int y = -1; y <= 1; y++)\n" \
    "      for (int x = -1; x <= 1; x++) {\n" \
    "        float2 c = float2(x, y), o = h2(i + c);\n" \
    "        o = 0.5 + 0.42 * sin(t * 0.35 + 6.2831 * o);\n" \
    "        float2 d = c + o - f;\n" \
    "        float l = dot(d, d);\n" \
    "        if (l < f1) { f2 = f1; f1 = l; at1 = d; id = h1(i + c + 3.7); } else if (l < f2) f2 = l;\n" \
    "      }\n" \
    "    float gap = sqrt(f2) - sqrt(f1);\n" \
    "    float hot = 1.0 - smoothstep(0.02, 0.13 + 0.10 * b.x, gap);\n" \
    "    float glow = exp(-gap * 5.0) * (0.75 + 0.25 * sin(t * 1.3 + id * 6.28));\n" \
    "    float shore = exp(-deep / 26.0);\n" \
    "    hot = saturate(hot + shore * 0.55 + smoothstep(0.66, 0.95, a.x) * 0.35);\n" \
    "    float grain = nz(q / 46.0).x * 0.5 + nz(q / 19.0).x * 0.5 * fine;\n" \
    "    float3 crust = lerp(float3(0.10, 0.045, 0.035), float3(0.24, 0.13, 0.10), grain) * (0.6 + 0.5 * id);\n" \
    "    float3 n = normalize(Y + (X * -at1.x + Z * -at1.y) * 0.25);\n" \
    "    crust *= 0.7 + 0.8 * saturate(dot(n, sun)) * lit;\n" \
    "    float3 fire = lerp(tint * float3(0.90, 0.32, 0.12), tint * float3(1.1, 1.12, 0.8), saturate(hot * hot * (0.35 + 0.8 * b.x)));\n" \
    "    return crust + tint * float3(0.75, 0.22, 0.06) * glow * 0.85 + (fire * 1.1 - crust) * hot;\n" \
    "  }\n" \
    "  if (kind > 1.5 && kind < 2.5) {\n" \
    "    /* goo: thick, folding over itself, with bubbles that swell and burst */\n" \
    "    float3 a = nz(q / 820.0 + float2(0.035, 0.05) * t), b = nz(q / 300.0 + a.yz * 0.55 - float2(0.06, 0.045) * t), c = nz(q / 120.0 + b.yz * 0.5 + float2(0.05, -0.08) * t);\n" \
    "    float h = a.x * 0.45 + b.x * 0.40 + c.x * 0.15;\n" \
    "    float2 slope = b.yz * 0.62 + c.yz * 0.30 * fine + a.yz * 0.3;\n" \
    "    float vein = pow(saturate(1.0 - abs(b.x - c.x) * 2.4), 5.0), bub = 0.0, film = 0.0;\n" \
    "    for (int m = 0; m < 2; m++) {\n" \
    "      float size = m == 0 ? 430.0 : 210.0;\n" \
    "      float2 g = q / size + float2(3.3, 7.1) * float(m), i = floor(g), f = g - i;\n" \
    "      for (int y = -1; y <= 1; y++)\n" \
    "        for (int x = -1; x <= 1; x++) {\n" \
    "          float2 cc = float2(x, y), o = h2(i + cc + 11.0 * float(m));\n" \
    "          float k = h1(i + cc + 5.1), life = frac(t * (0.16 + 0.2 * k) + k * 7.0);\n" \
    "          if (k > 0.55) continue;\n" \
    "          float r = 0.21 * (0.5 + k) * smoothstep(0.0, 0.8, life);\n" \
    "          float2 d = cc + 0.15 + 0.7 * o - f;\n" \
    "          float l = length(d);\n" \
    "          if (life < 0.9 && l < r) {\n" \
    "            float z = sqrt(max(r * r - l * l, 0.0)) / r;\n" \
    "            slope = -d / r * (1.6 / (z + 0.35)) * -1.0;\n" \
    "            bub = 1.0;\n" \
    "            film = 1.0 - z;\n" \
    "          } else if (life >= 0.9) {\n" \
    "            float ring = r * (1.0 + (life - 0.9) * 6.0);\n" \
    "            slope += d / max(l, 0.001) * exp(-pow((l - ring) * 22.0, 2.0)) * (1.0 - life) * 14.0;\n" \
    "          }\n" \
    "        }\n" \
    "    }\n" \
    "    float3 n = normalize(Y - (X * slope.x + Z * slope.y) * 0.55);\n" \
    "    float ndl = saturate(dot(n, sun)), fr = pow(1.0 - saturate(dot(n, v)), 3.0);\n" \
    "    float3 c0 = tint * lerp(0.30, 0.95, smoothstep(0.25, 0.75, h)) + tint * vein * 0.35;\n" \
    "    c0 *= 0.75 + 0.45 * ndl * (0.4 + 0.6 * lit);\n" \
    "    c0 += tint * film * 0.7 + (tint * 0.6 + 0.12) * exp(-deep / 70.0);\n" \
    "    float3 hv = normalize(sun + v);\n" \
    "    c0 += (tint * 0.5 + 0.5) * (pow(saturate(dot(n, hv)), 90.0) * 0.9 + fr * 0.10) * (0.35 + 0.65 * lit);\n" \
    "    return lerp(c0, mirrored(p, reflect(-v, n), dot(reflect(-v, n), Y)), 0.06 + 0.22 * fr);\n" \
    "  }\n" \
    "  /* water; and a whirlpool, whose water goes round its middle, faster the nearer */\n" \
    "  float3 s;\n" \
    "  float3 base = Y;\n" \
    "  float foam2 = 0.0;\n" \
    "  bool pond = kind > 4.5;\n" \
    "  if (kind > 3.5 && !pond) {\n" \
    "    float r = max(length(q), 1.0), an = atan2(q.y, q.x), sp = 0.30 + 900.0 / (r + 500.0);\n" \
    "    base = dot(fn, Y) < 0.0 ? -fn : fn;\n" \
    "    float n1 = 0.0, n2 = 0.0;\n" \
    "    float2 g = 0.0;\n" \
    "    for (int k = 0; k < 2; k++) {\n" \
    "      float ph = frac(t * 0.08 + 0.5 * float(k)), wgt = 1.0 - abs(2.0 * ph - 1.0);\n" \
    "      float aa = an + sp * (ph - 0.5) * 7.0 - log(r) * 1.6;\n" \
    "      float2 u = float2(aa * 2.546479, r / 420.0);\n" \
    "      float3 e = nz(float2(cos(aa), sin(aa)) * 3.2 + r / 520.0) * 0.6 + nz(float2(cos(aa), sin(aa)) * (r / 170.0) + r / 90.0) * 0.4;\n" \
    "      n1 += e.x * wgt;\n" \
    "      g += e.yz * wgt;\n" \
    "    }\n" \
    "    s = float3(n1 * 30.0, g * 0.16);\n" \
    "    float arm = sin(an * 5.0 + log(r) * 11.0 + t * 1.5 + n1 * 3.0) * 0.5 + 0.5;\n" \
    "    foam2 = smoothstep(0.50, 0.95, arm * arm * (0.35 + n1)) * 0.9;\n" \
    "    s.x += arm * 14.0;\n" \
    "  } else {\n" \
    "    s = sea(q, t, fine);\n" \
    "    if (pond) s = float3(24.0 + (s.x - 24.0) * 0.3, s.yz * 0.42);\n" \
    "  }\n" \
    "  float3 n = normalize(base - (X * s.y + Z * s.z));\n" \
    "  float3 soft = normalize(base - (X * s.y + Z * s.z) * 0.45);\n" \
    "  float shore = exp(-deep / 170.0);\n" \
    "  float rough = nz(q / 95.0 + float2(0.12, 0.09) * t).x * 0.6 + nz(q / 38.0 - float2(0.15, 0.2) * t).x * 0.4;\n" \
    "  float lap = sin(deep / 34.0 - t * 1.7 + rough * 5.0) * 0.5 + 0.5;\n" \
    "  float foam = smoothstep(0.52, 0.72, shore * (0.62 + 0.38 * lap) + (rough - 0.5) * 0.55) * step(deep, 900.0);\n" \
    "  float crest = saturate((s.x - 27.0) / 26.0);\n" \
    "  if (pond) crest = 0.25;\n" \
    "  foam = max(foam, smoothstep(0.66, 1.0, crest * 0.75 + rough * 0.6 - 0.12) * (pond ? 0.0 : 0.38) * fine);\n" \
    "  foam = max(foam, foam2 * 0.55);\n" \
    "  float3 deepc = tint * lerp(0.62, 1.0, crest * 0.7 + 0.2), shal = saturate(tint * 1.55 + float3(0.02, 0.10, 0.09));\n" \
    "  float3 c = lerp(deepc, shal, saturate(shore * 0.9 + crest * 0.25));\n" \
    "  float net = caust(q / 250.0 + s.yz * 0.9, t * 0.55);\n" \
    "  c += shal * net * (0.20 + 0.35 * shore) * fine;\n" \
    "  float ndl = saturate(dot(n, sun)), day = saturate(dot(sun3, float3(0.33, 0.33, 0.33)));\n" \
    "  c *= (0.72 + 0.22 * day) + 0.5 * day * ndl * lit;\n" \
    "  float fr = 0.03 + 0.75 * pow(1.0 - saturate(dot(soft, v)), 4.0);\n" \
    "  float3 r = reflect(-v, soft);\n" \
    "  if (dot(r, Y) < 0.02) r = normalize(r + Y * (0.02 - dot(r, Y)));\n" \
    "  c = lerp(c, mirrored(p, r, dot(r, Y)), saturate(fr + 0.05));\n" \
    "  float3 hv = normalize(sun + v);\n" \
    "  float glint = pow(saturate(dot(n, hv)), 260.0) * 2.4 + pow(saturate(dot(n, hv)), 36.0) * 0.16;\n" \
    "  c += (sun3 * 0.55 + 0.25) * glint * lit;\n" \
    "  float3 white = lerp(float3(0.80, 0.90, 0.95), float3(1.0, 1.0, 1.0), day) * (0.42 + 0.45 * day + 0.25 * day * lit) + tint * 0.15;\n" \
    "  return lerp(c, white, foam * 0.88);\n" \
    "}\n" \
    ""
