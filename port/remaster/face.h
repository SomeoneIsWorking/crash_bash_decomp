/* A new hero's eyes (face.c): opened, blinking and looking about, by its own model's bones */
#ifndef BASH_REMASTER_FACE_H
#define BASH_REMASTER_FACE_H

#include "model.h"

/* How an eye is: its lids' turns up from where they rest, in degrees (below 0: towards shut), how far it's shut (1: wholly), and where
   it looks (to its model's left and up, in degrees) */
typedef struct {
    float upper, lower, shut, left, up, in, brow; /* (in: each eye that much nearer the nose; brow: its brow lifted, of the ball's size) */
} RemasterEyes;

/* What bone b of that model does for its eyes, as it rests: a turn about the point at, then moved by go. 0 if it's none of theirs */
int remaster_eye_bone(const RemasterMesh *m, int b, const RemasterEyes *e, float turn[3][3], float at[3], float go[3]);
/* How a hero's eyes are open at their ease (hero 1 to 8), and what they do at that time: a blink now and then, a look about. who: each player's
   are his own. to_left and to_up: which way it's turning, from -1 to 1 */
void remaster_eyes_at(int hero, int who, float seconds, float to_left, float to_up, RemasterEyes *e);

#endif
