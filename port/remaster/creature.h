/* Nitro-Fueled's creatures in an arena, moving as they do there (creature.c; docs/REMASTER.md, Life) */
#ifndef REMASTER_CREATURE_H
#define REMASTER_CREATURE_H

#include "model.h"

/* Where a creature is on its way at a moment: from its box's middle, across, up and away in the game's units, which way it goes (across
   and away; its own way if it stays), how steeply up (1: as far up as along), and whether it's to be seen */
typedef struct {
    float at[3], way[2], climb;
    int turns, seen;
} CreaturePlace;

void creature_place(CreaturePlace *p, const RemasterFit *fit, float seconds, int seed);
/* The creature as it is at that moment, its model posed by its moves: one kept for each line (slot), or NULL if there's none.
   act: which of its moves it does, over and over, or -1: one after another in no order */
const RemasterMesh *creature_pose(int slot, const RemasterMesh *m, const RemasterFit *fit, float seconds, int act);

#endif
