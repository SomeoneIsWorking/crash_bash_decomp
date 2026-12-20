/* The remaster layer's models (remastermodel.c; docs/REMASTER.md): a hero's new model, read from a glTF the player puts in a
 * remaster/ folder, or a stand-in made here when there's none. Plain C for game/main/remaster.c to draw, in glTF's axes and units. */
#ifndef REMASTERMODEL_H
#define REMASTERMODEL_H

#include <stdint.h>

/* the most a model may have: more is left out, as the frame's triangles are shared with the rest of the game (gfx.c, MAX_TRIS) */
#define REMASTER_MAX_TRIS 20000

typedef struct {
    int first, count; /* its triangles */
    int image;        /* its picture in images, or -1 for none */
} RemasterPart;

typedef struct {
    int w, h;
    uint32_t *rgba; /* w * h, red in the low byte, alpha in the top */
} RemasterImage;

typedef struct {
    int nvert, ntri;
    float *pos;     /* nvert * 3, y up, facing +z, as glTF has them */
    float *normal;  /* nvert * 3 */
    float *uv;      /* nvert * 2, 0 to 1 */
    uint32_t *rgba; /* nvert: the vertex's colour, times its part's base colour */
    uint32_t *tri;  /* ntri * 3 */
    RemasterPart *parts;
    int nparts;
    RemasterImage *images;
    int nimages;
    float min[3], max[3];
    int standin;    /* made here, not read from a file */
} RemasterMesh;

/* Hero n's model (1 to 8, the game's hero_name: crash, coco, cortex, brio, tiny, kong, dingodile, kanga), read once: remaster/NAME.glb
   beside the program or in the user's folder. With none there, a stand-in of the hero's colours. NULL only if memory ran out. */
const RemasterMesh *remaster_hero_mesh(int hero);
/* What was read, for the log: "file", "stand-in" or "none" */
const char *remaster_hero_source(int hero);

#endif
