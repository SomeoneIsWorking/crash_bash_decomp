#ifndef BASH_PACKTEMPLATE_H
#define BASH_PACKTEMPLATE_H

/* A hero pack's template (PC only; docs/HERO_PACKS.md, Templates): the original hero whose model of each kind a pack's hero follows,
 * its moves and what it rides or holds. Crash's kinds are packfollow.c's own tables; each other hero's are maps of markers on its
 * model of that kind (main/packtemplates.c), each joint a point in its first frame, the corners near it that joint's. */

#include "common.h"

typedef struct {
    float x, y, z; /* Crash Bash's units and axes, y down, as the model first moves (its first move's first frame) */
} TmplPoint;

/* A box of the model, lo to hi; sym: its x is either side (lo.x to hi.x out from the middle, left or right). A prop's box takes the
 * strips with most of their corners in it; with faces 1, the faces all in it (a strip that runs on from a prop into its hero: Coco's
 * pogo's grips into her arms); with faces 2 it leaves out the faces all in it, whatever took them (her hands in her race cart); with 3
 * the strips mostly in it (Tiny's legs down his dino's sides, where its own faces are within theirs) */
typedef struct {
    TmplPoint lo, hi;
    s32 sym, faces;
} TmplBox;
#define TMPL_BOXES 8

/* Each pair is its left first (x below 0). A point left at 0, 0, 0 isn't there. */
typedef struct {
    s32 hero;      /* 2 Coco to 8 Rilla Roo (heropack.c's numbers) */
    s32 kind;      /* KIND_ */
    s32 bank;      /* its model of the kind (DB_Chars...) */
    float r;       /* a joint's corners are those within r of its marker */
    TmplPoint hips, chest, head, shoulder[2], elbow[2], hand[2], hip[2], knee[2], ankle[2], foot[2];
    TmplPoint grip[2], peg[2]; /* on what it rides or holds, where Crash's kind has them */
    TmplBox prop[TMPL_BOXES]; /* what it rides or holds: the strips with most of their corners in one of these */
    float scale;   /* the pack's size on it against Crash's kind's for this hero's height (PackTemplateHeight), 1 as it is */
    s32 mesh1;     /* the mesh of the model it follows, plus 1 (0: Crash's kind's: a hero's model may have fewer) */
    s32 carry;     /* the hand it carries its prop in, 1 its left, 2 its right (0: Crash's kind's: Cortex has his keg on his right) */
    const s16 *skip; /* strips left out whatever box takes them, ended by -1 (NULL: none): a hero's its prop's own are among (Kong's
                      * legs about his dino's back) */
} TemplateMap;

/* The moves on foot a template gives (the crate games' heroes', the same for all eight) */
#define PACK_FOOT_MOVES 5
extern const char *const PackFootMoves[PACK_FOOT_MOVES];
/* Each original hero's height on foot (its model of it, crate2), 1 Crash to 8 Rilla Roo */
extern const float PackTemplateHeight[9];
/* The map of a hero's model of a kind, or NULL if there's none yet (the pack follows Crash's there) */
const TemplateMap *pack_template_map(s32 hero, s32 kind);

/* An original hero's model where it rides or holds something, taken apart (packfollow.c), for the remaster's look (remaster/pose.c): which
 * corners each joint is the middle of, and which faces are what it rides or holds. By the corners' places in the mesh its moves move. */
enum { RIDE_HIPS, RIDE_CHEST, RIDE_HEAD, RIDE_SHOULDER, RIDE_ELBOW = RIDE_SHOULDER + 2, RIDE_HAND = RIDE_ELBOW + 2, RIDE_FOOT = RIDE_HAND + 2,
       RIDE_KNEE = RIDE_FOOT + 2, RIDE_HIP = RIDE_KNEE + 2, RIDE_JOINTS = RIDE_HIP + 2 };
#define RIDE_SET 128
typedef struct {
    s32 kind;                        /* KIND_ */
    s32 corners;                     /* the mesh's */
    float (*ref)[3];                 /* corners: where each is as the model first moves */
    s16 set[RIDE_JOINTS][RIDE_SET];  /* each joint's (a pair's left first); a foot's is its ankle's where the hero sits astride */
    s32 nset[RIDE_JOINTS];           /* 0: the model hasn't it (its legs, in a cart or a tank) */
    s16 (*prop)[3];                  /* the faces of what it rides or holds, */
    s32 nprop;                       /* 0: it's no part of the model */
    s32 hidden;                      /* the hero's lower half isn't there: it's in a hatch or a cockpit */
} RideParts;
/* That of a hero's (1 Crash to 8 Rilla Roo) model in that bank: 0 if it's none of those, or can't be read. To free */
s32 pack_ride_parts(s32 hero, s32 bank, RideParts *out);
void pack_ride_free(RideParts *r);

#endif
