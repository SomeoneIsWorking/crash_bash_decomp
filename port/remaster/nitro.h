/* The remaster layer's reader of Crash Team Racing Nitro-Fueled's own files (nitro.c; docs/REMASTER.md): a hero's driver model and its
 * pictures, read from the player's copy of that game's archives in remaster/nitro/, as the port ships no art of its own. */
#ifndef REMASTER_NITRO_H
#define REMASTER_NITRO_H

#include "havok.h"
#include "model.h"

/* The folder the player puts the game's archives in (remaster/nitro/ in the user's folder), made with a note in it if it isn't there:
   the path, with a slash at the end */
const char *nitro_folder(void);
/* Hero n's model (from 1, as remaster_hero_mesh) from the archives in dir, into m (empty): 1 if there was one */
int nitro_read_hero(RemasterMesh *m, int hero, const char *dir);
/* Any model of that game, the file at that path (its end, no letter case) in the archive of that name: its pictures from the same
   archive. 1 if there was one */
int nitro_read_model(RemasterMesh *m, const char *archive, const char *file, const char *dir);
/* The same, with its skeleton if bones (a creature that moves, not a driver: a boss) */
int nitro_read_figure(RemasterMesh *m, const char *archive, const char *file, const char *dir, int bones);
/* A creature's move of that name, from its animations' file in that archive (model.c, "act="): 1 if there was one */
int nitro_read_move(RemasterMove *m, const char *archive, const char *file, const char *move, const char *dir);
/* One picture of that game by itself (an effect's, which no model has): the file of that name in the archive of that name, as w by h
   colours, red in the low byte and alpha in the top, to be freed; NULL if there's none */
uint32_t *nitro_read_image(const char *archive, const char *file, const char *dir, int *w, int *h);
/* The same, or with normal a normal map read as one: red and green its x and y, 128 for none */
uint32_t *nitro_read_picture(const char *archive, const char *file, const char *dir, int *w, int *h, int normal);
/* Lets go of the archives kept open between reads (each read opens those it needs): once the models wanted now are all read */
void nitro_close(void);

#endif
