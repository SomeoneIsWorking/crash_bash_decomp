/* The game's own shape with one of Nitro-Fueled's surfaces on it (skin.c; docs/REMASTER.md, The bosses) */
#ifndef REMASTER_SKIN_H
#define REMASTER_SKIN_H

#include "model.h"

/* which of its faces: any, those that face up, or the others; and by the game's colours, the browns, reds and golds or the rest */
enum { REMASTER_SKIN_ALL, REMASTER_SKIN_UP, REMASTER_SKIN_SIDES, REMASTER_SKIN_WARM, REMASTER_SKIN_COOL };

typedef struct {
    float at[3][3];          /* its corners in glTF's axes (y up), in the game's units, turning so that it's seen from its front */
    float uv[3][2];          /* their places in the game's own picture on it, 0 to 1 across it ("own=") */
    uint8_t colour[3][3];    /* the game's colour at each, 128 a part its picture's own */
    uint8_t mean[3];         /* the game's picture's colour taken all together ("like="), 128 each for a plain face */
} SkinFace;

/* The model of those of n faces that the line wants (model.h: skin, faces, keep, like, ring, edge, box), with the picture (a sheet's)
   on them. m: the last one made here, or empty; its pictures aren't its own. 0 if there's nothing to draw */
int remaster_skin_make(RemasterMesh *m, const SkinFace *faces, int n, const RemasterMesh *picture, const RemasterFit *fit);

#endif
