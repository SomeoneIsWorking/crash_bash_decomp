/* The native renderer on SDL3's GPU API (gfx.h). On Windows it runs on Direct3D 12, with its shaders compiled from the HLSL here by
 * d3dcompiler_47.dll, which comes with Windows; on Linux on Vulkan, with the same shaders in GLSL compiled ahead to SPIR-V; on the Mac on
 * Metal, with those made into MSL (shaders/, make.sh). */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(_WIN32) && !defined(__APPLE__)
#include <vulkan/vulkan.h> /* to say why there's no Vulkan device, when there isn't (vulkan_lacks) */
#endif
#include <SDL3/SDL.h>
#if !defined(_WIN32) && !defined(__APPLE__)
#include <SDL3/SDL_vulkan.h>
#endif
#include "platform.h"
#include "gfx.h"
#include "launcher.h"
#include "texpack.h"
#include "touch.h"
#include "upscale.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

/* Each system's own GPU API */
#if defined(_WIN32)
#define GPU_SHADERS SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXBC_BOOLEAN
#define GPU_DRIVER "direct3d12"
#define GPU_NEEDS "Crash Bash needs a graphics card with Direct3D 12."
#elif defined(__APPLE__)
#define GPU_SHADERS SDL_PROP_GPU_DEVICE_CREATE_SHADERS_MSL_BOOLEAN
#define GPU_DRIVER "metal"
#define GPU_NEEDS "Crash Bash needs a graphics card with Metal."
#else
#define GPU_SHADERS SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN
#define GPU_DRIVER "vulkan"
#define GPU_VULKAN
#ifdef __ANDROID__
#define GPU_NEEDS "Crash Bash can't use this device's graphics (Vulkan)."
#else
#define GPU_NEEDS "Crash Bash needs a graphics card with Vulkan."
#endif
#endif

#if defined(BASH_REMASTER) && !defined(__ANDROID__)
/* the remaster layer's models are another game's, of far more faces: a hero's 14,000, and an arena of its pieces 100,000 more. Not
   on a phone, where it's memory for a look that needs a console game's files */
#define MAX_TRIS 320000
#else
#define MAX_TRIS 100000
#endif
#define ATLAS_NORMAL 4096
#define ATLAS_BIG 8192 /* 4X is 16 times the texels, the biggest level's being about 5% of the normal atlas, and a pack's can be any size */
#define MAX_TEXTURES 16384
#define MAX_CLIPS 64
#define MAX_DIRTY 1024
#define ATLAS_UPLOAD_BYTES (32 * 1024 * 1024)

typedef struct {
    float x, y, z, w;
    float u, v;
    uint32_t rgba;
    signed char n[4]; /* its normal in the view, for the remaster's light (gfx_normals); all 0 for none */
} GpuVert;

typedef struct {
    float x, y, w;
} GfxPos;

typedef struct {
    GfxVert v[3];
    GfxPos from[3]; /* where it was in the game's last frame, if moving */
    const GfxTex *tex;
    uint64_t object;
    uint64_t owner; /* the object drawing it, whichever mesh (gfx_mark_owner), or 0 */
    int face;
    int key;
    short blend;
    short clip;
    char depth;
    char moving;
    signed char wind; /* a model's face: which way it shows, or 0 for either way */
    char hidden;
    char mesh;
    char shows; /* a hero or a hero's picture, for the launcher's examples (gfx_mark_shows) */
    char lit;   /* for the remaster's light (gfx_relight): 2 the game's own face in the world, 1 one lit already, 0 flat (the HUD),
                   3 one that's turned from the eye and only casts its shadow, 4 one of the remaster's that isn't in the world (a
                   model in the HUD, gfx_unlit): the sun's on it, but it's in no shadow and casts none */
    signed char n[3][3]; /* its corners' normals in the view (gfx_normals), or all 0 */
    unsigned char sway[3]; /* how much each corner sways in the wind, of 127 (gfx_sway) */
    char given;          /* where it was last frame came with it (gfx_was): it isn't looked for */
} Tri;

typedef struct {
    const void *pixels, *palette;
    int w, h, bpp;
    int factor;
    int icon;
    uint64_t hash;
    GfxTex t;
} Cached;

static SDL_Window *Window;
static SDL_GPUDevice *Device;
static int DepthClip;    /* the device has no depth clamping (make_device) */
static int WithoutClamp; /* a test run: as if it had none */
static SDL_GPUTexture *Target, *Base, *Depth, *Atlas;
static SDL_GPUTexture *Multisampled; /* with anti-aliasing: what's drawn to, and resolved to Target */
static SDL_GPUSampleCount Samples = SDL_GPU_SAMPLECOUNT_1;
static SDL_GPUShader *ShaderV, *ShaderF;
static SDL_GPUSampler *Sampler, *SamplerSmooth;
/* The remaster's sun (gfx_relight): what it reaches is drawn first into ShadowMap, as the sun sees it, and a point of the picture
   is in its light if nothing there is nearer the sun. SurfTex is a second atlas, half the size of the first: what the surface is
   like at each texel of a picture of the remaster's (gfx_texture_art_lit). The small ones stand in until they're wanted. */
#define SHADOW_SIZE 4096
static SDL_GPUShader *ShadowV, *ShadowF;
static SDL_GPUGraphicsPipeline *PipeShadow;
static SDL_GPUSampler *SamplerShadow;
static SDL_GPUTexture *ShadowMap, *ShadowNone, *SurfTex, *SurfNone;
static SDL_GPUTransferBuffer *SurfXfer;
#define SURF_UPLOAD_BYTES (4 * 1024 * 1024)
#define SURF_FLAT 0x00008080u /* no slope, not glossy, no metal */
static uint8_t *SurfPixels;
static SDL_Rect *SurfDirty;
static int NumSurfDirty, SurfDirtyRoom, SurfNoneUp;
static int ShadowOn;         /* the shown frame has something for the sun to reach */
static float ShadowBox[5];   /* what the map covers, in the sun's own axes: x and y from, how far across both, depth from and to */
static unsigned ShadowSerial = ~0u; /* the frame that's of */
static int Smooth;
static SDL_GPUBuffer *VertexBuf;
static SDL_GPUTransferBuffer *VertexXfer, *AtlasXfer, *ShotXfer;
/* solid or textured for each blend, by how the fragment shader is told to treat alpha */
static SDL_GPUGraphicsPipeline *PipeOpaque, *PipeDepth, *PipeHalf, *PipeAdd, *PipeSub, *PipeQuarter, *PipeGlow;
/* The remaster's glow (gfx_relight; draw_glow): the bright parts of the world in the picture, spread out and put back over it, into
   Glow, which is then what's shown. Bloom A and B are a quarter of the picture's size each way, C and D a sixteenth. */
static SDL_GPUShader *PostV, *PostF;
static SDL_GPUGraphicsPipeline *PipePost;
static SDL_GPUSampler *SamplerPost;
static SDL_GPUTexture *Glow, *BloomA, *BloomB, *BloomC, *BloomD;
static int GlowW, GlowH;
/* The remaster's light on the whole picture (draw_glow's last step, LIGHT_FS_SRC): the world's depths from the eye (EyeDepth, drawn
   by draw_eye as the sun's map is), how open each point is to the sky from them (AoA, AoB: half the picture's size each way), and
   the haze the frame asked for (gfx_haze: from, to, how much, its colour), the frame being drawn's and the shown one's */
static SDL_GPUShader *EyeV, *LightF;
static SDL_GPUGraphicsPipeline *PipeEye, *PipeLight;
static SDL_GPUSampler *SamplerNear;
static SDL_GPUTexture *EyeDepth, *AoA, *AoB;
/* The liquids (gfx_liquid; liquid_hlsl.h): the world's depths without them, the last picture for what's seen in them, whether the
   frame being drawn and the shown one have any, and where the arena is in their views: the rows from a view's place to the arena's
   across, up and away, this frame's and the shown one's and the one before's, the sky's two colours, and how much light plays under water */
static SDL_GPUTexture *UnderDepth, *LastPicture;
static int HaveLiquid, ShownLiquid;
static float LiquidRows[12], ShownRows[12], WasRows[12], LiquidSky[7], ShownSky[7], ShownStep = 1;
static int HaveRows, ShownHaveRows;
static int LightW, LightH, LightShow;
static float Haze[6], ShownHaze[6];
/* How far round a point counts for how open it is, in the view's units (a crate's about 250 across), how much it darkens, and the
   most of the picture's width that's looked across; then how much darker the picture's corners are and how much more contrast */
#define AO_REACH 130.0f
#define AO_MUCH 3.0f
#define AO_ACROSS 0.05f
#define LOOK_CORNERS 0.3f
#define LOOK_CONTRAST 0.22f
/* The remaster's lights (gfx_light) and how many of the frame's triangles are its fire's (GFX_GLOW): the frame being drawn's, and
   the shown one's */
typedef struct {
    float x, y, w, reach, rgb[3];
    int steady; /* a lamp's: it doesn't flicker as a fire's does */
} Light;
static Light Lights[GFX_MAX_LIGHTS], ShownLights[GFX_MAX_LIGHTS];
static int NumLights, NumShownLights, NumGlow, NumShownGlow;
/* The touch buttons, over the picture on the window itself (touch.h) */
static SDL_GPUGraphicsPipeline *PipeOverlay;
/* The glow: how bright a part of the picture has to be to have any (of 1), and how much of the near and the wide one is put back */
#define BLOOM_FROM 0.7f
#define BLOOM_NEAR 0.65f
#define BLOOM_WIDE 0.9f
#define OVERLAY_MAX_VERTS 6000
static int TargetW, TargetH;
static int ScreenW = 640, ScreenH = 480;
static int Wide;
static float ViewExtra; /* how much past each side of the screen the picture goes, in the game's units */
static uint8_t ClearRGB[3];
static int ClearPending = 1;

/* The game's frame being added to, and the one being shown. */
static Tri *Tris, *Shown;
static int *Order;
/* The triangles of each that have to be looked for in the other (find_movement): not the ones that came with where they were
   (gfx_was), which with the remaster's models are nearly all of a frame */
static int *Loose, *ShownLoose;
static int NumLoose, NumShownLoose;
static int NumTris, NumShown;
static SDL_Rect Clips[MAX_CLIPS], ShownClips[MAX_CLIPS];
static int NumClips, CurClip;
static int ShownClear; /* the shown frame starts from a cleared picture */

static int DepthOn;

/* The sun's own axes in the view (x right, y down, z away): across, down, and the way its light goes. It's 60 degrees up the sky,
   to the left and behind the eye, as the eye looks down into an arena at 35 degrees: what faces the eye or the left is in its
   light, and shadows fall short, to the right and away. (In the view, not the world: an arena's camera moves but hardly turns.)
   A test can put it elsewhere: CRASHBASH_GFX_SUN=UP,ROUND in degrees, round from behind the eye towards its left. */
static float SunAxes[3][3];
/* the sun's light on a face it's full on, added to what the face has of the sky's (FS_SRC's sc), where it stands (degrees up from
   the ground and round from behind the eye), and whether a test fixed that (CRASHBASH_GFX_SUN) */
static float SunColour[3] = { 1.5f, 1.15f, 0.65f }, SunUp = 60, SunRound = 45;
static int SunFixed;

static void sun_set(float up, float round) {
    const float pitch = 35.3f * SDL_PI_F / 180;
    float top[3] = { 0, -SDL_cosf(pitch), -SDL_sinf(pitch) }, on[3] = { 0, -SDL_sinf(pitch), SDL_cosf(pitch) };
    float su = SDL_sinf(up * SDL_PI_F / 180), cu = SDL_cosf(up * SDL_PI_F / 180);
    float sr = SDL_sinf(round * SDL_PI_F / 180), cr = SDL_cosf(round * SDL_PI_F / 180);
    float *x = SunAxes[0], *y = SunAxes[1], *z = SunAxes[2], l;
    int i;

    for (i = 0; i < 3; i++) {
        z[i] = -(su * top[i] + cu * (-cr * on[i] - (i == 0 ? sr : 0)));
    }
    l = SDL_sqrtf(z[2] * z[2] + z[0] * z[0]);
    x[0] = z[2] / l;
    x[1] = 0;
    x[2] = -z[0] / l;
    y[0] = z[1] * x[2] - z[2] * x[1];
    y[1] = z[2] * x[0] - z[0] * x[2];
    y[2] = z[0] * x[1] - z[1] * x[0];
}

static unsigned FrameSerial; /* the shown frame's number */
/* The remaster's light (gfx_relight): this frame's and the shown one's, with the game's projection then; and whether what's drawn now
   is lit already (gfx_own_light) */
static int Relight, ShownRelight, OwnLight;
static float RelightView[5] = { 0, 0, 0, 1, 1 }, ShownView[5] = { 0, 0, 0, 1, 1 };
static uint64_t MarkObject, MarkOwner;
static int MarkShows;
static int MarkFace;

/* Above the game's own rate: how far through the step to the shown frame the next picture is. */
static int Stepping;
static int DrawEvery, DrawnSince;
static int StepsDone, StepsPerFrame;
/* How many pictures a second are asked for, whether the screen's waited for, and how much of a picture it has room for by now. */
static int PictureRate;
static int VsyncOn = 1;
static float PicturesFree;
static int BaseStale;
/* UNLIMITED (fps 0): a picture's place between the two frames goes by the clock, as their number in a frame isn't fixed */
static int Unlimited;
static Uint64 FrameStart, FrameLength;
/* UNLIMITED goes by the game's own clock, a step every 60th as it's due (host_wait_vblank, gfx_step_at), not by when a frame got done:
   a present that's held up (vsync, or a frame limiter outside the game such as RivaTuner's, which holds each picture back to its own
   rate) holds up the steps after it, and a frame done late by the wall clock was drawn as if the game had paused, then jumped. And a
   picture is of the moment it'll be shown, not the moment it's started: held up, it shows as the last one did and a gap later, the gap
   pictures have lately come at (ShownAt, ShownGap), so the game's time is drawn a gap behind that, evenly, however late it was begun. */
static Uint64 StepAt;
static Uint64 ShownAt, ShownGap;
/* A test: hold each picture back to the next of so many a second, as a frame limiter outside the game does (--pretend-cap); and how
   evenly the game's time goes on from one picture to the next, against how much real time does (--pace-log) */
static int PretendCap;
static Uint64 PretendSlot;
static int PaceLog;
static Uint64 IdealPrev, IdealStart, PaceLastShown, PaceCount, PaceHolds;
static double PaceLastGame, PaceErr, PaceReal, PaceBehind;

static int AtlasSize = ATLAS_NORMAL;
static int Upscale = 1;
static int Icons;
static uint8_t *AtlasPixels;
static Cached *Textures;
static int NumTextures;
static int ShelfX, ShelfY, ShelfH;
static SDL_Rect Dirty[MAX_DIRTY];
static int NumDirty;
static const char *ShotPath;

/* (a vertex alpha of 0.19 is a face that only casts a shadow: gfx_own_light. It's put where nothing's drawn.)
 * Wind (gfx_sway): a vertex's nrm.w is how much it sways, 0 for nearly everything, and it's moved across and a little up and
 * down in the picture by that: wind.x the time, wind.y and wind.z how far across and up a whole sway is (in clip space before
 * the divide, so what's further off moves less). Each point's a little out of step with those beside it across the picture
 * and in depth, so a gust passes over a plant, and the gusts come and go. Where the point is for its light (at) is left. The
 * sun's map and the eye's depths move theirs the same (SHADOW_VS_SRC, EYE_VS_SRC). */
static const char *const VS_SRC =
    "cbuffer U : register(b0, space1) { float4 wind; };\n"
    "struct In { float4 pos : TEXCOORD0; float2 uv : TEXCOORD1; float4 col : TEXCOORD2; float4 nrm : TEXCOORD3; };\n"
    "struct Out { float2 uv : TEXCOORD0; float4 col : TEXCOORD1; float3 at : TEXCOORD2; float4 nrm : TEXCOORD3; float4 pos : SV_Position; };\n"
    "float4 swayed(float4 p, float s, float4 wind) {\n"
    "  if (s < 0.0) {\n"
    "    if (s < -0.75) p.y += (-s * 127.0 - 99.0) / 28.0 * wind.z * 3.4 * sin(wind.x * 0.75 + p.x / max(p.w, 1.0) * 2.3 + p.w * 0.0011);\n"
    "    return p;\n"
    "  }\n"
    "  float ph = p.x / max(p.w, 1.0) * 6.0 + p.w * 0.003;\n"
    "  float d = s * (0.6 + 0.4 * sin(wind.x * 0.31 + ph * 0.5)) * (sin(wind.x + ph) + 0.35 * sin(wind.x * 2.7 + ph * 1.9));\n"
    "  return float4(p.x + d * wind.y, p.y + d * wind.z, p.z, p.w);\n"
    "}\n"
    "Out main(In i) {\n"
    "  Out o;\n"
    "  o.pos = i.col.a > 0.1 && i.col.a < 0.25 ? float4(4.0, 4.0, 4.0, 1.0) : swayed(i.pos, i.nrm.w, wind);\n"
    "  o.uv = i.uv;\n"
    "  o.col = i.col;\n"
    "  o.at = i.pos.xyw;\n"
    "  o.nrm = i.nrm;\n"
    "  return o;\n"
    "}\n";

/* mode.x: the alpha written, for the blend. mode.y: 0 solid, 1 textured keeping all but clear texels, 2 textured keeping only
 * opaque ones, 3 textured keeping only the semi-transparent ones (a texel's alpha: 0 clear, 0.5 semi, 1 opaque), 4 the last picture,
 * put back as it was. mode.z: 1 for the remaster's look on solid faces (gfx_relight): a vertex alpha of 1 is the game's own face, lit
 * by its slope; 0.5 one of the remaster's (0.38: one in the HUD, in no shadow), whose colour is what the sky and the ground give it,
 * and the sun's added here, at each
 * pixel: by the corners' normals (nrm), turned by the picture's normal map (surf: red and green its x and y, y up the picture; blue
 * how glossy, alpha how much a metal), and only where the sun reaches (shade: the depths the sun sees, sunlit).
 * view: how a point's place in clip space is its place in the game's view (x right, y down, z away), for its face's slope: x is
 * (clip x - view.x w) view.y, y (view.z w - clip y) view.w, and z is w.
 * l0, l1, l2: a point of the view's place in the sun's map, across, down and its depth there (each a row: x, y, z and what's added).
 * lp: x a texel of the map, y how far across the world a texel is, z 1 if there's a map, w how much nearer the sun a point is
 * taken to be, so a face doesn't shade itself. sn: the way to the sun, in the view (SunAxes). sc: the sun's colour (SunColour). */
/* centroid: with anti-aliasing, a triangle that only just touches a pixel would otherwise be read at the pixel's middle, outside itself, and
 * pick up the next texture on the atlas or a clear texel. */
#include "liquid_hlsl.h"
static const char *const FS_SRC =
    "Texture2D<float4> tex : register(t0, space2);\n"
    "Texture2D<float4> surf : register(t1, space2);\n"
    "Texture2D<float> shade : register(t2, space2);\n"
    "Texture2D<float> under : register(t3, space2);\n"
    "Texture2D<float4> last : register(t4, space2);\n"
    "SamplerState smp3 : register(s3, space2);\n"
    "SamplerState smp4 : register(s4, space2);\n"
    "SamplerState smp : register(s0, space2);\n"
    "SamplerState smp1 : register(s1, space2);\n"
    "SamplerComparisonState smp2 : register(s2, space2);\n"
    "cbuffer U : register(b0, space3) { float4 mode; float4 view; float4 l0; float4 l1; float4 l2; float4 lp; float4 sn;\n"
    "                                   float4 la[6]; float4 lc[6]; float4 sc;\n"
    "                                   float4 wx; float4 wy; float4 wz; float4 lq; float4 skya; float4 skyb; };\n"
    "struct In { centroid float2 uv : TEXCOORD0; centroid float4 col : TEXCOORD1; float3 at : TEXCOORD2; float4 nrm : TEXCOORD3; };\n"
    "#define sun (sn.xyz)\n"
    LIQUID_SRC
    "float3 relit(float3 c, float3 n) {\n"
    "  float wrap = saturate(dot(n, sun) * 0.5 + 0.5);\n"
    "  return c * lerp(0.8, 1.15, wrap) * lerp(float3(0.9, 0.95, 1.06), float3(1.05, 1.01, 0.94), wrap);\n"
    "}\n"
    "float3 graded(float3 c, float k) {\n"
    "  float l = dot(c, float3(0.2126, 0.7152, 0.0722));\n"
    /* (what's past 0.7 eases up to white, so a bright face keeps its colour and its shape) */
    "  c = max(lerp(float3(l, l, l), c, k), 0.0);\n"
    "  return lerp(c, 1.0 - 0.3 * exp((0.7 - c) / 0.3), step(0.7, c));\n"
    "}\n"
    "float sunlit(float3 p, float3 n, float ndl) {\n"
    "  if (lp.z < 0.5) return 1.0;\n"
    "  float3 q = p + n * (lp.y * (1.0 + 3.0 * (1.0 - saturate(ndl))));\n"
    "  float3 s = float3(dot(l0.xyz, q) + l0.w, dot(l1.xyz, q) + l1.w, dot(l2.xyz, q) + l2.w - lp.w);\n"
    "  if (s.x < 0.002 || s.x > 0.998 || s.y < 0.002 || s.y > 0.998) return 1.0;\n"
    "  float sum = 0.0;\n"
    "  for (int y = -1; y <= 1; y++)\n"
    "    for (int x = -1; x <= 1; x++)\n"
    "      sum += shade.SampleCmpLevelZero(smp2, s.xy + float2(x, y) * (lp.x * 1.25), s.z);\n"
    /* (what's far behind an arena is a painted sky: a mountain's shadow doesn't fall on it, nor its own) */
    "  return lerp(sum / 9.0, 1.0, smoothstep(10500.0, 13000.0, p.z));\n"
    "}\n"
    "float3 torches(float3 p, float3 n) {\n"
    "  float3 sum = float3(0.0, 0.0, 0.0);\n"
    "  for (int k = 0; k < 6; k++) {\n"
    "    float3 d = la[k].xyz - p;\n"
    "    float dd = dot(d, d), q = dd * la[k].w;\n"
    "    if (q < 1.0) {\n"
    "      float f = (1.0 - q) * (1.0 - q) / (1.0 + 8.0 * q);\n"
    "      sum += lc[k].rgb * (f * (0.3 + 0.7 * saturate(dot(n, d) * rsqrt(dd + 1.0))));\n"
    "    }\n"
    "  }\n"
    "  return sum;\n"
    "}\n"
    /* (cov: which of the pixel's samples it's drawn in. A cut-out picture of the remaster's is tested at each of them, where
       the game's own are at the pixel's middle alone, so the edge of a leaf is as smooth as a face's is; at[]: where the
       eight samples are, which with fewer are still eight places about the pixel) */
    "static const float2 at[8] = { float2(0.0625, -0.1875), float2(-0.0625, 0.1875), float2(0.3125, 0.0625), float2(-0.1875, -0.3125),\n"
    "                              float2(-0.3125, 0.3125), float2(-0.4375, -0.0625), float2(0.1875, 0.4375), float2(0.4375, -0.4375) };\n"
    "float4 main(In i, out uint cov : SV_Coverage) : SV_Target0 {\n"
    "  float3 p = float3((i.at.x - view.x * i.at.z) * view.y, (view.z * i.at.z - i.at.y) * view.w, i.at.z);\n"
    "  float3 px = ddx(p), py = ddy(p);\n"
    "  float2 ux = ddx(i.uv), uy = ddy(i.uv);\n"
    "  float3 fn = cross(px, py);\n"
    "  cov = 0xFFFFFFFFu;\n"
    "  if (mode.y > 3.5) return tex.Sample(smp, i.uv);\n"
    "  float3 c = i.col.rgb;\n"
    "  if (mode.y > 0.5) {\n"
    "    float4 t = tex.Sample(smp, i.uv);\n"
    "    if (mode.z > 0.5 && mode.y < 1.5 && i.col.a > 0.3 && i.col.a < 0.75 && t.a > 0.004 && t.a < 0.996) {\n"
    "      uint m = 0u;\n"
    "      for (int k = 0; k < 8; k++)\n"
    "        if (tex.SampleLevel(smp, i.uv + ux * at[k].x + uy * at[k].y, 0.0).a >= 0.4) m |= 1u << k;\n"
    "      if (m == 0u) discard;\n"
    "      cov = m;\n"
    "    } else if (t.a < 0.25) discard;\n"
    "    if (mode.y > 1.5 && mode.y < 2.5 && t.a < 0.75) discard;\n"
    "    if (mode.y > 2.5 && t.a > 0.75) discard;\n"
    "    c = c * t.rgb * 2.0;\n"
    "  }\n"
    "  if (mode.z > 0.5 && i.col.a > 0.25 && dot(fn, fn) > 0.0) {\n"
    "    fn = normalize(fn);\n"
    "    if (dot(fn, p) > 0.0) fn = -fn;\n"
    "    float lit = i.col.a < 0.45 ? 1.0 : sunlit(p, fn, dot(fn, sun));\n"
    "    if (lp.z > 1.5 && lp.z < 2.5) return float4(lit, lit, lit, 1.0);\n"
    "    float kind = round(-i.nrm.w * 127.0);\n"
    "    if (kind > 0.5 && kind < 90.0) {\n"
    "      if (lp.z > 2.5) return float4(0.5, 1.0, 0.5, 1.0);\n"
    "      if (dot(i.nrm.xyz, i.nrm.xyz) > 0.05) fn = normalize(i.nrm.xyz);\n"
    "      return float4(saturate(graded(liquid(p, fn, i.col.rgb, kind, lit) * (1.0 + 0.6 * torches(p, fn)), 1.12)), 1.0);\n"
    "    }\n"
    "    if (lq.z > 0.0) {\n"
    "      float3 wp = float3(dot(wx.xyz, p) + wx.w, 0.0, dot(wz.xyz, p) + wz.w);\n"
    "      float play = caust(wp.xz / 210.0, lq.x * 0.6) + 0.6 * caust(wp.zx / 330.0 + 2.0, lq.x * 0.45);\n"
    "      c *= 1.0 + lq.z * (play * 1.6 - 0.12) * saturate(dot(fn, normalize(wy.xyz)) * 1.2) * saturate(1.5 - p.z / 11000.0);\n"
    "    }\n"
    "    if (i.col.a < 0.75) {\n"
    "      float3 n = fn;\n"
    "      float gloss = 0.0, metal = 0.0;\n"
    "      if (dot(i.nrm.xyz, i.nrm.xyz) > 0.05) {\n"
    "        n = normalize(i.nrm.xyz);\n"
    "        if (dot(n, fn) < 0.0) n = -n;\n"
    "      }\n"
    "      if (mode.y > 0.5) {\n"
    "        float4 s = surf.Sample(smp1, i.uv);\n"
    "        float2 xy = (s.xy * 255.0 - 128.0) / 127.0;\n"
    "        float3 a = cross(py, n), b = cross(n, px);\n"
    "        float3 T = a * ux.x + b * uy.x, B = a * ux.y + b * uy.y;\n"
    "        float m = max(dot(T, T), dot(B, B));\n"
    "        float side = dot(n, cross(px, py)) < 0.0 ? -1.0 : 1.0;\n"
    "        if (m > 0.0) n = normalize((T * xy.x - B * xy.y) * (side * rsqrt(m)) + n * sqrt(saturate(1.0 - dot(xy, xy))));\n"
    "        gloss = s.z;\n"
    "        metal = s.w;\n"
    "        if (lp.z > 3.5) return float4(s.xyz, 1.0);\n"
    "      }\n"
    "      if (lp.z > 2.5) return float4(n.x * 0.5 + 0.5, 0.5 - n.y * 0.5, 0.5 - n.z * 0.5, 1.0);\n"
    "      float ndl = dot(n, sun);\n"
    "      float3 base = c;\n"
    "      float3 h = normalize(sun - normalize(p));\n"
    "      float spot = pow(saturate(dot(n, h)), 8.0 + gloss * gloss * 120.0) * lit * step(0.0, ndl);\n"
    "      c = base * (1.0 + sc.rgb * (saturate(ndl) * lit) + (i.col.a < 0.45 ? float3(0.0, 0.0, 0.0) : torches(p, n)));\n"
    "      c += spot * lerp(float3(0.3, 0.3, 0.3) * gloss, base * 2.5, metal);\n"
    "      c = graded(c * 1.15, 1.3);\n"
    "    } else {\n"
    "      float sh = min(lit, smoothstep(-0.1, 0.25, dot(fn, sun)));\n"
    "      c = graded(relit(saturate(c), fn) * lerp(0.62, 1.0, sh) + saturate(c) * torches(p, fn), 1.1);\n"
    "    }\n"
    "  }\n"
    "  return float4(saturate(c), mode.z > 0.5 ? (i.col.a > 0.45 ? 1.0 : 0.0) : mode.x);\n"
    "}\n";

/* The remaster's glow: a picture drawn over the whole of another, from its three corners' numbers alone (no vertices) */
static const char *const POST_VS_SRC =
    "struct Out { float2 uv : TEXCOORD0; float4 pos : SV_Position; };\n"
    "Out main(uint id : SV_VertexID) {\n"
    "  Out o;\n"
    "  o.uv = float2(float((id << 1) & 2), float(id & 2));\n"
    "  o.pos = float4(o.uv.x * 2.0 - 1.0, 1.0 - o.uv.y * 2.0, 0.0, 1.0);\n"
    "  return o;\n"
    "}\n";

/* mode.x says which step. 0: a's bright parts, made a quarter the size (mode.yz: a texel of a; mode.w: how bright counts; a's alpha
 * is how much of the world it is, so the HUD doesn't glow). 1: a blurred along mode.yz, a texel that way. 2: a made a quarter the
 * size. 3: a with the two blurred ones (b, c) put over it, mode.y and mode.z of each. */
static const char *const POST_FS_SRC =
    "Texture2D<float4> a : register(t0, space2);\n"
    "Texture2D<float4> b : register(t1, space2);\n"
    "Texture2D<float4> c : register(t2, space2);\n"
    "SamplerState sa : register(s0, space2);\n"
    "SamplerState sb : register(s1, space2);\n"
    "SamplerState sc : register(s2, space2);\n"
    "cbuffer U : register(b0, space3) { float4 mode; };\n"
    "float4 main(float2 uv : TEXCOORD0) : SV_Target0 {\n"
    "  if (mode.x < 0.5 || (mode.x > 1.5 && mode.x < 2.5)) {\n"
    "    float3 sum = float3(0.0, 0.0, 0.0);\n"
    "    for (int y = 0; y < 2; y++) {\n"
    "      for (int x = 0; x < 2; x++) {\n"
    "        float4 t = a.Sample(sa, uv + (float2(x, y) * 2.0 - 1.0) * mode.yz);\n"
    "        float k = saturate((max(t.r, max(t.g, t.b)) - mode.w) / (1.0 - mode.w));\n"
    "        sum += mode.x < 0.5 ? t.rgb * (k * k * t.a) : t.rgb;\n"
    "      }\n"
    "    }\n"
    "    return float4(sum * 0.25, 1.0);\n"
    "  }\n"
    "  if (mode.x < 1.5) {\n"
    "    float3 sum = a.Sample(sa, uv).rgb * 0.227027;\n"
    "    sum += (a.Sample(sa, uv + mode.yz * 1.3846).rgb + a.Sample(sa, uv - mode.yz * 1.3846).rgb) * 0.3162162;\n"
    "    sum += (a.Sample(sa, uv + mode.yz * 3.2308).rgb + a.Sample(sa, uv - mode.yz * 3.2308).rgb) * 0.0702703;\n"
    "    return float4(sum, 1.0);\n"
    "  }\n"
    "  float3 t = a.Sample(sa, uv).rgb;\n"
    "  float3 g = b.Sample(sb, uv).rgb * mode.y + c.Sample(sc, uv).rgb * mode.z;\n"
    "  return float4(1.0 - (1.0 - t) * (1.0 - saturate(g)), 1.0);\n"
    "}\n";

/* The world's depths from the eye, for the remaster's light on the whole picture (LIGHT_FS_SRC): the picture's own vertices where
 * they're drawn, but only the world's (a vertex alpha over 0.45: gfx_own_light), the rest put where nothing's drawn. Its fragment
 * shader is the sun's map's. */
static const char *const EYE_VS_SRC =
    "cbuffer U : register(b0, space1) { float4 wind; };\n"
    "struct In { float4 pos : TEXCOORD0; float2 uv : TEXCOORD1; float4 col : TEXCOORD2; float4 nrm : TEXCOORD3; };\n"
    "struct Out { float2 uv : TEXCOORD0; float4 pos : SV_Position; };\n"
    "float4 swayed(float4 p, float s, float4 wind) {\n"
    "  if (s < 0.0) {\n"
    "    if (s < -0.75) p.y += (-s * 127.0 - 99.0) / 28.0 * wind.z * 3.4 * sin(wind.x * 0.75 + p.x / max(p.w, 1.0) * 2.3 + p.w * 0.0011);\n"
    "    return p;\n"
    "  }\n"
    "  float ph = p.x / max(p.w, 1.0) * 6.0 + p.w * 0.003;\n"
    "  float d = s * (0.6 + 0.4 * sin(wind.x * 0.31 + ph * 0.5)) * (sin(wind.x + ph) + 0.35 * sin(wind.x * 2.7 + ph * 1.9));\n"
    "  return float4(p.x + d * wind.y, p.y + d * wind.z, p.z, p.w);\n"
    "}\n"
    "Out main(In i) {\n"
    "  Out o;\n"
    "  bool wet = i.nrm.w < -0.001 && i.nrm.w > -0.75;\n"
    "  o.pos = i.col.a > 0.45 && !(wet && wind.w > 0.5) ? swayed(i.pos, i.nrm.w, wind) : float4(4.0, 4.0, 4.0, 1.0);\n"
    "  o.uv = i.uv;\n"
    "  return o;\n"
    "}\n";

/* The remaster's light on the whole picture, from the world's depths from the eye (z: put_vert's, a layer and how far in it; 1
 * where there's nothing). mode.x says which step.
 * 0: how open each point is to the sky (1: wholly), from the points round it: the world's place at a pixel is worked back from
 *    its depth (view, as FS_SRC's), its slope from the pixels beside it, and each of ten points round it, within ao.x of the
 *    view's units, counts by how far it stands above that slope. ao.y: how much. ao.z: the furthest across the picture.
 * 1: that blurred along mode.yz, a texel that way, but not across a step in depth.
 * 2: the picture (a; its alpha how much of the world it is, so the HUD's left as it is) with all of it: the open-ness (o) darkens
 *    it, a little blue, as a shadow's light is the sky's; haze by its distance (haze: from, 1 over how far to the whole of it, how
 *    much at most; hazec its colour); the glow (b, c: mode.y and mode.z of each, as POST_FS_SRC's last step); then more contrast
 *    (look.y), shadows a little cool and lights a little warm, and the picture's corners darker (look.x).
 *    ao.w over 0.5: the open-ness alone, a test's.
 * dz: x and y the nearest and furthest depths (put_vert), z and w a texel of z. */
static const char *const LIGHT_FS_SRC =
    "Texture2D<float4> a : register(t0, space2);\n"
    "Texture2D<float4> b : register(t1, space2);\n"
    "Texture2D<float4> c : register(t2, space2);\n"
    "Texture2D<float4> o : register(t3, space2);\n"
    "Texture2D<float> z : register(t4, space2);\n"
    "SamplerState sa : register(s0, space2);\n"
    "SamplerState sb : register(s1, space2);\n"
    "SamplerState sc : register(s2, space2);\n"
    "SamplerState so : register(s3, space2);\n"
    "SamplerState sz : register(s4, space2);\n"
    "cbuffer U : register(b0, space3) { float4 mode; float4 view; float4 dz; float4 ao; float4 haze; float4 hazec; float4 look; };\n"
    "float eye(float2 uv) {\n"
    "  float d = z.SampleLevel(sz, uv, 0.0) * 64.0;\n"
    "  if (d > 63.9995) return 1e9;\n"
    "  float n = d >= 63.0 ? 512.0 : dz.x;\n"
    "  return n / (1.0 - frac(d) * (dz.y - n) / dz.y);\n"
    "}\n"
    "float3 at(float2 uv, float w) {\n"
    "  return float3((uv.x * 2.0 - 1.0 - view.x) * view.y, (view.z - 1.0 + uv.y * 2.0) * view.w, 1.0) * w;\n"
    "}\n"
    "float4 main(float2 uv : TEXCOORD0) : SV_Target0 {\n"
    "  float w0 = eye(uv);\n"
    "  if (mode.x < 0.5) {\n"
    "    if (w0 > 1e8) return float4(1.0, 1.0, 1.0, 1.0);\n"
    "    float3 p = at(uv, w0);\n"
    "    float2 tx = float2(dz.z, 0.0), ty = float2(0.0, dz.w);\n"
    "    float wl = eye(uv - tx), wr = eye(uv + tx), wu = eye(uv - ty), wd = eye(uv + ty);\n"
    "    float3 dx = abs(wl - w0) < abs(wr - w0) ? p - at(uv - tx, wl) : at(uv + tx, wr) - p;\n"
    "    float3 dy = abs(wu - w0) < abs(wd - w0) ? p - at(uv - ty, wu) : at(uv + ty, wd) - p;\n"
    "    float3 n = cross(dx, dy);\n"
    "    if (dot(n, n) <= 0.0) return float4(1.0, 1.0, 1.0, 1.0);\n"
    "    n = normalize(n);\n"
    "    if (dot(n, p) > 0.0) n = -n;\n"
    "    float2 r = min(float2(ao.x / (w0 * view.y), ao.x / (w0 * view.w)) * 0.5, float2(ao.z, ao.z * dz.w / dz.z));\n"
    "    float2 px = uv / dz.zw;\n"
    "    float turn = frac(52.9829189 * frac(dot(px, float2(0.06711056, 0.00583715)))) * 6.2831853;\n"
    "    float reach = 1.0 / (ao.x * ao.x * 2.25);\n"
    "    float sum = 0.0;\n"
    "    for (int k = 0; k < 10; k++) {\n"
    "      float an = turn + float(k) * 2.3999632;\n"
    "      float2 q = uv + float2(cos(an), sin(an)) * (sqrt((float(k) + 0.5) / 10.0) * r);\n"
    "      float3 v = at(q, eye(q)) - p;\n"
    "      float dd = dot(v, v);\n"
    "      sum += saturate(dot(v, n) * rsqrt(dd + 1.0) - 0.12) * saturate(1.0 - dd * reach);\n"
    "    }\n"
    /* (far off a depth is too coarse for a slope: a painted sky came out in lines) */
    "    float open = saturate(1.0 - ao.y * sum / 8.8 * (1.0 - smoothstep(9000.0, 12500.0, w0)));\n"
    "    return float4(open, open, open, 1.0);\n"
    "  }\n"
    "  if (mode.x < 1.5) {\n"
    "    float sum = 0.0, all = 0.0;\n"
    "    for (int k = -3; k <= 3; k++) {\n"
    "      float2 q = uv + mode.yz * float(k);\n"
    "      float g = exp(-float(k * k) / 6.0) * saturate(1.0 - abs(eye(q) - w0) / (0.012 * w0)) + 0.0001;\n"
    "      sum += a.SampleLevel(sa, q, 0.0).r * g;\n"
    "      all += g;\n"
    "    }\n"
    "    sum /= all;\n"
    "    return float4(sum, sum, sum, 1.0);\n"
    "  }\n"
    "  float4 t = a.Sample(sa, uv);\n"
    "  float open = o.Sample(so, uv).r;\n"
    "  if (ao.w > 0.5) return float4(open, open, open, 1.0);\n"
    "  float3 col = t.rgb;\n"
    "  float l = dot(col, float3(0.2126, 0.7152, 0.0722));\n"
    "  col *= 1.0 - (1.0 - open) * t.a * (1.0 - 0.2 * saturate(l * 1.3)) * float3(0.92, 0.86, 0.72);\n"
    "  float f = w0 > 1e8 ? 0.0 : saturate((w0 - haze.x) * haze.y);\n"
    "  col = lerp(col, hazec.rgb, f * f * (3.0 - 2.0 * f) * haze.z * t.a);\n"
    "  float3 g = b.Sample(sb, uv).rgb * mode.y + c.Sample(sc, uv).rgb * mode.z;\n"
    "  col = 1.0 - (1.0 - col) * (1.0 - saturate(g));\n"
    "  float3 gr = lerp(col, col * col * (3.0 - 2.0 * col), look.y);\n"
    "  l = dot(gr, float3(0.2126, 0.7152, 0.0722));\n"
    "  gr += lerp(float3(-0.012, 0.0, 0.022), float3(0.02, 0.008, -0.022), l);\n"
    "  float2 d = uv - 0.5;\n"
    "  gr *= 1.0 - look.x * smoothstep(0.3, 2.0, dot(d, d) * 4.0);\n"
    "  return float4(lerp(col, saturate(gr), t.a), 1.0);\n"
    "}\n";

/* The sun's map: the same vertices, each put where the sun sees it (view, l0, l1, l2 as FS_SRC's); only those of the world
 * (an alpha over 0.1, but for 0.38's, a model of the remaster's in the HUD: FS_SRC, VS_SRC), the rest put where nothing's drawn. A
 * picture's clear texels cast nothing (mode.y: textured). */
static const char *const SHADOW_VS_SRC =
    "cbuffer U : register(b0, space1) { float4 view; float4 l0; float4 l1; float4 l2; float4 wind; };\n"
    "struct In { float4 pos : TEXCOORD0; float2 uv : TEXCOORD1; float4 col : TEXCOORD2; float4 nrm : TEXCOORD3; };\n"
    "struct Out { float2 uv : TEXCOORD0; float4 pos : SV_Position; };\n"
    "float4 swayed(float4 p, float s, float4 wind) {\n"
    "  if (s < 0.0) {\n"
    "    if (s < -0.75) p.y += (-s * 127.0 - 99.0) / 28.0 * wind.z * 3.4 * sin(wind.x * 0.75 + p.x / max(p.w, 1.0) * 2.3 + p.w * 0.0011);\n"
    "    return p;\n"
    "  }\n"
    "  float ph = p.x / max(p.w, 1.0) * 6.0 + p.w * 0.003;\n"
    "  float d = s * (0.6 + 0.4 * sin(wind.x * 0.31 + ph * 0.5)) * (sin(wind.x + ph) + 0.35 * sin(wind.x * 2.7 + ph * 1.9));\n"
    "  return float4(p.x + d * wind.y, p.y + d * wind.z, p.z, p.w);\n"
    "}\n"
    "Out main(In i) {\n"
    "  Out o;\n"
    "  float4 q = swayed(i.pos, i.nrm.w, wind);\n"
    "  float w = q.w;\n"
    "  float3 p = float3((q.x - view.x * w) * view.y, (view.z * w - q.y) * view.w, w);\n"
    "  float3 s = float3(dot(l0.xyz, p) + l0.w, dot(l1.xyz, p) + l1.w, dot(l2.xyz, p) + l2.w);\n"
    "  bool wet = i.nrm.w < -0.001 && i.nrm.w > -0.75;\n"
    "  o.pos = !wet && i.col.a > 0.1 && (i.col.a < 0.3 || i.col.a > 0.45) ? float4(s.x * 2.0 - 1.0, 1.0 - s.y * 2.0, s.z, 1.0)\n"
    "                                                                : float4(4.0, 4.0, 4.0, 1.0);\n"
    "  o.uv = i.uv;\n"
    "  return o;\n"
    "}\n";

static const char *const SHADOW_FS_SRC =
    "Texture2D<float4> tex : register(t0, space2);\n"
    "SamplerState smp : register(s0, space2);\n"
    "cbuffer U : register(b0, space3) { float4 mode; };\n"
    "struct In { float2 uv : TEXCOORD0; };\n"
    "void main(In i) {\n"
    "  if (mode.y > 0.5 && tex.Sample(smp, i.uv).a < 0.5) discard;\n"
    "}\n";

#ifdef _WIN32
typedef struct ID3DBlobVtbl {
    long(__stdcall *QueryInterface)(void *, const void *, void **);
    unsigned long(__stdcall *AddRef)(void *);
    unsigned long(__stdcall *Release)(void *);
    void *(__stdcall *GetBufferPointer)(void *);
    size_t(__stdcall *GetBufferSize)(void *);
} ID3DBlobVtbl;
typedef struct { ID3DBlobVtbl *v; } ID3DBlob_;
typedef long(__stdcall *D3DCompileFn)(const void *, size_t, const char *, const void *, void *, const char *, const char *, unsigned, unsigned,
                                      ID3DBlob_ **, ID3DBlob_ **);

#else
#include "shaders/gfx_vert.h"
#include "shaders/gfx_frag.h"
#include "shaders/gfx_vert_msl.h"
#include "shaders/gfx_frag_msl.h"
#include "shaders/shadow_vert.h"
#include "shaders/shadow_frag.h"
#include "shaders/shadow_vert_msl.h"
#include "shaders/shadow_frag_msl.h"
#include "shaders/post_vert.h"
#include "shaders/post_frag.h"
#include "shaders/post_vert_msl.h"
#include "shaders/post_frag_msl.h"
#include "shaders/light_vert.h"
#include "shaders/light_frag.h"
#include "shaders/light_vert_msl.h"
#include "shaders/light_frag_msl.h"
#endif

/* A shader from its code for the GPU API in use */
static SDL_GPUShader *create_shader(const void *code, size_t size, const char *entry, SDL_GPUShaderFormat format, SDL_GPUShaderStage stage,
                                    int samplers, int uniforms) {
    SDL_GPUShaderCreateInfo info;
    SDL_GPUShader *s;

    SDL_zero(info);
    info.code = code;
    info.code_size = size;
    info.entrypoint = entry;
    info.format = format;
    info.stage = stage;
    info.num_samplers = samplers;
    info.num_uniform_buffers = uniforms;
    s = SDL_CreateGPUShader(Device, &info);
    if (s == NULL) {
        fprintf(stderr, "SDL_CreateGPUShader: %s\n", SDL_GetError());
    }
    return s;
}

/* shadow: 1 for the sun's map's shaders, 2 for the glow's, 0 for the picture's own.
 * src and profile are the HLSL's, which Direct3D's are compiled from as the game starts. Vulkan's are the shaders in shaders/, compiled
 * ahead to SPIR-V, and Metal's those made into MSL by SPIRV-Cross, which calls each one's entry point main0 (make.sh). */
static SDL_GPUShader *make_shader(const char *src, const char *profile, SDL_GPUShaderStage stage, int samplers, int uniforms, int shadow) {
#ifdef _WIN32
    static D3DCompileFn compile;
    ID3DBlob_ *code = NULL, *err = NULL;

    (void)shadow;

    if (compile == NULL) {
        HMODULE dll = LoadLibraryA("d3dcompiler_47.dll");
        compile = dll ? (D3DCompileFn)GetProcAddress(dll, "D3DCompile") : NULL;
        if (compile == NULL) {
            fprintf(stderr, "No d3dcompiler_47.dll\n");
            return NULL;
        }
    }
    if (compile(src, strlen(src), "gfx", NULL, NULL, "main", profile, 0, 0, &code, &err) < 0) {
        fprintf(stderr, "Shader: %s\n", err ? (char *)err->v->GetBufferPointer(err) : "failed");
        return NULL;
    }
    return create_shader(code->v->GetBufferPointer(code), code->v->GetBufferSize(code), "main", SDL_GPU_SHADERFORMAT_DXBC, stage, samplers,
                         uniforms);
#else
    int vertex = stage == SDL_GPU_SHADERSTAGE_VERTEX;

    (void)src;
    (void)profile;
    if (SDL_GetGPUShaderFormats(Device) & SDL_GPU_SHADERFORMAT_MSL) {
        if (shadow == 3) {
            return create_shader(vertex ? light_vert_msl : light_frag_msl, vertex ? sizeof(light_vert_msl) - 1 : sizeof(light_frag_msl) - 1,
                                 "main0", SDL_GPU_SHADERFORMAT_MSL, stage, samplers, uniforms);
        }
        if (shadow == 2) {
            return create_shader(vertex ? post_vert_msl : post_frag_msl, vertex ? sizeof(post_vert_msl) - 1 : sizeof(post_frag_msl) - 1, "main0",
                                 SDL_GPU_SHADERFORMAT_MSL, stage, samplers, uniforms);
        }
        if (shadow) {
            return create_shader(vertex ? shadow_vert_msl : shadow_frag_msl, vertex ? sizeof(shadow_vert_msl) - 1 : sizeof(shadow_frag_msl) - 1,
                                 "main0", SDL_GPU_SHADERFORMAT_MSL, stage, samplers, uniforms);
        }
        return create_shader(vertex ? gfx_vert_msl : gfx_frag_msl, vertex ? sizeof(gfx_vert_msl) - 1 : sizeof(gfx_frag_msl) - 1, "main0",
                             SDL_GPU_SHADERFORMAT_MSL, stage, samplers, uniforms);
    }
    if (shadow == 3) {
        return create_shader(vertex ? (const void *)light_vert_spv : (const void *)light_frag_spv,
                             vertex ? sizeof(light_vert_spv) : sizeof(light_frag_spv), "main", SDL_GPU_SHADERFORMAT_SPIRV, stage, samplers, uniforms);
    }
    if (shadow == 2) {
        return create_shader(vertex ? (const void *)post_vert_spv : (const void *)post_frag_spv,
                             vertex ? sizeof(post_vert_spv) : sizeof(post_frag_spv), "main", SDL_GPU_SHADERFORMAT_SPIRV, stage, samplers, uniforms);
    }
    if (shadow) {
        return create_shader(vertex ? (const void *)shadow_vert_spv : (const void *)shadow_frag_spv,
                             vertex ? sizeof(shadow_vert_spv) : sizeof(shadow_frag_spv), "main", SDL_GPU_SHADERFORMAT_SPIRV, stage, samplers,
                             uniforms);
    }
    return create_shader(vertex ? gfx_vert_spv : gfx_frag_spv, vertex ? sizeof(gfx_vert_spv) : sizeof(gfx_frag_spv), "main",
                         SDL_GPU_SHADERFORMAT_SPIRV, stage, samplers, uniforms);
#endif
}

/* For a target of this format and samples, with or without the depth buffer */
static SDL_GPUGraphicsPipeline *make_pipeline_for(SDL_GPUShader *vs, SDL_GPUShader *fs, SDL_GPUBlendFactor src, SDL_GPUBlendFactor dst,
                                                  SDL_GPUBlendOp op, int blend, int depth, SDL_GPUTextureFormat format,
                                                  SDL_GPUSampleCount samples, int has_depth) {
    SDL_GPUGraphicsPipelineCreateInfo p;
    SDL_GPUVertexBufferDescription vb;
    SDL_GPUVertexAttribute a[4];
    SDL_GPUColorTargetDescription c;

    SDL_zero(p);
    SDL_zero(vb);
    SDL_zero(a);
    SDL_zero(c);
    vb.slot = 0;
    vb.pitch = sizeof(GpuVert);
    vb.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    a[0].location = 0;
    a[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4;
    a[0].offset = 0;
    a[1].location = 1;
    a[1].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    a[1].offset = 16;
    a[2].location = 2;
    a[2].format = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM;
    a[2].offset = 24;
    a[3].location = 3;
    a[3].format = SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM;
    a[3].offset = 28;
    c.format = format;
    if (blend) {
        c.blend_state.enable_blend = true;
        c.blend_state.color_blend_op = op;
        c.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        c.blend_state.src_color_blendfactor = src;
        c.blend_state.dst_color_blendfactor = dst;
        c.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        c.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    }
    p.vertex_shader = vs;
    p.fragment_shader = fs;
    p.vertex_input_state.vertex_buffer_descriptions = &vb;
    p.vertex_input_state.num_vertex_buffers = 1;
    p.vertex_input_state.vertex_attributes = a;
    p.vertex_input_state.num_vertex_attributes = 4;
    p.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    p.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    p.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    p.rasterizer_state.enable_depth_clip = DepthClip != 0;
    p.multisample_state.sample_count = samples;
    /* (no format: the sun's map, which is depths alone) */
    p.target_info.color_target_descriptions = &c;
    p.target_info.num_color_targets = format != SDL_GPU_TEXTUREFORMAT_INVALID;
    p.target_info.has_depth_stencil_target = has_depth != 0;
    p.target_info.depth_stencil_format = has_depth ? SDL_GPU_TEXTUREFORMAT_D32_FLOAT : SDL_GPU_TEXTUREFORMAT_INVALID;
    /* (depth 2: tested, none written: the remaster's fire, behind what's nearer) */
    p.depth_stencil_state.enable_depth_test = depth != 0;
    p.depth_stencil_state.enable_depth_write = depth == 1;
    p.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    return SDL_CreateGPUGraphicsPipeline(Device, &p);
}

/* What the sun's map and the second atlas need, made as the renderer starts: the small textures that stand in for them, and the
   map's own shaders and pipeline if the card can read a texture of depths (else there are no shadows) */
static void make_sun(void) {
    SDL_GPUTextureCreateInfo t;
    SDL_GPUSamplerCreateInfo sc;
    SDL_GPUTransferBufferCreateInfo tc;
    int depths = SDL_GPUTextureSupportsFormat(Device, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTURETYPE_2D,
                                              SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);

    SDL_zero(t);
    t.type = SDL_GPU_TEXTURETYPE_2D;
    t.layer_count_or_depth = 1;
    t.num_levels = 1;
    t.width = t.height = 1;
    t.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    t.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    SurfNone = SDL_CreateGPUTexture(Device, &t);
    if (depths) {
        t.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
        t.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    }
    ShadowNone = SDL_CreateGPUTexture(Device, &t);
    SDL_zero(sc);
    sc.min_filter = SDL_GPU_FILTER_LINEAR;
    sc.mag_filter = SDL_GPU_FILTER_LINEAR;
    sc.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sc.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sc.enable_compare = true;
    sc.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    SamplerShadow = SDL_CreateGPUSampler(Device, &sc);
    SDL_zero(tc);
    tc.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tc.size = SURF_UPLOAD_BYTES;
    SurfXfer = SDL_CreateGPUTransferBuffer(Device, &tc);
    if (!depths) {
        return;
    }
    ShadowV = make_shader(SHADOW_VS_SRC, "vs_5_1", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1, 1);
    ShadowF = make_shader(SHADOW_FS_SRC, "ps_5_1", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1, 1);
    if (ShadowV != NULL && ShadowF != NULL) {
        PipeShadow = make_pipeline_for(ShadowV, ShadowF, 0, 0, 0, 0, 1, SDL_GPU_TEXTUREFORMAT_INVALID, SDL_GPU_SAMPLECOUNT_1, 1);
    }
    if (PipeShadow == NULL) {
        fprintf(stderr, "No shadows: %s\n", SDL_GetError());
    }
}

/* What the remaster's glow needs, made as the renderer starts: without, the picture's shown as it's drawn */
static void make_glow(void) {
    SDL_GPUGraphicsPipelineCreateInfo p;
    SDL_GPUColorTargetDescription c;
    SDL_GPUSamplerCreateInfo sc;

    PostV = make_shader(POST_VS_SRC, "vs_5_1", SDL_GPU_SHADERSTAGE_VERTEX, 0, 0, 2);
    PostF = make_shader(POST_FS_SRC, "ps_5_1", SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 1, 2);
    if (PostV == NULL || PostF == NULL) {
        return;
    }
    SDL_zero(p);
    SDL_zero(c);
    c.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    p.vertex_shader = PostV;
    p.fragment_shader = PostF;
    p.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    p.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    p.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    p.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
    p.target_info.color_target_descriptions = &c;
    p.target_info.num_color_targets = 1;
    PipePost = SDL_CreateGPUGraphicsPipeline(Device, &p);
    SDL_zero(sc);
    sc.min_filter = SDL_GPU_FILTER_LINEAR;
    sc.mag_filter = SDL_GPU_FILTER_LINEAR;
    sc.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sc.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    SamplerPost = SDL_CreateGPUSampler(Device, &sc);
    if (PipePost == NULL || SamplerPost == NULL) {
        fprintf(stderr, "No glow: %s\n", SDL_GetError());
        PipePost = NULL;
    }
}

/* Its pictures, as big as the game's (and remade when that's another size): 0 if there's no glow */
static int ready_glow(void) {
    static int off = -1;
    SDL_GPUTextureCreateInfo t;
    SDL_GPUTexture **all[] = { &Glow, &BloomA, &BloomB, &BloomC, &BloomD };
    size_t i;

    if (off < 0) {
        const char *e = getenv("CRASHBASH_GFX_BLOOM"); /* a test's: 0 for none */

        off = e != NULL && e[0] == '0';
    }
    if (PipePost == NULL || off) {
        return 0;
    }
    if (Glow != NULL && GlowW == TargetW && GlowH == TargetH) {
        return BloomD != NULL;
    }
    for (i = 0; i < SDL_arraysize(all); i++) {
        if (*all[i] != NULL) {
            SDL_ReleaseGPUTexture(Device, *all[i]);
        }
    }
    SDL_zero(t);
    t.type = SDL_GPU_TEXTURETYPE_2D;
    t.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    t.layer_count_or_depth = 1;
    t.num_levels = 1;
    t.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    for (i = 0; i < SDL_arraysize(all); i++) {
        int by = i == 0 ? 1 : i < 3 ? 4 : 16;

        t.width = (Uint32)(TargetW / by > 0 ? TargetW / by : 1);
        t.height = (Uint32)(TargetH / by > 0 ? TargetH / by : 1);
        *all[i] = SDL_CreateGPUTexture(Device, &t);
    }
    GlowW = TargetW;
    GlowH = TargetH;
    return Glow != NULL && BloomA != NULL && BloomB != NULL && BloomC != NULL && BloomD != NULL;
}

/* What the remaster's light on the whole picture needs (LIGHT_FS_SRC), made as the renderer starts, after the sun's and the glow's:
   without, the picture has its glow alone */
static void make_light(void) {
    SDL_GPUGraphicsPipelineCreateInfo p;
    SDL_GPUColorTargetDescription c;
    SDL_GPUSamplerCreateInfo sc;
    const char *e = getenv("CRASHBASH_GFX_LIGHT"); /* a test's: 0 for none, ao for the contact shading alone */

    LightShow = e != NULL && e[0] == 'a';
    if (PipePost == NULL || ShadowF == NULL || (e != NULL && e[0] == '0')) {
        return;
    }
    EyeV = make_shader(EYE_VS_SRC, "vs_5_1", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1, 3);
    LightF = make_shader(LIGHT_FS_SRC, "ps_5_1", SDL_GPU_SHADERSTAGE_FRAGMENT, 5, 1, 3);
    if (EyeV == NULL || LightF == NULL) {
        return;
    }
    PipeEye = make_pipeline_for(EyeV, ShadowF, 0, 0, 0, 0, 1, SDL_GPU_TEXTUREFORMAT_INVALID, SDL_GPU_SAMPLECOUNT_1, 1);
    SDL_zero(p);
    SDL_zero(c);
    c.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    p.vertex_shader = PostV;
    p.fragment_shader = LightF;
    p.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    p.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    p.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    p.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
    p.target_info.color_target_descriptions = &c;
    p.target_info.num_color_targets = 1;
    PipeLight = SDL_CreateGPUGraphicsPipeline(Device, &p);
    SDL_zero(sc);
    sc.min_filter = SDL_GPU_FILTER_NEAREST;
    sc.mag_filter = SDL_GPU_FILTER_NEAREST;
    sc.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sc.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    SamplerNear = SDL_CreateGPUSampler(Device, &sc);
    if (PipeEye == NULL || PipeLight == NULL || SamplerNear == NULL) {
        fprintf(stderr, "No light on the whole picture: %s\n", SDL_GetError());
        PipeLight = NULL;
    }
}

/* One step of it: a (and b and c) drawn over the whole of to, as mode says (POST_FS_SRC) */
static void post_pass(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *to, SDL_GPUTexture *a, SDL_GPUTexture *b, SDL_GPUTexture *c, float m0, float m1,
                      float m2, float m3) {
    SDL_GPUColorTargetInfo ct;
    SDL_GPUTextureSamplerBinding tb[3];
    SDL_GPURenderPass *pass;
    float mode[4] = { m0, m1, m2, m3 };

    SDL_zero(ct);
    ct.texture = to;
    ct.load_op = SDL_GPU_LOADOP_DONT_CARE;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    pass = SDL_BeginGPURenderPass(cmd, &ct, 1, NULL);
    SDL_BindGPUGraphicsPipeline(pass, PipePost);
    tb[0].texture = a;
    tb[1].texture = b != NULL ? b : a;
    tb[2].texture = c != NULL ? c : a;
    tb[0].sampler = tb[1].sampler = tb[2].sampler = SamplerPost;
    SDL_BindGPUFragmentSamplers(pass, 0, tb, 3);
    SDL_PushGPUFragmentUniformData(cmd, 0, mode, sizeof(mode));
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
}

/* The picture with its glow, into Glow: the world's bright parts (a fire, the sun on pale stone) spread a little way and a long way */
static void light_pass(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *to, SDL_GPUTexture *a, SDL_GPUTexture *o, float m0, float m1, float m2, float m3);

/* (lit: with the light on the whole picture too, the world's depths being in EyeDepth) */
static void draw_glow(SDL_GPUCommandBuffer *cmd, int lit) {
    float aw = (float)(GlowW / 4 > 0 ? GlowW / 4 : 1), ah = (float)(GlowH / 4 > 0 ? GlowH / 4 : 1);
    float cw = (float)(GlowW / 16 > 0 ? GlowW / 16 : 1), ch = (float)(GlowH / 16 > 0 ? GlowH / 16 : 1);

    post_pass(cmd, BloomA, Target, NULL, NULL, 0, 1.0f / (float)GlowW, 1.0f / (float)GlowH, BLOOM_FROM);
    post_pass(cmd, BloomB, BloomA, NULL, NULL, 1, 1 / aw, 0, 0);
    post_pass(cmd, BloomA, BloomB, NULL, NULL, 1, 0, 1 / ah, 0);
    post_pass(cmd, BloomC, BloomA, NULL, NULL, 2, 1 / aw, 1 / ah, 0);
    post_pass(cmd, BloomD, BloomC, NULL, NULL, 1, 1 / cw, 0, 0);
    post_pass(cmd, BloomC, BloomD, NULL, NULL, 1, 0, 1 / ch, 0);
    if (!lit) {
        post_pass(cmd, Glow, Target, BloomA, BloomC, 3, BLOOM_NEAR, BLOOM_WIDE, 0);
        return;
    }
    light_pass(cmd, AoA, Target, NULL, 0, 0, 0, 0);
    light_pass(cmd, AoB, AoA, NULL, 1, 2.0f / (float)LightW, 0, 0);
    light_pass(cmd, AoA, AoB, NULL, 1, 0, 2.0f / (float)LightH, 0);
    light_pass(cmd, Glow, Target, AoA, 2, BLOOM_NEAR, BLOOM_WIDE, 0);
}

/* For the picture the game's drawn into */
static SDL_GPUGraphicsPipeline *make_pipeline(SDL_GPUShader *vs, SDL_GPUShader *fs, SDL_GPUBlendFactor src, SDL_GPUBlendFactor dst, SDL_GPUBlendOp op, int blend, int depth) {
    return make_pipeline_for(vs, fs, src, dst, op, blend, depth, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, Samples, 1);
}

static SDL_GPUGraphicsPipeline **const Pipes[] = { &PipeOpaque, &PipeDepth, &PipeHalf, &PipeAdd, &PipeSub, &PipeQuarter, &PipeGlow };

/* They're made for a number of samples. */
static int make_pipelines(void) {
    size_t i;

    for (i = 0; i < SDL_arraysize(Pipes); i++) {
        if (*Pipes[i] != NULL) {
            SDL_ReleaseGPUGraphicsPipeline(Device, *Pipes[i]);
        }
    }
    PipeOpaque = make_pipeline(ShaderV, ShaderF, 0, 0, 0, 0, 0);
    PipeDepth = make_pipeline(ShaderV, ShaderF, 0, 0, 0, 0, 1);
    PipeHalf = make_pipeline(ShaderV, ShaderF, SDL_GPU_BLENDFACTOR_SRC_ALPHA, SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_GPU_BLENDOP_ADD, 1, 0);
    PipeAdd = make_pipeline(ShaderV, ShaderF, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDOP_ADD, 1, 0);
    PipeSub = make_pipeline(ShaderV, ShaderF, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDOP_REVERSE_SUBTRACT, 1, 0);
    PipeQuarter = make_pipeline(ShaderV, ShaderF, SDL_GPU_BLENDFACTOR_SRC_ALPHA, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDOP_ADD, 1, 0);
    PipeGlow = make_pipeline(ShaderV, ShaderF, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDOP_ADD, 1, 2);
    return PipeOpaque && PipeDepth && PipeHalf && PipeAdd && PipeSub && PipeQuarter && PipeGlow;
}

/* The most the card can do, of what's asked for. */
static SDL_GPUSampleCount sample_count(int asked) {
    static const SDL_GPUSampleCount Counts[] = { SDL_GPU_SAMPLECOUNT_8, SDL_GPU_SAMPLECOUNT_4, SDL_GPU_SAMPLECOUNT_2 };
    static const int Numbers[] = { 8, 4, 2 };
    size_t i;

    for (i = 0; i < SDL_arraysize(Counts); i++) {
        if (asked >= Numbers[i] && SDL_GPUTextureSupportsSampleCount(Device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, Counts[i]) &&
            SDL_GPUTextureSupportsSampleCount(Device, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, Counts[i])) {
            return Counts[i];
        }
    }
    return SDL_GPU_SAMPLECOUNT_1;
}

/* What's as big as the picture. */
#define MIN_TARGET_W 320
#define MIN_TARGET_H 240
static int FollowsWindow;

static void make_targets(int width, int height) {
    SDL_GPUTextureCreateInfo t;
    SDL_GPUTransferBufferCreateInfo tc;

    SDL_zero(t);
    t.type = SDL_GPU_TEXTURETYPE_2D;
    t.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    t.layer_count_or_depth = 1;
    t.num_levels = 1;
    t.width = width;
    t.height = height;
    t.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    Target = SDL_CreateGPUTexture(Device, &t);
    t.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    Base = SDL_CreateGPUTexture(Device, &t);
    Multisampled = NULL;
    if (Samples != SDL_GPU_SAMPLECOUNT_1) {
        t.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        t.sample_count = Samples;
        Multisampled = SDL_CreateGPUTexture(Device, &t);
    }
    t.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    t.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    t.sample_count = Samples;
    Depth = SDL_CreateGPUTexture(Device, &t);
    SDL_zero(tc);
    tc.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    tc.size = width * height * 4;
    ShotXfer = SDL_CreateGPUTransferBuffer(Device, &tc);
    TargetW = width;
    TargetH = height;
}

static void set_vsync(int vsync) {
    SDL_GPUPresentMode mode = SDL_GPU_PRESENTMODE_VSYNC;

    if (!vsync && SDL_WindowSupportsGPUPresentMode(Device, Window, SDL_GPU_PRESENTMODE_IMMEDIATE)) {
        mode = SDL_GPU_PRESENTMODE_IMMEDIATE;
    }
    SDL_SetGPUSwapchainParameters(Device, Window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, mode);
    VsyncOn = mode == SDL_GPU_PRESENTMODE_VSYNC;
}

/* A size of 0 x 0 asks for what the window can show of a 4:3 picture, pixel for pixel: the window's part that's the picture's, where
   the touch buttons have a part of their own (touch.h). */
static void resolve_size(int *width, int *height) {
    int w, h, x, y;
    int asked_h = *height;

    FollowsWindow = *width == 0 || *height == 0 || Wide;
    if (!FollowsWindow) {
        return;
    }
    SDL_GetWindowSizeInPixels(Window, &w, &h);
    touch_picture_area(w, h, &x, &y, &w, &h);
    if (w <= 0 || h <= 0) {
        return;
    }
    if (Wide && w * 3 > h * 4) {
        /* the window's shape, at the height asked for */
        if (asked_h != 0) {
            w = (int)((long long)w * asked_h / h);
            h = asked_h;
        }
    } else if (asked_h != 0) {
        return;
    } else if (w * 3 > h * 4) {
        w = h * 4 / 3;
    } else {
        h = w * 3 / 4;
    }
    *width = w < MIN_TARGET_W ? MIN_TARGET_W : w;
    *height = h < MIN_TARGET_H ? MIN_TARGET_H : h;
}

static void update_view_extra(void) {
    ViewExtra = Wide && TargetW * 3 > TargetH * 4 ? ScreenW * ((float)TargetW * 3 / ((float)TargetH * 4) - 1) / 2 : 0;
}

/* What it draws at, in pixels high: the button prompts are drawn at the size they're shown (prompts.c) */
int gfx_target_height(void) {
    return TargetH;
}

int gfx_view_extra(void) {
    return (int)ceilf(ViewExtra);
}

static int RenderH; /* what's been asked for: a wide picture's width comes from the window */
static int RenderW;

static void set_target_size(int width, int height, int remake) {
    RenderW = width;
    RenderH = height;
    resolve_size(&width, &height);
    if (remake || width != TargetW || height != TargetH) {
        SDL_ReleaseGPUTexture(Device, Target);
        SDL_ReleaseGPUTexture(Device, Base);
        SDL_ReleaseGPUTexture(Device, Depth);
        if (Multisampled != NULL) {
            SDL_ReleaseGPUTexture(Device, Multisampled);
        }
        SDL_ReleaseGPUTransferBuffer(Device, ShotXfer);
        make_targets(width, height);
        gfx_clear(0, 0, 0);
    }
    update_view_extra();
}

/* Android takes the window's surface away and gives it another: when the app's left and come back to, and sometimes when a phone
   that folds is opened or closed onto its other screen. SDL makes its swapchain again on the new one by itself, when getting or
   showing a picture is what tells it the surface is lost. When making a swapchain is what fails on the lost surface, SDL's Vulkan
   code (3.4.18) asks for no new surface, and every frame after fails the same way, a black screen for good: seen once in the
   emulator's folding phone (2026-11-11), Android's Vulkan saying "BufferQueue has been abandoned" every frame. So after a few frames
   running that couldn't get the window's picture, the window's claimed again, surface and all, and again every few frames till that
   works. */
#define RECLAIM_AFTER 8

static int AcquireFailed;

static void reclaim_window(const char *why) {
    fprintf(stderr, "gfx: no picture from the window (%s), so it's claimed again\n", why);
    SDL_WaitForGPUIdle(Device);
    SDL_ReleaseWindowFromGPUDevice(Device, Window);
    if (!SDL_ClaimWindowForGPUDevice(Device, Window)) {
        fprintf(stderr, "SDL_ClaimWindowForGPUDevice: %s\n", SDL_GetError());
        return;
    }
    if (!VsyncOn) {
        set_vsync(0);
    }
}

void gfx_window_resized(void) {
    if (FollowsWindow && Device != NULL) {
        SDL_WaitForGPUIdle(Device);
        set_target_size(RenderW, RenderH, 0);
        BaseStale = 1;
    }
}

static void atlas_reset(void);

static void make_atlas(void) {
    SDL_GPUTextureCreateInfo t;

    SDL_zero(t);
    t.type = SDL_GPU_TEXTURETYPE_2D;
    t.layer_count_or_depth = 1;
    t.num_levels = 1;
    t.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    t.width = AtlasSize;
    t.height = AtlasSize;
    t.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    Atlas = SDL_CreateGPUTexture(Device, &t);
    AtlasPixels = calloc((size_t)AtlasSize * AtlasSize, 4);
}

/* What's on it was made at the old factor, or with other textures in place of the game's, so it all goes, to come back as it's next
   drawn. */
static unsigned PackGeneration;

static int atlas_size_for(int factor) {
    return factor == 4 || texpack_active() ? ATLAS_BIG : ATLAS_NORMAL;
}

static void set_upscale(int factor) {
    int size;

    PackGeneration = texpack_generation();
    size = atlas_size_for(factor);
    Upscale = factor;
    NumDirty = 0;
    if (size != AtlasSize) {
        SDL_ReleaseGPUTexture(Device, Atlas);
        free(AtlasPixels);
        AtlasSize = size;
        make_atlas();
        /* the second atlas is half its size: made again when next written */
        if (SurfTex != NULL) {
            SDL_ReleaseGPUTexture(Device, SurfTex);
            SurfTex = NULL;
        }
        free(SurfPixels);
        SurfPixels = NULL;
        NumSurfDirty = 0;
    }
    atlas_reset();
}

void gfx_configure(const GfxConfig *config) {
    SDL_GPUSampleCount samples;

    SDL_WaitForGPUIdle(Device);
    /* filtered, a tile's border holds the next tile's edge, and it doesn't otherwise */
    if (config->upscale != Upscale || texpack_generation() != PackGeneration || !config->smooth != !Smooth) {
        Smooth = config->smooth;
        set_upscale(config->upscale);
    }
    Wide = config->wide;
    Icons = config->icons;
    samples = sample_count(config->antialias);
    if (samples != Samples) {
        Samples = samples;
        make_pipelines();
        set_target_size(config->width, config->height, 1);
    } else {
        set_target_size(config->width, config->height, 0);
    }
    set_vsync(config->vsync);
    Smooth = config->smooth;
    Stepping = config->fps == 0 || config->fps > 30;
    Unlimited = config->fps == 0;
    PictureRate = config->fps;
    StepsPerFrame = 2 * config->fps / 60;
    StepsDone = 0;
    BaseStale = 1;
}

/* Unless it's told not to, SDL asks a Vulkan device for features this renderer doesn't use: clip distances in shaders, indirect draws'
   first instance and anisotropic filtering. Many phones haven't got them, so they're off everywhere. It does use depth clamping, which
   Direct3D 12 and Metal always have, but a phone may not: then a point outside the depth range is clipped instead of drawn at its edge. */
static SDL_GPUDevice *make_device(int clamp) {
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_GPUDevice *device;

    SDL_SetBooleanProperty(props, GPU_SHADERS, true);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, false);
    SDL_SetStringProperty(props, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, GPU_DRIVER);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_CLIP_DISTANCE_BOOLEAN, false);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_INDIRECT_DRAW_FIRST_INSTANCE_BOOLEAN, false);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_ANISOTROPY_BOOLEAN, false);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_DEPTH_CLAMPING_BOOLEAN, clamp != 0);
    device = SDL_CreateGPUDeviceWithProperties(props);
    SDL_DestroyProperties(props);
    return device;
}

#ifdef GPU_VULKAN
static void append(char *out, size_t size, const char *format, ...) {
    size_t used = strlen(out);
    va_list args;

    va_start(args, format);
    SDL_vsnprintf(out + used, size - used, format, args);
    va_end(args);
}

/* Why SDL found no Vulkan device to use, for the log and the message: each one's name, and what it hasn't got of what SDL still needs
   with the features above turned off (SDL_gpu_vulkan.c, VULKAN_INTERNAL_IsDeviceSuitable). */
static void vulkan_lacks(char *out, size_t size) {
    static const char *const Extensions[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_KHR_MAINTENANCE1_EXTENSION_NAME };
    PFN_vkGetInstanceProcAddr get;
    PFN_vkCreateInstance create_instance = NULL;
    PFN_vkDestroyInstance destroy_instance;
    PFN_vkEnumeratePhysicalDevices devices_of;
    PFN_vkGetPhysicalDeviceProperties properties_of;
    PFN_vkGetPhysicalDeviceFeatures features_of;
    PFN_vkEnumerateDeviceExtensionProperties extensions_of;
    VkApplicationInfo app;
    VkInstanceCreateInfo info;
    VkInstance instance;
    VkPhysicalDevice devices[4];
    uint32_t count = SDL_arraysize(devices), i, j, k, n;

    out[0] = 0;
    if (!SDL_Vulkan_LoadLibrary(NULL)) {
        append(out, size, "There's no Vulkan here: %s", SDL_GetError());
        return;
    }
    get = (PFN_vkGetInstanceProcAddr)SDL_Vulkan_GetVkGetInstanceProcAddr();
    if (get != NULL) {
        create_instance = (PFN_vkCreateInstance)get(NULL, "vkCreateInstance");
    }
    SDL_zero(app);
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.apiVersion = VK_API_VERSION_1_0;
    SDL_zero(info);
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pApplicationInfo = &app;
    if (create_instance == NULL || create_instance(&info, NULL, &instance) != VK_SUCCESS) {
        append(out, size, "Vulkan won't start here.");
        SDL_Vulkan_UnloadLibrary();
        return;
    }
    destroy_instance = (PFN_vkDestroyInstance)get(instance, "vkDestroyInstance");
    devices_of = (PFN_vkEnumeratePhysicalDevices)get(instance, "vkEnumeratePhysicalDevices");
    properties_of = (PFN_vkGetPhysicalDeviceProperties)get(instance, "vkGetPhysicalDeviceProperties");
    features_of = (PFN_vkGetPhysicalDeviceFeatures)get(instance, "vkGetPhysicalDeviceFeatures");
    extensions_of = (PFN_vkEnumerateDeviceExtensionProperties)get(instance, "vkEnumerateDeviceExtensionProperties");
    if (devices_of(instance, &count, devices) < 0 || count == 0) {
        append(out, size, "Vulkan has no graphics device here.");
        count = 0;
    }
    for (i = 0; i < count; i++) {
        VkPhysicalDeviceProperties p;
        VkPhysicalDeviceFeatures f;
        VkExtensionProperties *has = NULL;
        int lacking = 0;

        properties_of(devices[i], &p);
        features_of(devices[i], &f);
        append(out, size, "%s%s, Vulkan %u.%u.%u: ", i ? "\n" : "", p.deviceName, VK_API_VERSION_MAJOR(p.apiVersion),
               VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion));
        if (!f.independentBlend) {
            append(out, size, "%sno independentBlend", lacking++ ? ", " : "");
        }
        if (!f.imageCubeArray) {
            append(out, size, "%sno imageCubeArray", lacking++ ? ", " : "");
        }
        if (!f.sampleRateShading) {
            append(out, size, "%sno sampleRateShading", lacking++ ? ", " : "");
        }
        n = 0;
        if (extensions_of(devices[i], NULL, &n, NULL) >= 0 && n > 0) {
            has = calloc(n, sizeof(*has));
        }
        if (has != NULL && extensions_of(devices[i], NULL, &n, has) >= 0) {
            for (j = 0; j < SDL_arraysize(Extensions); j++) {
                for (k = 0; k < n && strcmp(has[k].extensionName, Extensions[j]) != 0; k++) {
                }
                if (k == n) {
                    append(out, size, "%sno %s", lacking++ ? ", " : "", Extensions[j]);
                }
            }
        }
        free(has);
        if (lacking == 0) {
            append(out, size, "has all SDL needs");
        }
    }
    destroy_instance(instance, NULL);
    SDL_Vulkan_UnloadLibrary();
}
#endif

/* A phone can take the app's window away as it starts, when something else comes to the front: Android 16 did in the emulator
   (2026-11-12), and the game, with a device and no window, crashed drawing its first frame. There's no window to claim till the
   app's in front again, and SDL holds the game in its events till then, so the claim's tried again after them. */
#define CLAIM_TRIES 100

static int claim_window(void) {
    int i;

    for (i = 0; i < CLAIM_TRIES; i++) {
        if (SDL_ClaimWindowForGPUDevice(Device, Window)) {
            return 1;
        }
#ifndef SDL_PLATFORM_ANDROID
        break;
#else
        if (i == 0) {
            fprintf(stderr, "gfx: no window to claim yet (%s), so waiting for it\n", SDL_GetError());
        }
        SDL_PumpEvents();
        SDL_Delay(50);
#endif
    }
    return 0;
}

/* It couldn't be set up. With no device nothing's drawn, as in a run without a window; with one and nothing made for it, the first
   frame crashed. */
static int init_failed(void) {
    SDL_DestroyGPUDevice(Device);
    Device = NULL;
    return 0;
}

int gfx_init(void *window, const GfxConfig *config) {
    int width = config->width, height = config->height;
    Wide = config->wide;
    RenderW = width;
    RenderH = height;
    SDL_GPUSamplerCreateInfo sc;
    SDL_GPUBufferCreateInfo bc;
    SDL_GPUTransferBufferCreateInfo tc;

    Window = window;
    Device = WithoutClamp ? NULL : make_device(1);
    if (Device == NULL) {
        if (!WithoutClamp) {
            fprintf(stderr, "gfx: no " GPU_DRIVER " device with depth clamping (%s), so trying one without\n", SDL_GetError());
        }
        Device = make_device(0);
        DepthClip = 1;
    }
    if (Device == NULL) {
        char error[256], why[1024] = "", message[1400];

        SDL_strlcpy(error, SDL_GetError(), sizeof(error));
#ifdef GPU_VULKAN
        vulkan_lacks(why, sizeof(why));
#endif
        fprintf(stderr, "SDL_CreateGPUDevice: %s\n%s\n", error, why);
        SDL_snprintf(message, sizeof(message), "%s%s%s", GPU_NEEDS, why[0] ? "\n\n" : "", why);
        platform_fatal(message);
        return 0;
    }
    if (DepthClip) {
        fprintf(stderr, "gfx: the device has no depth clamping, so depth is clipped\n");
    }
    /* the GPU and its driver, for the log (docs/PORT.md, The log): a crash in a driver is the driver's module in the report */
    {
        static int said;
        SDL_PropertiesID p = SDL_GetGPUDeviceProperties(Device);

        if (!said) {
            said = 1;
            const char *driver = SDL_GetStringProperty(p, SDL_PROP_GPU_DEVICE_DRIVER_NAME_STRING, "");

            printf("gfx: %s on %s, driver %s%s%s\n", SDL_GetGPUDeviceDriver(Device), SDL_GetStringProperty(p, SDL_PROP_GPU_DEVICE_NAME_STRING, "a GPU"),
                   driver, driver[0] ? " " : "",
                   SDL_GetStringProperty(p, SDL_PROP_GPU_DEVICE_DRIVER_INFO_STRING, SDL_GetStringProperty(p, SDL_PROP_GPU_DEVICE_DRIVER_VERSION_STRING, "?")));
        }
    }
    if (!claim_window()) {
        fprintf(stderr, "SDL_ClaimWindowForGPUDevice: %s\n", SDL_GetError());
        return init_failed();
    }
    if (!config->vsync) {
        set_vsync(0);
    }
    ShaderV = make_shader(VS_SRC, "vs_5_1", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1, 0);
    ShaderF = make_shader(FS_SRC, "ps_5_1", SDL_GPU_SHADERSTAGE_FRAGMENT, 5, 1, 0);
    if (ShaderV == NULL || ShaderF == NULL) {
        return init_failed();
    }
    {
        const char *sun = getenv("CRASHBASH_GFX_SUN");
        float up = 60, round = 45;

        if (sun != NULL) {
            SDL_sscanf(sun, "%f,%f", &up, &round);
            SunFixed = 1;
        }
        SunUp = up;
        SunRound = round;
        sun_set(up, round);
    }
    make_sun();
    make_glow();
    make_light();
    Samples = sample_count(config->antialias);
    Smooth = config->smooth;
    if (!make_pipelines()) {
        fprintf(stderr, "Pipeline: %s\n", SDL_GetError());
        return init_failed();
    }
    PipeOverlay = make_pipeline_for(ShaderV, ShaderF, SDL_GPU_BLENDFACTOR_SRC_ALPHA, SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                                    SDL_GPU_BLENDOP_ADD, 1, 0, SDL_GetGPUSwapchainTextureFormat(Device, Window), SDL_GPU_SAMPLECOUNT_1, 0);
    if (PipeOverlay == NULL) {
        fprintf(stderr, "Overlay pipeline: %s\n", SDL_GetError());
    }

    resolve_size(&width, &height);
    make_targets(width, height);
    update_view_extra();

    Upscale = config->upscale;
    Icons = config->icons;
    PackGeneration = texpack_generation();
    AtlasSize = atlas_size_for(Upscale);
    make_atlas();

    SDL_zero(sc);
    sc.min_filter = SDL_GPU_FILTER_NEAREST;
    sc.mag_filter = SDL_GPU_FILTER_NEAREST;
    sc.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sc.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    Sampler = SDL_CreateGPUSampler(Device, &sc);
    sc.min_filter = SDL_GPU_FILTER_LINEAR;
    sc.mag_filter = SDL_GPU_FILTER_LINEAR;
    SamplerSmooth = SDL_CreateGPUSampler(Device, &sc);

    SDL_zero(bc);
    bc.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    bc.size = MAX_TRIS * 3 * sizeof(GpuVert);
    VertexBuf = SDL_CreateGPUBuffer(Device, &bc);
    SDL_zero(tc);
    tc.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tc.size = bc.size;
    VertexXfer = SDL_CreateGPUTransferBuffer(Device, &tc);
    tc.size = ATLAS_UPLOAD_BYTES;
    AtlasXfer = SDL_CreateGPUTransferBuffer(Device, &tc);
    if (!Target || !Base || !Depth || !Atlas || !Sampler || !SamplerSmooth || !VertexBuf || !VertexXfer || !AtlasXfer || !ShotXfer ||
        !SurfNone || !ShadowNone || !SamplerShadow || !SurfXfer) {
        fprintf(stderr, "GPU resources: %s\n", SDL_GetError());
        return 0;
    }
    Stepping = config->fps == 0 || config->fps > 30;
    Unlimited = config->fps == 0;
    PictureRate = config->fps;
    StepsPerFrame = 2 * config->fps / 60;
    Tris = malloc(sizeof(Tri) * MAX_TRIS);
    Shown = malloc(sizeof(Tri) * MAX_TRIS);
    Order = malloc(sizeof(int) * MAX_TRIS);
    Loose = malloc(sizeof(int) * MAX_TRIS);
    ShownLoose = malloc(sizeof(int) * MAX_TRIS);
    Textures = malloc(sizeof(Cached) * MAX_TEXTURES);
    launcher_gpu(Device, Window, (int)SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    gfx_begin_frame();
    return 1;
}

void gfx_quit(void) {
    if (Device != NULL) {
        SDL_WaitForGPUIdle(Device);
    }
}

void gfx_clear(uint8_t r, uint8_t g, uint8_t b) {
    ClearPending = 1;
    ClearRGB[0] = r;
    ClearRGB[1] = g;
    ClearRGB[2] = b;
}

void gfx_set_screen(int width, int height) {
    ScreenW = width;
    ScreenH = height;
    update_view_extra();
}

void gfx_set_clip(int x, int y, int w, int h) {
    float sx = (float)TargetW / (ScreenW + ViewExtra * 2), sy = (float)TargetH / ScreenH;
    SDL_Rect r;

    /* a view of the whole screen is a view of the whole picture */
    if (ViewExtra != 0 && x <= 0 && x + w >= ScreenW) {
        r.x = 0;
        r.y = (int)(y * sy);
        r.w = TargetW;
        r.h = (int)(h * sy);
        if (NumClips > 0 && memcmp(&Clips[CurClip], &r, sizeof(r)) == 0) {
            return;
        }
        if (NumClips < MAX_CLIPS) {
            CurClip = NumClips++;
            Clips[CurClip] = r;
        }
        return;
    }
    x = (int)(x + ViewExtra);
    r.x = (int)(x * sx);
    r.y = (int)(y * sy);
    r.w = (int)(w * sx);
    r.h = (int)(h * sy);
    if (NumClips > 0 && memcmp(&Clips[CurClip], &r, sizeof(r)) == 0) {
        return;
    }
    if (NumClips < MAX_CLIPS) {
        CurClip = NumClips++;
        Clips[CurClip] = r;
    }
}

int gfx_current_clip(void) {
    return CurClip;
}

void gfx_use_clip(int clip) {
    CurClip = clip;
}

void gfx_set_depth(int layer) {
    DepthOn = layer;
}

void gfx_mark(uint64_t object, int face) {
    MarkObject = object;
    MarkFace = face;
}

void gfx_mark_owner(uint64_t owner) {
    MarkOwner = owner;
}

void gfx_relight(int on, float cx, float cy, float distance, float squash_x, float squash_y) {
    Relight = on && distance > 0 && squash_x > 0 && squash_y > 0;
    RelightView[0] = cx;
    RelightView[1] = cy;
    RelightView[2] = distance;
    RelightView[3] = squash_x;
    RelightView[4] = squash_y;
}

void gfx_own_light(int own) {
    OwnLight = own;
}

static int Unlit;

void gfx_unlit(int on) {
    Unlit = on;
}

static signed char NextNormals[3][3];
static unsigned char NextSway[3];
static int HaveSway;
#define WIND_REACH 42.0f /* how far a point that sways wholly goes each way, in the game's units */
static int HaveNormals;

static float NextWas[9];
static int HaveWas;

void gfx_was(const float *was) {
    HaveWas = 1;
    if (was != NULL) {
        memcpy(NextWas, was, sizeof(NextWas));
        HaveWas = 2;
    }
}

static int moved_far(const Tri *t);

int gfx_sun_casts(void) {
    return PipeShadow != NULL;
}

void gfx_sun(float to[3]) {
    to[0] = -SunAxes[2][0];
    to[1] = -SunAxes[2][1];
    to[2] = -SunAxes[2][2];
}

void gfx_normals(const signed char n[3][3]) {
    memcpy(NextNormals, n, sizeof(NextNormals));
    HaveNormals = 1;
}

void gfx_liquid(const float rows[12], const float level[3], const float above[3], float play) {
    memcpy(LiquidRows, rows, sizeof(LiquidRows));
    memcpy(LiquidSky, level, sizeof(float) * 3);
    memcpy(&LiquidSky[3], above, sizeof(float) * 3);
    LiquidSky[6] = play;
    HaveRows = 1;
}

void gfx_sway(const unsigned char s[3]) {
    memcpy(NextSway, s, sizeof(NextSway));
    HaveLiquid |= s[0] >= 256 - 90;
    HaveSway = 1;
}

/* The wind for the vertex shaders (VS_SRC): the time, and how far across and up a whole sway is, from the game's view back to
   the picture's own space (view_back). All 0 with no remaster's look, for the launcher's examples, and for a test
   (CRASHBASH_GFX_WIND=0), whose shots are then the same from run to run. */
static void view_back(float view[4]);

static void wind_now(float wind[4], int psx) {
    static int on = -1;
    float view[4];

    if (on < 0) {
        const char *e = getenv("CRASHBASH_GFX_WIND");

        on = e == NULL || e[0] != '0';
    }
    wind[0] = wind[1] = wind[2] = wind[3] = 0;
    if (!on || !ShownRelight || psx) {
        return;
    }
    view_back(view);
    wind[0] = (float)((double)(SDL_GetTicksNS() % 3600000000000ull) * 1.6e-9);
    wind[1] = view[1] > 1e-9f ? WIND_REACH / view[1] : 0;
    wind[2] = view[3] > 1e-9f ? WIND_REACH * 0.25f / view[3] : 0;
}

int gfx_mark_shows(int what) {
    int was = MarkShows;

    MarkShows = what;
    return was;
}

void gfx_sun_look(float up, float round, float r, float g, float b) {
    if (!SunFixed && (up != SunUp || round != SunRound)) {
        SunUp = up;
        SunRound = round;
        sun_set(up, round);
    }
    SunColour[0] = r;
    SunColour[1] = g;
    SunColour[2] = b;
}

static void add_light(float x, float y, float w, float reach, float r, float g, float b, int steady) {
    Light *l;

    if (NumLights >= GFX_MAX_LIGHTS || !(w > 1) || !(reach > 0)) {
        return;
    }
    l = &Lights[NumLights++];
    l->x = x;
    l->y = y;
    l->w = w;
    l->reach = reach;
    l->rgb[0] = r;
    l->rgb[1] = g;
    l->rgb[2] = b;
    l->steady = steady;
}

void gfx_light(float x, float y, float w, float reach, float r, float g, float b) {
    add_light(x, y, w, reach, r, g, b, 0);
}

void gfx_lamp(float x, float y, float w, float reach, float r, float g, float b) {
    add_light(x, y, w, reach, r, g, b, 1);
}

void gfx_haze(float from, float to, float much, float r, float g, float b) {
    Haze[0] = from;
    Haze[1] = to;
    Haze[2] = much;
    Haze[3] = r;
    Haze[4] = g;
    Haze[5] = b;
}

void gfx_begin_frame(void) {
    Haze[2] = 0;
    NumLights = 0;
    NumGlow = 0;
    NumTris = 0;
    NumLoose = 0;
    NumClips = 0;
    CurClip = 0;
    gfx_set_clip(0, 0, ScreenW, ScreenH);
}

static int MostTris; /* the most a frame has had (gfx_counts) */
static void time_add(int what, Uint64 from);
static int TimeRuns;

void gfx_tri(int key, const GfxVert v[3], const GfxTex *tex, int blend) {
    Tri *t;

    if (NumTris >= MAX_TRIS) {
        MostTris = MAX_TRIS + 1;
        return;
    }
    if (NumTris >= MostTris) {
        MostTris = NumTris + 1;
    }
    /* (a face that only casts a shadow, of a model that isn't in the world: nothing) */
    if (Unlit && OwnLight == 2) {
        HaveNormals = 0;
        HaveWas = 0;
        return;
    }
    NumGlow += blend == GFX_GLOW;
    t = &Tris[NumTris++];
    memcpy(t->v, v, sizeof(t->v));
    t->tex = tex;
    t->key = key;
    t->blend = (short)blend;
    t->clip = (short)CurClip;
    t->depth = (char)DepthOn;
    t->moving = 0;
    t->wind = 0;
    t->hidden = 0;
    t->mesh = 0;
    t->object = MarkObject;
    t->owner = MarkOwner;
    t->shows = (char)MarkShows;
    t->lit = (char)((v[0].w == 1 && v[1].w == 1 && v[2].w == 1) || (Unlit && !OwnLight) ? 0 : OwnLight == 2 ? 3 : !OwnLight ? 2 : Unlit ? 4 : 1);
    t->face = MarkFace++;
    if (HaveNormals) {
        memcpy(t->n, NextNormals, sizeof(t->n));
        HaveNormals = 0;
    } else {
        memset(t->n, 0, sizeof(t->n));
    }
    if (HaveSway) {
        memcpy(t->sway, NextSway, sizeof(t->sway));
        HaveSway = 0;
    } else {
        memset(t->sway, 0, sizeof(t->sway));
    }
    t->given = (char)(HaveWas != 0);
    if (!t->given) {
        Loose[NumLoose++] = NumTris - 1;
    }
    if (HaveWas == 2) {
        int j;

        for (j = 0; j < 3; j++) {
            t->from[j].x = NextWas[j * 3];
            t->from[j].y = NextWas[j * 3 + 1];
            t->from[j].w = NextWas[j * 3 + 2];
        }
        t->moving = (char)!moved_far(t);
    }
    HaveWas = 0;
}

void gfx_face_tri(int key, const GfxVert v[3], const GfxTex *tex, int blend, int wind, int hidden) {
    int before = NumTris;

    gfx_tri(key, v, tex, blend);
    if (NumTris != before) {
        Tris[before].wind = (signed char)wind;
        Tris[before].hidden = (char)hidden;
        Tris[before].mesh = 1;
    }
}

int gfx_stepping(void) {
    return Stepping;
}

/* UNLIMITED's pictures a second: the screen's rate with vsync on, as one more would only be dropped; without, as many as the cap */
int gfx_unlimited_rate(void) {
    const SDL_DisplayMode *mode = Window != NULL ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(Window)) : NULL;

    if (VsyncOn && mode != NULL && mode->refresh_rate > 0) {
        return (int)(mode->refresh_rate + 0.5f);
    }
    return GFX_UNLIMITED_CAP;
}

void gfx_quad(int key, const GfxVert v[4], const GfxTex *tex, int blend) {
    GfxVert a[3];

    /* the PS1 draws the first triangle first, and a later add in a bucket draws earlier */
    a[0] = v[1];
    a[1] = v[3];
    a[2] = v[2];
    gfx_tri(key, a, tex, blend);
    gfx_tri(key, v, tex, blend);
}

/* the texture atlas */
static unsigned AtlasResets; /* how many times it has been emptied */

/* The most triangles a frame has had (one more than the most there can be, if some were dropped), the most there can be, and how
   many times the atlas has filled and been emptied: for a test to see how near the limits a scene is */
void gfx_counts(int *most_tris, int *max_tris, unsigned *atlas_resets) {
    *most_tris = MostTris;
    *max_tris = MAX_TRIS;
    *atlas_resets = AtlasResets;
}

static void atlas_reset(void) {
    AtlasResets++;
    gfx_forget_textures();
    NumTextures = 0;
    ShelfX = ShelfY = ShelfH = 0;
}

static uint32_t decode_colour(uint16_t c) {
    uint32_t r, g, b, a;

    if (c == 0) {
        return 0;
    }
    r = (c & 0x1F) * 255 / 31;
    g = ((c >> 5) & 0x1F) * 255 / 31;
    b = ((c >> 10) & 0x1F) * 255 / 31;
    a = (c & 0x8000) ? 128 : 255;
    return r | (g << 8) | (b << 16) | (a << 24);
}

static size_t edge_bytes(const GfxEdge *e) {
    return e->bpp == 8 ? (size_t)((e->w + 1) & ~1) * e->h : (size_t)((e->w + 3) / 4 * 2) * e->h;
}

static uint32_t edge_texel(const GfxEdge *e, int x, int y) {
    const uint16_t *pal = e->palette;

    if (e->bpp == 8) {
        return decode_colour(pal[((const uint8_t *)e->pixels)[y * ((e->w + 1) & ~1) + x]]);
    }
    return decode_colour(pal[(((const uint8_t *)e->pixels)[y * ((e->w + 3) / 4 * 2) + x / 2] >> ((x & 1) * 4)) & 15]);
}

/* Two levels: ids seen since the last gfx_forget_textures, then the pixels' own content, for when the same pixels load again. */
#define ID_SLOTS 65536
typedef struct {
    uint64_t id;
    int gen, index;
} IdSlot;
static IdSlot IdCache[ID_SLOTS];
static int IdGen = 1;

static uint64_t hash_bytes(const uint8_t *p, size_t n, uint64_t h) {
    size_t i;

    for (i = 0; i < n; i++) {
        h = (h ^ p[i]) * 0x100000001B3ULL;
    }
    return h;
}

/* Copies the rect of the atlas to the GPU with the frame. */
static void mark_dirty(int x, int y, int w, int h) {
    /* a big one goes in strips that fit a frame */
    while (NumDirty < MAX_DIRTY && h * w * 4 > ATLAS_UPLOAD_BYTES) {
        int rows = ATLAS_UPLOAD_BYTES / (w * 4);

        Dirty[NumDirty].x = x;
        Dirty[NumDirty].y = y;
        Dirty[NumDirty].w = w;
        Dirty[NumDirty].h = rows;
        NumDirty++;
        y += rows;
        h -= rows;
    }
    /* too much waiting to keep a list of: all of it again, in strips that fit a frame */
    if (NumDirty >= MAX_DIRTY) {
        int rows = ATLAS_UPLOAD_BYTES / (AtlasSize * 4);
        int top;

        NumDirty = 0;
        for (top = 0; top < AtlasSize; top += rows) {
            Dirty[NumDirty].x = 0;
            Dirty[NumDirty].y = top;
            Dirty[NumDirty].w = AtlasSize;
            Dirty[NumDirty].h = top + rows > AtlasSize ? AtlasSize - top : rows;
            NumDirty++;
        }
        return;
    }
    Dirty[NumDirty].x = x;
    Dirty[NumDirty].y = y;
    Dirty[NumDirty].w = w;
    Dirty[NumDirty].h = h;
    NumDirty++;
}

/* In a cached texture's factor: it came from the pack. */
#define FACTOR_REPLACED (-1)

/* How far into a tile its edge is eased, in the tile's own texels, and how different two edge texels can be and still be the same art. */
#define RELAX_TEXELS 4
#define RELAX_MOST 240

/* The art's tiles don't quite meet: its square texels hide that, and filtering shows it as a line. So both sides of a join ease over their last
   few texels to the colour halfway between them, which each works out for itself, and the border holds that too. */
static void relax_edge(uint32_t *px, int side, int k, int sw, int sh, int factor, uint32_t other) {
    int across = side == GFX_LEFT || side == GFX_RIGHT;
    int depth = RELAX_TEXELS * (factor > 0 ? factor : 1);
    int step = across ? (side == GFX_LEFT ? 1 : -1) : (side == GFX_TOP ? AtlasSize : -AtlasSize);
    uint32_t *edge = across ? px + (ShelfY + 1 + k) * AtlasSize + ShelfX + (side == GFX_LEFT ? 1 : sw)
                            : px + (ShelfY + (side == GFX_TOP ? 1 : sh)) * AtlasSize + ShelfX + 1 + k;
    uint32_t own = *edge;
    int gap[3];
    int c, d;

    if ((own >> 24) == 0 || (other >> 24) == 0) {
        return;
    }
    for (c = 0; c < 3; c++) {
        gap[c] = (int)((other >> (c * 8)) & 255) - (int)((own >> (c * 8)) & 255);
    }
    if (abs(gap[0]) + abs(gap[1]) + abs(gap[2]) > RELAX_MOST) {
        return;
    }
    if (depth > (across ? sw : sh) / 2) {
        depth = (across ? sw : sh) / 2;
    }
    for (d = 0; d < depth; d++) {
        uint32_t *t = edge + step * d;
        uint32_t out = *t & 0xFF000000u;

        if ((*t >> 24) == 0) {
            break;
        }
        for (c = 0; c < 3; c++) {
            int v = (int)((*t >> (c * 8)) & 255) + gap[c] * (depth - d) / (depth * 2);

            out |= (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v) << (c * 8);
        }
        *t = out;
    }
    edge[-step] = *edge;
}

/* icon: made sharp at factor (upscale_texels_sharp), rather than upscale_texels */
/* The texels just put at the shelf's place, sw x sh: each clear one takes the colour next to it, for filtering to blend with (it's still
 * clear, so it's never drawn itself), and a border of one all round copies the edges. */
static void atlas_finish(int sw, int sh) {
    uint32_t *px = (uint32_t *)AtlasPixels, *out;
    int x, y;

    for (y = 0; y < sh; y++) {
        out = px + (ShelfY + 1 + y) * AtlasSize + ShelfX + 1;
        for (x = 0; x < sw; x++) {
            if ((out[x] >> 24) == 0) {
                uint32_t beside = 0;

                if (x > 0 && (out[x - 1] >> 24) != 0) {
                    beside = out[x - 1];
                } else if (x + 1 < sw && (out[x + 1] >> 24) != 0) {
                    beside = out[x + 1];
                } else if (y > 0 && (out[x - AtlasSize] >> 24) != 0) {
                    beside = out[x - AtlasSize];
                } else if (y + 1 < sh && (out[x + AtlasSize] >> 24) != 0) {
                    beside = out[x + AtlasSize];
                }
                out[x] = beside & 0xFFFFFF;
            }
        }
    }
    for (y = 1; y <= sh; y++) {
        out = px + (ShelfY + y) * AtlasSize + ShelfX;
        out[0] = out[1];
        out[sw + 1] = out[sw];
    }
    memcpy(px + ShelfY * AtlasSize + ShelfX, px + (ShelfY + 1) * AtlasSize + ShelfX, (size_t)(sw + 2) * 4);
    memcpy(px + (ShelfY + sh + 1) * AtlasSize + ShelfX, px + (ShelfY + sh) * AtlasSize + ShelfX, (size_t)(sw + 2) * 4);
}

static const GfxTex *texture_scaled(uint64_t id, const void *pixels, int w, int h, int bpp, const void *palette, int factor, int sharp, const void *source, int top, const GfxEdge *edges, int icon) {
    static uint32_t *decoded;
    static int decoded_size;
    Cached *c;
    uint32_t *out;
    uint32_t *art = NULL; /* from the texture pack */
    int own_factor = factor, own_sharp = sharp, own_icon = icon;
    int i, x, y;
    int sw = w * factor, sh = h * factor;
    uint64_t hash, pack_hash;
    size_t bytes;
    IdSlot *slot = &IdCache[(id * 0x9E3779B97F4A7C15ULL) >> 48];

    if (id != 0 && slot->gen == IdGen && slot->id == id) {
        return &Textures[slot->index].t;
    }
    if (w <= 0 || h <= 0 || w > 1024 || h > 1024) {
        return NULL;
    }
    bytes = bpp == 16 ? (size_t)w * h * 2 : bpp == 8 ? (size_t)((w + 1) & ~1) * h : (size_t)((w + 3) / 4 * 2) * h;
    hash = hash_bytes(pixels, bytes, 0xCBF29CE484222325ULL);
    if (palette != NULL) {
        hash = hash_bytes(palette, bpp == 8 ? 512 : 32, hash);
    }
    /* a pack names a texture by how it is at rest */
    pack_hash = hash;
    /* the same pixels beside other tiles have other borders */
    if (edges != NULL && Smooth) {
        for (i = 0; i < 4; i++) {
            if (edges[i].pixels != NULL) {
                hash = hash_bytes(edges[i].pixels, edge_bytes(&edges[i]), hash + (uint64_t)i);
                hash = hash_bytes(edges[i].palette, edges[i].bpp == 8 ? 512 : 32, hash);
            }
        }
    }
    if (source != pixels && (texpack_active() || texpack_dumping())) {
        pack_hash = hash_bytes(source, bytes, 0xCBF29CE484222325ULL);
        if (palette != NULL) {
            pack_hash = hash_bytes(palette, bpp == 8 ? 512 : 32, pack_hash);
        }
    }
    /* a replacement's found by its hash, whatever the settings would have made of the original */
    if (texpack_has(pack_hash)) {
        factor = FACTOR_REPLACED;
        sharp = 0;
        icon = 0;
    }
    for (i = NumTextures - 1; i >= 0; i--) {
        c = &Textures[i];
        if (c->hash == hash && c->w == w && c->h == h && c->factor == factor && c->t.sharp == sharp && c->icon == icon) {
            slot->gen = IdGen;
            slot->id = id;
            slot->index = i;
            return &c->t;
        }
    }
    if (factor == FACTOR_REPLACED) {
        art = texpack_load(pack_hash, &sw, &sh);
        if (art == NULL) {
            /* the game's own, as a broken file shouldn't leave a hole */
            texpack_drop(pack_hash);
            return texture_scaled(id, pixels, w, h, bpp, palette, own_factor, own_sharp, source, top, edges, own_icon);
        }
    }
    if (NumTextures >= MAX_TEXTURES) {
        atlas_reset();
    }
    if (ShelfX + sw + 2 > AtlasSize) {
        ShelfX = 0;
        ShelfY += ShelfH;
        ShelfH = 0;
    }
    if (ShelfY + sh + 2 > AtlasSize) {
        atlas_reset();
    }
    slot->gen = IdGen;
    slot->id = id;
    slot->index = NumTextures;
    c = &Textures[NumTextures++];
    c->hash = hash;
    c->pixels = pixels;
    c->palette = palette;
    c->w = w;
    c->h = h;
    c->bpp = bpp;
    c->factor = factor;
    c->icon = icon;
    c->t.sharp = sharp;
    c->t.w = w;
    c->t.h = h;
    c->t.joined = 0;
    c->t.icon = icon;
    c->t.crisp = icon;
    c->t.plain = NULL;
    /* one texel of border all round, copied from the edges below */
    c->t.u0 = (float)(ShelfX + 1) / AtlasSize;
    c->t.v0 = (float)(ShelfY + 1) / AtlasSize;
    c->t.us = (float)sw / w / AtlasSize;
    c->t.vs = (float)sh / h / AtlasSize;
    if (factor != 1 && w * h > decoded_size) {
        free(decoded);
        decoded = malloc(sizeof(uint32_t) * (size_t)w * h);
        decoded_size = w * h;
    }
    for (y = 0; art == NULL && y < h; y++) {
        out = factor != 1 ? decoded + y * w : (uint32_t *)AtlasPixels + (ShelfY + 1 + y) * AtlasSize + ShelfX + 1;
        if (bpp == 16) {
            const uint16_t *row = (const uint16_t *)pixels + y * w;
            for (x = 0; x < w; x++) {
                out[x] = decode_colour(row[x]) | 0xFF000000u; /* a full-screen picture: black is black here */
            }
        } else if (bpp == 8) {
            const uint8_t *row = (const uint8_t *)pixels + y * ((w + 1) & ~1);
            const uint16_t *pal = palette;
            for (x = 0; x < w; x++) {
                out[x] = decode_colour(pal ? pal[row[x]] : 0x7FFF);
            }
        } else {
            const uint8_t *row = (const uint8_t *)pixels + y * ((w + 3) / 4 * 2);
            const uint16_t *pal = palette;
            for (x = 0; x < w; x++) {
                int n = (row[x / 2] >> ((x & 1) * 4)) & 15;
                out[x] = decode_colour(pal ? pal[n] : 0x7FFF);
            }
        }
    }
    if (art == NULL && texpack_dumping()) {
        if (factor != 1) {
            texpack_dump(pack_hash, decoded, w, h, w * 4, top);
        } else {
            texpack_dump(pack_hash, (uint32_t *)AtlasPixels + (ShelfY + 1) * AtlasSize + ShelfX + 1, w, h, AtlasSize * 4, top);
        }
    }
    if (art != NULL) {
        for (y = 0; y < sh; y++) {
            memcpy((uint32_t *)AtlasPixels + (ShelfY + 1 + y) * AtlasSize + ShelfX + 1, art + (y + top * sh / h) % sh * sw, (size_t)sw * 4);
        }
        free(art);
    } else if (factor != 1) {
        static uint32_t *big;
        static int big_size;

        if (sw * sh > big_size) {
            free(big);
            big = malloc(sizeof(uint32_t) * (size_t)sw * sh);
            big_size = sw * sh;
        }
        if (icon) {
            upscale_texels_sharp(decoded, w, h, big);
        } else {
            upscale_texels(decoded, w, h, big, factor);
        }
        for (y = 0; y < sh; y++) {
            memcpy((uint32_t *)AtlasPixels + (ShelfY + 1 + y) * AtlasSize + ShelfX + 1, big + y * sw, (size_t)sw * 4);
        }
    }
    {
        uint32_t *px = (uint32_t *)AtlasPixels;

        atlas_finish(sw, sh);
        /* filtered, tiles of the same art blend across their join. Not a pack's, which has its own size */
        if (edges != NULL && Smooth && factor != FACTOR_REPLACED) {
            for (i = 0; i < 4; i++) {
                const GfxEdge *e = &edges[i];
                int across = i == GFX_LEFT || i == GFX_RIGHT;
                int n = across ? sh : sw;
                int k;

                if (e->pixels == NULL || (across ? e->h != h : e->w != w)) {
                    continue;
                }
                for (k = 0; k < n; k++) {
                    int along = k * (across ? h : w) / n;
                    uint32_t texel = i == GFX_LEFT ? edge_texel(e, e->w - 1, along) : i == GFX_RIGHT ? edge_texel(e, 0, along)
                                   : i == GFX_TOP ? edge_texel(e, along, e->h - 1) : edge_texel(e, along, 0);

                    relax_edge(px, i, k, sw, sh, factor, texel);
                }
                c->t.joined |= 1 << i;
            }
        }
    }
    mark_dirty(ShelfX, ShelfY, sw + 2, sh + 2);
    ShelfX += sw + 2;
    if (sh + 2 > ShelfH) {
        ShelfH = sh + 2;
    }
    /* upscaled or made sharp: the game's own beside it too, for the launcher's examples (gfx_want_psx), while the pixels are at hand */
    if (factor != 1 && factor != FACTOR_REPLACED) {
        unsigned resets = AtlasResets;
        int index = (int)(c - Textures);
        const GfxTex *plain = texture_scaled(0, pixels, w, h, bpp, palette, 1, 0, source, top, edges, 0);

        if (AtlasResets != resets) {
            /* the atlas filled, and was emptied under it: made again, into the empty one */
            return texture_scaled(id, pixels, w, h, bpp, palette, own_factor, own_sharp, source, top, edges, own_icon);
        }
        Textures[index].t.plain = plain;
        return &Textures[index].t;
    }
    return &c->t;
}

const GfxTex *gfx_texture(uint64_t id, const void *pixels, int w, int h, int bpp, const void *palette) {
    /* a picture that fills the screen is already as big as it needs to be */
    return texture_scaled(id, pixels, w, h, bpp, palette, bpp == 16 ? 1 : Upscale, 0, pixels, 0, NULL, 0);
}

const GfxTex *gfx_texture_joined(uint64_t id, const void *pixels, int w, int h, int bpp, const void *palette, const GfxEdge edges[4]) {
    return texture_scaled(id, pixels, w, h, bpp, palette, Upscale, 0, pixels, 0, edges, 0);
}

int gfx_smooth(void) {
    return Smooth;
}

const GfxTex *gfx_texture_plain(uint64_t id, const void *pixels, int w, int h, int bpp, const void *palette) {
    return texture_scaled(id, pixels, w, h, bpp, palette, 1, 0, pixels, 0, NULL, 0);
}

const GfxTex *gfx_texture_scrolled(uint64_t id, const void *pixels, const void *source, int top, int w, int h, int bpp, const void *palette, const GfxEdge *edges) {
    return texture_scaled(id, pixels, w, h, bpp, palette, 1, 0, source, top, edges, 0);
}

const GfxTex *gfx_texture_sharp(uint64_t id, const void *pixels, int w, int h, int bpp, const void *palette) {
    return texture_scaled(id, pixels, w, h, bpp, palette, 1, 1, pixels, 0, NULL, 0);
}

#define FACTOR_ART (-2) /* gfx_texture_art's */

/* What the surface is like over the picture just put on the shelf, into the second atlas (half the first's size, so a texel of it is
   two of the picture's): surface, sw by sh, or NULL for flat and dull. The second atlas is made the first time */
static void surface_write(int art_w, int art_h, const uint32_t *surface, int sw, int sh) {
    int size = AtlasSize / 2, x0 = ShelfX / 2, y0 = ShelfY / 2, x1 = (ShelfX + art_w + 3) / 2, y1 = (ShelfY + art_h + 3) / 2, x, y;
    uint32_t *px;

    if (SurfPixels == NULL) {
        size_t n = (size_t)size * (size_t)size, i;

        SurfPixels = malloc(n * 4);
        if (SurfPixels == NULL) {
            return;
        }
        for (i = 0, px = (uint32_t *)SurfPixels; i < n; i++) {
            px[i] = SURF_FLAT;
        }
    }
    px = (uint32_t *)SurfPixels;
    x1 = x1 > size ? size : x1;
    y1 = y1 > size ? size : y1;
    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++) {
            uint32_t c = SURF_FLAT;

            if (surface != NULL && sw > 0 && sh > 0) {
                int sx = (int)(((float)(x * 2 + 1) - (float)(ShelfX + 1)) / (float)art_w * (float)sw);
                int sy = (int)(((float)(y * 2 + 1) - (float)(ShelfY + 1)) / (float)art_h * (float)sh);

                c = surface[(size_t)(sy < 0 ? 0 : sy >= sh ? sh - 1 : sy) * (size_t)sw + (size_t)(sx < 0 ? 0 : sx >= sw ? sw - 1 : sx)];
            }
            px[(size_t)y * size + x] = c;
        }
    }
    /* to go up to the card, in strips that fit a frame's upload */
    while (y0 < y1) {
        int rows = SURF_UPLOAD_BYTES / ((x1 - x0) * 4);

        rows = rows > y1 - y0 ? y1 - y0 : rows;
        if (NumSurfDirty >= SurfDirtyRoom) {
            SDL_Rect *more = realloc(SurfDirty, sizeof(*more) * (size_t)(SurfDirtyRoom + 256));

            if (more == NULL) {
                return;
            }
            SurfDirty = more;
            SurfDirtyRoom += 256;
        }
        SurfDirty[NumSurfDirty].x = x0;
        SurfDirty[NumSurfDirty].y = y0;
        SurfDirty[NumSurfDirty].w = x1 - x0;
        SurfDirty[NumSurfDirty].h = rows;
        NumSurfDirty++;
        y0 += rows;
    }
}

static const GfxTex *texture_art(uint64_t id, const uint32_t *art, int art_w, int art_h, int w, int h, int lit, const uint32_t *surface, int sw,
                                 int sh) {
    IdSlot *slot = &IdCache[(id * 0x9E3779B97F4A7C15ULL) >> 48];
    uint64_t hash;
    Cached *c;
    int i, y;

    if (id != 0 && slot->gen == IdGen && slot->id == id) {
        return &Textures[slot->index].t;
    }
    if (art == NULL || w <= 0 || h <= 0 || art_w <= 0 || art_h <= 0 || art_w + 2 > AtlasSize || art_h + 2 > AtlasSize) {
        return NULL;
    }
    hash = hash_bytes((const uint8_t *)art, (size_t)art_w * art_h * 4, 0xCBF29CE484222325ULL);
    for (i = NumTextures - 1; i >= 0; i--) {
        c = &Textures[i];
        if (c->hash == hash && c->w == w && c->h == h && c->factor == FACTOR_ART) {
            slot->gen = IdGen;
            slot->id = id;
            slot->index = i;
            return &c->t;
        }
    }
    if (NumTextures >= MAX_TEXTURES) {
        atlas_reset();
    }
    if (ShelfX + art_w + 2 > AtlasSize) {
        ShelfX = 0;
        ShelfY += ShelfH;
        ShelfH = 0;
    }
    if (ShelfY + art_h + 2 > AtlasSize) {
        atlas_reset();
    }
    slot->gen = IdGen;
    slot->id = id;
    slot->index = NumTextures;
    c = &Textures[NumTextures++];
    memset(c, 0, sizeof(*c));
    c->hash = hash;
    c->w = w;
    c->h = h;
    c->bpp = 32;
    c->factor = FACTOR_ART;
    c->t.w = w;
    c->t.h = h;
    c->t.u0 = (float)(ShelfX + 1) / AtlasSize;
    c->t.v0 = (float)(ShelfY + 1) / AtlasSize;
    c->t.us = (float)art_w / w / AtlasSize;
    c->t.vs = (float)art_h / h / AtlasSize;
    /* the remaster's own pictures are made to be filtered: unfiltered, as the PS1's art is drawn, they're blocks up close */
    c->t.sharp = lit ? -1 : 0;
    for (y = 0; y < art_h; y++) {
        memcpy((uint32_t *)AtlasPixels + (ShelfY + 1 + y) * AtlasSize + ShelfX + 1, art + (size_t)y * art_w, (size_t)art_w * 4);
    }
    atlas_finish(art_w, art_h);
    mark_dirty(ShelfX, ShelfY, art_w + 2, art_h + 2);
    if (lit) {
        surface_write(art_w, art_h, surface, sw, sh);
    }
    ShelfX += art_w + 2;
    if (art_h + 2 > ShelfH) {
        ShelfH = art_h + 2;
    }
    return &c->t;
}

const GfxTex *gfx_texture_art(uint64_t id, const uint32_t *art, int art_w, int art_h, int w, int h) {
    return texture_art(id, art, art_w, art_h, w, h, 0, NULL, 0, 0);
}

const GfxTex *gfx_texture_art_smooth(uint64_t id, const uint32_t *art, int art_w, int art_h, int w, int h) {
    GfxTex *t = (GfxTex *)texture_art(id, art, art_w, art_h, w, h, 0, NULL, 0, 0);

    if (t != NULL) {
        t->sharp = -1;
    }
    return t;
}

const GfxTex *gfx_texture_art_lit(uint64_t id, const uint32_t *art, int art_w, int art_h, int w, int h, const uint32_t *surface, int sw, int sh) {
    return texture_art(id, art, art_w, art_h, w, h, 1, surface, sw, sh);
}

const GfxTex *gfx_texture_icon(uint64_t id, const void *pixels, int w, int h, int bpp, const void *palette) {
    GfxTex *t = (GfxTex *)(Icons ? texture_scaled(id, pixels, w, h, bpp, palette, UPSCALE_SHARP_FACTOR, 0, pixels, 0, NULL, 1)
                                 : gfx_texture(id, pixels, w, h, bpp, palette));

    /* the launcher's ICONS example finds them by it */
    if (t != NULL) {
        t->icon = 1;
    }
    return t;
}

const GfxTex *gfx_texture_crisp(uint64_t id, const void *pixels, int w, int h, int bpp, const void *palette) {
    return texture_scaled(id, pixels, w, h, bpp, palette, UPSCALE_SHARP_FACTOR, 0, pixels, 0, NULL, 1);
}

int gfx_sharp_icons(void) {
    return Icons;
}


void gfx_forget_textures(void) {
    IdGen++;
}

void gfx_screenshot(const char *path) {
    ShotPath = path;
}

static void sort_tris(void) {
    int i;
    int minK = 0x7FFFFFFF, maxK = -0x7FFFFFFF;
    static int *counts;
    static int countsSize;
    int range, pos;

    for (i = 0; i < NumShown; i++) {
        if (Shown[i].key < minK) minK = Shown[i].key;
        if (Shown[i].key > maxK) maxK = Shown[i].key;
    }
    if (NumShown == 0) {
        return;
    }
    range = maxK - minK + 1;
    if (range > countsSize) {
        free(counts);
        counts = malloc(sizeof(int) * range);
        countsSize = range;
    }
    memset(counts, 0, sizeof(int) * range);
    for (i = 0; i < NumShown; i++) {
        counts[maxK - Shown[i].key]++;
    }
    pos = 0;
    for (i = 0; i < range; i++) {
        int n = counts[i];
        counts[i] = pos;
        pos += n;
    }
    /* within a bucket the last added draws first, as the PS1's lists had it */
    for (i = NumShown - 1; i >= 0; i--) {
        Order[counts[maxK - Shown[i].key]++] = i;
    }
    /* the remaster's fire (GFX_GLOW) is added to what's behind it, so it's drawn after the last of the world's solid faces, wherever
       its own place in the order is: it tests their depths, and what's drawn later still (the HUD) is over it */
    if (NumShownGlow > 0) {
        static int held[1024];
        int last = -1, n = 0, to = 0;

        for (i = NumShown - 1; i >= 0 && last < 0; i--) {
            const Tri *t = &Shown[Order[i]];

            if (t->depth && t->blend == GFX_OPAQUE && t->lit && t->lit != 4) {
                last = i;
            }
        }
        for (i = 0; i <= last; i++) {
            if (Shown[Order[i]].blend == GFX_GLOW && n < (int)SDL_arraysize(held)) {
                held[n++] = Order[i];
            } else {
                Order[to++] = Order[i];
            }
        }
        memcpy(&Order[to], held, sizeof(int) * (size_t)n);
    }
}

/* Depth for the triangles that test it, from 1 to the projection's furthest. */
#define DEPTH_NEAR 1.0f
#define DEPTH_NEAR_REMASTER 128.0f
#define DEPTH_FAR 65536.0f
/* What's behind everything is far away, and a depth buffer's floats are at their coarsest there: with the near of 1, hundreds of units apart at a level's far wall. So its layer starts further out. */
#define DEPTH_NEAR_BEHIND 512.0f

/* Whether a face shows at this point between two frames, by the same sum as points_facing's at the positions it's drawn at. */
static int tri_shows(const Tri *t, float step) {
    float x[3], y[3], area;
    int i;

    if (t->wind == 0) {
        return 1;
    }
    if (!t->moving || step >= 1.0f) {
        return !t->hidden;
    }
    for (i = 0; i < 3; i++) {
        x[i] = t->from[i].x + (t->v[i].x - t->from[i].x) * step;
        y[i] = t->from[i].y + (t->v[i].y - t->from[i].y) * step;
    }
    area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    return t->wind > 0 ? area > 0 : area <= 0;
}

/* A side joined to the next tile goes right to its edge, where the two blend: halfway between its last texel and that tile's first, from
   both sides. */
static float filtered_texel(float t, int size, int low_joined, int high_joined) {
    float low, high, at;

    if ((!low_joined && !high_joined) || size < 2) {
        return t + 0.5f;
    }
    low = low_joined ? 0 : 0.5f;
    high = high_joined ? (float)size : size - 0.5f;
    at = low + t / (size - 1) * (high - low);
    return at < 0 ? 0 : at > size ? (float)size : at;
}

static void put_vert(GpuVert *o, const GfxVert *v, const GfxPos *from, float step, const GfxTex *tex, int depth, int smooth, int lit,
                     const signed char *n, int sway) {
    float x = v->x, y = v->y, w = v->w;
    float closest;

    if (from != NULL) {
        x = from->x + (x - from->x) * step;
        y = from->y + (y - from->y) * step;
        w = from->w + (w - from->w) * step;
    }
    if (w < 0.001f) {
        w = 0.001f;
    }
    o->x = ((x + ViewExtra) / (ScreenW + ViewExtra * 2) * 2.0f - 1.0f) * w;
    o->y = (1.0f - y / ScreenH * 2.0f) * w;
    /* linear in w, so it interpolates across the triangle like 1/w's depth does */
    /* with the remaster's models, the depths start further out: from 1, two of its faces at an arena's back wall (8,000 away)
       had to be 140 apart to be told apart, and a decal on a wall flickered through it. From 128 it's about 1. (Nothing of
       an arena is nearer than that; what is draws as if in front.) */
    closest = depth == GFX_DEPTH_LAYERS ? DEPTH_NEAR_BEHIND : ShownRelight ? DEPTH_NEAR_REMASTER : DEPTH_NEAR;
    o->z = depth ? ((depth - 1) * w + (w - closest) * DEPTH_FAR / (DEPTH_FAR - closest)) / GFX_DEPTH_LAYERS : 0.5f * w;
    o->w = w;
    if (tex != NULL) {
        /* filtered, a whole number's the middle of a texel, or it would blend with the next */
        if (tex->sharp < 0 || (smooth && !tex->sharp)) {
            o->u = tex->u0 + filtered_texel(v->u, tex->w, tex->joined & (1 << GFX_LEFT), tex->joined & (1 << GFX_RIGHT)) * tex->us;
            o->v = tex->v0 + filtered_texel(v->v, tex->h, tex->joined & (1 << GFX_TOP), tex->joined & (1 << GFX_BOTTOM)) * tex->vs;
        } else {
            o->u = tex->u0 + v->u * tex->us;
            o->v = tex->v0 + v->v * tex->vs;
        }
    } else {
        o->u = 0;
        o->v = 0;
    }
    /* its alpha isn't the game's: it says whether the remaster's light is on it */
    o->rgba = (v->rgba & 0x00FFFFFFu) | (lit == 2 ? 0xFF000000u : lit == 1 ? 0x80000000u : lit == 3 ? 0x30000000u : lit == 4 ? 0x60000000u : 0);
    o->n[0] = n[0];
    o->n[1] = n[1];
    o->n[2] = n[2];
    o->n[3] = (signed char)sway;
}

/* The game's projection, from its screen back into its view (FS_SRC's view) */
static void view_back(float view[4]) {
    float across = (float)ScreenW + ViewExtra * 2;

    view[0] = (ShownView[0] + ViewExtra) * 2 / across - 1;
    view[1] = across / (2 * ShownView[2] * ShownView[3]);
    view[2] = 1 - 2 * ShownView[1] / (float)ScreenH;
    view[3] = (float)ScreenH / (2 * ShownView[2] * ShownView[4]);
}

/* How far a frame's world reaches in those axes, for what the sun's map has to cover: a written triangle's corners added */
typedef struct {
    float lo[3], hi[3];
    float view[4];
} Reach;

static void reach_start(Reach *r) {
    r->lo[0] = r->lo[1] = r->lo[2] = 1e30f;
    r->hi[0] = r->hi[1] = r->hi[2] = -1e30f;
    view_back(r->view);
}

static void reach_add(Reach *r, const GpuVert *o) {
    int i, k;

    for (i = 0; i < 3; i++) {
        float w = o[i].w, x = (o[i].x - r->view[0] * w) * r->view[1], y = (r->view[2] * w - o[i].y) * r->view[3];

        for (k = 0; k < 3; k++) {
            float at = x * SunAxes[k][0] + y * SunAxes[k][1] + w * SunAxes[k][2];

            r->lo[k] = at < r->lo[k] ? at : r->lo[k];
            r->hi[k] = at > r->hi[k] ? at : r->hi[k];
        }
    }
}

/* What the map covers for the shown frame, from how far its world reaches: in whole steps, so it stays where it is while what's
   in the frame does, and a shadow's edge doesn't crawl */
static void reach_done(const Reach *r) {
    float across = r->hi[0] - r->lo[0] > r->hi[1] - r->lo[1] ? r->hi[0] - r->lo[0] : r->hi[1] - r->lo[1];

    ShadowSerial = FrameSerial;
    ShadowOn = r->hi[0] >= r->lo[0];
    if (!ShadowOn) {
        return;
    }
    ShadowBox[0] = SDL_floorf((r->lo[0] - 128) / 256) * 256;
    ShadowBox[1] = SDL_floorf((r->lo[1] - 128) / 256) * 256;
    ShadowBox[2] = SDL_ceilf((across + 512) / 1024) * 1024;
    ShadowBox[3] = r->lo[2] - 256;
    ShadowBox[4] = r->hi[2] + 256;
}

/* And the rows that take a point of the view into the map (FS_SRC's l0, l1, l2 and lp) */
static void shadow_rows(float rows[16]) {
    float deep = ShadowBox[4] - ShadowBox[3];
    int k;

    for (k = 0; k < 3; k++) {
        rows[k] = SunAxes[0][k] / ShadowBox[2];
        rows[4 + k] = SunAxes[1][k] / ShadowBox[2];
        rows[8 + k] = SunAxes[2][k] / deep;
    }
    rows[3] = -ShadowBox[0] / ShadowBox[2];
    rows[7] = -ShadowBox[1] / ShadowBox[2];
    rows[11] = -ShadowBox[3] / deep;
    rows[12] = 1.0f / SHADOW_SIZE;
    rows[13] = ShadowBox[2] / SHADOW_SIZE;
    {
        /* a test's (CRASHBASH_GFX_SHADE): the picture is 1 where the sun reaches, white, and where not; 2 each pixel's normal as a
           colour; 3 what its surface is like (red and green its normal map's, blue how glossy) */
        static int test = -1;

        if (test < 0) {
            const char *v = SDL_getenv("CRASHBASH_GFX_SHADE");

            test = v != NULL ? SDL_atoi(v) : 0;
            test = test < 0 || test > 3 ? 0 : test;
        }
        rows[14] = 1 + (float)test;
    }
    rows[15] = 6.0f / deep;
}

/* Whether the shown frame has the sun's shadows */
static int shadows_shown(void) {
    return ShownRelight && PipeShadow != NULL && ShadowOn && ShadowSerial == FrameSerial;
}

/* A blend for a depth-tested opaque triangle, past the others in Run.blend. */
#define BLEND_DEPTH (-3)
/* And for putting the last picture back, under anti-aliasing. */
#define BLEND_PICTURE (-4)

/* One run of triangles with the same state, in draw order. */
typedef struct {
    int first, count;
    short blend, textured, clip, sharp;
} Run;

/* The launcher's VIDEO examples (launcher.cpp, draw_example): the frame drawn a second time, beside the player's own, from the same
   triangles (the game's own models and textures, as they are this frame), with the player's settings but the one the row is: that
   as the PlayStation had it (GFX_PSX_*, gfx.h). One sample a pixel. Only while the launcher shows an example. */
#define PSX_LINES 240
static SDL_GPUTexture *PsxTarget, *PsxDepth;
static SDL_GPUGraphicsPipeline *PsxPipes[6]; /* as Pipes, for one sample */
static int PsxW, PsxH, PsxLike, PsxShown, PsxHasIcon;
static unsigned FrameSerial, PsxSerial;
static float PsxIcon[4]; /* a hero's picture's corners, in clip space: the biggest all on screen, the top left one of those */
static float PsxModel[4]; /* a player's hero's */
static int PsxHasModel;
static int PsxHero = -1; /* whose: the one furthest up the screen (Crashball's top player, the user's word), and the same one till
                            another's well above it, as a camera would follow it */
#define PSX_PICTURES 32

void gfx_want_psx(int like) {
    if (like != PsxLike) {
        PsxLike = like;
        PsxShown = 0;
    }
}

void *gfx_psx_picture(int like, int *w, int *h) {
    *w = PsxW;
    *h = PsxH;
    return like != GFX_PSX_NONE && like == PsxLike && PsxShown ? PsxTarget : NULL;
}

/* a box in clip space as fractions of the picture, from its top left */
static int psx_box(int has, const float *clip, float box[4]) {
    if (!has) {
        return 0;
    }
    box[0] = (clip[0] + 1) / 2;
    box[1] = (1 - clip[3]) / 2;
    box[2] = (clip[2] + 1) / 2;
    box[3] = (1 - clip[1]) / 2;
    return 1;
}

int gfx_psx_icon(float box[4]) {
    return psx_box(PsxHasIcon, PsxIcon, box);
}

int gfx_psx_model(float box[4]) {
    return psx_box(PsxHasModel, PsxModel, box);
}

static int boxes_touch(const float *a, const float *b, float gap) {
    return a[0] <= b[2] + gap && a[2] >= b[0] - gap && a[1] <= b[3] + gap && a[3] >= b[1] - gap;
}

static void box_add(float *a, const float *b) {
    a[0] = SDL_min(a[0], b[0]);
    a[1] = SDL_min(a[1], b[1]);
    a[2] = SDL_max(a[2], b[2]);
    a[3] = SDL_max(a[3], b[3]);
}

/* Its picture and pipelines, made the first time and again when the window's shape or the setting changes */
static int ready_psx(void) {
    int w = PsxLike == GFX_PSX_LINES ? (TargetW * PSX_LINES + TargetH / 2) / TargetH : TargetW;
    int h = PsxLike == GFX_PSX_LINES ? PSX_LINES : TargetH;

    if (PsxPipes[0] == NULL) {
        PsxPipes[0] = make_pipeline_for(ShaderV, ShaderF, 0, 0, 0, 0, 0, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_SAMPLECOUNT_1, 1);
        PsxPipes[1] = make_pipeline_for(ShaderV, ShaderF, 0, 0, 0, 0, 1, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_SAMPLECOUNT_1, 1);
        PsxPipes[2] = make_pipeline_for(ShaderV, ShaderF, SDL_GPU_BLENDFACTOR_SRC_ALPHA, SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_GPU_BLENDOP_ADD, 1, 0,
                                        SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_SAMPLECOUNT_1, 1);
        PsxPipes[3] = make_pipeline_for(ShaderV, ShaderF, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDOP_ADD, 1, 0,
                                        SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_SAMPLECOUNT_1, 1);
        PsxPipes[4] = make_pipeline_for(ShaderV, ShaderF, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDOP_REVERSE_SUBTRACT, 1, 0,
                                        SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_SAMPLECOUNT_1, 1);
        PsxPipes[5] = make_pipeline_for(ShaderV, ShaderF, SDL_GPU_BLENDFACTOR_SRC_ALPHA, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDOP_ADD, 1, 0,
                                        SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_SAMPLECOUNT_1, 1);
        if (PsxPipes[0] == NULL || PsxPipes[5] == NULL) {
            return 0;
        }
    }
    if (PsxTarget == NULL || w != PsxW || h != PsxH) {
        SDL_GPUTextureCreateInfo t;

        if (PsxTarget != NULL) {
            SDL_ReleaseGPUTexture(Device, PsxTarget);
            SDL_ReleaseGPUTexture(Device, PsxDepth);
        }
        SDL_zero(t);
        t.type = SDL_GPU_TEXTURETYPE_2D;
        t.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        t.layer_count_or_depth = 1;
        t.num_levels = 1;
        t.width = w;
        t.height = h;
        t.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        PsxTarget = SDL_CreateGPUTexture(Device, &t);
        t.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
        t.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        PsxDepth = SDL_CreateGPUTexture(Device, &t);
        PsxW = w;
        PsxH = h;
        PsxShown = 0;
    }
    return PsxTarget != NULL && PsxDepth != NULL;
}

/* A frame of very many triangles (the remaster's models) is made into a picture's vertices by several threads at once, each a
   part of the order: at 140,000 triangles one thread took 5 ms a picture, and there are four pictures to a frame at 120 a second.
   Each part's vertices and runs are its own, then put together in order (put_tris). */
typedef struct {
    int from, to; /* of Order */
    GpuVert *verts;
    int room;
    Run *runs;
    int nruns, runs_room;
    Uint32 used, base;
    int failed;
    Reach reach;
} Part;

#define PARTS_FROM 20000 /* triangles in a frame */
#define MOST_PARTS 7     /* threads besides the one that asks: as many as half the processor's, and at least 3 */
static int PartThreads = 3;
static Part Parts[MOST_PARTS + 1];
static struct {
    GpuVert *gv;
    float step;
    int smooth, copying;
    int reach; /* how far the world reaches is wanted too (Reach) */
} PartJob;
static SDL_Semaphore *PartGo[MOST_PARTS], *PartDone;
static int PartsUp;

static void part_build(Part *p) {
    int n = p->to - p->from, i;

    p->used = 0;
    p->nruns = 0;
    p->failed = 0;
    reach_start(&p->reach);
    if (p->room < n * 6) {
        GpuVert *v = realloc(p->verts, sizeof(GpuVert) * (size_t)n * 6);

        if (v == NULL) {
            p->failed = 1;
            return;
        }
        p->verts = v;
        p->room = n * 6;
    }
    if (p->runs_room < n * 2) {
        Run *r = realloc(p->runs, sizeof(Run) * (size_t)n * 2);

        if (r == NULL) {
            p->failed = 1;
            return;
        }
        p->runs = r;
        p->runs_room = n * 2;
    }
    for (i = p->from; i < p->to; i++) {
        const Tri *t = &Shown[Order[i]];
        const GfxTex *tex = t->tex;
        int textured = tex != NULL;
        int passes = (t->blend != GFX_OPAQUE && t->blend != GFX_GLOW && textured) ? 2 : 1;
        int k;

        if (!tri_shows(t, PartJob.step)) {
            continue;
        }
        for (k = 0; k < passes; k++) {
            int b = (passes == 2 && k == 0) ? -2 : t->blend;
            int depth = b == GFX_OPAQUE || b == GFX_GLOW ? t->depth : 0;
            Run *r = p->nruns ? &p->runs[p->nruns - 1] : NULL;
            GpuVert *o = &p->verts[p->used];

            if (depth && b == GFX_OPAQUE) {
                b = BLEND_DEPTH;
            }
            if (r == NULL || r->blend != b || r->textured != textured || r->clip != t->clip || r->sharp != (textured ? tex->sharp : 0)) {
                r = &p->runs[p->nruns++];
                r->first = (int)p->used;
                r->count = 0;
                r->blend = (short)b;
                r->textured = (short)textured;
                r->sharp = (short)(textured ? tex->sharp : 0);
                r->clip = t->clip;
            }
            put_vert(&o[0], &t->v[0], t->moving ? &t->from[0] : NULL, PartJob.step, tex, depth, PartJob.smooth, t->lit, t->n[0], t->sway[0]);
            put_vert(&o[1], &t->v[1], t->moving ? &t->from[1] : NULL, PartJob.step, tex, depth, PartJob.smooth, t->lit, t->n[1], t->sway[1]);
            put_vert(&o[2], &t->v[2], t->moving ? &t->from[2] : NULL, PartJob.step, tex, depth, PartJob.smooth, t->lit, t->n[2], t->sway[2]);
            if (PartJob.reach && b == BLEND_DEPTH && t->lit && t->lit != 4) {
                reach_add(&p->reach, o);
            }
            p->used += 3;
            r->count += 3;
        }
    }
}

static void part_work(Part *p) {
    if (!PartJob.copying) {
        part_build(p);
    } else if (p->used > 0) {
        memcpy(&PartJob.gv[p->base], p->verts, sizeof(GpuVert) * (size_t)p->used);
    }
}

static int SDLCALL part_thread(void *ud) {
    int n = (int)(intptr_t)ud;

    for (;;) {
        SDL_WaitSemaphore(PartGo[n]);
        part_work(&Parts[n + 1]);
        SDL_SignalSemaphore(PartDone);
    }
    return 0;
}

/* The threads, made the first time: 0 if they can't be (the picture's then made as it always was) */
static int parts_ready(void) {
    int i;

    if (PartsUp != 0) {
        return PartsUp > 0;
    }
    PartsUp = -1;
    PartThreads = SDL_clamp(SDL_GetNumLogicalCPUCores() / 2 - 1, 3, MOST_PARTS);
    PartDone = SDL_CreateSemaphore(0);
    if (PartDone == NULL) {
        return 0;
    }
    for (i = 0; i < PartThreads; i++) {
        SDL_Thread *t;

        PartGo[i] = SDL_CreateSemaphore(0);
        t = PartGo[i] != NULL ? SDL_CreateThread(part_thread, "picture vertices", (void *)(intptr_t)i) : NULL;
        if (t == NULL) {
            return 0; /* (the ones made wait for ever, which costs nothing) */
        }
        SDL_DetachThread(t);
    }
    PartsUp = 1;
    return 1;
}

static void parts_run(void) {
    int i;

    for (i = 0; i < PartThreads; i++) {
        SDL_SignalSemaphore(PartGo[i]);
    }
    part_work(&Parts[0]);
    for (i = 0; i < PartThreads; i++) {
        SDL_WaitSemaphore(PartDone);
    }
}

/* The whole shown frame so: 1, with the vertices and runs added, or 0 if it couldn't be (nothing's added) */
static int put_tris_parts(GpuVert *gv, Uint32 *at, Run *runs, int *num_runs, float step, int smooth) {
    Uint32 used = *at;
    int n = *num_runs, i, k;

    PartJob.gv = gv;
    PartJob.step = step;
    PartJob.smooth = smooth;
    PartJob.copying = 0;
    PartJob.reach = ShownRelight && PipeShadow != NULL && ShadowSerial != FrameSerial;
    for (i = 0; i <= PartThreads; i++) {
        Parts[i].from = (int)((Sint64)NumShown * i / (PartThreads + 1));
        Parts[i].to = (int)((Sint64)NumShown * (i + 1) / (PartThreads + 1));
    }
    parts_run();
    for (i = 0; i <= PartThreads; i++) {
        if (Parts[i].failed) {
            return 0;
        }
    }
    for (i = 0; i <= PartThreads; i++) {
        Part *p = &Parts[i];

        p->base = used;
        for (k = 0; k < p->nruns; k++) {
            const Run *from = &p->runs[k];
            Run *r = n ? &runs[n - 1] : NULL;

            /* (no more than the buffers hold: what's past them is left out, as it always was) */
            if (used + (Uint32)from->count > (Uint32)MAX_TRIS * 3 || n >= MAX_TRIS) {
                p->used = (Uint32)from->first;
                i = PartThreads;
                break;
            }
            if (r != NULL && r->blend == from->blend && r->textured == from->textured && r->clip == from->clip && r->sharp == from->sharp) {
                r->count += from->count;
            } else {
                r = &runs[n++];
                *r = *from;
                r->first = (int)used;
            }
            used += (Uint32)from->count;
        }
    }
    if (PartJob.reach) {
        Reach all = Parts[0].reach;

        for (i = 1; i <= PartThreads; i++) {
            for (k = 0; k < 3; k++) {
                all.lo[k] = Parts[i].reach.lo[k] < all.lo[k] ? Parts[i].reach.lo[k] : all.lo[k];
                all.hi[k] = Parts[i].reach.hi[k] > all.hi[k] ? Parts[i].reach.hi[k] : all.hi[k];
            }
        }
        reach_done(&all);
    }
    PartJob.copying = 1;
    parts_run();
    *at = used;
    *num_runs = n;
    return 1;
}

/* The shown frame's triangles as runs, from vertex used on, at a step between the last frame and this one; like, for the launcher's
   examples' picture (GFX_PSX_*), or GFX_PSX_NONE */
static int put_tris(GpuVert *gv, Uint32 *at, Run *runs, int numRuns, float step, int like) {
    Uint32 used = *at;
    int i;
    int smooth = Smooth && like != GFX_PSX_TEXELS;
    float heroes[4][4], pictures[PSX_PICTURES][4];
    int heroFaces[4] = { 0, 0, 0, 0 }, numPictures = 0;
    Reach reach;
    int reaching = like == GFX_PSX_NONE && ShownRelight && PipeShadow != NULL && ShadowSerial != FrameSerial;

    if (like == GFX_PSX_NONE && NumShown >= PARTS_FROM && parts_ready() && put_tris_parts(gv, at, runs, &numRuns, step, smooth)) {
        return numRuns;
    }
    reach_start(&reach);
    for (i = 0; i < NumShown; i++) {
        const Tri *t = &Shown[Order[i]];
        const GfxTex *tex = t->tex;
        int textured = tex != NULL;
        int passes = (t->blend != GFX_OPAQUE && t->blend != GFX_GLOW && textured) ? 2 : 1;
        int p;

        if (!tri_shows(t, step)) {
            continue;
        }
        /* the game's own texture, for the setting the example shows: a hero's picture's whichever way ICONS is set, so that side
           stays as it is when it's changed */
        if (tex != NULL && tex->plain != NULL &&
            ((like == GFX_PSX_UPSCALE && !tex->crisp) || (like == GFX_PSX_ICONS && (tex->crisp || t->shows == GFX_SHOWS_PORTRAIT)))) {
            tex = tex->plain;
        }

        for (p = 0; p < passes && used + 3 <= MAX_TRIS * 3 && numRuns < MAX_TRIS; p++) {
            int b = (passes == 2 && p == 0) ? -2 : t->blend; /* -2: the opaque texels of a semi-transparent triangle */
            int depth = b == GFX_OPAQUE || b == GFX_GLOW ? t->depth : 0;
            Run *r = numRuns ? &runs[numRuns - 1] : NULL;

            if (depth && b == GFX_OPAQUE) {
                b = BLEND_DEPTH;
            }
            if (r == NULL || r->blend != b || r->textured != textured || r->clip != t->clip || r->sharp != (textured ? tex->sharp : 0)) {
                r = &runs[numRuns++];
                r->first = used;
                r->count = 0;
                r->blend = (short)b;
                r->textured = (short)textured;
                r->sharp = (short)(textured ? tex->sharp : 0);
                r->clip = t->clip;
            }
            put_vert(&gv[used++], &t->v[0], t->moving ? &t->from[0] : NULL, step, tex, depth, smooth, t->lit, t->n[0], t->sway[0]);
            put_vert(&gv[used++], &t->v[1], t->moving ? &t->from[1] : NULL, step, tex, depth, smooth, t->lit, t->n[1], t->sway[1]);
            put_vert(&gv[used++], &t->v[2], t->moving ? &t->from[2] : NULL, step, tex, depth, smooth, t->lit, t->n[2], t->sway[2]);
            if (reaching && b == BLEND_DEPTH && t->lit && t->lit != 4) {
                reach_add(&reach, &gv[used - 3]);
            }
            r->count += 3;
            /* for the example to be shown at: what the game said is a player's hero, and the heroes' pictures (gfx_mark_shows; a
               picture's two triangles touch) */
            if (like != GFX_PSX_NONE && p == 0 && t->shows != GFX_SHOWS_NOTHING) {
                float box[4] = { 2, 2, -2, -2 };
                int k, behind = 0;

                for (k = 1; k <= 3; k++) {
                    float w = gv[used - k].w;
                    float x = w > 0 ? gv[used - k].x / w : 0, y = w > 0 ? gv[used - k].y / w : 0;
                    float b[4] = { x, y, x, y };

                    behind |= !(w > 0);
                    box_add(box, b);
                }
                if (behind) {
                    /* partly behind the view: it has no place on the picture */
                } else if (t->shows < GFX_SHOWS_PORTRAIT) {
                    /* its solid faces: its shadow on the floor is drawn with it, and isn't it */
                    if (t->depth && t->blend == GFX_OPAQUE) {
                        float *hero = heroes[t->shows - GFX_SHOWS_HERO];

                        if (heroFaces[t->shows - GFX_SHOWS_HERO]++ == 0) {
                            SDL_memcpy(hero, box, sizeof(box));
                        } else {
                            box_add(hero, box);
                        }
                    }
                } else {
                    for (k = 0; k < numPictures && !boxes_touch(box, pictures[k], 0.002f); k++) {
                    }
                    if (k < numPictures) {
                        box_add(pictures[k], box);
                    } else if (numPictures < PSX_PICTURES) {
                        SDL_memcpy(pictures[numPictures++], box, sizeof(box));
                    }
                }
            }
        }
    }
    if (like != GFX_PSX_NONE) {
        int best = -1, k;

        /* the highest hero whose middle's on screen and that's of a size to look at; the one looked at last counts as a little
           higher than it is, so two side by side don't take turns */
        {
            float top = -2;

            for (k = 0; k < 4; k++) {
                const float *b = heroes[k];
                float x = (b[0] + b[2]) / 2, y = (b[1] + b[3]) / 2 + (k == PsxHero ? 0.2f : 0);

                if (heroFaces[k] >= 4 && x > -0.9f && x < 0.9f && y > -0.9f && y < 1.1f && b[2] - b[0] > 0.01f && b[3] - b[1] > 0.01f &&
                    b[2] - b[0] < 1.5f && b[3] - b[1] < 1.5f && y > top) {
                    best = k;
                    top = y;
                }
            }
        }
        PsxHero = best;
        PsxHasModel = best >= 0;
        if (PsxHasModel) {
            SDL_memcpy(PsxModel, heroes[best], sizeof(PsxModel));
        }
        /* the biggest picture that's all on screen; of those as big, the highest, then the furthest left */
        best = -1;
        for (k = 0; k < numPictures; k++) {
            const float *b = pictures[k];
            float area = (b[2] - b[0]) * (b[3] - b[1]);

            if (b[0] >= -1 && b[2] <= 1 && b[1] >= -1 && b[3] <= 1 && area > 0) {
                const float *o = best >= 0 ? pictures[best] : NULL;
                float most = o != NULL ? (o[2] - o[0]) * (o[3] - o[1]) : 0;

                if (o == NULL || area > most * 1.05f ||
                    (area > most * 0.95f && (b[3] > o[3] + 0.01f || (b[3] > o[3] - 0.01f && b[0] < o[0])))) {
                    best = k;
                }
            }
        }
        PsxHasIcon = best >= 0;
        if (PsxHasIcon) {
            SDL_memcpy(PsxIcon, pictures[best], sizeof(PsxIcon));
        }
    }
    if (reaching) {
        reach_done(&reach);
    }
    *at = used;
    return numRuns;
}

/* The sun's map drawn: the frame's solid faces of the world, as the sun sees them */
static void draw_shadows(SDL_GPUCommandBuffer *cmd, const Run *runs, int count) {
    SDL_GPUDepthStencilTargetInfo dt;
    SDL_GPURenderPass *pass;
    SDL_GPUBufferBinding vb;
    SDL_GPUTextureSamplerBinding tb;
    SDL_GPUViewport port;
    float rows[16], vu[20];
    int i;

    if (ShadowMap == NULL) {
        SDL_GPUTextureCreateInfo t;

        SDL_zero(t);
        t.type = SDL_GPU_TEXTURETYPE_2D;
        t.layer_count_or_depth = 1;
        t.num_levels = 1;
        t.width = t.height = SHADOW_SIZE;
        t.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
        t.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        ShadowMap = SDL_CreateGPUTexture(Device, &t);
        if (ShadowMap == NULL) {
            ShadowOn = 0;
            return;
        }
    }
    SDL_zero(dt);
    dt.texture = ShadowMap;
    dt.clear_depth = 1;
    dt.load_op = SDL_GPU_LOADOP_CLEAR;
    dt.store_op = SDL_GPU_STOREOP_STORE;
    dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    dt.cycle = true;
    pass = SDL_BeginGPURenderPass(cmd, NULL, 0, &dt);
    if (pass == NULL) {
        ShadowOn = 0;
        return;
    }
    SDL_zero(port);
    port.w = port.h = SHADOW_SIZE;
    port.max_depth = 1;
    SDL_SetGPUViewport(pass, &port);
    view_back(vu);
    shadow_rows(rows);
    SDL_memcpy(&vu[4], rows, sizeof(float) * 12);
    vb.buffer = VertexBuf;
    vb.offset = 0;
    SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
    SDL_BindGPUGraphicsPipeline(pass, PipeShadow);
    wind_now(&vu[16], 0);
    SDL_PushGPUVertexUniformData(cmd, 0, vu, sizeof(vu));
    tb.texture = Atlas;
    tb.sampler = Sampler;
    SDL_BindGPUFragmentSamplers(pass, 0, &tb, 1);
    for (i = 0; i < count; i++) {
        const Run *r = &runs[i];
        float mode[4] = { 0, r->textured ? 1.0f : 0.0f, 0, 0 };

        if (r->blend != BLEND_DEPTH) {
            continue;
        }
        SDL_PushGPUFragmentUniformData(cmd, 0, mode, sizeof(mode));
        SDL_DrawGPUPrimitives(pass, r->count, 1, r->first, 0);
    }
    SDL_EndGPURenderPass(pass);
}

/* Its pictures, the size of the glow's (ready_glow first): the world's depths from the eye, and two of half the size each way for
   how open each point is */
static int ready_light(void) {
    SDL_GPUTextureCreateInfo t;

    if (PipeLight == NULL) {
        return 0;
    }
    if (EyeDepth != NULL && LightW == GlowW && LightH == GlowH) {
        return AoA != NULL && AoB != NULL;
    }
    if (EyeDepth != NULL) {
        SDL_ReleaseGPUTexture(Device, EyeDepth);
    }
    if (AoA != NULL) {
        SDL_ReleaseGPUTexture(Device, AoA);
    }
    if (AoB != NULL) {
        SDL_ReleaseGPUTexture(Device, AoB);
    }
    SDL_zero(t);
    t.type = SDL_GPU_TEXTURETYPE_2D;
    t.layer_count_or_depth = 1;
    t.num_levels = 1;
    t.width = (Uint32)GlowW;
    t.height = (Uint32)GlowH;
    t.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    t.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    if (UnderDepth != NULL) {
        SDL_ReleaseGPUTexture(Device, UnderDepth);
    }
    if (LastPicture != NULL) {
        SDL_ReleaseGPUTexture(Device, LastPicture);
    }
    EyeDepth = SDL_CreateGPUTexture(Device, &t);
    UnderDepth = SDL_CreateGPUTexture(Device, &t);
    t.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    t.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    LastPicture = SDL_CreateGPUTexture(Device, &t);
    t.width = (Uint32)(GlowW / 2 > 0 ? GlowW / 2 : 1);
    t.height = (Uint32)(GlowH / 2 > 0 ? GlowH / 2 : 1);
    t.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    t.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    AoA = SDL_CreateGPUTexture(Device, &t);
    AoB = SDL_CreateGPUTexture(Device, &t);
    LightW = GlowW;
    LightH = GlowH;
    return EyeDepth != NULL && AoA != NULL && AoB != NULL;
}

/* One step of it: a (and the glow's two, and o) drawn over the whole of to, as mode says (LIGHT_FS_SRC) */
static void light_pass(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *to, SDL_GPUTexture *a, SDL_GPUTexture *o, float m0, float m1, float m2, float m3) {
    SDL_GPUColorTargetInfo ct;
    SDL_GPUTextureSamplerBinding tb[5];
    SDL_GPURenderPass *pass;
    float u[28];

    SDL_zero(ct);
    ct.texture = to;
    ct.load_op = SDL_GPU_LOADOP_DONT_CARE;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    pass = SDL_BeginGPURenderPass(cmd, &ct, 1, NULL);
    SDL_BindGPUGraphicsPipeline(pass, PipeLight);
    tb[0].texture = a;
    tb[1].texture = BloomA;
    tb[2].texture = BloomC;
    tb[3].texture = o != NULL ? o : a;
    tb[4].texture = EyeDepth;
    tb[0].sampler = tb[1].sampler = tb[2].sampler = tb[3].sampler = SamplerPost;
    tb[4].sampler = SamplerNear;
    SDL_BindGPUFragmentSamplers(pass, 0, tb, 5);
    u[0] = m0;
    u[1] = m1;
    u[2] = m2;
    u[3] = m3;
    view_back(&u[4]);
    u[8] = DEPTH_NEAR_REMASTER;
    u[9] = DEPTH_FAR;
    u[10] = 1.0f / (float)LightW;
    u[11] = 1.0f / (float)LightH;
    u[12] = AO_REACH;
    u[13] = AO_MUCH;
    u[14] = AO_ACROSS;
    u[15] = (float)LightShow;
    u[16] = ShownHaze[0];
    u[17] = ShownHaze[1] > ShownHaze[0] ? 1.0f / (ShownHaze[1] - ShownHaze[0]) : 0;
    u[18] = ShownHaze[2];
    u[19] = 0;
    u[20] = ShownHaze[3];
    u[21] = ShownHaze[4];
    u[22] = ShownHaze[5];
    u[23] = 0;
    u[24] = LOOK_CORNERS;
    u[25] = LOOK_CONTRAST;
    u[26] = u[27] = 0;
    SDL_PushGPUFragmentUniformData(cmd, 0, u, sizeof(u));
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
}

/* The world's depths from the eye, into EyeDepth: the picture's solid runs again, as the sun's map's are (draw_shadows) */
static void draw_eye(SDL_GPUCommandBuffer *cmd, const Run *runs, int count, int under) {
    SDL_GPUDepthStencilTargetInfo dt;
    SDL_GPURenderPass *pass;
    SDL_GPUBufferBinding vb;
    SDL_GPUTextureSamplerBinding tb;
    float wind[4];
    int i;

    SDL_zero(dt);
    dt.texture = under ? UnderDepth : EyeDepth;
    dt.clear_depth = 1;
    dt.load_op = SDL_GPU_LOADOP_CLEAR;
    dt.store_op = SDL_GPU_STOREOP_STORE;
    dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    dt.cycle = true;
    pass = SDL_BeginGPURenderPass(cmd, NULL, 0, &dt);
    if (pass == NULL) {
        return;
    }
    vb.buffer = VertexBuf;
    vb.offset = 0;
    SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
    SDL_BindGPUGraphicsPipeline(pass, PipeEye);
    wind_now(wind, 0);
    wind[3] = under ? 1.0f : 0.0f;
    SDL_PushGPUVertexUniformData(cmd, 0, wind, sizeof(wind));
    tb.texture = Atlas;
    tb.sampler = Sampler;
    SDL_BindGPUFragmentSamplers(pass, 0, &tb, 1);
    for (i = 0; i < count; i++) {
        const Run *r = &runs[i];
        float mode[4] = { 0, r->textured ? 1.0f : 0.0f, 0, 0 };

        if (r->blend != BLEND_DEPTH) {
            continue;
        }
        SDL_PushGPUFragmentUniformData(cmd, 0, mode, sizeof(mode));
        SDL_DrawGPUPrimitives(pass, r->count, 1, r->first, 0);
    }
    SDL_EndGPURenderPass(pass);
}

/* Runs from first to last drawn, into the game's picture or the examples' (psx: its pipelines, its sampler, its clips) */
static void draw_runs(SDL_GPUCommandBuffer *cmd, SDL_GPURenderPass *pass, const Run *runs, int first, int last, int psx) {
    SDL_GPUBufferBinding vb;
    SDL_GPUTextureSamplerBinding tb[5];
    float view[4] = { 0, 1, 0, 1 }, rows[20], lights[GFX_MAX_LIGHTS * 8], wind[4], liquid[24];
    int i, wet = ShownLiquid && ShownRelight && !psx && UnderDepth != NULL && LastPicture != NULL && LightW == TargetW && LightH == TargetH;

    wind_now(wind, psx);
    SDL_PushGPUVertexUniformData(cmd, 0, wind, sizeof(wind));

    /* the game's projection, from its screen back into its view (FS_SRC); the launcher's examples are as the game draws them */
    SDL_zero(rows);
    if (ShownRelight && !psx) {
        view_back(view);
        if (shadows_shown() && ShadowMap != NULL) {
            shadow_rows(rows);
        }
    }
    rows[16] = -SunAxes[2][0];
    rows[17] = -SunAxes[2][1];
    rows[18] = -SunAxes[2][2];
    /* the remaster's lights, each where it is in the view (FS_SRC's la: the last of each how far it reaches, as 1 over its square)
       and its colour (lc), which flickers as a fire's does: by the clock, each its own way */
    SDL_zero(lights);
    for (i = 0; i < GFX_MAX_LIGHTS; i++) {
        lights[i * 4 + 3] = 1e30f;
    }
    for (i = 0; ShownRelight && !psx && i < NumShownLights; i++) {
        const Light *l = &ShownLights[i];
        float t = (float)(SDL_GetTicks() % 100000) / 1000.0f;
        float f = l->steady ? 1.0f : 0.84f + 0.10f * SDL_sinf(t * 9.7f + (float)i * 2.1f) + 0.06f * SDL_sinf(t * 23.3f + (float)i * 4.3f);
        float cx = ((l->x + ViewExtra) / ((float)ScreenW + ViewExtra * 2) * 2.0f - 1.0f) * l->w, cy = (1.0f - l->y / (float)ScreenH * 2.0f) * l->w;

        lights[i * 4] = (cx - view[0] * l->w) * view[1];
        lights[i * 4 + 1] = (view[2] * l->w - cy) * view[3];
        lights[i * 4 + 2] = l->w;
        lights[i * 4 + 3] = 1 / (l->reach * l->reach);
        lights[GFX_MAX_LIGHTS * 4 + i * 4] = l->rgb[0] * f;
        lights[GFX_MAX_LIGHTS * 4 + i * 4 + 1] = l->rgb[1] * f;
        lights[GFX_MAX_LIGHTS * 4 + i * 4 + 2] = l->rgb[2] * f;
    }
    /* the liquids: where the arena is (between the two frames as the picture is), the time, and what's seen in them */
    SDL_zero(liquid);
    for (i = 0; i < 12 && ShownHaveRows && !psx; i++) {
        liquid[i] = WasRows[i] + (ShownRows[i] - WasRows[i]) * ShownStep;
    }
    liquid[12] = wind[0] / 1.6f; /* (seconds, and still if the wind is, for a test) */
    liquid[13] = wet ? 1.0f : 0.0f;
    liquid[14] = ShownHaveRows && !psx && ShownRelight ? ShownSky[6] : 0;
    SDL_memcpy(&liquid[16], &ShownSky[0], sizeof(float) * 3);
    SDL_memcpy(&liquid[20], &ShownSky[3], sizeof(float) * 3);
    tb[3].texture = wet ? UnderDepth : ShadowNone;
    tb[3].sampler = SamplerNear != NULL ? SamplerNear : Sampler;
    tb[4].texture = wet ? LastPicture : SurfNone;
    tb[4].sampler = SamplerSmooth;
    /* the second atlas and the sun's map, or what stands in for them */
    tb[1].texture = SurfTex != NULL ? SurfTex : SurfNone;
    tb[1].sampler = SamplerSmooth;
    tb[2].texture = rows[14] != 0 ? ShadowMap : ShadowNone;
    tb[2].sampler = SamplerShadow;
    vb.buffer = VertexBuf;
    vb.offset = 0;
    SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
    for (i = first; i < last; i++) {
        const Run *r = &runs[i];
        float mode[28 + GFX_MAX_LIGHTS * 8 + 4 + 24];
        int pipe;

        mode[1] = 1;
        mode[2] = mode[3] = 0;
        switch (r->blend) {
        case GFX_HALF:
            pipe = 2;
            mode[0] = 0.5f;
            mode[1] = 3;
            break;
        case GFX_ADD:
            pipe = 3;
            mode[0] = 1;
            mode[1] = 3;
            break;
        case GFX_SUB:
            pipe = 4;
            mode[0] = 1;
            mode[1] = 3;
            break;
        case GFX_ADD_QUARTER:
            pipe = 5;
            mode[0] = 0.25f;
            mode[1] = 3;
            break;
        case GFX_GLOW:
            /* (the launcher's examples have no depths of the world's to test) */
            pipe = psx ? 3 : 6;
            mode[0] = 1;
            mode[1] = 1;
            break;
        case -2:
            pipe = 0;
            mode[0] = 1;
            mode[1] = 2;
            break;
        case BLEND_DEPTH:
            pipe = 1;
            mode[0] = 1;
            mode[1] = 1;
            break;
        case BLEND_PICTURE:
            pipe = 0;
            mode[0] = 1;
            mode[1] = 4;
            break;
        default:
            pipe = 0;
            mode[0] = 1;
            mode[1] = 1;
            break;
        }
        if (!r->textured) {
            mode[1] = 0;
        }
        /* the remaster's light on solid faces only: not what's blended, nor the game's own picture */
        mode[2] = ShownRelight && !psx && (r->blend == GFX_OPAQUE || r->blend == -2 || r->blend == BLEND_DEPTH) ? 1.0f : 0.0f;
        SDL_memcpy(&mode[4], view, sizeof(view));
        SDL_memcpy(&mode[8], rows, sizeof(rows)); /* l0, l1, l2, lp and sn */
        SDL_memcpy(&mode[28], lights, sizeof(lights)); /* la and lc */
        SDL_memcpy(&mode[28 + GFX_MAX_LIGHTS * 8], SunColour, sizeof(SunColour)); /* sc */
        mode[28 + GFX_MAX_LIGHTS * 8 + 3] = 0;
        SDL_memcpy(&mode[28 + GFX_MAX_LIGHTS * 8 + 4], liquid, sizeof(liquid));
        SDL_BindGPUGraphicsPipeline(pass, psx ? PsxPipes[pipe] : *Pipes[pipe]);
        if (psx) {
            SDL_Rect c = ShownClips[r->clip];

            c.x = c.x * PsxW / TargetW;
            c.y = c.y * PsxH / TargetH;
            c.w = (c.w * PsxW + TargetW - 1) / TargetW;
            c.h = (c.h * PsxH + TargetH - 1) / TargetH;
            SDL_SetGPUScissor(pass, &c);
        } else {
            SDL_SetGPUScissor(pass, &ShownClips[r->clip]);
        }
        tb[0].texture = r->blend == BLEND_PICTURE ? Base : Atlas;
        /* (a fire's picture is always smoothed: it's a few texels of flame, far bigger on the picture) */
        tb[0].sampler = (r->sharp < 0 || ((Smooth || r->blend == GFX_GLOW) && !r->sharp)) && !(psx && PsxLike == GFX_PSX_TEXELS) ? SamplerSmooth : Sampler;
        SDL_BindGPUFragmentSamplers(pass, 0, tb, 5);
        SDL_PushGPUFragmentUniformData(cmd, 0, mode, sizeof(mode));
        SDL_DrawGPUPrimitives(pass, r->count, 1, r->first, 0);
    }
}

/* The largest part of a window with the picture's shape, centred: in the window's part that's the picture's, where the touch buttons
   have a part of their own (touch.h). */
static void fit_picture(Uint32 sw, Uint32 sh, SDL_GPUBlitRegion *r) {
    int x = 0, y = 0, aw = (int)sw, ah = (int)sh;
    Uint32 w, h;

    touch_picture_area((int)sw, (int)sh, &x, &y, &aw, &ah);
    if (aw <= 0 || ah <= 0) {
        x = y = 0;
        aw = (int)sw;
        ah = (int)sh;
    }
    w = (Uint32)aw;
    h = (Uint32)ah;
    if ((Uint64)aw * TargetH > (Uint64)ah * TargetW) {
        w = (Uint32)((Uint64)ah * TargetW / TargetH);
    } else {
        h = (Uint32)((Uint64)aw * TargetH / TargetW);
    }
    r->x = (Uint32)x + ((Uint32)aw - w) / 2;
    r->y = (Uint32)y + ((Uint32)ah - h) / 2;
    r->w = w;
    r->h = h;
}

int gfx_window_point(float wx, float wy, float *x, float *y) {
    SDL_GPUBlitRegion r;
    int pw = 0, ph = 0;
    float density = Window != NULL ? SDL_GetWindowPixelDensity(Window) : 1.0f, fx, fy;

    if (Window == NULL || !SDL_GetWindowSizeInPixels(Window, &pw, &ph) || pw <= 0 || ph <= 0 || TargetW <= 0 || TargetH <= 0) {
        return 0;
    }
    SDL_zero(r);
    fit_picture((Uint32)pw, (Uint32)ph, &r);
    if (r.w == 0 || r.h == 0) {
        return 0;
    }
    fx = (wx * density - r.x) / r.w;
    fy = (wy * density - r.y) / r.h;
    /* the game's screen units first, its sides past it in a wide view, then a 640 x 480 picture's from the middle */
    *x = (fx * (ScreenW + ViewExtra * 2) - ViewExtra) * 640.0f / ScreenW - 320.0f;
    *y = fy * 480.0f - 240.0f;
    return fx >= 0.0f && fx <= 1.0f && fy >= 0.0f && fy <= 1.0f;
}

/* The touch buttons' corners (touch.h) into gv from used, in clip space for the window: how many, of them the buttons' own, and the
   two layers' alphas */
static int put_overlay(GpuVert *gv, Uint32 used, int *bodies, float alpha[2]) {
    static TouchVert tv[OVERLAY_MAX_VERTS];
    int ww = 0, wh = 0, n, i;

    *bodies = 0;
    if (PipeOverlay == NULL || !SDL_GetWindowSizeInPixels(Window, &ww, &wh) || ww <= 0 || wh <= 0) {
        return 0;
    }
    n = touch_shapes(ww, wh, tv, OVERLAY_MAX_VERTS, bodies, alpha);
    if (used + n > MAX_TRIS * 3) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        GpuVert *g = &gv[used + i];

        g->x = tv[i].x / ww * 2 - 1;
        g->y = 1 - tv[i].y / wh * 2;
        g->z = 0;
        g->w = 1;
        g->u = g->v = 0;
        g->rgba = tv[i].rgb | 0xFF000000u;
        SDL_zero(g->n);
    }
    return n;
}

/* Over the picture on the window: the buttons, then their marks, each at its own alpha */
static void draw_overlay(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *swap, Uint32 first, int bodies, int count, const float alpha[2]) {
    SDL_GPUColorTargetInfo ct;
    SDL_GPURenderPass *pass;
    SDL_GPUBufferBinding vb;
    SDL_GPUTextureSamplerBinding tb[5];
    float mode[28 + GFX_MAX_LIGHTS * 8 + 4 + 24] = { alpha[0], 0, 0, 0, 0, 1, 0, 1 };

    SDL_zero(ct);
    ct.texture = swap;
    ct.load_op = SDL_GPU_LOADOP_LOAD;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    pass = SDL_BeginGPURenderPass(cmd, &ct, 1, NULL);
    if (pass == NULL) {
        return;
    }
    vb.buffer = VertexBuf;
    vb.offset = 0;
    SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
    SDL_BindGPUGraphicsPipeline(pass, PipeOverlay);
    /* the shader has a texture, though nothing here is textured */
    tb[0].texture = Atlas;
    tb[0].sampler = Sampler;
    tb[1].texture = SurfNone;
    tb[1].sampler = SamplerSmooth;
    tb[2].texture = ShadowNone;
    tb[2].sampler = SamplerShadow;
    tb[3].texture = ShadowNone;
    tb[3].sampler = Sampler;
    tb[4].texture = SurfNone;
    tb[4].sampler = SamplerSmooth;
    SDL_BindGPUFragmentSamplers(pass, 0, tb, 5);
    SDL_PushGPUFragmentUniformData(cmd, 0, mode, sizeof(mode));
    SDL_DrawGPUPrimitives(pass, bodies, 1, first, 0);
    mode[0] = alpha[1];
    SDL_PushGPUFragmentUniformData(cmd, 0, mode, sizeof(mode));
    SDL_DrawGPUPrimitives(pass, count - bodies, 1, first + bodies, 0);
    SDL_EndGPURenderPass(pass);
}

/* Draws the shown frame, step of the way from where it was, and shows it. */
/* The launcher's picture (launcher.cpp): the window's size, the game's picture with the launcher over it, then the window's whole; and
   where a test's shot of it goes */
static SDL_GPUTexture *LauncherPicture;
static SDL_GPUTransferBuffer *LauncherShot;
static Uint32 LauncherPictureW, LauncherPictureH;

static int ready_launcher_picture(Uint32 w, Uint32 h) {
    SDL_GPUTextureCreateInfo ti;
    SDL_GPUTransferBufferCreateInfo bi;

    if (LauncherPicture != NULL && LauncherPictureW == w && LauncherPictureH == h) {
        return 1;
    }
    if (LauncherPicture != NULL) {
        SDL_ReleaseGPUTexture(Device, LauncherPicture);
        SDL_ReleaseGPUTransferBuffer(Device, LauncherShot);
        LauncherPicture = NULL;
        LauncherShot = NULL;
    }
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ti.width = w;
    ti.height = h;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    LauncherPicture = SDL_CreateGPUTexture(Device, &ti);
    SDL_zero(bi);
    bi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    bi.size = w * h * 4;
    LauncherShot = LauncherPicture != NULL ? SDL_CreateGPUTransferBuffer(Device, &bi) : NULL;
    if (LauncherShot == NULL) {
        SDL_ReleaseGPUTexture(Device, LauncherPicture);
        LauncherPicture = NULL;
        return 0;
    }
    LauncherPictureW = w;
    LauncherPictureH = h;
    return 1;
}

static void draw_shown(float step) {
    static Run runs[MAX_TRIS];
    int numRuns = 0, mainRuns, overlay, overlay_bodies, psx = 0;
    Uint32 overlay_first;
    float overlay_alpha[2];
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(Device);
    SDL_GPUTexture *swap = NULL, *shown = Target;
    Uint32 sw = 0, sh = 0;
    int shot_launcher = 0;
    int glow, lit;
    GpuVert *gv;
    SDL_GPUCopyPass *copy;
    SDL_GPURenderPass *pass;
    SDL_GPUColorTargetInfo ct;
    SDL_GPUDepthStencilTargetInfo dt;
    int i;
    Uint32 used;

    if (cmd == NULL) {
        return;
    }

    /* Each semi-transparent textured triangle draws twice: its opaque texels, then its semi-transparent ones. */
    gv = SDL_MapGPUTransferBuffer(Device, VertexXfer, true);
    used = 0;
    /* many samples can't be loaded back from the one picture they resolved to: it's drawn into them, as the first thing */
    if (Multisampled != NULL && !ShownClear) {
        static const float Corners[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
        Run *r = &runs[numRuns++];

        for (i = 0; i < 6; i++) {
            gv[i].x = Corners[i][0] * 2 - 1;
            gv[i].y = 1 - Corners[i][1] * 2;
            gv[i].z = 0;
            gv[i].w = 1;
            gv[i].u = Corners[i][0];
            gv[i].v = Corners[i][1];
            gv[i].rgba = 0xFFFFFFFF;
            SDL_zero(gv[i].n);
        }
        used = 6;
        r->first = 0;
        r->count = 6;
        r->blend = BLEND_PICTURE;
        r->textured = 1;
        r->clip = 0;
        r->sharp = 1;
    }
    {
        Uint64 from = SDL_GetPerformanceCounter();

        numRuns = put_tris(gv, &used, runs, numRuns, step, GFX_PSX_NONE);
        TimeRuns = numRuns;
        time_add(2, from);
    }
    overlay_first = used;
    overlay = put_overlay(gv, used, &overlay_bodies, overlay_alpha);
    used += overlay;
    /* the launcher's examples' picture, at the same step; or for FPS, and a picture that stays from frame to frame (which can't be
       drawn over at each step: what blends would build up), once a game frame, the frame itself */
    mainRuns = numRuns;
    if (PsxLike != GFX_PSX_NONE && ((PsxLike != GFX_PSX_FPS && ShownClear) || FrameSerial != PsxSerial) && ready_psx()) {
        int once = PsxLike == GFX_PSX_FPS || !ShownClear;

        numRuns = put_tris(gv, &used, runs, numRuns, once ? 1 : step, PsxLike);
        psx = 1;
    }
    SDL_UnmapGPUTransferBuffer(Device, VertexXfer);

    copy = SDL_BeginGPUCopyPass(cmd);
    if (used != 0) {
        SDL_GPUTransferBufferLocation src;
        SDL_GPUBufferRegion dst;

        SDL_zero(src);
        SDL_zero(dst);
        src.transfer_buffer = VertexXfer;
        dst.buffer = VertexBuf;
        dst.size = used * sizeof(GpuVert);
        SDL_UploadToGPUBuffer(copy, &src, &dst, true);
    }
    if (NumDirty != 0) {
        uint8_t *a = SDL_MapGPUTransferBuffer(Device, AtlasXfer, true);
        Uint32 offset = 0;
        int done = 0;

        /* what doesn't fit this frame goes in the next */
        while (done < NumDirty) {
            const SDL_Rect *r = &Dirty[done];
            Uint32 size = (Uint32)r->w * r->h * 4;
            SDL_GPUTextureTransferInfo src;
            SDL_GPUTextureRegion dst;
            int y;

            if (offset + size > ATLAS_UPLOAD_BYTES) {
                break;
            }
            for (y = 0; y < r->h; y++) {
                memcpy(a + offset + (size_t)y * r->w * 4, AtlasPixels + ((size_t)(r->y + y) * AtlasSize + r->x) * 4, (size_t)r->w * 4);
            }
            SDL_zero(src);
            SDL_zero(dst);
            src.transfer_buffer = AtlasXfer;
            src.offset = offset;
            src.pixels_per_row = r->w;
            src.rows_per_layer = r->h;
            dst.texture = Atlas;
            dst.x = r->x;
            dst.y = r->y;
            dst.w = r->w;
            dst.h = r->h;
            dst.d = 1;
            SDL_UploadToGPUTexture(copy, &src, &dst, false); /* no cycling: the rest of the atlas has to stay */
            offset += size;
            done++;
        }
        SDL_UnmapGPUTransferBuffer(Device, AtlasXfer);
        NumDirty -= done;
        memmove(Dirty, Dirty + done, sizeof(Dirty[0]) * NumDirty);
    }
    /* the second atlas: made when it's first written, and what's new of it sent up, as much as fits a frame */
    if (SurfPixels != NULL && SurfTex == NULL) {
        SDL_GPUTextureCreateInfo t;

        SDL_zero(t);
        t.type = SDL_GPU_TEXTURETYPE_2D;
        t.layer_count_or_depth = 1;
        t.num_levels = 1;
        t.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        t.width = t.height = AtlasSize / 2;
        t.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        SurfTex = SDL_CreateGPUTexture(Device, &t);
    }
    if (!SurfNoneUp || (NumSurfDirty != 0 && SurfTex != NULL)) {
        uint8_t *a = SDL_MapGPUTransferBuffer(Device, SurfXfer, true);
        Uint32 offset = 0;
        int done = 0, size = AtlasSize / 2;
        SDL_GPUTextureTransferInfo src;
        SDL_GPUTextureRegion dst;

        if (!SurfNoneUp) {
            const uint32_t flat = SURF_FLAT;

            memcpy(a, &flat, 4);
            SDL_zero(src);
            SDL_zero(dst);
            src.transfer_buffer = SurfXfer;
            src.pixels_per_row = 1;
            src.rows_per_layer = 1;
            dst.texture = SurfNone;
            dst.w = dst.h = dst.d = 1;
            SDL_UploadToGPUTexture(copy, &src, &dst, false);
            offset = 4;
            SurfNoneUp = 1;
        }
        while (SurfTex != NULL && done < NumSurfDirty) {
            const SDL_Rect *r = &SurfDirty[done];
            Uint32 bytes = (Uint32)r->w * r->h * 4;
            int y;

            if (offset + bytes > SURF_UPLOAD_BYTES) {
                break;
            }
            for (y = 0; y < r->h; y++) {
                memcpy(a + offset + (size_t)y * r->w * 4, SurfPixels + ((size_t)(r->y + y) * size + r->x) * 4, (size_t)r->w * 4);
            }
            SDL_zero(src);
            SDL_zero(dst);
            src.transfer_buffer = SurfXfer;
            src.offset = offset;
            src.pixels_per_row = r->w;
            src.rows_per_layer = r->h;
            dst.texture = SurfTex;
            dst.x = r->x;
            dst.y = r->y;
            dst.w = r->w;
            dst.h = r->h;
            dst.d = 1;
            SDL_UploadToGPUTexture(copy, &src, &dst, false);
            offset += bytes;
            done++;
        }
        SDL_UnmapGPUTransferBuffer(Device, SurfXfer);
        NumSurfDirty -= done;
        memmove(SurfDirty, SurfDirty + done, sizeof(SurfDirty[0]) * (size_t)NumSurfDirty);
    }
    if ((Stepping || Multisampled != NULL) && !ShownClear) {
        /* each step starts from the same picture, so what blends over it doesn't build up */
        SDL_GPUTextureLocation a, b;

        SDL_zero(a);
        SDL_zero(b);
        a.texture = Target;
        b.texture = Base;
        if (BaseStale || !Stepping) {
            SDL_CopyGPUTextureToTexture(copy, &a, &b, TargetW, TargetH, 1, false);
            BaseStale = 0;
        }
        if (Multisampled == NULL) {
            SDL_CopyGPUTextureToTexture(copy, &b, &a, TargetW, TargetH, 1, false);
        }
    }
    if (ShownLiquid && ShownRelight && LastPicture != NULL && LightW == TargetW && LightH == TargetH) {
        /* (what's seen in the liquids is the picture before this one's) */
        SDL_GPUTextureLocation a, b;

        SDL_zero(a);
        SDL_zero(b);
        a.texture = Target;
        b.texture = LastPicture;
        SDL_CopyGPUTextureToTexture(copy, &a, &b, TargetW, TargetH, 1, false);
    }
    SDL_EndGPUCopyPass(copy);
    ShownStep = step;

    if (shadows_shown() && mainRuns != 0) {
        draw_shadows(cmd, runs, mainRuns);
    }
    /* the remaster's look has a glow and a light on the whole picture, which needs the world's depths from the eye */
    glow = ShownRelight && ready_glow();
    lit = glow && ready_light();
    if (lit) {
        draw_eye(cmd, runs, mainRuns, 0);
        if (ShownLiquid && UnderDepth != NULL && LastPicture != NULL) {
            draw_eye(cmd, runs, mainRuns, 1);
        }
    }
    SDL_zero(ct);
    ct.texture = Target;
    ct.clear_color.r = ClearRGB[0] / 255.0f;
    ct.clear_color.g = ClearRGB[1] / 255.0f;
    ct.clear_color.b = ClearRGB[2] / 255.0f;
    ct.clear_color.a = 1;
    ct.load_op = ShownClear ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    if (Multisampled != NULL) {
        ct.texture = Multisampled;
        ct.resolve_texture = Target;
        ct.load_op = SDL_GPU_LOADOP_CLEAR;
        ct.store_op = SDL_GPU_STOREOP_RESOLVE;
    }
    SDL_zero(dt);
    dt.texture = Depth;
    dt.clear_depth = 1;
    dt.load_op = SDL_GPU_LOADOP_CLEAR;
    dt.store_op = SDL_GPU_STOREOP_DONT_CARE;
    dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
    if (mainRuns != 0) {
        draw_runs(cmd, pass, runs, 0, mainRuns, 0);
    }
    SDL_EndGPURenderPass(pass);
    if (psx) {
        SDL_zero(ct);
        ct.texture = PsxTarget;
        ct.clear_color.r = ClearRGB[0] / 255.0f;
        ct.clear_color.g = ClearRGB[1] / 255.0f;
        ct.clear_color.b = ClearRGB[2] / 255.0f;
        ct.clear_color.a = 1;
        ct.load_op = ShownClear || !PsxShown ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
        ct.store_op = SDL_GPU_STOREOP_STORE;
        dt.texture = PsxDepth;
        pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
        draw_runs(cmd, pass, runs, mainRuns, numRuns, 1);
        SDL_EndGPURenderPass(pass);
        PsxSerial = FrameSerial;
        PsxShown = 1;
    }

    /* the remaster's look has a glow, in a picture of its own: the game's is what the next one starts from, and is left as it is */
    if (glow) {
        draw_glow(cmd, lit);
        shown = Glow;
    }
    if (ShotPath != NULL) {
        SDL_GPUCopyPass *c2 = SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTextureRegion src;
        SDL_GPUTextureTransferInfo dst;

        SDL_zero(src);
        SDL_zero(dst);
        src.texture = shown;
        src.w = TargetW;
        src.h = TargetH;
        src.d = 1;
        dst.transfer_buffer = ShotXfer;
        dst.pixels_per_row = TargetW;
        dst.rows_per_layer = TargetH;
        SDL_DownloadFromGPUTexture(c2, &src, &dst);
        SDL_EndGPUCopyPass(c2);
    }

    /* a picture the card has no room for yet is dropped, and the game's clock doesn't wait */
    if (!(Stepping ? SDL_AcquireGPUSwapchainTexture(cmd, Window, &swap, &sw, &sh)
                   : SDL_WaitAndAcquireGPUSwapchainTexture(cmd, Window, &swap, &sw, &sh))) {
        AcquireFailed++;
    } else if (swap != NULL) {
        SDL_GPUBlitInfo b;
        /* the launcher (launcher.cpp) is drawn over the game in a picture of the window's size of its own, which goes to the window
           whole, so that a test's shot has it as the window does */
        SDL_GPUTexture *to = launcher_open() && ready_launcher_picture(sw, sh) ? LauncherPicture : swap;

        AcquireFailed = 0;

        SDL_zero(b);
        b.source.texture = shown;
        b.source.w = TargetW;
        b.source.h = TargetH;
        b.destination.texture = to;
        fit_picture(sw, sh, &b.destination);
        b.load_op = SDL_GPU_LOADOP_CLEAR;
        b.filter = SDL_GPU_FILTER_LINEAR;
        SDL_BlitGPUTexture(cmd, &b);
        if (overlay != 0 && !launcher_open()) {
            draw_overlay(cmd, swap, overlay_first, overlay_bodies, overlay, overlay_alpha);
        }
        if (to == LauncherPicture) {
            launcher_draw(cmd, LauncherPicture, (int)sw, (int)sh, Target, TargetW, TargetH);
            SDL_zero(b);
            b.source.texture = LauncherPicture;
            b.source.w = sw;
            b.source.h = sh;
            b.destination.texture = swap;
            b.destination.w = sw;
            b.destination.h = sh;
            b.load_op = SDL_GPU_LOADOP_DONT_CARE;
            b.filter = SDL_GPU_FILTER_NEAREST;
            SDL_BlitGPUTexture(cmd, &b);
            if (ShotPath != NULL) {
                SDL_GPUCopyPass *c2 = SDL_BeginGPUCopyPass(cmd);
                SDL_GPUTextureRegion src;
                SDL_GPUTextureTransferInfo dst;

                SDL_zero(src);
                SDL_zero(dst);
                src.texture = LauncherPicture;
                src.w = sw;
                src.h = sh;
                src.d = 1;
                dst.transfer_buffer = LauncherShot;
                dst.pixels_per_row = sw;
                dst.rows_per_layer = sh;
                SDL_DownloadFromGPUTexture(c2, &src, &dst);
                SDL_EndGPUCopyPass(c2);
                shot_launcher = 1;
            }
        }
    }
    if (ShotPath != NULL) {
        SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
        SDL_GPUTransferBuffer *from = shot_launcher ? LauncherShot : ShotXfer;
        int w = shot_launcher ? (int)LauncherPictureW : TargetW, h = shot_launcher ? (int)LauncherPictureH : TargetH;
        SDL_Surface *s;
        void *px;

        SDL_WaitForGPUFences(Device, true, &f, 1);
        SDL_ReleaseGPUFence(Device, f);
        px = SDL_MapGPUTransferBuffer(Device, from, false);
        s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_XBGR8888, px, w * 4);
        if (s != NULL) {
            SDL_SavePNG(s, ShotPath);
            SDL_DestroySurface(s);
        }
        SDL_UnmapGPUTransferBuffer(Device, from);
        ShotPath = NULL;
    } else {
        SDL_SubmitGPUCommandBuffer(cmd);
    }
    if (AcquireFailed >= RECLAIM_AFTER) {
        AcquireFailed = 0;
        reclaim_window(SDL_GetError());
    }
}

/* Finds each named triangle of the new frame in the one shown, to move it from there. */
/* (several times the most triangles a frame has, so a look is one or two slots: with the remaster's 190,000 in a table of
   262,144, finding them all took 14 ms a frame) */
#define FIND_BITS (MAX_TRIS > 100000 ? 20 : 18)
#define FIND_SLOTS (1 << FIND_BITS)
#define MOVE_LIMIT 0.25f /* of the screen: further than this is a jump, not movement */

typedef struct {
    uint64_t object;
    int face, index, gen;
} FindSlot;

static uint32_t find_hash(uint64_t object, int face) {
    uint64_t h = (object ^ ((uint64_t)face * 0x9E3779B1u)) * 0x9E3779B97F4A7C15ULL;

    return (uint32_t)(h >> (64 - FIND_BITS));
}

/* A triangle wholly off one side of the picture, by a sixth of it and more: not worth a frame's room. (Nearer than that it's
   kept, to be known by the time it comes on, for the steps between frames.) Not one with a corner behind the eye, whose place
   means nothing. */
void gfx_screen_edges(float edge[4]) {
    edge[0] = -(ScreenW / 6.0f + ViewExtra);
    edge[1] = ScreenW + ScreenW / 6.0f + ViewExtra;
    edge[2] = -ScreenH / 6.0f;
    edge[3] = ScreenH + ScreenH / 6.0f;
}

int gfx_off_screen(const GfxVert v[3]) {
    float mx = ScreenW / 6.0f + ViewExtra, my = ScreenH / 6.0f;

    if (!(v[0].w > 1 && v[1].w > 1 && v[2].w > 1)) {
        return 0;
    }
    return (v[0].x < -mx && v[1].x < -mx && v[2].x < -mx) || (v[0].x > ScreenW + mx && v[1].x > ScreenW + mx && v[2].x > ScreenW + mx) ||
           (v[0].y < -my && v[1].y < -my && v[2].y < -my) || (v[0].y > ScreenH + my && v[1].y > ScreenH + my && v[2].y > ScreenH + my);
}

static int on_screen(float x, float y) {
    return x >= -ViewExtra && x <= ScreenW + ViewExtra && y >= 0 && y <= ScreenH;
}

/* Near enough to the screen that its projection means something: right by the camera, a face's corners go anywhere. */
static int near_screen(float x, float y, float w) {
    return w > 1 && x >= -ScreenW - ViewExtra && x <= ScreenW * 2.0f + ViewExtra && y >= -ScreenH && y <= ScreenH * 2.0f;
}

/* An object that's drawn another of its meshes this frame (a flipbook: the bash modes' falling fruit turn by 14 meshes, a new one every
   other frame) has none of its triangles found, as another mesh is another thing; drawn where they are now, while the frames between
   are drawn moving from where they were, it went ahead and back every frame as it fell. Its new triangles move as it has, all of its
   triangles' middle from the last frame to this one, as far as a triangle may (the player's report, 2026-11-30). */
#define OWNER_SLOTS (1 << 14)

typedef struct {
    uint64_t owner;
    int gen, was, now, found;
    float wx, wy, nx, ny;
} OwnerSlot;

static OwnerSlot *owner_slot(OwnerSlot *slots, uint64_t owner, int gen, int make) {
    uint32_t h = find_hash(owner, 0) & (OWNER_SLOTS - 1);
    int n;

    for (n = 0; n < OWNER_SLOTS && slots[h].gen == gen; n++) {
        if (slots[h].owner == owner) {
            return &slots[h];
        }
        h = (h + 1) & (OWNER_SLOTS - 1);
    }
    if (!make || n == OWNER_SLOTS) {
        return NULL;
    }
    memset(&slots[h], 0, sizeof(slots[h]));
    slots[h].gen = gen;
    slots[h].owner = owner;
    return &slots[h];
}

static void follow_owners(float limit_x, float limit_y) {
    static OwnerSlot slots[OWNER_SLOTS];
    static int gen;
    OwnerSlot *o;
    int i, j;

    gen++;
    for (i = 0; i < NumShownLoose; i++) {
        const Tri *t = &Shown[ShownLoose[i]];

        if (t->owner != 0 && (o = owner_slot(slots, t->owner, gen, 1)) != NULL) {
            for (j = 0; j < 3; j++) {
                o->wx += t->v[j].x;
                o->wy += t->v[j].y;
            }
            o->was += 3;
        }
    }
    for (i = 0; i < NumLoose; i++) {
        const Tri *t = &Tris[Loose[i]];

        if (t->owner != 0 && (o = owner_slot(slots, t->owner, gen, 0)) != NULL) {
            for (j = 0; j < 3; j++) {
                o->nx += t->v[j].x;
                o->ny += t->v[j].y;
            }
            o->now += 3;
            o->found += t->moving;
        }
    }
    for (i = 0; i < NumLoose; i++) {
        Tri *t = &Tris[Loose[i]];
        float dx, dy;

        if (t->owner == 0 || t->moving || (o = owner_slot(slots, t->owner, gen, 0)) == NULL || o->found != 0 || o->was == 0 ||
            o->now == 0) {
            continue;
        }
        dx = o->nx / o->now - o->wx / o->was;
        dy = o->ny / o->now - o->wy / o->was;
        if (SDL_fabsf(dx) > limit_x || SDL_fabsf(dy) > limit_y) {
            continue;
        }
        t->moving = 1;
        for (j = 0; j < 3; j++) {
            t->from[j].x = t->v[j].x - dx;
            t->from[j].y = t->v[j].y - dy;
            t->from[j].w = t->v[j].w;
        }
    }
}

/* CRASHBASH_GFX_TIME: how long the renderer's own work takes, a line every 300 pictures: matching a frame's triangles to the
   last's, sorting them, and building a picture's vertices; with how many triangles and draw calls */
static double TimeSpent[3];
static int TimeCount[3], TimeOn = -1;

static void time_add(int what, Uint64 from) {
    if (TimeOn < 0) {
        TimeOn = SDL_getenv("CRASHBASH_GFX_TIME") != NULL;
    }
    if (!TimeOn) {
        return;
    }
    TimeSpent[what] += (double)(SDL_GetPerformanceCounter() - from) * 1000 / (double)SDL_GetPerformanceFrequency();
    TimeCount[what]++;
    if (what == 2 && TimeCount[2] % 300 == 0) {
        fprintf(stderr, "gfx time: match %.2f ms, sort %.2f ms a frame; build %.2f ms a picture, %d triangles, %d draw calls\n",
                TimeSpent[0] / (TimeCount[0] ? TimeCount[0] : 1), TimeSpent[1] / (TimeCount[1] ? TimeCount[1] : 1), TimeSpent[2] / TimeCount[2],
                NumShown, TimeRuns);
        if (ShadowOn) {
            fprintf(stderr, "gfx time: the sun's map is %.0f across (%.1f a texel) from %.0f, %.0f, and %.0f deep\n", ShadowBox[2],
                    ShadowBox[2] / SHADOW_SIZE, ShadowBox[0], ShadowBox[1], ShadowBox[4] - ShadowBox[3]);
        }
        memset(TimeSpent, 0, sizeof(TimeSpent));
        memset(TimeCount, 0, sizeof(TimeCount));
    }
}

double gfx_now_ms(void) {
    return (double)SDL_GetPerformanceCounter() * 1000 / (double)SDL_GetPerformanceFrequency();
}

/* Whether a triangle's corners are further from where they were than anything moves in a frame: a jump (a cut to another view) */
static int moved_far(const Tri *t) {
    float limit_x = ScreenW * MOVE_LIMIT, limit_y = ScreenH * MOVE_LIMIT;
    int j;

    for (j = 0; j < 3; j++) {
        float dx = t->from[j].x - t->v[j].x, dy = t->from[j].y - t->v[j].y;

        if ((dx > limit_x || dx < -limit_x || dy > limit_y || dy < -limit_y)
            && (on_screen(t->from[j].x, t->from[j].y) || on_screen(t->v[j].x, t->v[j].y))) {
            return 1;
        }
    }
    return 0;
}

static void find_movement(void) {
    static FindSlot slots[FIND_SLOTS];
    static int gen;
    float limit_x = ScreenW * MOVE_LIMIT, limit_y = ScreenH * MOVE_LIMIT;
    int i, j, k;

    gen++;
    for (k = 0; k < NumShownLoose; k++) {
        const Tri *t = &Shown[i = ShownLoose[k]];
        int face = t->face;

        if (t->object == 0) {
            continue;
        }
        {
            uint32_t h = find_hash(t->object, face);

            while (slots[h].gen == gen) {
                h = (h + 1) & (FIND_SLOTS - 1);
            }
            slots[h].gen = gen;
            slots[h].object = t->object;
            slots[h].face = face;
            slots[h].index = i;
        }
    }
    for (k = 0; k < NumLoose; k++) {
        Tri *t = &Tris[Loose[k]];
        const Tri *old = NULL;

        if (t->object == 0) {
            continue;
        }
        {
            uint32_t h = find_hash(t->object, t->face);

            while (slots[h].gen == gen) {
                if (slots[h].object == t->object && slots[h].face == t->face) {
                    old = &Shown[slots[h].index];
                    break;
                }
                h = (h + 1) & (FIND_SLOTS - 1);
            }
        }
        if (old == NULL) {
            continue;
        }
        /* another texture is another thing here, however close, unless it's a model's: its face has only moved on a frame */
        if (old->tex != t->tex && !t->mesh) {
            continue;
        }
        t->moving = 1;
        for (j = 0; j < 3; j++) {
            t->from[j].x = old->v[j].x;
            t->from[j].y = old->v[j].y;
            t->from[j].w = old->v[j].w;
            /* the far vertices of a huge model that's turning move this fast too, and stay off the screen */
            float dx = t->from[j].x - t->v[j].x, dy = t->from[j].y - t->v[j].y;

            /* (no call for the size of each: there are 400,000 of these a frame with the remaster's models) */
            if ((dx > limit_x || dx < -limit_x || dy > limit_y || dy < -limit_y)
                && (on_screen(t->from[j].x, t->from[j].y) || on_screen(t->v[j].x, t->v[j].y))) {
                t->moving = 0;
            }
            /* a face turning away or back shows when its area says, which only means something for a sane shape */
            if ((t->hidden || old->hidden) && !(near_screen(t->from[j].x, t->from[j].y, t->from[j].w)
                && near_screen(t->v[j].x, t->v[j].y, t->v[j].w))) {
                t->moving = 0;
            }
        }
    }
    follow_owners(limit_x, limit_y);
}

void gfx_without_depth_clamp(void) {
    WithoutClamp = 1;
}

void gfx_draw_every(int frames) {
    DrawEvery = frames;
}

void gfx_end_frame(void) {
    Tri *swap = Tris;

    if (Stepping) {
        Uint64 now = SDL_GetPerformanceCounter(), freq = SDL_GetPerformanceFrequency();

        find_movement();
        time_add(0, now);
        /* as many steps as this frame took to come round */
        if (StepsDone > 0) {
            StepsPerFrame = StepsDone;
        }
        StepsDone = 0;
        BaseStale = 1;
        /* and as long as it was by the game's clock, for UNLIMITED: a 60th to a 15th of a second, so a stall (a load, a window drag)
           doesn't stretch the next */
        Uint64 at = StepAt != 0 ? StepAt : now;

        FrameLength = FrameStart != 0 ? at - FrameStart : freq / 30;
        FrameLength = FrameLength < freq / 60 ? freq / 60 : FrameLength > freq / 15 ? freq / 15 : FrameLength;
        FrameStart = at;
        IdealPrev = IdealStart;
        IdealStart = StepAt;
    }
    Tris = Shown;
    Shown = swap;
    {
        int *loose = Loose;

        Loose = ShownLoose;
        ShownLoose = loose;
        NumShownLoose = NumLoose;
    }
    FrameSerial++;
    NumShown = NumTris;
    memcpy(ShownClips, Clips, sizeof(ShownClips));
    ShownRelight = Relight;
    ShownLiquid = HaveLiquid;
    HaveLiquid = 0;
    memcpy(WasRows, ShownHaveRows ? ShownRows : LiquidRows, sizeof(WasRows));
    memcpy(ShownRows, LiquidRows, sizeof(ShownRows));
    memcpy(ShownSky, LiquidSky, sizeof(ShownSky));
    ShownHaveRows = HaveRows;
    HaveRows = 0;
    memcpy(ShownView, RelightView, sizeof(ShownView));
    ShownClear = ClearPending;
    ClearPending = 0;
    memcpy(ShownLights, Lights, sizeof(ShownLights));
    NumShownLights = NumLights;
    memcpy(ShownHaze, Haze, sizeof(ShownHaze));
    NumShownGlow = NumGlow;
    /* a test run that's after speed draws now and then, when it wants a shot, and while new textures are waiting to go up */
    if (DrawEvery > 1 && ShotPath == NULL && NumDirty == 0 && ++DrawnSince < DrawEvery) {
        gfx_begin_frame();
        return;
    }
    DrawnSince = 0;
    {
        Uint64 from = SDL_GetPerformanceCounter();

        sort_tris();
        time_add(1, from);
    }
    if (!Stepping) {
        draw_shown(1);
    }
    gfx_begin_frame();
}

/* With vsync on a screen takes so many pictures a second, and one more waits for it, which holds up the game's clock too: 120 on a 60 Hz screen ran the game at half speed.
   So well above the screen's rate, what doesn't fit is left out, by a share of the pictures: going by the clock wouldn't do, as the waiting itself would seem to make room.
   Only just above it, as 60 on a 59.94 Hz screen, leaving one out would be a hitch every few seconds, and waiting only slows the clock by that little. */
#define SCREEN_RATE_LEEWAY 1.02f

static int picture_fits(void) {
    const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(Window));
    float rate = mode != NULL ? mode->refresh_rate : 0;

    if (Unlimited || !VsyncOn || rate <= 0 || (float)PictureRate <= rate * SCREEN_RATE_LEEWAY) {
        return 1;
    }
    PicturesFree += rate / (float)PictureRate;
    if (PicturesFree < 1) {
        return 0;
    }
    PicturesFree -= 1;
    return 1;
}

void gfx_step_at(uint64_t due) {
    StepAt = due;
}

void gfx_pretend_cap(int rate) {
    PretendCap = rate;
}

void gfx_pace_log(void) {
    PaceLog = 1;
}

/* --pretend-cap: wait for the next slot, as a limiter does before it lets the picture through */
static void pretend_cap_wait(void) {
    Uint64 freq = SDL_GetPerformanceFrequency(), every = PretendCap > 0 ? freq / (Uint64)PretendCap : 0, now = SDL_GetPerformanceCounter();

    if (every == 0) {
        return;
    }
    PretendSlot = PretendSlot + every < now ? now : PretendSlot + every;
    while ((now = SDL_GetPerformanceCounter()) < PretendSlot) {
        Uint64 left = (PretendSlot - now) * 1000 / freq; /* (the counter read once: read again, it could be past the slot) */

        if (left > 1) {
            SDL_Delay((Uint32)(left - 1));
        }
    }
}

/* --pace-log: the game's moment a picture shows (by the game's clock, between the two frames it's drawn from) against when it's shown */
static void pace_note(float t, Uint64 shown) {
    Uint64 freq = SDL_GetPerformanceFrequency();
    double game = ((double)IdealPrev + t * (double)(IdealStart - IdealPrev)) / (double)freq, real = (double)shown / (double)freq;

    if (!PaceLog || IdealPrev == 0) {
        return;
    }
    if (PaceLastShown != 0) {
        double dg = game - PaceLastGame, dr = real - (double)PaceLastShown / (double)freq;

        PaceErr += dg > dr ? dg - dr : dr - dg;
        PaceReal += dr;
        PaceHolds += dg <= 0;
        PaceBehind += real - game;
        if (++PaceCount % 600 == 0) {
            printf("pace: %llu pictures, %.1f a second, the game's time off the real time's by %.2f ms a picture, %llu held, %.1f ms behind the game\n",
                   (unsigned long long)PaceCount, PaceCount / PaceReal, PaceErr * 1000 / PaceCount, (unsigned long long)PaceHolds,
                   PaceBehind * 1000 / PaceCount);
            fflush(stdout);
        }
    }
    PaceLastGame = game;
    PaceLastShown = shown;
}

void gfx_present(void) {
    if (Stepping) {
        StepsDone++;
        if (picture_fits()) {
            if (Unlimited) {
                Uint64 now = SDL_GetPerformanceCounter(), freq = SDL_GetPerformanceFrequency(), gap;
                /* when it'll be shown: now, or a gap after the last if it's to be held up till then. With vsync on, the screen paces the
                   pictures and host_wait_vblank presents by the game's clock already: now (going by the last one jittered, 10 ms). Drawn
                   half a gap before it shows: a whole gap before was the smoothest (0.7 ms at a 60 cap) but 15 ms more behind the game
                   than with no cap, and none at all 8 ms less behind than half but uneven (5.4 ms); half is 1.3 ms, 42 ms behind */
                Uint64 shows = ShownAt != 0 && ShownAt + ShownGap > now ? ShownAt + ShownGap : now;
                Sint64 since = (Sint64)(VsyncOn ? now : shows - ShownGap / 2) - (Sint64)FrameStart;
                float t = since <= 0 ? 0.0f : (float)since / (float)FrameLength;

                t = t >= 1 ? 1.0f : t;
                pretend_cap_wait();
                draw_shown(t);
                now = SDL_GetPerformanceCounter();
                gap = ShownAt != 0 ? now - ShownAt : 0;
                gap = gap > freq / 20 ? freq / 20 : gap;
                ShownGap = (ShownGap * 7 + gap) / 8;
                ShownAt = now;
                pace_note(t, now);
            } else {
                draw_shown(StepsDone >= StepsPerFrame ? 1.0f : (float)StepsDone / StepsPerFrame);
            }
        }
    }
}
