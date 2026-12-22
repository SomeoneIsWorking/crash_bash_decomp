/* The native renderer: what the game's drawing code calls (docs/PORT.md). Triangles go in with a sort key, the ordering the
 * game's buckets give them, and are drawn back to front through SDL3's GPU API. Textures are decoded from the game's own pixels
 * and palettes into one atlas. Positions are real: x and y already divided into the game's screen units, with the depth kept
 * as w, so a triangle stays perspective correct at any resolution. */
#ifndef GFX_H
#define GFX_H

#include <stdint.h>

typedef struct GfxVert {
    float x, y;    /* in screen units: the game's 640 by 480-ish space, set by gfx_set_screen */
    float w;       /* depth for perspective, 1 for 2D */
    float u, v;    /* in the texture's own texels */
    uint32_t rgba; /* 0x80 is full brightness when textured, as on the PS1 */
} GfxVert;

/* Blends, as the PS1's semi-transparency modes. */
enum { GFX_OPAQUE = -1, GFX_HALF = 0, GFX_ADD = 1, GFX_SUB = 2, GFX_ADD_QUARTER = 3, GFX_GLOW = 4 };
/* GFX_GLOW isn't the PS1's: the remaster's fire. Added to the picture whole, as GFX_ADD (all its texels but the clear ones), but
   behind what's nearer in the world (it tests the depths its layer's solid faces wrote, gfx_set_depth, and writes none), and drawn
   after all the world's solid faces, wherever its key puts it. */

typedef struct GfxTex {
    float u0, v0, us, vs; /* where it is in the atlas: origin and scale per texel */
    int sharp;            /* always as it was: not upscaled, and not filtered; less than 0: always filtered, whatever the
                             setting (a picture of the remaster's, made for it) */
    int w, h;             /* in its own texels */
    int joined;           /* filtered, which sides blend into the next tile (GFX_LEFT and so on) */
    int icon;             /* a hero's or boss's picture (gfx_texture_icon) */
    int crisp;            /* made sharp at 4x, by the ICONS setting */
    const struct GfxTex *plain; /* upscaled or made sharp: the same texture as the game has it, for the launcher's examples; or NULL */
} GfxTex;

/* The tile on the other side of a texture's edge, in the same art. */
enum { GFX_LEFT, GFX_RIGHT, GFX_TOP, GFX_BOTTOM };
typedef struct GfxEdge {
    const void *pixels; /* NULL: none */
    const void *palette;
    int w, h, bpp;
} GfxEdge;

/* What the renderer's asked for, from the player's settings. */
typedef struct GfxConfig {
    int width, height; /* what it draws at. 0 x 0: as sharp as the window can show */
    int vsync;
    int fps;           /* 30 draws once for each of the game's frames; higher draws between them too, through gfx_present; 0 is UNLIMITED */
    int antialias;     /* samples a pixel: 1 is off */
    int smooth;        /* textures filtered, rather than their square texels */
    int wide;          /* a wider window shows more of the world, rather than bars at the sides */
    int upscale;       /* textures made this many times bigger (upscale.c): 1 is off, or 2 or 4 */
    int icons;         /* the heroes' and bosses' icons made sharp at 4x (upscale_texels_sharp), whatever upscale is */
} GfxConfig;

int gfx_init(void *window, const GfxConfig *config);
void gfx_quit(void);

void gfx_begin_frame(void);
void gfx_end_frame(void);
void gfx_without_depth_clamp(void); /* a test run: draw as a device without depth clamping does (--depth-clip) */
void gfx_draw_every(int frames); /* a test run: draw one frame in this many */ /* what was added is the game's new frame */
void gfx_present(void);   /* draws and shows the next step towards it, at frame rates above the game's */
void gfx_step_at(uint64_t due); /* the game's step now starting was due then (host_wait_vblank): UNLIMITED's pictures go by it */
void gfx_pretend_cap(int rate); /* a test: each picture held back to the next of so many a second, as RivaTuner's limiter does */
void gfx_pace_log(void);        /* a test: log how evenly the pictures follow the game's clock */
/* The picture stays from frame to frame, as a PS1's screen does, until the game clears it. */
void gfx_clear(uint8_t r, uint8_t g, uint8_t b);

/* The screen units vertices arrive in, and a clip rect in those units for what follows. */
void gfx_set_screen(int width, int height);
void gfx_set_clip(int x, int y, int w, int h);
/* The clip in use, to go back to it. */
int gfx_current_clip(void);
void gfx_use_clip(int clip);

/* Whether the next opaque triangles test and write real depth, between themselves, on top of the order by key. 0 is no;
 * otherwise a layer from 1 to GFX_DEPTH_LAYERS: a lower layer is always in front of a higher one, whatever their depths. */
#define GFX_DEPTH_LAYERS 64
void gfx_set_depth(int layer);
/* Names the next triangles, counting up from face, so the same ones can be found in the game's next frame and drawn moving
 * between the two. An object of 0 has no name, and just appears. */
void gfx_mark(uint64_t object, int face);
/* the object drawing what's drawn next, whichever of its meshes (a flipbook's, as the bash modes' falling fruit): 0 for none */
void gfx_mark_owner(uint64_t owner);
/* The most triangles a frame has had (one more than the most there can be, if some were dropped), the most there can be, and how many
 * times the atlas has filled and been emptied: for a test to see how near the limits a scene is. */
void gfx_counts(int *most_tris, int *max_tris, unsigned *atlas_resets);
/* A triangle wholly off one side of the picture, with room to spare: one a model of many thousands of faces needn't draw */
int gfx_off_screen(const GfxVert v[3]);
/* The edges it tests by: left, right, top, bottom */
void gfx_screen_edges(float edge[4]);
/* The time now, in thousandths of a second, for timing a part of a frame (CRASHBASH_GFX_TIME) */
double gfx_now_ms(void);
/* what the next triangles are, for the launcher's examples to look at (gfx_psx_model, gfx_psx_icon): player 1 to 4's hero
   (GFX_SHOWS_HERO + 0 to 3), or a hero's or boss's picture. Returns what it was */
enum { GFX_SHOWS_NOTHING, GFX_SHOWS_HERO, GFX_SHOWS_PORTRAIT = GFX_SHOWS_HERO + 4 };
int gfx_mark_shows(int what);
/* The remaster's light on the game's own faces in the world, from this frame on (port/remaster/): the game's projection, its centre and
   distance, takes a point on the screen back into the view for its face's slope; squash_x and squash_y are how much narrower and
   shorter than it is the game's camera draws the world (its screen's dots aren't square: 0.8 and 0.5), so the light's worked out in
   the world's own shape. What's drawn while gfx_own_light is on is lit already. */
void gfx_relight(int on, float cx, float cy, float distance, float squash_x, float squash_y);
void gfx_own_light(int own); /* (2: and it's turned from the eye, so isn't drawn: it only casts its shadow) */
/* What's drawn while it's on isn't of the world the light is on: a model the game draws by another projection (one in the HUD) */
void gfx_unlit(int on);

/* A triangle, with key the sort order: higher draws first. tex NULL is untextured. */
void gfx_tri(int key, const GfxVert v[3], const GfxTex *tex, int blend);
/* A model's face, which shows only one way round: wind 1 when its area is positive, -1 when it isn't, 0 either way.
 * hidden says it faces away in this frame. It still comes, because the pictures between two frames decide for
 * themselves: a face dropped at once would leave a hole where its neighbours haven't arrived yet. */
void gfx_face_tri(int key, const GfxVert v[3], const GfxTex *tex, int blend, int wind, int hidden);
/* Whether pictures are drawn between the game's frames. */
int gfx_stepping(void);
#define GFX_UNLIMITED_CAP 500 /* UNLIMITED's most pictures a second, with vsync off: more is only heat (a Steam Deck's, a laptop's) */
int gfx_unlimited_rate(void); /* UNLIMITED's pictures a second: the screen's rate with vsync on, else the cap */
/* The window has a new size: the picture's redrawn at it, if that's what the settings ask. */
void gfx_window_resized(void);
/* v[0] v[1] v[2] v[3] in PS1 quad order (Z), as two triangles. */
void gfx_quad(int key, const GfxVert v[4], const GfxTex *tex, int blend);

/* A texture that isn't upscaled, for one that's made again as it moves. Otherwise as gfx_texture. */
const GfxTex *gfx_texture_plain(uint64_t id, const void *pixels, int width_texels, int height, int bpp, const void *palette);
/* A texture with its rows rotated by top, so made again as it moves: source is how it is at rest, which a texture pack replaces. */
const GfxTex *gfx_texture_scrolled(uint64_t id, const void *pixels, const void *source, int top, int width_texels, int height, int bpp, const void *palette, const GfxEdge *edges);
/* One that's never upscaled or filtered, whatever the settings: text, whose small hand-placed pixels those would spoil. */
const GfxTex *gfx_texture_sharp(uint64_t id, const void *pixels, int width_texels, int height, int bpp, const void *palette);
/* A picture made on the player's machine, art_w x art_h colours (red in the low byte, alpha in the top), standing for a texture
 * width_texels x height, as a mod's picture does: the extra heroes' faces (game/main/extraheroes.c). */
const GfxTex *gfx_texture_art(uint64_t id, const uint32_t *art, int art_w, int art_h, int width_texels, int height);
/* As gfx_texture_art, always filtered whatever the settings: a picture of the remaster's in the HUD (a racer's icon). */
const GfxTex *gfx_texture_art_smooth(uint64_t id, const uint32_t *art, int art_w, int art_h, int width_texels, int height);
/* As gfx_texture_art, for a picture of the remaster's, lit at each pixel (gfx_relight): with what its surface is like there, sw by sh
   texels (any size: it's kept at half the picture's), red in the low byte: red and green the surface's slope across and up the
   picture (128 none), blue how glossy it is, alpha how much a metal. NULL: flat and dull. */
const GfxTex *gfx_texture_art_lit(uint64_t id, const uint32_t *art, int art_w, int art_h, int width_texels, int height, const uint32_t *surface,
                                  int sw, int sh);
/* The next triangle's corners' normals in the game's view (x right, y down, z away), each -127 to 127: one of the remaster's
   (gfx_own_light), whose light from the sun is worked out at each pixel by them. Without, by the triangle's own slope. */
void gfx_normals(const signed char n[3][3]);
/* How much the next triangle's corners sway in the wind, each 0 to 127 (a leaf's tip; 0, and a triangle not told: not at all).
   The renderer moves them, in its vertex shaders. */
void gfx_sway(const unsigned char s[3]);
/* Where the next triangle's corners were in the game's last frame (x, y and w of each), for the pictures between the two: one of
   the remaster's, which knows, so the renderer needn't look for it among the last frame's (it has ten times the game's
   triangles). NULL: it wasn't there. */
void gfx_was(const float *was);
/* The way to the remaster's sun, in the game's view: a unit */
void gfx_sun(float to[3]);
/* Whether that sun casts shadows: the renderer can draw its map (gfx.c, draw_shadows) */
int gfx_sun_casts(void);
/* A light of the remaster's in the frame being drawn (a torch's fire), on the world's faces round it: where it is on the game's
   screen (x, y and w, as a GfxVert's), how far it reaches in the view's units, and its colour (1: as bright as the picture's own).
   It flickers. GFX_MAX_LIGHTS a frame; more are left out. */
#define GFX_MAX_LIGHTS 6
void gfx_light(float x, float y, float w, float reach, float r, float g, float b);
/* The same, but steady: a lamp's or a lit window's, not a fire's */
void gfx_lamp(float x, float y, float w, float reach, float r, float g, float b);
/* Where the remaster's sun stands from now on (degrees up from the ground, and round from behind the eye) and its colour: what it
   adds to a face it's full on, over what the face has of the sky's. An arena's own: a jungle's noon, a moon over snow. */
void gfx_sun_look(float up, float round, float r, float g, float b);

/* This frame's arena, for the remaster's liquids and the light under water: from a place in the view (x right, y down, z away) to the
   arena's across, up and away, three rows of x, y, z and what's added; the sky liquids show, at the horizon and above (1 a part
   full); and how much light plays on what's under water (0: it isn't). A face is a liquid's by gfx_sway: 256 less 1 for water, 2 goo, 3
   lava, 4 a whirlpool, 5 still water, which its colour tints; and 256 less 100 to 127 floats, bobbing, more the higher. */
void gfx_liquid(const float rows[12], const float level[3], const float above[3], float play);
/* Haze over the world in the frame being drawn, with the remaster's look: none nearer than from, the whole of it at to (both how
   far from the eye, a GfxVert's w), much of the picture's colour given up to it at most (0 to 1), and its colour. A frame that
   doesn't ask has none. */
void gfx_haze(float from, float to, float much, float r, float g, float b);

/* An icon, made sharp at 4x if icons is on (GfxConfig), or else as gfx_texture. Its id has to be another than the same pixels' as gfx_texture. */
const GfxTex *gfx_texture_icon(uint64_t id, const void *pixels, int width_texels, int height, int bpp, const void *palette);
int gfx_sharp_icons(void);
/* As gfx_texture_icon with icons on, whatever the setting, and not marked an icon: the remaster's text. */
const GfxTex *gfx_texture_crisp(uint64_t id, const void *pixels, int width_texels, int height, int bpp, const void *palette);

/* As gfx_texture, for one with the tiles beside it known, in GFX_LEFT order. */
const GfxTex *gfx_texture_joined(uint64_t id, const void *pixels, int width_texels, int height, int bpp, const void *palette, const GfxEdge edges[4]);
/* Whether textures are filtered. */
int gfx_smooth(void);

/* A texture from the game's data: bpp 4 or 8 with a palette of u16 colours, or 16. Decoded on first use. id says which texture
 * this is, to find it again without looking at its pixels, until gfx_forget_textures; 0 for one that has no lasting id. */
/* Changed while running. */
void gfx_configure(const GfxConfig *config);

/* How far past each side of the game's screen the picture goes, in its units: 0 at 4:3. */
int gfx_view_extra(void);
int gfx_target_height(void); /* the picture's height in pixels */

const GfxTex *gfx_texture(uint64_t id, const void *pixels, int width_texels, int height, int bpp, const void *palette);
/* The ids are no longer good. What's decoded stays, for when the same pixels come back. */
void gfx_forget_textures(void);

/* Where a point in the window (SDL's window coordinates) is on the game's picture, in a 640 x 480 picture's units from its middle (a
   wide view's sides past +-320): what the launcher lays its menus out in. 0 if it's off the picture. */
int gfx_window_point(float wx, float wy, float *x, float *y);

/* Saves the next frame as a PNG. */
void gfx_screenshot(const char *path);

/* The launcher's VIDEO examples: the frame drawn a second time with the player's settings but one, which is as the PlayStation had
   it, while asked for. GFX_PSX_LINES: 240 lines; FPS: once a game frame (30 a second); SAMPLES: one sample a pixel; TEXELS: square
   texels; UPSCALE: textures as the game has them; ICONS: the heroes' pictures as the game has them. The picture, a GPU texture, and
   its size, for that one; or NULL till it's been drawn. And where a hero's picture was in it (the biggest all on screen), as fractions
   from its top left: 0 if none was */
enum { GFX_PSX_NONE, GFX_PSX_LINES, GFX_PSX_FPS, GFX_PSX_SAMPLES, GFX_PSX_TEXELS, GFX_PSX_UPSCALE, GFX_PSX_ICONS };
void gfx_want_psx(int like);
void *gfx_psx_picture(int like, int *w, int *h);
int gfx_psx_icon(float box[4]);
int gfx_psx_model(float box[4]); /* and where a player's hero was, the same way: the same one for as long as it's on screen */

#endif
