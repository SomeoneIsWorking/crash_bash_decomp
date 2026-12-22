/* Nitro-Fueled's creatures in an arena: gulls, crabs, penguins, a crowd ("act=", model.h). Each is that game's model with its skeleton,
 * moved by that game's own animations (havok.c), its moves played one after another in no order, and it can go somewhere as it does ("go=":
 * a gull round the sky, a fish out of the water). They're only drawn: nothing of the game's knows of them. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL_stdinc.h>
#include "creature.h"
#include "havok.h"

#define CM (100 / 2.54f) /* one of the animations' units, in the models' centimetres (nitro.c, bone_back) */
#define BLEND 0.25f /* how long one move takes to become the next, in seconds */

typedef struct {
    float m[3][3], t[3];
} Bone;

typedef struct {
    RemasterMesh mesh;      /* its points are its own, the rest its model's */
    const RemasterMesh *of;
    int act, was, plays;    /* the move it's doing, the one before (-1: none) and how many it has done */
    float began, was_at;    /* when it began this one, and how far through the one before it was */
    float last;
} State;
static State *States;
static int NumStates;

static float chance(int a, int b) {
    uint32_t h = (uint32_t)a * 0x9E3779B1u ^ (uint32_t)b * 0x85EBCA77u;

    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 13;
    return (float)(h & 0xFFFF) / 65536.0f;
}

static void turn_matrix(const float q[4], float m[3][3]) {
    float x = q[0], y = q[1], z = q[2], w = q[3];

    m[0][0] = 1 - 2 * (y * y + z * z), m[0][1] = 2 * (x * y - z * w), m[0][2] = 2 * (x * z + y * w);
    m[1][0] = 2 * (x * y + z * w), m[1][1] = 1 - 2 * (x * x + z * z), m[1][2] = 2 * (y * z - x * w);
    m[2][0] = 2 * (x * z - y * w), m[2][1] = 2 * (y * z + x * w), m[2][2] = 1 - 2 * (x * x + y * y);
}

static void joined(const Bone *a, const Bone *b, Bone *o) {
    int i, j;

    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            o->m[i][j] = a->m[i][0] * b->m[0][j] + a->m[i][1] * b->m[1][j] + a->m[i][2] * b->m[2][j];
        }
        o->t[i] = a->m[i][0] * b->t[0] + a->m[i][1] * b->t[1] + a->m[i][2] * b->t[2] + a->t[i];
    }
}

/* Which bone of a model's each of a move's tracks is for. With as many of one as the other, they're the skeleton walked from its root,
   each bone's own before the next beside it, and those beside each other in their names' order (that's how that game's files have them:
   every creature's whose file names all its tracks' does); or else by those names. */
static int walk(const RemasterMesh *m, int parent, short *out, int n) {
    int i, last = -1;

    for (;;) {
        int next = -1;

        for (i = 0; i < m->nbones; i++) {
            if (m->bone_parent[i] == parent && (last < 0 || SDL_strcasecmp(m->bone_name[i], m->bone_name[last]) > 0) &&
                (next < 0 || SDL_strcasecmp(m->bone_name[i], m->bone_name[next]) < 0)) {
                next = i;
            }
        }
        if (next < 0 || n >= m->nbones) {
            return n;
        }
        out[n++] = (short)next;
        n = walk(m, next, out, n);
        last = next;
    }
}

static void bones_of(const RemasterMesh *m, const RemasterMove *mv, short *out) {
    int t, i;

    if (mv->tracks == m->nbones && walk(m, -1, out, 0) == m->nbones) {
        return;
    }
    for (t = 0; t < mv->tracks; t++) {
        out[t] = -1;
        for (i = 0; i < m->nbones && mv->name[t][0]; i++) {
            if (strncmp(mv->name[t], m->bone_name[i], 31) == 0) {
                out[t] = (short)i;
            }
        }
    }
}

/* A turn and a place undone */
static void undone(const Bone *a, Bone *o) {
    int i, j;

    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            o->m[i][j] = a->m[j][i];
        }
    }
    for (i = 0; i < 3; i++) {
        o->t[i] = -(o->m[i][0] * a->t[0] + o->m[i][1] * a->t[1] + o->m[i][2] * a->t[2]);
    }
}

/* A move's pose so many seconds in, between its frames */
static void pose_at(const RemasterMove *mv, float s, float *out) {
    float f = s / mv->seconds * (float)(mv->frames - 1), part;
    int a = (int)f, i, k, n = mv->tracks;
    const float *p, *q;

    a = a < 0 ? 0 : a > mv->frames - 1 ? mv->frames - 1 : a;
    part = f - (float)a;
    p = &mv->pose[(size_t)a * (size_t)n * 7];
    q = a + 1 < mv->frames ? p + n * 7 : p;
    for (i = 0; i < n; i++, p += 7, q += 7, out += 7) {
        float same = p[3] * q[3] + p[4] * q[4] + p[5] * q[5] + p[6] * q[6] < 0 ? -part : part;

        for (k = 0; k < 7; k++) {
            out[k] = p[k] * (1 - part) + q[k] * (k < 3 ? part : same);
        }
    }
}

static void blended(float *to, const float *from, float part, int n) {
    int i, k;

    for (i = 0; i < n; i++, to += 7, from += 7) {
        float same = to[3] * from[3] + to[4] * from[4] + to[5] * from[5] + to[6] * from[6] < 0 ? -1.0f : 1.0f, l;

        for (k = 0; k < 7; k++) {
            to[k] = to[k] * part + from[k] * (1 - part) * (k < 3 ? 1 : same);
        }
        l = sqrtf(to[3] * to[3] + to[4] * to[4] + to[5] * to[5] + to[6] * to[6]);
        for (k = 3; k < 7 && l > 0; k++) {
            to[k] /= l;
        }
    }
}

const RemasterMesh *creature_pose(int slot, const RemasterMesh *m, const RemasterFit *fit, float seconds, int act) {
    const RemasterMove *mv;
    State *s;
    float *pose, *before;
    short *bone_of, *track_of;
    Bone *now, *rest;
    Bone *move;
    float in;
    int i, k, j;

    if (m == NULL || m->nbones == 0 || m->skin_bone == NULL || m->bone_back == NULL || fit->acts == 0) {
        return NULL;
    }
    if (slot >= NumStates) {
        State *more = realloc(States, sizeof(*more) * (size_t)(slot + 64));

        if (more == NULL) {
            return NULL;
        }
        States = more;
        memset(&States[NumStates], 0, sizeof(*more) * (size_t)(slot + 64 - NumStates));
        NumStates = slot + 64;
    }
    s = &States[slot];
    seconds *= fit->pace;
    if (s->of != m) {
        free(s->mesh.pos);
        free(s->mesh.normal);
        s->mesh = *m;
        s->mesh.pos = malloc(sizeof(float) * 3 * (size_t)m->nvert);
        s->mesh.normal = malloc(sizeof(float) * 3 * (size_t)m->nvert);
        s->mesh.nbones = 0;
        s->of = m;
        s->plays = 0;
        s->was = -1;
        s->act = (int)(chance(slot, 0) * (float)fit->acts);
        s->began = seconds - chance(slot, 77) * fit->act[s->act]->seconds; /* (no two of a crowd in step) */
        if (s->mesh.pos == NULL || s->mesh.normal == NULL) {
            s->of = NULL;
            return NULL;
        }
    }
    if (act >= 0) {
        act = act < fit->acts ? act : fit->acts - 1;
        if (act != s->act) {
            s->was = s->act;
            s->was_at = fmodf(seconds - s->began, fit->act[s->act]->seconds);
            s->act = act;
            s->began = seconds;
        }
    }
    mv = fit->act[s->act];
    if (seconds < s->began || seconds - s->began > mv->seconds * 3) {
        s->began = seconds; /* (it wasn't drawn for a while) */
        s->was = -1;
    }
    while (seconds - s->began >= mv->seconds) {
        s->was = s->act;
        s->was_at = mv->seconds;
        s->began += mv->seconds;
        s->act = act >= 0 ? act : (int)(chance(slot, ++s->plays) * (float)fit->acts);
        mv = fit->act[s->act];
    }
    in = seconds - s->began;
    pose = malloc(sizeof(float) * 14 * (size_t)mv->tracks + sizeof(Bone) * 3 * (size_t)m->nbones + sizeof(short) * (size_t)(mv->tracks + m->nbones * 2));
    if (pose == NULL) {
        return NULL;
    }
    before = pose + 7 * mv->tracks;
    now = (Bone *)(before + 7 * mv->tracks);
    rest = now + m->nbones;
    move = rest + m->nbones;
    bone_of = (short *)(move + m->nbones);
    track_of = bone_of + (mv->tracks > m->nbones ? mv->tracks : m->nbones);
    pose_at(mv, in, pose);
    if (s->was >= 0 && s->was != s->act && in < BLEND && fit->act[s->was]->tracks == mv->tracks) {
        pose_at(fit->act[s->was], s->was_at, before);
        blended(pose, before, in / BLEND, mv->tracks);
    }
    bones_of(m, mv, bone_of);
    for (i = 0; i < m->nbones; i++) {
        track_of[i] = -1;
    }
    for (i = 0; i < mv->tracks; i++) {
        if (bone_of[i] >= 0) {
            track_of[bone_of[i]] = (short)i;
        }
    }
    /* each of the model's bones': where it is, from its parent's by its track or as it rests; then from how it rests to that, in the model's
       axes (x that game's y, y its z, z its x) and units */
    for (i = 0; i < m->nbones; i++) {
        static const int Axis[3] = { 1, 2, 0 };
        const float *b = &m->bone_back[i * 12];
        int parent = m->bone_parent[i];
        Bone back, own, both;

        memcpy(back.m, b, sizeof(back.m));
        memcpy(back.t, b + 9, sizeof(back.t));
        undone(&back, &rest[i]);
        if (track_of[i] >= 0) {
            const float *q = &pose[track_of[i] * 7];

            turn_matrix(q + 3, own.m);
            for (k = 0; k < 3; k++) {
                own.t[k] = q[k] * CM;
            }
        } else if (parent >= 0) {
            undone(&rest[parent], &both);
            joined(&both, &rest[i], &own);
        } else {
            own = rest[i];
        }
        if (parent >= 0) {
            joined(&now[parent], &own, &now[i]);
        } else {
            now[i] = own;
        }
        joined(&now[i], &back, &both);
        for (k = 0; k < 3; k++) {
            int c;

            for (c = 0; c < 3; c++) {
                move[i].m[k][c] = both.m[Axis[k]][Axis[c]];
            }
            move[i].t[k] = both.t[Axis[k]] * 0.01f;
        }
    }
    for (i = 0; i < m->nvert; i++) {
        const unsigned char *bone = &m->skin_bone[i * 4], *share = &m->skin_share[i * 4];
        const float *q = &m->pos[i * 3], *nq = &m->normal[i * 3];
        float *o = &s->mesh.pos[i * 3], *no = &s->mesh.normal[i * 3];

        o[0] = o[1] = o[2] = no[0] = no[1] = no[2] = 0;
        for (k = 0; k < 4 && (share[k] != 0 || k == 0); k++) {
            const Bone *b = &move[bone[k] < m->nbones ? bone[k] : 0];
            float w = share[0] == 0 ? 1 : (float)share[k] / 255;

            for (j = 0; j < 3; j++) {
                o[j] += w * (b->m[j][0] * q[0] + b->m[j][1] * q[1] + b->m[j][2] * q[2] + b->t[j]);
                no[j] += w * (b->m[j][0] * nq[0] + b->m[j][1] * nq[1] + b->m[j][2] * nq[2]);
            }
        }
    }
    free(pose);
    s->mesh.changes++;
    return &s->mesh;
}

void creature_place(CreaturePlace *p, const RemasterFit *fit, float seconds, int seed) {
    const float *g = fit->go;
    float t, a;

    memset(p, 0, sizeof(*p));
    p->seen = 1;
    if (fit->goes == 0 || g[3] == 0) {
        return;
    }
    p->turns = 1;
    t = seconds / fabsf(g[3]) + g[4] + (g[4] == 0 ? chance(seed, 5) * 7 : 0);
    switch (fit->goes) {
    case REMASTER_GO_ROUND: {
        /* round its box's middle, g0 across and g1 away, once in g3 seconds (less than 0: the other way), rising and falling by g2 */
        float side = g[3] < 0 ? -1.0f : 1.0f;

        a = (t - floorf(t)) * 6.2831853f * side;
        p->at[0] = cosf(a) * g[0];
        p->at[2] = sinf(a) * g[1];
        p->at[1] = sinf(a * 2 + 1.3f) * g[2];
        p->way[0] = -sinf(a) * g[0] * side;
        p->way[1] = cosf(a) * g[1] * side;
        break;
    }
    case REMASTER_GO_THERE:
        /* there and back along g0, g1, in g3 seconds, turning about at each end */
        a = (t - floorf(t)) * 2;
        a = a < 1 ? a : 2 - a;
        p->at[0] = g[0] * (a - 0.5f);
        p->at[2] = g[1] * (a - 0.5f);
        a = (t - floorf(t)) * 2;
        {
            /* (its last and first tenth it turns in) */
            float from = a < 1 ? 1.0f : -1.0f, at = a < 1 ? a : a - 1, spin = at < 0.08f ? (1 - at / 0.08f) * 3.14159265f : 0;

            p->way[0] = from * (g[0] * cosf(spin) - g[1] * sinf(spin));
            p->way[1] = from * (g[0] * sinf(spin) + g[1] * cosf(spin));
        }
        break;
    case REMASTER_GO_PAST:
        /* past, from one end of g0, g1 to the other, then again from the first */
        a = t - floorf(t);
        p->at[0] = g[0] * (a - 0.5f);
        p->at[2] = g[1] * (a - 0.5f);
        p->at[1] = sinf(a * 9.4f) * g[2];
        p->way[0] = g[0];
        p->way[1] = g[1];
        break;
    case REMASTER_GO_LEAP: {
        /* out of the water and in again, g0, g1 along and g2 up, once in g3 seconds, taking g5 of them */
        float took = g[5] > 0 ? g[5] : 1.6f;
        int turn = (int)floorf(t);

        a = (t - floorf(t)) * fabsf(g[3]) / took;
        p->seen = a < 1;
        a = a < 1 ? a : 1;
        p->at[0] = g[0] * (a - 0.5f) + (chance(seed, turn * 2) - 0.5f) * fabsf(g[0]) * 1.2f;
        p->at[2] = g[1] * (a - 0.5f) + (chance(seed, turn * 2 + 1) - 0.5f) * fabsf(g[1]) * 1.2f;
        p->at[1] = g[2] * 4 * a * (1 - a);
        p->way[0] = g[0];
        p->way[1] = g[1];
        p->climb = g[2] * 4 * (1 - 2 * a) / (sqrtf(g[0] * g[0] + g[1] * g[1]) + 1);
        break;
    }
    case REMASTER_GO_FALL: {
        /* down from g2, drifting g0 and g1, in g3 seconds, somewhere else each time */
        int turn = (int)floorf(t);

        a = t - floorf(t);
        p->at[0] = (chance(seed, turn * 2) - 0.5f) * 3 * g[0] + g[0] * a + sinf(a * 17 + (float)seed) * 60;
        p->at[2] = (chance(seed, turn * 2 + 1) - 0.5f) * 3 * g[1] + g[1] * a + cosf(a * 13 + (float)seed) * 60;
        p->at[1] = g[2] * (1 - a);
        p->way[0] = sinf(a * 9);
        p->way[1] = cosf(a * 9);
        p->climb = sinf(a * 21 + (float)seed) * 1.2f;
        break;
    }
    default: /* REMASTER_GO_FLOAT: up and down where it is, by g2 in g3 seconds */
        p->turns = 0;
        p->at[1] = sinf(t * 6.2831853f) * g[2];
        p->at[0] = sinf(t * 3.7f) * g[0];
        p->at[2] = cosf(t * 2.9f) * g[1];
        break;
    }
}
