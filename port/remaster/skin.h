/* The game's own shape with one of Nitro-Fueled's surfaces on it (skin.c; docs/REMASTER.md, The bosses) */
#ifndef REMASTER_SKIN_H
#define REMASTER_SKIN_H

#include "model.h"

/* which of its faces: any, those that face up, or the others; and by the game's colours, the browns, reds and golds or the rest */
enum { REMASTER_SKIN_ALL, REMASTER_SKIN_UP, REMASTER_SKIN_SIDES, REMASTER_SKIN_WARM, REMASTER_SKIN_COOL };

typedef struct {
    float at[3][3];          /* its corners in glTF's axes (y up), in the game's units, turning so that it's seen from its front */
    uint8_t colour[3][3];    /* the game's colour at each, 128 a part its picture's own */
} SkinFace;

/* The model of those of n faces, with the picture (a sheet's), size units to a copy, and keep of the game's own colours (0 none, 1 all).
   Only those wholly in the box (a line's box=). m: the last one made here, or empty; its pictures aren't its own. 0 if there's
   nothing to draw */
int remaster_skin_make(RemasterMesh *m, const SkinFace *faces, int n, const RemasterMesh *picture, float size, float keep, int which,
                       const float box[6]);

#endif
