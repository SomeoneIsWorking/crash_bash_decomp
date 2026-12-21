/* The remaster layer's reader of Crash Team Racing Nitro-Fueled's own files (nitro.c; docs/REMASTER.md): a hero's driver model and its
 * pictures, read from the player's copy of that game's archives in remaster/nitro/, as the port ships no art of its own. */
#ifndef REMASTER_NITRO_H
#define REMASTER_NITRO_H

#include "model.h"

/* The folder the player puts the game's archives in (remaster/nitro/ in the user's folder), made with a note in it if it isn't there:
   the path, with a slash at the end */
const char *nitro_folder(void);
/* Hero n's model (1 to 8, as remaster_hero_mesh) from the archives in dir, into m (empty): 1 if there was one */
int nitro_read_hero(RemasterMesh *m, int hero, const char *dir);
/* Any model of that game, the file at that path (its end, no letter case) in the archive of that name: its pictures from the same
   archive. 1 if there was one */
int nitro_read_model(RemasterMesh *m, const char *archive, const char *file, const char *dir);

#endif
