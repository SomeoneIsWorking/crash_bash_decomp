/* The remaster layer's heroes moved as the game's move (pose.c; docs/REMASTER.md, The heroes move). */
#ifndef REMASTER_POSE_H
#define REMASTER_POSE_H

#include "common.h"
#include "model.h"
#include "bash/packtemplate.h"

/* the figures drawn at once that can each be posed: a player's hero (0 to 3), one that's no player's, and each boss */
#define REMASTER_POSE_SLOTS (5 + REMASTER_FIGURES - 8)

typedef struct {
    const float *pos, *normal; /* the model's points and normals as it's posed, in its own axes: nvert * 3 each */
    float k;                   /* how it's fitted to the game's model then: the game's units to one of its own, */
    float mx, mz;              /* the place in it that's over the game's model's middle (its x and z are 0 there), */
    float my, foot;            /* and its floor, with the game's (its y, down) */
} RemasterPosed;

/* A hero's new model (one with a skeleton) posed as the game's hero is this frame: v, the n points of the game's model as it drew
   them (bank: which of the bank's models it is). 0 if it can't be: no skeleton, a model that isn't the hero on foot (only those
   have a map of where their joints are: bash/packtemplate.h), or bones the pose needs that the skeleton hasn't. slot: which hero
   on screen, 0 to REMASTER_POSE_SLOTS - 1, each with its own room. A boss's joints are lists of points instead (pose.c, Bosses). */
int remaster_pose(int slot, int hero, int bank, const RemasterMesh *m, const SVECTOR *v, int n, RemasterPosed *out);
/* Which way that slot's model is turned in the view, in radians, before it's posed: its eyes go ahead of a turn */
void remaster_pose_facing(int slot, float facing);

/* A hero's model of that bank where it rides or holds something, taken apart (packtemplate.h), if its new model can be posed as it: NULL
   if not (it's on foot, or can't be read), and the model stays the game's. Worked out the first time it's asked for */
const RideParts *remaster_ride(int hero, int bank);

#endif
