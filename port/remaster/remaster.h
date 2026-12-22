/* The remaster layer (remaster.c; docs/REMASTER.md), a proof of concept of what Diablo II: Resurrected does: the game runs as it
 * always does and a second look is drawn from what it shows, swapped with F3 at any moment. Only drawing: nothing here is read by
 * the game, so it plays the same either way.
 *
 * It's all in port/remaster/, and built only with BASH_REMASTER on (CMake's option of that name): without it these hooks are empty, the
 * game's drawing is as it was, and nothing of it is in the program. */
#ifndef BASH_REMASTER_H
#define BASH_REMASTER_H

#include <stdint.h>
#include "../platform/maths.h"

struct subengine;
struct DrawFace;

/* A hero or a swapped prop as the game drew it this frame: the scene snapshot a remaster renderer works from */
typedef struct RemasterObject {
    const struct subengine *sub; /* the game's object, only to tell one from another */
    int32_t player;              /* 0 to 3, or -1 for a hero that's no player's (the adventure hub's) */
    int32_t hero;                /* the game's hero_name, 1 to 8, or 0 for a prop */
    int32_t prop;                /* a prop's index (remaster/props.txt), or -1 for a hero */
    int32_t entity;              /* which of its model's entities the game drew */
    MATRIX view;                 /* its model's points into the view, as the game projects them */
    int16_t min[3], max[3];      /* its model's extent this frame, in its own axes (y down) */
    int32_t layer, otz_add, ot_len; /* where its view puts it in the frame's order */
    int32_t fade;                /* how far the game has faded it to black: 0 not at all, 0x1000 wholly */
    int32_t verts;               /* the game's points drawn: 0 for one that drew none */
    int32_t effect;              /* one of the game's own effects (remaster.c, Effects): which kind, or 0 */
    uint32_t effect_colour;      /* and its first face's colour this frame (0xBBGGRR, 128 a part its picture's own), and */
    uint32_t effect_hue;         /* its picture's colour taken all together (0: none) */
    int filler; /* a copy the port draws to fill a wide screen's sides (remaster_filler), not the game's own drawing */
    const void *ride;            /* a hero that rides or holds something: its model taken apart (packtemplate.h, RideParts), or NULL */
    uint32_t paint;              /* a model of one quad: its picture's colour taken all together this frame, 0xBBGGRR (0: none) */
} RemasterObject;

#ifdef BASH_REMASTER
/* draw.c's draw_owner: what's drawn next is this object's (NULL: nothing's). It finishes the last one, drawing it anew if it's
   taken over. */
void remaster_owner(const struct subengine *sub);
/* prims.c's draw_verts: notes a model's points for the snapshot (and its faces, one a triangle, for the snoop's dump), and says
   whether the remaster draws it instead (1: the game's triangles are left out) */
int remaster_take_verts(const struct DrawFace *faces, const SVECTOR *v, const uint8_t *runs);
/* A model of one quad's face as the game is to draw it this frame (draw_model_quad): a prop with "paint=" takes its colour, as a
   square of Pogo Painter's floor does its player's */
void remaster_take_face(const struct DrawFace *face);
/* What a view's picture starts as, 0xBBGGRR, where an arena's own light is on (its look's): the game's own colour there, and the
   black it puts past a 4:3 view's sides on a wide screen, would show as a band beside the arena's pieces. Returns whether it is. */
int remaster_back_colour(uint32_t *colour);
/* What's drawn from here (on: 1) to there (0) is the port's own copies of the game's scenery for a wide screen's sides
   (wide_scenery_draw). An arena's placed pieces aren't drawn again on a copy: they reach the sides themselves, and N. Ballism's
   room, copied round its ring, was three times its 160,000 triangles. */
void remaster_filler(int on);
/* Whether an arena's placed pieces are what's on the screen (this frame's or the last's): they reach a wide screen's sides
   themselves, so none of the port's own filling there is drawn. It copied the old scenery beside the new, and where the new covered
   it, its shadows still fell on the arena's floor */
int remaster_fills_sides(void);
/* The game is loading a model bank (dbase_asload_with_anims): an arena's pieces are read from then, to be there when it's drawn */
void remaster_bank_loading(int bank);
/* The level's loaded, and is to be drawn from now (LevelLoadStep): waits here, ten seconds at most, for its arena's pieces if they
   aren't read yet, under the last picture of the loading screen, so the arena isn't seen to change. Time is all it takes: the
   game's steps are the same */
void remaster_level_loaded(void);
/* draw.c's draw_end_frame: the frame is done */
void remaster_frame_end(void);
/* This frame's snapshot so far */
const RemasterObject *remaster_objects(int *count);
/* draw.c's tex_of: a hero's face on the panel (hero from 1; the game's is tw x th texels) as the other game draws that racer,
   w x h colours with red in the low byte and alpha in the top, while the remaster's look is on. NULL: the game's own (the
   look's off, or no picture of that hero) */
const uint32_t *remaster_face(int hero, int tw, int th, int *w, int *h);
/* The figure (model.h) whose face an icon of a model bank is, a boss's on the panel: 0 for one it has none for */
int remaster_boss_face(int bank, int index);
/* Whether the remaster's look is on in the game being drawn: draw.c's text is then made crisp, as the icons setting makes
   icons (gfx_texture_crisp) */
int remaster_look(void);
#else
static inline int remaster_look(void) {
    return 0;
}
static inline int remaster_boss_face(int bank, int index) {
    (void)bank;
    (void)index;
    return 0;
}
static inline const uint32_t *remaster_face(int hero, int tw, int th, int *w, int *h) {
    (void)hero;
    (void)tw;
    (void)th;
    (void)w;
    (void)h;
    return NULL;
}
static inline void remaster_owner(const struct subengine *sub) {
    (void)sub;
}
static inline void remaster_take_face(const struct DrawFace *face) {
    (void)face;
}
static inline int remaster_back_colour(uint32_t *colour) {
    (void)colour;
    return 0;
}
static inline int remaster_fills_sides(void) {
    return 0;
}
static inline void remaster_filler(int on) {
    (void)on;
}
static inline void remaster_bank_loading(int bank) {
    (void)bank;
}
static inline void remaster_level_loaded(void) {
}
static inline int remaster_take_verts(const struct DrawFace *faces, const SVECTOR *v, const uint8_t *runs) {
    (void)faces;
    (void)v;
    (void)runs;
    return 0;
}
static inline void remaster_frame_end(void) {
}
#endif

/* draw.c: the colour of a face's picture taken all together, 0xBBGGRR (0: none), for the dump */
uint32_t draw_face_average(const struct DrawFace *f);
/* How many texels wide and high its picture is (draw.c): 0 if it has none */
int draw_face_size(const struct DrawFace *f, int *h);
/* draw.c: one of the remaster's triangles, named object and face for the steps between frames, with real depth among the others.
   Not drawn if it's off the picture, or (solid: a face of a closed shape, not a leaf's card) turned away from the eye. */
void draw_remaster_tri(int32_t layer, const ViewPoint q[3], const uint32_t rgba[3], const signed char normals[3][3], const void *tex,
                       const float uv[6], uint64_t object, int32_t face, int32_t solid, int32_t shadow_only, const float *was);
/* draw.c: a triangle of the remaster's fire, its picture added to what's behind it and hidden by what's nearer in the world (gfx.h,
   GFX_GLOW). Between draw_depth(1) and (0), as the model it burns on */
void draw_remaster_glow(int32_t layer, const ViewPoint q[3], uint32_t rgba, const void *tex, const float uv[6], uint64_t object,
                        int32_t face, const float *was);

#endif
