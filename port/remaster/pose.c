/* The remaster layer's heroes moved as the game's move (docs/REMASTER.md, The heroes move).
 *
 * The game's heroes have no skeleton: a move is its model's points, frame by frame. Nitro-Fueled's drivers have one (nitro.c reads
 * it with the model: each bone's joint as the model rests, and the bones each point moves with), but its moves are a kart's. So the
 * new model is posed from the game's own, every frame:
 * - where the game's hero's hips, chest, head, shoulders, elbows, hands and feet are is measured on its model as it's drawn, each
 *   the middle of the corners round a marker (the hero packs' maps of each hero on foot, bash/packtemplate.h, made for the same
 *   job: packfollow.c);
 * - the new model's trunk is put on the hips and turned as the game's has turned since it first moved (its chest over its hips,
 *   its shoulders across); its head leans as the game's does from its chest; each arm's two bones point as the game's do, shoulder
 *   to elbow and elbow to hand; each leg reaches (two bones, the knee forward) from its hip for where the game's foot is, the
 *   foot flat and facing as the trunk does;
 * - every other bone (fingers, a face, ears, hair, a tail) goes with the one it hangs from, and each point with its bones.
 * Only directions and the feet's places are taken, never a length: the new model keeps its own shape, whatever the game's is.
 * Nothing here is read by the game. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "bash/main.h"
#include "bash/modelbank.h"
#include "bash/herodef.h"
#include "bash/heromake.h"
#include "bash/packtemplate.h"
#include "model.h"
#include "pose.h"

enum { J_HIPS, J_CHEST, J_HEAD, J_SHOULDER, J_ELBOW = J_SHOULDER + 2, J_HAND = J_ELBOW + 2, J_FOOT = J_HAND + 2, J_KNEE = J_FOOT + 2,
       J_HIP = J_KNEE + 2, JOINTS = J_HIP + 2 };
/* the skeleton's bones the pose turns itself; a pair's first is the one on the side where x is less, as a map's is */
enum { B_PELVIS, B_NECK, B_UPPER, B_FORE = B_UPPER + 2, B_HAND = B_FORE + 2, B_THIGH = B_HAND + 2, B_CALF = B_THIGH + 2,
       B_FOOT = B_CALF + 2, B_TOE = B_FOOT + 2, BONES = B_TOE + 2 };
#define HAND_CLEAR 0.07f /* a hand's kept this far over the ground, of the model's height */
#define NEAREST 6      /* a marker's corners: out to its nearest so many, */
#define FARTHEST 5.0f  /* at least the map's r and at most this many times it (packfollow.c, map_reach) */

typedef struct {
    float m[3][3], t[3]; /* a bone's points turned and moved from where they rest */
} Move;

typedef struct {
    int tried, ok, hero, bank, corners;
    int failed[8], nfailed; /* the counts of points it couldn't be posed from */
    const RemasterMesh *mesh;
    short *set[JOINTS]; /* each joint's corners of the game's model */
    int nset[JOINTS];
    float ref[JOINTS][3]; /* where each joint is as the game's model first moves, in the new model's axes */
    int bone[BONES];
    float k, mx, mz, my, foot, rise; /* the fit (RemasterPosed), and how high the new hips are for the game's */
    float *pos, *normal;
    Move *moves;
} Pose;
static Pose Poses[REMASTER_POSE_SLOTS];

static void vsub(const float a[3], const float b[3], float out[3]) {
    out[0] = a[0] - b[0], out[1] = a[1] - b[1], out[2] = a[2] - b[2];
}
static float vdot(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
static void vcross(const float a[3], const float b[3], float out[3]) {
    float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];

    out[0] = x, out[1] = y, out[2] = z;
}
/* made a unit; 0 if it has no length to speak of (and it's left) */
static int vunit(float a[3]) {
    float l = sqrtf(vdot(a, a));

    if (l < 1e-6f) {
        return 0;
    }
    a[0] /= l, a[1] /= l, a[2] /= l;
    return 1;
}
static void mapply(const float m[3][3], const float v[3], float out[3]) {
    float x = m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2], y = m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2];
    float z = m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2];

    out[0] = x, out[1] = y, out[2] = z;
}
static void mmul(const float a[3][3], const float b[3][3], float out[3][3]) {
    float r[3][3];
    int i, j;

    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            r[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
        }
    }
    memcpy(out, r, sizeof(r));
}
static void midentity(float m[3][3]) {
    memset(m, 0, sizeof(float) * 9);
    m[0][0] = m[1][1] = m[2][2] = 1;
}
/* The least turn that takes one unit way to another */
static void swing(const float a[3], const float b[3], float out[3][3]) {
    float v[3], c = vdot(a, b), k;

    vcross(a, b, v);
    if (c < -0.9999f) {
        /* right round: half a turn about any way across it */
        float side[3] = { 1, 0, 0 }, axis[3];

        if (fabsf(a[0]) > 0.9f) {
            side[0] = 0, side[1] = 1;
        }
        vcross(a, side, axis);
        vunit(axis);
        out[0][0] = 2 * axis[0] * axis[0] - 1, out[0][1] = 2 * axis[0] * axis[1], out[0][2] = 2 * axis[0] * axis[2];
        out[1][0] = 2 * axis[1] * axis[0], out[1][1] = 2 * axis[1] * axis[1] - 1, out[1][2] = 2 * axis[1] * axis[2];
        out[2][0] = 2 * axis[2] * axis[0], out[2][1] = 2 * axis[2] * axis[1], out[2][2] = 2 * axis[2] * axis[2] - 1;
        return;
    }
    k = 1 / (1 + c);
    out[0][0] = c + k * v[0] * v[0], out[0][1] = k * v[0] * v[1] - v[2], out[0][2] = k * v[0] * v[2] + v[1];
    out[1][0] = k * v[1] * v[0] + v[2], out[1][1] = c + k * v[1] * v[1], out[1][2] = k * v[1] * v[2] - v[0];
    out[2][0] = k * v[2] * v[0] - v[1], out[2][1] = k * v[2] * v[1] + v[0], out[2][2] = c + k * v[2] * v[2];
}
/* A body's lie as a turn: its way across, its way up (which is kept) and the way it faces, in its columns. 0 if it has none */
static int lie(const float up_in[3], const float across_in[3], float out[3][3]) {
    float up[3], across[3], front[3], d;
    int i;

    memcpy(up, up_in, sizeof(up));
    memcpy(across, across_in, sizeof(across));
    if (!vunit(up)) {
        return 0;
    }
    d = vdot(across, up);
    for (i = 0; i < 3; i++) {
        across[i] -= up[i] * d;
    }
    if (!vunit(across)) {
        return 0;
    }
    vcross(across, up, front);
    for (i = 0; i < 3; i++) {
        out[i][0] = across[i], out[i][1] = up[i], out[i][2] = front[i];
    }
    return 1;
}
/* A bone's move: turned by m about where its joint rests, which goes to `to` */
static void move_set(Move *mv, const float m[3][3], const float rest[3], const float to[3]) {
    float turned[3];

    memcpy(mv->m, m, sizeof(mv->m));
    mapply(m, rest, turned);
    vsub(to, turned, mv->t);
}
static void move_point(const Move *mv, const float p[3], float out[3]) {
    mapply(mv->m, p, out);
    out[0] += mv->t[0], out[1] += mv->t[1], out[2] += mv->t[2];
}

static void pose_free(Pose *p) {
    int j;

    for (j = 0; j < JOINTS; j++) {
        free(p->set[j]);
    }
    free(p->pos);
    free(p->normal);
    free(p->moves);
    memset(p, 0, sizeof(*p));
}

static s32 keep_all(void *ctx, const V3 *rest, s32 n, s32 textured) {
    (void)ctx, (void)rest, (void)n, (void)textured;
    return 1;
}

/* A marker's corners on the game's model as it first moves (side: 0 any, less its x below 0, more above), their middle to mid.
   0 if it has none */
static int marker_set(const V3 *at, int n, TmplPoint m, float r, int side, short **set, int *count, float mid[3]) {
    float best[NEAREST], reach;
    int k, i, nb = 0;

    for (k = 0; k < n; k++) {
        float dx = at[k].x - m.x, dy = at[k].y - m.y, dz = at[k].z - m.z, d = sqrtf(dx * dx + dy * dy + dz * dz);

        if ((side < 0 && at[k].x > 0) || (side > 0 && at[k].x <= 0)) {
            continue;
        }
        if (nb < NEAREST) {
            i = nb++;
        } else if (d >= best[NEAREST - 1]) {
            continue;
        } else {
            i = NEAREST - 1;
        }
        for (; i > 0 && best[i - 1] > d; i--) {
            best[i] = best[i - 1];
        }
        best[i] = d;
    }
    if (nb == 0) {
        return 0;
    }
    reach = fminf(fmaxf(best[nb - 1] + 1, r), r * FARTHEST);
    *set = malloc(sizeof(short) * (size_t)n);
    if (*set == NULL) {
        return 0;
    }
    *count = 0;
    mid[0] = mid[1] = mid[2] = 0;
    for (k = 0; k < n; k++) {
        float dx = at[k].x - m.x, dy = at[k].y - m.y, dz = at[k].z - m.z;

        if ((side < 0 && at[k].x > 0) || (side > 0 && at[k].x <= 0) || dx * dx + dy * dy + dz * dz > reach * reach) {
            continue;
        }
        (*set)[(*count)++] = (short)k;
        mid[0] += at[k].x, mid[1] += at[k].y, mid[2] += at[k].z;
    }
    if (*count == 0) {
        return 0;
    }
    mid[0] /= (float)*count, mid[1] /= (float)*count, mid[2] /= (float)*count;
    return 1;
}

static int bone_named(const RemasterMesh *m, const char *name) {
    int i;

    for (i = 0; i < m->nbones; i++) {
        if (SDL_strcasecmp(m->bone_name[i], name) == 0) {
            return i;
        }
    }
    return -1;
}

/* A point of the game's model in the new model's axes, by the pose's fit */
static void to_new(const Pose *p, const float g[3], float out[3]) {
    out[0] = g[0] / p->k + p->mx;
    out[1] = (p->foot - g[1]) / p->k + p->my;
    out[2] = -g[2] / p->k + p->mz;
}

/* The hero's map read against its model in the archive and the skeleton's bones found: once for a slot's hero and model */
static int pose_setup(Pose *p, int hero, int bank, const RemasterMesh *m, int n) {
    static const char *const Sided[] = { "UpperArm", "Forearm", "Hand", "Thigh", "Calf", "Foot", "Toe0" };
    const TemplateMap *map = pack_template_map(hero, KIND_FOOT);
    GamePart part;
    V3 *at = NULL;
    float mid[JOINTS][3], floor = -1e9f, top = 1e9f;
    const float *pelvis;
    const char *why = "no map of the hero on foot, or no skeleton";
    int anim, j, k, i, ok = 0, have = 0;

    pose_free(p);
    p->tried = 1;
    p->hero = hero;
    p->bank = bank;
    p->mesh = m;
    p->corners = n;
    if (map == NULL || m->nbones == 0 || m->skin_bone == NULL || m->skin_share == NULL) {
        goto done;
    }
    /* the map is of the hero on foot, and so is for any of its models on foot (a game may have its own, with other corners: the
       corners round each marker are found on the one drawn); not for one where it rides or holds something, which has its own map */
    why = "the model drawn isn't the hero on foot";
    for (k = KIND_FOOT + 1; k < NUM_KINDS; k++) {
        const TemplateMap *other = pack_template_map(hero, k);

        if (other != NULL && other->bank == bank && bank != map->bank) {
            goto done;
        }
    }
    memset(&part, 0, sizeof(part));
    why = "the model drawn can't be read from the archive";
    if (!hm_game_part(bank, keep_all, NULL, &part)) {
        goto done;
    }
    have = 1;
    why = "the points drawn aren't the model's first mesh";
    /* (the model the game draws must be the map's: a hero that rides or holds something has another, with other corners) */
    at = part.corners == n ? malloc(sizeof(V3) * (size_t)n) : NULL;
    anim = hm_model_anim(&part, "BREATHE", NULL);
    if (at == NULL || !hm_model_at(&part, anim < 0 ? 0 : anim, 0, at)) {
        goto done;
    }
    why = "a marker of its map has no corners";
    for (k = 0; k < n; k++) {
        floor = at[k].y > floor ? at[k].y : floor;
        top = at[k].y < top ? at[k].y : top;
    }
    if (!marker_set(at, n, map->hips, map->r, 0, &p->set[J_HIPS], &p->nset[J_HIPS], mid[J_HIPS]) ||
        !marker_set(at, n, map->chest, map->r, 0, &p->set[J_CHEST], &p->nset[J_CHEST], mid[J_CHEST]) ||
        !marker_set(at, n, map->head, map->r, 0, &p->set[J_HEAD], &p->nset[J_HEAD], mid[J_HEAD])) {
        goto done;
    }
    for (i = 0; i < 2; i++) {
        int side = i == 0 ? -1 : 1;

        if (!marker_set(at, n, map->shoulder[i], map->r, side, &p->set[J_SHOULDER + i], &p->nset[J_SHOULDER + i], mid[J_SHOULDER + i]) ||
            !marker_set(at, n, map->elbow[i], map->r, side, &p->set[J_ELBOW + i], &p->nset[J_ELBOW + i], mid[J_ELBOW + i]) ||
            !marker_set(at, n, map->hand[i], map->r, side, &p->set[J_HAND + i], &p->nset[J_HAND + i], mid[J_HAND + i]) ||
            !marker_set(at, n, map->foot[i], map->r, side, &p->set[J_FOOT + i], &p->nset[J_FOOT + i], mid[J_FOOT + i])) {
            goto done;
        }
        /* (a knee's marker or a hip's may not be there: the knee bends forward then) */
        mid[J_KNEE + i][0] = mid[J_KNEE + i][1] = mid[J_KNEE + i][2] = 0;
        mid[J_HIP + i][0] = mid[J_HIP + i][1] = mid[J_HIP + i][2] = 0;
        if ((map->knee[i].x != 0 || map->knee[i].y != 0 || map->knee[i].z != 0) &&
            (map->hip[i].x != 0 || map->hip[i].y != 0 || map->hip[i].z != 0)) {
            if (!marker_set(at, n, map->knee[i], map->r, side, &p->set[J_KNEE + i], &p->nset[J_KNEE + i], mid[J_KNEE + i]) ||
                !marker_set(at, n, map->hip[i], map->r, side, &p->set[J_HIP + i], &p->nset[J_HIP + i], mid[J_HIP + i])) {
                p->nset[J_KNEE + i] = p->nset[J_HIP + i] = 0;
            }
        }
    }
    /* the bones: a pair's by its name's side, put by where it rests */
    why = "its skeleton hasn't the bones (hips, neck, arms and legs)";
    p->bone[B_PELVIS] = bone_named(m, "Bone_Pelvis");
    p->bone[B_NECK] = bone_named(m, "Bone_Neck");
    if (p->bone[B_NECK] < 0) {
        p->bone[B_NECK] = bone_named(m, "Bone_Head");
    }
    if (p->bone[B_PELVIS] < 0 || p->bone[B_NECK] < 0) {
        goto done;
    }
    for (j = 0; j < (int)SDL_arraysize(Sided); j++) {
        char name[32];
        int l, r;

        SDL_snprintf(name, sizeof(name), "Bone_L_%s", Sided[j]);
        l = bone_named(m, name);
        SDL_snprintf(name, sizeof(name), "Bone_R_%s", Sided[j]);
        r = bone_named(m, name);
        if (l < 0 || r < 0) {
            if (j == 6) {
                /* no toes: its feet's own joints */
                p->bone[B_TOE] = p->bone[B_FOOT];
                p->bone[B_TOE + 1] = p->bone[B_FOOT + 1];
                continue;
            }
            goto done;
        }
        i = m->bone_at[l * 3] < m->bone_at[r * 3];
        p->bone[B_UPPER + j * 2] = i ? l : r;
        p->bone[B_UPPER + j * 2 + 1] = i ? r : l;
    }
    /* the fit: as tall as the game's hero as it first moves, its hips over the game's and its floor on the game's */
    why = "its size can't be told";
    pelvis = &m->bone_at[p->bone[B_PELVIS] * 3];
    if (floor - top < 1 || m->max[1] - m->min[1] < 1e-4f || floor - mid[J_HIPS][1] < 1 || pelvis[1] - m->min[1] < 1e-4f) {
        goto done;
    }
    p->k = (floor - top) / (m->max[1] - m->min[1]);
    p->foot = floor;
    p->my = m->min[1];
    p->mx = pelvis[0] - mid[J_HIPS][0] / p->k;
    p->mz = pelvis[2] + mid[J_HIPS][2] / p->k;
    for (j = 0; j < JOINTS; j++) {
        to_new(p, mid[j], p->ref[j]);
    }
    /* its hips rest at their own height, whatever the game's hero's legs are for its height */
    p->rise = (pelvis[1] - p->my) / (p->ref[J_HIPS][1] - p->my);
    p->pos = malloc(sizeof(float) * 3 * (size_t)m->nvert);
    p->normal = malloc(sizeof(float) * 3 * (size_t)m->nvert);
    p->moves = malloc(sizeof(Move) * (size_t)m->nbones);
    ok = p->pos != NULL && p->normal != NULL && p->moves != NULL;
done:
    free(at);
    p->ok = ok;
    if (!ok) {
        fprintf(stderr, "remaster: hero %d stands as its model rests, not posed (%d points drawn, %d in its model on foot): %s\n", hero, n,
                have ? (int)part.corners : 0, why);
    }
    if (have) {
        hm_part_free(&part);
    }
    return ok;
}

/* A leg's knee: l1 from the hip and l2 from the foot's place, bent the way of hint. The foot's place is brought within reach */
static void two_bone(const float root[3], float target[3], float l1, float l2, const float hint[3], float knee[3]) {
    float dir[3], side[3], d, a, h, most = (l1 + l2) * 0.999f, least = fabsf(l1 - l2) + 1e-4f, along;
    int i;

    vsub(target, root, dir);
    d = sqrtf(vdot(dir, dir));
    if (d < 1e-6f) {
        dir[0] = 0, dir[1] = -1, dir[2] = 0;
        d = 1e-6f;
    } else {
        dir[0] /= d, dir[1] /= d, dir[2] /= d;
    }
    d = d > most ? most : d < least ? least : d;
    for (i = 0; i < 3; i++) {
        target[i] = root[i] + dir[i] * d;
    }
    a = (l1 * l1 - l2 * l2 + d * d) / (2 * d);
    h = l1 * l1 - a * a;
    h = h > 0 ? sqrtf(h) : 0;
    along = vdot(hint, dir);
    for (i = 0; i < 3; i++) {
        side[i] = hint[i] - dir[i] * along;
    }
    if (!vunit(side)) {
        side[0] = 0, side[1] = 0, side[2] = 1;
    }
    for (i = 0; i < 3; i++) {
        knee[i] = root[i] + dir[i] * a + side[i] * h;
    }
}

int remaster_pose(int slot, int hero, int bank, const RemasterMesh *m, const SVECTOR *v, int n, RemasterPosed *out) {
    Pose *p;
    float now[JOINTS][3], trunk[3][3], was[3][3], is[3][3], yaw[3][3], head[3][3], a[3], b[3], up[3], across[3], to[3], l;
    const float *pelvis;
    uint8_t *driven;
    Move *mv;
    int j, k, i, s;

    if (slot < 0 || slot >= REMASTER_POSE_SLOTS || m == NULL || v == NULL || n <= 0) {
        return 0;
    }
    p = &Poses[slot];
    if (!p->tried || p->hero != hero || p->mesh != m || p->bank != bank) {
        pose_setup(p, hero, bank, m, n);
    } else if (p->corners != n) {
        /* another model of the same hero's (one it rides, a piece of it): its pose is kept for the one it's for, and a model
           it can't be posed from is tried once */
        if (p->ok) {
            return 0;
        }
        for (k = 0; k < p->nfailed; k++) {
            if (p->failed[k] == n) {
                return 0;
            }
        }
        if (p->nfailed >= (int)SDL_arraysize(p->failed)) {
            return 0;
        }
        {
            int failed[8], nfailed = p->nfailed;

            memcpy(failed, p->failed, sizeof(failed));
            failed[nfailed++] = p->corners;
            pose_setup(p, hero, bank, m, n);
            memcpy(p->failed, failed, sizeof(failed));
            p->nfailed = nfailed;
        }
    }
    if (!p->ok) {
        return 0;
    }
    mv = p->moves;
    /* where the game's hero's joints are now */
    for (j = 0; j < JOINTS; j++) {
        float g[3] = { 0, 0, 0 };

        if (p->nset[j] == 0) {
            continue;
        }
        for (k = 0; k < p->nset[j]; k++) {
            const SVECTOR *c = &v[p->set[j][k]];

            g[0] += (float)c->vx, g[1] += (float)c->vy, g[2] += (float)c->vz;
        }
        g[0] /= (float)p->nset[j], g[1] /= (float)p->nset[j], g[2] /= (float)p->nset[j];
        to_new(p, g, now[j]);
    }
    /* the trunk: turned as the game's has since it first moved, its hips on the game's (as high as its own legs make them) */
    vsub(p->ref[J_CHEST], p->ref[J_HIPS], up);
    vsub(p->ref[J_SHOULDER + 1], p->ref[J_SHOULDER], across);
    midentity(trunk);
    if (lie(up, across, was)) {
        vsub(now[J_CHEST], now[J_HIPS], up);
        vsub(now[J_SHOULDER + 1], now[J_SHOULDER], across);
        if (lie(up, across, is)) {
            float back[3][3];

            for (i = 0; i < 3; i++) {
                for (k = 0; k < 3; k++) {
                    back[i][k] = was[k][i];
                }
            }
            mmul(is, back, trunk);
        }
    }
    pelvis = &m->bone_at[p->bone[B_PELVIS] * 3];
    to[0] = now[J_HIPS][0];
    to[1] = p->my + p->rise * (now[J_HIPS][1] - p->my);
    to[2] = now[J_HIPS][2];
    /* which way it faces, on the floor: its feet's way, and its knees' */
    {
        float front[3] = { 0, 0, 1 }, f[3];

        mapply(trunk, front, f);
        l = sqrtf(f[0] * f[0] + f[2] * f[2]);
        midentity(yaw);
        if (l > 1e-4f) {
            yaw[0][0] = f[2] / l, yaw[0][2] = f[0] / l;
            yaw[2][0] = -f[0] / l, yaw[2][2] = f[2] / l;
        }
    }
    /* every bone goes with the one it hangs from, but those turned here (driven), which are before what hangs from them */
    driven = calloc((size_t)m->nbones, 1);
    if (driven == NULL) {
        return 0;
    }
    move_set(&mv[p->bone[B_PELVIS]], trunk, pelvis, to);
    driven[p->bone[B_PELVIS]] = 1;
    for (i = 0; i < m->nbones; i++) {
        /* (the skeleton's root, and its spine, which hangs from the root beside the hips: the trunk) */
        if (m->bone_parent[i] < 0 || SDL_strncasecmp(m->bone_name[i], "Bone_Spine", 10) == 0 || SDL_strcasecmp(m->bone_name[i], "Bone_Root") == 0) {
            mv[i] = mv[p->bone[B_PELVIS]];
            driven[i] = 1;
        }
    }
    /* the head: leant as the game's is from its chest */
    {
        const float *rest = &m->bone_at[p->bone[B_NECK] * 3];
        float lean[3][3];

        memcpy(head, trunk, sizeof(head));
        vsub(p->ref[J_HEAD], p->ref[J_CHEST], a);
        vsub(now[J_HEAD], now[J_CHEST], b);
        if (vunit(a) && vunit(b)) {
            mapply(trunk, a, a);
            swing(a, b, lean);
            mmul(lean, trunk, head);
        }
        move_point(&mv[p->bone[B_PELVIS]], rest, to);
        move_set(&mv[p->bone[B_NECK]], head, rest, to);
        driven[p->bone[B_NECK]] = 1;
    }
    for (s = 0; s < 2; s++) {
        const float *shoulder = &m->bone_at[p->bone[B_UPPER + s] * 3], *elbow = &m->bone_at[p->bone[B_FORE + s] * 3];
        const float *hand = &m->bone_at[p->bone[B_HAND + s] * 3], *hip = &m->bone_at[p->bone[B_THIGH + s] * 3];
        const float *knee = &m->bone_at[p->bone[B_CALF + s] * 3], *ankle = &m->bone_at[p->bone[B_FOOT + s] * 3];
        const float *toe = &m->bone_at[p->bone[B_TOE + s] * 3];
        float upper[3][3], fore[3][3], thigh[3][3], calf[3][3], turn[3][3], at[3], bent[3], foot[3], front[3] = { 0, 0, 1 }, l1, l2;

        /* an arm: its two bones the way the game's point, from where the trunk has its shoulder */
        memcpy(upper, trunk, sizeof(upper));
        vsub(elbow, shoulder, a);
        vsub(now[J_ELBOW + s], now[J_SHOULDER + s], b);
        if (vunit(a) && vunit(b)) {
            mapply(trunk, a, a);
            swing(a, b, turn);
            mmul(turn, trunk, upper);
        }
        move_point(&mv[p->bone[B_PELVIS]], shoulder, to);
        move_set(&mv[p->bone[B_UPPER + s]], upper, shoulder, to);
        driven[p->bone[B_UPPER + s]] = 1;
        memcpy(fore, upper, sizeof(fore));
        vsub(hand, elbow, a);
        vsub(now[J_HAND + s], now[J_ELBOW + s], b);
        if (vunit(a) && vunit(b)) {
            mapply(upper, a, a);
            swing(a, b, turn);
            mmul(turn, upper, fore);
        }
        move_point(&mv[p->bone[B_UPPER + s]], elbow, to);
        move_set(&mv[p->bone[B_FORE + s]], fore, elbow, to);
        driven[p->bone[B_FORE + s]] = 1;
        /* an arm longer for its body than the game's hero's would put its hand in the ground where the game's hangs by its
           side: the hand's kept over the ground, and the elbow bends for it, back and out if the arm was straight */
        {
            float wrist[3], low = p->my + HAND_CLEAR * (m->max[1] - m->min[1]);

            move_point(&mv[p->bone[B_FORE + s]], hand, wrist);
            if (wrist[1] < low) {
                float root[3], was_at[3], hint[3], line[3], back[3] = { s == 0 ? -0.6f : 0.6f, 0, -1 }, la, lb, t;

                move_point(&mv[p->bone[B_PELVIS]], shoulder, root);
                memcpy(was_at, to, sizeof(was_at));
                wrist[1] = low;
                vsub(elbow, shoulder, a);
                la = sqrtf(vdot(a, a));
                vsub(hand, elbow, b);
                lb = sqrtf(vdot(b, b));
                vsub(wrist, root, line);
                vsub(was_at, root, hint);
                mapply(yaw, back, back);
                if (vunit(line)) {
                    t = vdot(hint, line);
                    hint[0] -= line[0] * t, hint[1] -= line[1] * t, hint[2] -= line[2] * t;
                }
                if (sqrtf(vdot(hint, hint)) < 0.1f * la) {
                    memcpy(hint, back, sizeof(hint));
                }
                two_bone(root, wrist, la, lb, hint, bent);
                vsub(was_at, root, a);
                vsub(bent, root, b);
                if (vunit(a) && vunit(b)) {
                    swing(a, b, turn);
                    mmul(turn, upper, upper);
                    move_set(&mv[p->bone[B_UPPER + s]], upper, shoulder, root);
                }
                memcpy(fore, upper, sizeof(fore));
                vsub(hand, elbow, a);
                vsub(wrist, bent, b);
                if (vunit(a) && vunit(b)) {
                    mapply(upper, a, a);
                    swing(a, b, turn);
                    mmul(turn, upper, fore);
                }
                move_set(&mv[p->bone[B_FORE + s]], fore, elbow, bent);
            }
        }
        /* a leg: from where the trunk has its hip to the game's foot's place, which is its toes' (as high off the floor as
           they rest, and as much more as the game's foot is off its own) */
        move_point(&mv[p->bone[B_PELVIS]], hip, at);
        vsub(ankle, toe, a);
        mapply(yaw, a, a);
        foot[0] = now[J_FOOT + s][0] + a[0];
        foot[1] = toe[1] + (now[J_FOOT + s][1] - p->ref[J_FOOT + s][1]) + a[1];
        foot[2] = now[J_FOOT + s][2] + a[2];
        vsub(knee, hip, a);
        l1 = sqrtf(vdot(a, a));
        vsub(ankle, knee, b);
        l2 = sqrtf(vdot(b, b));
        /* its knee bends the way the game's is from the line of its leg, or forward */
        mapply(yaw, front, front);
        if (p->nset[J_KNEE + s] > 0 && p->nset[J_HIP + s] > 0) {
            float line[3], out_[3], t;

            vsub(now[J_FOOT + s], now[J_HIP + s], line);
            vsub(now[J_KNEE + s], now[J_HIP + s], out_);
            if (vunit(line)) {
                t = vdot(out_, line);
                out_[0] -= line[0] * t, out_[1] -= line[1] * t, out_[2] -= line[2] * t;
                /* (only a knee well off the line says which way: a straight leg's is no more than its model's shape) */
                if (sqrtf(vdot(out_, out_)) > 0.12f * l1) {
                    vunit(out_);
                    front[0] = front[0] * 0.35f + out_[0], front[1] = front[1] * 0.35f + out_[1], front[2] = front[2] * 0.35f + out_[2];
                }
            }
        }
        two_bone(at, foot, l1, l2, front, bent);
        memcpy(thigh, yaw, sizeof(thigh));
        vsub(bent, at, b);
        if (vunit(a) && vunit(b)) {
            mapply(yaw, a, a);
            swing(a, b, turn);
            mmul(turn, yaw, thigh);
        }
        move_set(&mv[p->bone[B_THIGH + s]], thigh, hip, at);
        driven[p->bone[B_THIGH + s]] = 1;
        memcpy(calf, thigh, sizeof(calf));
        vsub(ankle, knee, a);
        vsub(foot, bent, b);
        if (vunit(a) && vunit(b)) {
            mapply(thigh, a, a);
            swing(a, b, turn);
            mmul(turn, thigh, calf);
        }
        move_set(&mv[p->bone[B_CALF + s]], calf, knee, bent);
        driven[p->bone[B_CALF + s]] = 1;
        move_set(&mv[p->bone[B_FOOT + s]], yaw, ankle, foot);
        driven[p->bone[B_FOOT + s]] = 1;
    }
    for (i = 0; i < m->nbones; i++) {
        if (!driven[i]) {
            mv[i] = mv[m->bone_parent[i]];
        }
    }
    free(driven);
    /* each point with its bones */
    for (i = 0; i < m->nvert; i++) {
        const unsigned char *bone = &m->skin_bone[i * 4], *share = &m->skin_share[i * 4];
        const float *q = &m->pos[i * 3], *nq = &m->normal[i * 3];
        float *o = &p->pos[i * 3], *no = &p->normal[i * 3];

        if (share[0] == 255 || share[0] + share[1] + share[2] + share[3] == 0) {
            const Move *one = share[0] == 255 ? &mv[bone[0]] : &mv[p->bone[B_PELVIS]];

            o[0] = one->m[0][0] * q[0] + one->m[0][1] * q[1] + one->m[0][2] * q[2] + one->t[0];
            o[1] = one->m[1][0] * q[0] + one->m[1][1] * q[1] + one->m[1][2] * q[2] + one->t[1];
            o[2] = one->m[2][0] * q[0] + one->m[2][1] * q[1] + one->m[2][2] * q[2] + one->t[2];
            no[0] = one->m[0][0] * nq[0] + one->m[0][1] * nq[1] + one->m[0][2] * nq[2];
            no[1] = one->m[1][0] * nq[0] + one->m[1][1] * nq[1] + one->m[1][2] * nq[2];
            no[2] = one->m[2][0] * nq[0] + one->m[2][1] * nq[1] + one->m[2][2] * nq[2];
            continue;
        }
        o[0] = o[1] = o[2] = no[0] = no[1] = no[2] = 0;
        for (k = 0; k < 4 && share[k] != 0; k++) {
            const Move *one = &mv[bone[k]];
            float w = (float)share[k] * (1.0f / 255.0f);

            o[0] += w * (one->m[0][0] * q[0] + one->m[0][1] * q[1] + one->m[0][2] * q[2] + one->t[0]);
            o[1] += w * (one->m[1][0] * q[0] + one->m[1][1] * q[1] + one->m[1][2] * q[2] + one->t[1]);
            o[2] += w * (one->m[2][0] * q[0] + one->m[2][1] * q[1] + one->m[2][2] * q[2] + one->t[2]);
            no[0] += w * (one->m[0][0] * nq[0] + one->m[0][1] * nq[1] + one->m[0][2] * nq[2]);
            no[1] += w * (one->m[1][0] * nq[0] + one->m[1][1] * nq[1] + one->m[1][2] * nq[2]);
            no[2] += w * (one->m[2][0] * nq[0] + one->m[2][1] * nq[1] + one->m[2][2] * nq[2]);
        }
    }
    out->pos = p->pos;
    out->normal = p->normal;
    out->k = p->k;
    out->mx = p->mx;
    out->mz = p->mz;
    out->my = p->my;
    out->foot = p->foot;
    return 1;
}
