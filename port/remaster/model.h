/* The remaster layer's models (model.c; docs/REMASTER.md): a hero's new model, read from a glTF the player puts in a remaster/ folder,
 * or from their own copy of Crash Team Racing Nitro-Fueled (nitro.c), or a stand-in made here when there's neither. Plain C for
 * remaster.c to draw, in glTF's axes and units. */
#ifndef REMASTER_MODEL_H
#define REMASTER_MODEL_H

#include <stdint.h>
#include <SDL3/SDL_stdinc.h>

/* the most a model may have: more is left out, as the frame's triangles are shared with the rest of the game (gfx.c, MAX_TRIS) */
#define REMASTER_MAX_TRIS 20000

typedef struct {
    int first, count; /* its triangles */
    int image;        /* its picture in images, or -1 for none */
} RemasterPart;

typedef struct {
    int w, h;
    uint32_t *rgba; /* w * h, red in the low byte, alpha in the top */
    int cutout;     /* it has see-through texels: a decal, drawn over the parts under it */
} RemasterImage;

typedef struct {
    int nvert, ntri;
    float *pos;     /* nvert * 3, y up, facing +z, as glTF has them */
    float *normal;  /* nvert * 3 */
    float *uv;      /* nvert * 2: 0 to 1 across a picture, and past it to repeat it */
    uint32_t *rgba; /* nvert: the vertex's colour, times its part's base colour */
    uint32_t *tri;  /* ntri * 3 */
    RemasterPart *parts;
    int nparts;
    RemasterImage *images;
    int nimages;
    float min[3], max[3];
    int standin;    /* made here, not read from a file */
    int max_side;   /* its pictures made no bigger than this on a side (0: 512): a prop's small on screen, and the atlas has no
                       smaller copies, so a big picture there sparkles into a smear */
} RemasterMesh;

/* Hero n's model (1 to 8, the game's hero_name: crash, coco, cortex, brio, tiny, kong, dingodile, kanga), read once: remaster/NAME.glb
   beside the program or in the user's folder, or else that hero from the Nitro-Fueled archives in remaster/nitro/. With neither, a
   stand-in of the hero's colours if CRASHBASH_REMASTER_STANDINS is set. NULL for none, and until all are read (remaster_models_ready). */
const RemasterMesh *remaster_hero_mesh(int hero);
/* A line for the log from the thread that reads the models: kept, and logged from the game's own thread once they're all read, so it
   can't land in the middle of a line the game's writing (a test's fingerprints) */
void remaster_note(const char *format, ...) SDL_PRINTF_VARARG_FUNC(1);
/* Whether the heroes' models are all read: the first call starts reading them, on a thread of their own */
int remaster_models_ready(void);
/* Where it came from, for the log: "file", "Nitro-Fueled", "stand-in" or "none" */
const char *remaster_hero_source(int hero);
/* A prop's new model (model.c, remaster/props.txt): for that model of the bank and entity, and its index; NULL for none, and until
   all are read */
const RemasterMesh *remaster_prop_mesh(int bank, int entity, int *index);
/* And by its index */
const RemasterMesh *remaster_prop_index(int index);

/* Making one (model.c, for nitro.c): room for nvert points and ntri triangles in all, 0 if there's no memory */
int remaster_mesh_reserve(RemasterMesh *m, int nvert, int ntri);
/* A part, its triangles from first, with picture image (-1: none) */
int remaster_mesh_add_part(RemasterMesh *m, int first, int count, int image);
/* A picture, w by h RGBA, made small enough to share the atlas: its index, or -1 */
int remaster_mesh_add_image(RemasterMesh *m, const uint32_t *rgba, int w, int h);
/* Normals from the faces, for the points from from_vert on */
void remaster_mesh_face_normals(RemasterMesh *m, int from_vert);
/* Done: its extent worked out; 0 if it has nothing to draw */
int remaster_mesh_finish(RemasterMesh *m);
/* Everything it holds freed, and emptied */
void remaster_mesh_free(RemasterMesh *m);

#endif
