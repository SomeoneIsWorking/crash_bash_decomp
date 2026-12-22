/* Nitro-Fueled's animations (havok.c): a creature's moves, read from its .hka file (docs/REMASTER.md, Life) */
#ifndef REMASTER_HAVOK_H
#define REMASTER_HAVOK_H

#include <stddef.h>
#include <stdint.h>

/* One move of a creature's, every frame of it worked out: a track is one bone's place and turn from its parent's, in that game's own axes
   (x ahead, y left, z up) and units. Some files name each track's bone, others only have them in order (creature.c, bones_of) */
typedef struct RemasterMove {
    int tracks, frames;
    float seconds;
    char (*name)[32];   /* tracks: the bone's, or "" */
    float *pose;        /* frames * tracks * 7: its place, then its turn (x, y, z, w) */
} RemasterMove;

/* The move of that name from a file's bytes: 0 if there's none, or the file isn't as expected. With no name, their names are logged */
int havok_read(RemasterMove *m, const uint8_t *file, size_t size, const char *name);
void havok_free(RemasterMove *m);

#endif
