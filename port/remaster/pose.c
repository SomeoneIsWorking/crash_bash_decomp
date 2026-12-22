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
#include "face.h"
#include "model.h"
#include "../platform/platform.h"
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
    int legless; /* (a boss's, or a hero's in a hatch or a cockpit) only its upper half is the game's, and is drawn */
    float (*curl)[4]; /* bones: a finger's joint's axis as it rests and how far it's closed on it (0: none), where it holds something */
    float side, turning, shown; /* which way its head faced when it was last drawn, how fast that's turning, and when */
    int rides;   /* it rides something: its hips, hands and feet are where the game's are, not only its limbs' ways */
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
/* the joints are in the riding models' order (packtemplate.h) */
_Static_assert((int)J_HIPS == RIDE_HIPS && (int)J_SHOULDER == RIDE_SHOULDER && (int)J_FOOT == RIDE_FOOT && (int)J_HIP == RIDE_HIP && (int)JOINTS == RIDE_JOINTS,
               "pose.c's joints go with packtemplate.h's");

/* CRASHBASH_REMASTER_RIDES=FOLDER: what a hero rides or holds is written there as the model first moves, as KIND_HERO_BANK.obj, with its
   joints' middles as comments, to fit a new one to */
static void ride_dump(int hero, int bank, const RideParts *r) {
    const char *to = getenv("CRASHBASH_REMASTER_RIDES");
    char path[600];
    FILE *f;
    int i, k;

    if (to == NULL || *to == 0) {
        return;
    }
    snprintf(path, sizeof(path), "%s/%d_%d_%d.obj", to, (int)r->kind, hero, bank);
    f = fopen(path, "w");
    if (f == NULL) {
        return;
    }
    for (i = 0; i < RIDE_JOINTS; i++) {
        float mid[3] = { 0, 0, 0 };

        for (k = 0; k < r->nset[i] * 3; k++) {
            mid[k % 3] += r->ref[r->set[i][k / 3]][k % 3] / (float)r->nset[i];
        }
        fprintf(f, "# joint %d %d %.0f %.0f %.0f\n", i, (int)r->nset[i], (double)mid[0], (double)mid[1], (double)mid[2]);
    }
    for (i = 0; i < r->corners; i++) {
        fprintf(f, "v %.1f %.1f %.1f\n", (double)r->ref[i][0], (double)r->ref[i][1], (double)r->ref[i][2]);
    }
    for (i = 0; i < r->nprop; i++) {
        fprintf(f, "f %d %d %d\n", r->prop[i][0] + 1, r->prop[i][1] + 1, r->prop[i][2] + 1);
    }
    fclose(f);
}

const RideParts *remaster_ride(int hero, int bank) {
    static RideParts Parts[DB_COUNT];
    static uint8_t tried[DB_COUNT]; /* 1: there, 2: not */

    if (hero < 1 || hero > 8 || bank < 0 || bank >= DB_COUNT) {
        return NULL;
    }
    if (!tried[bank]) {
        tried[bank] = pack_ride_parts(hero, bank, &Parts[bank]) ? 1 : 2;
        if (tried[bank] == 1) {
            ride_dump(hero, bank, &Parts[bank]);
        }
    }
    return tried[bank] == 1 ? &Parts[bank] : NULL;
}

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

static int finger(const RemasterMesh *m, int b) {
    static const char *const Of[] = { "_Index", "_Middle", "_Ring", "_Pinky", "_Thumb" };
    int i;

    for (i = 0; b >= 0 && i < (int)SDL_arraysize(Of); i++) {
        if (strstr(m->bone_name[b], Of[i]) != NULL) {
            return i + 1;
        }
    }
    return 0;
}

static int finger_next(const RemasterMesh *m, int b) {
    int i;

    for (i = b + 1; b >= 0 && i < m->nbones; i++) {
        if (m->bone_parent[i] == b && finger(m, i)) {
            return i;
        }
    }
    return -1;
}

/* A hand that holds something is closed: each finger's three joints turned the way it's bent already as the model rests */
static float (*curl_fingers(const RemasterMesh *m))[4] {
    static const float Closed[3] = { 48, 62, 45 };
    float (*curl)[4] = calloc((size_t)m->nbones + 1, sizeof(*curl));
    int a, j, k;

    for (a = 0; curl != NULL && a < m->nbones; a++) {
        int chain[3], thumb = finger(m, a) == 5;
        float u[3], w[3], x[3];

        chain[0] = a;
        if (!finger(m, a) || finger(m, m->bone_parent[a])) {
            continue;
        }
        chain[1] = finger_next(m, a);
        chain[2] = finger_next(m, chain[1]);
        if (chain[2] < 0) {
            continue;
        }
        vsub(&m->bone_at[chain[1] * 3], &m->bone_at[a * 3], u);
        vsub(&m->bone_at[chain[2] * 3], &m->bone_at[chain[1] * 3], w);
        x[0] = u[1] * w[2] - u[2] * w[1], x[1] = u[2] * w[0] - u[0] * w[2], x[2] = u[0] * w[1] - u[1] * w[0];
        if (sqrtf(vdot(x, x)) < 0.12f * sqrtf(vdot(u, u) * vdot(w, w))) {
            /* a straight finger: towards its palm, the lower side of the hand's fan of fingers (its arms are out as it rests) */
            const float *hand = &m->bone_at[m->bone_parent[a] * 3];
            float one[3], two[3], palm[3], widest = 0;

            memset(palm, 0, sizeof(palm));
            for (j = 0; j < m->nbones; j++) {
                for (k = j + 1; k < m->nbones; k++) {
                    float n[3], l;

                    if (m->bone_parent[j] != m->bone_parent[a] || m->bone_parent[k] != m->bone_parent[a] || !finger(m, j) || !finger(m, k) ||
                        finger(m, j) == 5 || finger(m, k) == 5) {
                        continue;
                    }
                    vsub(&m->bone_at[j * 3], hand, one);
                    vsub(&m->bone_at[k * 3], hand, two);
                    n[0] = one[1] * two[2] - one[2] * two[1], n[1] = one[2] * two[0] - one[0] * two[2], n[2] = one[0] * two[1] - one[1] * two[0];
                    l = vdot(n, n);
                    if (l > widest) {
                        widest = l;
                        memcpy(palm, n, sizeof(palm));
                    }
                }
            }
            if (palm[1] > 0) {
                palm[0] = -palm[0], palm[1] = -palm[1], palm[2] = -palm[2];
            }
            x[0] = u[1] * palm[2] - u[2] * palm[1], x[1] = u[2] * palm[0] - u[0] * palm[2], x[2] = u[0] * palm[1] - u[1] * palm[0];
        }
        if (!vunit(x)) {
            continue;
        }
        for (j = 0; j < 3; j++) {
            for (k = 0; k < 3; k++) {
                curl[chain[j]][k] = x[k];
            }
            curl[chain[j]][3] = Closed[j] * (thumb ? 0.55f : 1) * 3.14159265f / 180;
        }
    }
    return curl;
}

static void pose_free(Pose *p) {
    int j;

    for (j = 0; j < JOINTS; j++) {
        free(p->set[j]);
    }
    free(p->pos);
    free(p->normal);
    free(p->moves);
    free(p->curl);
    memset(p, 0, sizeof(*p));
}

static s32 keep_all(void *ctx, const V3 *rest, s32 n, s32 textured) {
    (void)ctx, (void)rest, (void)n, (void)textured;
    return 1;
}

/* The bosses' maps: each joint the middle of these of the game's points (the model's own order, whatever it's doing), and where that
   is in the frame the pose is measured from. Found by scratch tools from every frame of each boss's fight, as groups of points that
   keep their distances whatever he does (docs/REMASTER.md, The bosses). Where the game has only his upper half (Oxide in his craft,
   the brothers in their tanks) there are no feet, and the new model's legs aren't drawn. Only numbers for where things are: no art. */
typedef struct {
    short figure, bank, points, top, floor;
    struct {
        short n, at[24];
        float ref[3];
    } joint[J_KNEE];
} BossMap;
static const BossMap Bosses[] = {
    { REMASTER_PAPU, DB_Papu, 428, -1254, 0, /* Papu */
      {
        { 15, { 0, 109, 110, 111, 112, 120, 122, 144, 148, 149, 162, 188, 314, 315, 330 }, { -44.9f, -396.3f, -8.7f } },
        { 4, { 197, 199, 201, 221 }, { -21.2f, -919.2f, -7.5f } },
        { 14, { 48, 50, 228, 47, 340, 49, 349, 234, 351, 242, 344, 239, 248, 54 }, { -31.7f, -1011.9f, -74.4f } },
        { 4, { 196, 194, 157, 155 }, { -191.0f, -821.0f, -1.2f } },
        { 5, { 221, 246, 275, 108, 274 }, { 140.2f, -851.8f, -26.8f } },
        { 3, { 154, 156, 153 }, { -276.3f, -620.0f, 105.0f } },
        { 4, { 130, 128, 270, 131 }, { 297.8f, -634.5f, 106.2f } },
        { 4, { 144, 149, 173, 151 }, { -258.2f, -431.2f, -15.5f } },
        { 8, { 8, 58, 9, 62, 13, 60, 136, 135 }, { 278.9f, -456.9f, -137.6f } },
        { 9, { 116, 376, 388, 386, 378, 389, 384, 377, 382 }, { -209.2f, -34.1f, -53.8f } },
        { 9, { 119, 403, 400, 402, 405, 399, 396, 401, 398 }, { 214.9f, -33.9f, -61.3f } },
      } },
    { REMASTER_OXIDE, DB_Oxide, 402, -626, -25, /* Oxide */
      {
        { 6, { 174, 176, 178, 179, 183, 184 }, { 0.0f, -68.0f, 220.7f } },
        { 12, { 20, 22, 24, 25, 70, 71, 82, 91, 162, 167, 169, 171 }, { -0.1f, -383.5f, 175.3f } },
        { 20, { 0, 1, 2, 3, 4, 5, 110, 121, 125, 126, 127, 128, 129, 139, 160, 205, 251, 252, 253, 261 }, { -0.1f, -518.8f, 117.4f } },
        { 2, { 82, 91 }, { -31.5f, -383.0f, 172.5f } },
        { 2, { 20, 25 }, { 31.0f, -383.0f, 172.0f } },
        { 2, { 66, 102 }, { -187.5f, -331.5f, 320.5f } },
        { 1, { 29 }, { 217.0f, -300.0f, 350.0f } },
        { 5, { 56, 58, 60, 61, 362 }, { -268.4f, -242.6f, 100.0f } },
        { 5, { 10, 11, 12, 13, 391 }, { 268.0f, -243.2f, 100.6f } },
        { 0, { 0 }, { 0.0f, 0.0f, 0.0f } },
        { 0, { 0 }, { 0.0f, 0.0f, 0.0f } },
      } },
    { REMASTER_JOE, DB_ArenaBossKomodoKomodotank, 210, -739, -300, /* Joe on his tank */
      {
        { 5, { 25, 26, 58, 96, 119 }, { 0.0f, -300.6f, 13.8f } },
        { 2, { 29, 53 }, { 0.0f, -536.0f, -59.5f } },
        { 24, { 2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13, 14, 16, 17, 31, 33, 39, 40, 41, 45, 47, 48, 49, 51 }, { -4.8f, -626.8f, -49.3f } },
        { 2, { 60, 74 }, { -77.5f, -484.5f, 20.0f } },
        { 2, { 78, 80 }, { 76.5f, -484.5f, 20.0f } },
        { 2, { 61, 64 }, { -162.5f, -380.5f, 7.5f } },
        { 3, { 82, 85, 92 }, { 173.3f, -385.0f, 18.0f } },
        { 9, { 65, 66, 164, 165, 166, 167, 168, 169, 170 }, { -136.4f, -367.7f, -145.0f } },
        { 7, { 84, 180, 181, 182, 184, 185, 191 }, { 139.3f, -358.4f, -140.1f } },
        { 0, { 0 }, { 0.0f, 0.0f, 0.0f } },
        { 0, { 0 }, { 0.0f, 0.0f, 0.0f } },
      } },
    { REMASTER_MOE, DB_ArenaBossKomodoKomodotank, 240, -805, -302, /* Moe on his tank */
      {
        { 6, { 85, 86, 95, 99, 100, 114 }, { 0.0f, -302.0f, 3.7f } },
        { 5, { 36, 37, 46, 47, 76 }, { 0.0f, -590.2f, 10.6f } },
        { 20, { 37, 38, 39, 40, 41, 42, 44, 46, 48, 50, 149, 151, 152, 154, 159, 160, 161, 162, 185, 227 }, { 0.0f, -699.3f, -5.8f } },
        { 1, { 35 }, { -106.0f, -608.0f, 26.0f } },
        { 1, { 45 }, { 106.0f, -608.0f, 26.0f } },
        { 1, { 23 }, { -272.0f, -411.0f, 98.0f } },
        { 1, { 72 }, { 273.0f, -461.0f, 11.0f } },
        { 7, { 26, 209, 210, 211, 214, 215, 216 }, { -230.9f, -409.3f, -140.7f } },
        { 3, { 192, 198, 203 }, { 231.7f, -357.3f, -198.7f } },
        { 0, { 0 }, { 0.0f, 0.0f, 0.0f } },
        { 0, { 0 }, { 0.0f, 0.0f, 0.0f } },
      } },
    { REMASTER_MOE, DB_ArenaBossKomodoKomodo, 352, -686, 0, /* Moe on foot */
      {
        { 13, { 47, 51, 67, 69, 74, 76, 77, 78, 169, 170, 172, 188, 204 }, { -0.5f, -120.5f, -65.3f } },
        { 7, { 117, 118, 119, 127, 128, 129, 158 }, { 1.1f, -470.6f, -28.4f } },
        { 20, { 119, 120, 121, 122, 123, 124, 126, 128, 130, 132, 227, 229, 230, 232, 237, 238, 239, 240, 297, 339 }, { 0.0f, -574.5f, -62.8f } },
        { 1, { 117 }, { -113.0f, -478.0f, -14.0f } },
        { 1, { 127 }, { 114.0f, -477.0f, -25.0f } },
        { 1, { 114 }, { -226.0f, -331.0f, -131.0f } },
        { 1, { 149 }, { 208.0f, -209.0f, -129.0f } },
        { 8, { 108, 321, 323, 328, 325, 327, 324, 326 }, { -35.8f, -301.4f, -197.6f } },
        { 9, { 305, 309, 307, 146, 144, 308, 310, 306, 304 }, { 16.3f, -322.2f, -222.2f } },
        { 6, { 75, 77, 86, 88, 89, 96 }, { -148.2f, -26.0f, -115.3f } },
        { 6, { 42, 43, 44, 45, 47, 48 }, { 171.0f, -25.8f, -111.0f } },
      } },
    { REMASTER_JOE, DB_ArenaBossKomodoKomodo, 358, -671, 0, /* Joe on foot */
      {
        { 3, { 73, 89, 253 }, { 0.0f, -217.3f, 18.7f } },
        { 6, { 52, 53, 126, 128, 129, 322 }, { 0.3f, -456.5f, -52.0f } },
        { 24, { 2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13, 14, 16, 17, 52, 53, 54, 56, 86, 97, 98, 99, 106, 107 }, { -2.0f, -545.1f, -61.9f } },
        { 1, { 126 }, { -80.0f, -429.0f, -38.0f } },
        { 1, { 322 }, { 82.0f, -429.0f, -34.0f } },
        { 4, { 60, 62, 63, 68 }, { -149.5f, -306.5f, -80.0f } },
        { 3, { 240, 243, 248 }, { 159.7f, -312.3f, -52.0f } },
        { 6, { 64, 65, 80, 304, 305, 310 }, { -74.2f, -231.2f, -146.7f } },
        { 5, { 246, 328, 330, 332, 339 }, { 80.8f, -238.4f, -168.8f } },
        { 6, { 141, 142, 143, 144, 146, 148 }, { -90.8f, -16.3f, -212.7f } },
        { 6, { 25, 26, 27, 28, 29, 31 }, { 90.8f, -25.0f, -234.0f } },
      } },
};

static const BossMap *boss_map(int hero, int bank, int n) {
    int i;

    for (i = 0; i < (int)SDL_arraysize(Bosses); i++) {
        if (Bosses[i].figure == hero && Bosses[i].bank == bank && Bosses[i].points == n) {
            return &Bosses[i];
        }
    }
    return NULL;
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
    const TemplateMap *map = hero <= 8 ? pack_template_map(hero, KIND_FOOT) : NULL;
    const BossMap *boss = boss_map(hero, bank, n);
    const RideParts *ride = remaster_ride(hero, bank);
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
    if ((map == NULL && boss == NULL && ride == NULL) || m->nbones == 0 || m->skin_bone == NULL || m->skin_share == NULL) {
        goto done;
    }
    if (ride != NULL) {
        why = "the points drawn aren't its riding model's";
        if (ride->corners != n) {
            goto done;
        }
        for (j = 0; j < JOINTS; j++) {
            memset(mid[j], 0, sizeof(mid[j]));
            p->nset[j] = ride->nset[j];
            p->set[j] = malloc(sizeof(short) * (size_t)(p->nset[j] + 1));
            if (p->set[j] == NULL) {
                goto done;
            }
            memcpy(p->set[j], ride->set[j], sizeof(short) * (size_t)p->nset[j]);
            for (k = 0; k < p->nset[j]; k++) {
                for (i = 0; i < 3; i++) {
                    mid[j][i] += ride->ref[p->set[j][k]][i] / (float)p->nset[j];
                }
            }
        }
        p->legless = ride->hidden || p->nset[J_FOOT] == 0 || p->nset[J_FOOT + 1] == 0;
        p->rides = ride->kind != KIND_MALLET && ride->kind != KIND_KEGS; /* (those stand) */
        for (k = 0; k < n; k++) {
            floor = ride->ref[k][1] > floor ? ride->ref[k][1] : floor;
        }
        top = floor - PackTemplateHeight[hero];
        goto bones;
    }
    if (boss != NULL) {
        for (j = 0; j < J_KNEE; j++) {
            p->nset[j] = boss->joint[j].n;
            p->set[j] = malloc(sizeof(short) * (size_t)(p->nset[j] + 1));
            if (p->set[j] == NULL) {
                goto done;
            }
            memcpy(p->set[j], boss->joint[j].at, sizeof(short) * (size_t)p->nset[j]);
            memcpy(mid[j], boss->joint[j].ref, sizeof(mid[j]));
        }
        memset(mid[J_KNEE], 0, sizeof(mid[0]) * (JOINTS - J_KNEE));
        floor = boss->floor;
        top = boss->top;
        p->legless = p->nset[J_FOOT] == 0;
        goto bones;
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
bones:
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

        if (p->legless && j >= 3) {
            /* (none's drawn: Oxide has four, by names of their own) */
            p->bone[B_UPPER + j * 2] = p->bone[B_UPPER + j * 2 + 1] = p->bone[B_PELVIS];
            continue;
        }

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
    if (floor - top < 1 || m->max[1] - m->min[1] < 1e-4f || (floor - mid[J_HIPS][1] < 1 && !p->legless) || pelvis[1] - m->min[1] < 1e-4f) {
        goto done;
    }
    p->k = (floor - top) / (m->max[1] - m->min[1]);
    p->foot = floor;
    p->my = m->min[1];
    p->mx = pelvis[0] - mid[J_HIPS][0] / p->k;
    p->mz = pelvis[2] + mid[J_HIPS][2] / p->k;
    if (p->rides) {
        /* as big as on foot against its own trunk (a rider's is drawn smaller, or bigger), its hips on the game's */
        const float *a = mid[J_SHOULDER], *b = mid[J_SHOULDER + 1], *h = mid[J_HIPS];
        float trunk = sqrtf(((a[0] + b[0]) / 2 - h[0]) * ((a[0] + b[0]) / 2 - h[0]) + ((a[1] + b[1]) / 2 - h[1]) * ((a[1] + b[1]) / 2 - h[1]) +
                            ((a[2] + b[2]) / 2 - h[2]) * ((a[2] + b[2]) / 2 - h[2]));
        float on_foot = map != NULL ? map->hips.y - (map->shoulder[0].y + map->shoulder[1].y) / 2 : trunk, big = on_foot > 1 ? trunk / on_foot : 1;

        big = big < 0.65f ? 0.65f : big > 1.1f ? 1.1f : big;
        p->k = PackTemplateHeight[hero] * big / (m->max[1] - m->min[1]);
        p->foot = mid[J_HIPS][1];
        p->my = pelvis[1];
        p->mx = pelvis[0] - mid[J_HIPS][0] / p->k;
        p->mz = pelvis[2] + mid[J_HIPS][2] / p->k;
    } else if (p->legless) {
        /* (from the hips up only: those are its floor) */
        p->k = (mid[J_HIPS][1] - top) / (m->max[1] - pelvis[1]);
        p->foot = mid[J_HIPS][1];
        p->my = pelvis[1];
        p->mx = pelvis[0] - mid[J_HIPS][0] / p->k;
        p->mz = pelvis[2] + mid[J_HIPS][2] / p->k;
    }
    for (j = 0; j < JOINTS; j++) {
        to_new(p, mid[j], p->ref[j]);
    }
    /* its hips rest at their own height, whatever the game's hero's legs are for its height */
    p->rise = p->legless || p->rides ? 1 : (pelvis[1] - p->my) / (p->ref[J_HIPS][1] - p->my);
    p->pos = malloc(sizeof(float) * 3 * (size_t)m->nvert);
    p->normal = malloc(sizeof(float) * 3 * (size_t)m->nvert);
    p->moves = malloc(sizeof(Move) * (size_t)m->nbones);
    ok = p->pos != NULL && p->normal != NULL && p->moves != NULL;
    p->curl = ok && ride != NULL ? curl_fingers(m) : NULL;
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

/* Whether a bone hangs from the hips, not from the chest and its arms */
static int below_hips(const RemasterMesh *m, int bone, int pelvis) {
    int i;

    for (i = bone; i >= 0 && i != pelvis; i = m->bone_parent[i]) {
        if (SDL_strcasestr(m->bone_name[i], "Spine2") != NULL || SDL_strcasestr(m->bone_name[i], "Clavicle") != NULL ||
            SDL_strcasestr(m->bone_name[i], "Neck") != NULL) {
            return 0;
        }
    }
    return 1;
}

/* Each of the model's points moved with its bones; one with none goes with `loose` */
static void skin(Pose *p, const RemasterMesh *m, int loose) {
    const Move *mv = p->moves;
    int i, k;

    for (i = 0; i < m->nvert; i++) {
        const unsigned char *bone = &m->skin_bone[i * 4], *share = &m->skin_share[i * 4];
        const float *q = &m->pos[i * 3], *nq = &m->normal[i * 3];
        float *o = &p->pos[i * 3], *no = &p->normal[i * 3];

        if (share[0] == 255 || share[0] + share[1] + share[2] + share[3] == 0) {
            const Move *one = share[0] == 255 ? &mv[bone[0]] : &mv[loose];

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
}

/* The middle of some of the game's points, in the bear's axes: his units are BEAR_K of the game's, and the two have one middle */
#define BEAR_K 400.0f
static void bear_mid(const SVECTOR *v, const short *at, int n, float out[3]) {
    int i;

    out[0] = out[1] = out[2] = 0;
    for (i = 0; i < n; i++) {
        out[0] += (float)v[at[i]].vx, out[1] -= (float)v[at[i]].vy, out[2] -= (float)v[at[i]].vz;
    }
    for (i = 0; i < 3; i++) {
        out[i] /= (float)n * BEAR_K;
    }
}
/* A turn that lifts what faces forward by so much */
static void pitch(float angle, float out[3][3]) {
    float c = cosf(angle), s = sinf(angle);

    midentity(out);
    out[1][1] = c, out[1][2] = s;
    out[2][1] = -s, out[2][2] = c;
}

/* The Bearminator (the game's 281 points; the machine he sits in is another model): Nitro-Fueled's bear goes on all fours, so he's
   sat up in the hatch: his chest raised, his forelegs his arms, their paws where the game's hands are, his head as the game's nods
   and is thrown back to laugh, his mouth open the more for that, and all behind his chest drawn to a point inside the machine. */
static int pose_bear(Pose *p, const RemasterMesh *m, const SVECTOR *v, int n) {
    enum { SPINE, HIND, NECK, HEAD, JAW, ARM, FORE = ARM + 2, PAW = FORE + 2, NAMED = PAW + 2 };
    static const char *const Name[NAMED] = { "Bone_Spine2", "Bone_Pelvis", "Bone_Neck", "Bone_Head", "Bone_Jaw", "Bone_R_Thigh", "Bone_L_Thigh",
                                             "Bone_R_Calf", "Bone_L_Calf", "Bone_R_Foot", "Bone_L_Foot" };
    static const short Back[] = { 50, 130, 66, 52, 197, 71, 202 }, Nose[] = { 223, 3, 5 };
    static const short Shoulder[2][2] = { { 128, 173 }, { 49, 79 } }, Hand[2][3] = { { 117, 118, 120 }, { 84, 85, 86 } };
    static const float InHatch[3] = { 0, 1500 / BEAR_K, -200 / BEAR_K }, Raised = 1.05f;
    float face[3][3], turn[3][3], trunk[3][3], neck[3][3], head[3][3], jaw[3][3], back[3], nose[3], shoulder[2][3], hand[3], chest[3], to[3],
        rest[3], up[3] = { 0, 1, 0 }, a[3], b[3], nod, l;
    Move *mv;
    uint8_t *driven;
    int bone[NAMED], i, k, s;

    if (p->mesh != m) {
        pose_free(p);
        p->tried = 1;
        p->mesh = m;
        p->pos = malloc(sizeof(float) * 3 * (size_t)m->nvert);
        p->normal = malloc(sizeof(float) * 3 * (size_t)m->nvert);
        p->moves = malloc(sizeof(Move) * (size_t)(m->nbones + 1));
        p->ok = p->pos != NULL && p->normal != NULL && p->moves != NULL && m->skin_bone != NULL;
        for (i = 0; i < NAMED; i++) {
            p->ok = p->ok && bone_named(m, Name[i]) >= 0;
        }
        if (!p->ok) {
            fprintf(stderr, "remaster: the bear can't be posed: he stays the game's\n");
        }
    }
    if (!p->ok || n != 281) {
        return 0;
    }
    for (i = 0; i < NAMED; i++) {
        bone[i] = bone_named(m, Name[i]);
    }
    mv = p->moves;
    bear_mid(v, Back, 7, back);
    bear_mid(v, Nose, 3, nose);
    bear_mid(v, Shoulder[0], 2, shoulder[0]);
    bear_mid(v, Shoulder[1], 2, shoulder[1]);
    vsub(shoulder[1], shoulder[0], a);
    if (!lie(up, a, face)) {
        midentity(face);
    }
    /* his chest: as high as the game's shoulders, less how thick his are over their joints */
    pitch(Raised, turn);
    mmul(face, turn, trunk);
    for (i = 0; i < 3; i++) {
        chest[i] = (shoulder[0][i] + shoulder[1][i]) / 2;
        rest[i] = (m->bone_at[bone[ARM] * 3 + i] + m->bone_at[bone[ARM + 1] * 3 + i]) / 2;
    }
    chest[0] *= 0.5f;
    chest[1] -= 0.75f;
    move_set(&mv[bone[SPINE]], trunk, rest, chest);
    /* how far his head's lifted: the game's nose from the back of its head, which looks down a little at rest */
    vsub(nose, back, a);
    l = sqrtf(a[0] * a[0] + a[2] * a[2]);
    nod = atan2f(a[1], l > 1e-4f ? l : 1e-4f) + 0.25f;
    pitch(nod, turn);
    mmul(face, turn, head);
    pitch((nod + Raised) / 2, turn);
    mmul(face, turn, neck);
    move_point(&mv[bone[SPINE]], &m->bone_at[bone[NECK] * 3], to);
    move_set(&mv[bone[NECK]], neck, &m->bone_at[bone[NECK] * 3], to);
    move_point(&mv[bone[NECK]], &m->bone_at[bone[HEAD] * 3], to);
    move_set(&mv[bone[HEAD]], head, &m->bone_at[bone[HEAD] * 3], to);
    l = nod < 0 ? 0 : nod > 0.8f ? 1 : nod / 0.8f;
    pitch(-0.1f - 0.35f * l, turn);
    mmul(head, turn, jaw);
    move_point(&mv[bone[HEAD]], &m->bone_at[bone[JAW] * 3], to);
    move_set(&mv[bone[JAW]], jaw, &m->bone_at[bone[JAW] * 3], to);
    for (s = 0; s < 2; s++) {
        const float *top = &m->bone_at[bone[ARM + s] * 3], *elbow = &m->bone_at[bone[FORE + s] * 3], *paw = &m->bone_at[bone[PAW + s] * 3];
        float upper[3][3], fore[3][3], swung[3][3], root[3], bent[3], hint[3] = { s == 0 ? -1.0f : 1.0f, 0, -0.4f }, l1, l2;

        move_point(&mv[bone[SPINE]], top, root);
        bear_mid(v, Hand[s], 3, hand);
        vsub(elbow, top, a);
        l1 = sqrtf(vdot(a, a));
        vsub(paw, elbow, b);
        l2 = sqrtf(vdot(b, b));
        mapply(face, hint, hint);
        two_bone(root, hand, l1, l2, hint, bent);
        memcpy(upper, face, sizeof(upper));
        vsub(bent, root, b);
        if (vunit(a) && vunit(b)) {
            mapply(face, a, a);
            swing(a, b, swung);
            mmul(swung, face, upper);
        }
        move_set(&mv[bone[ARM + s]], upper, top, root);
        memcpy(fore, upper, sizeof(fore));
        vsub(paw, elbow, a);
        vsub(hand, bent, b);
        if (vunit(a) && vunit(b)) {
            mapply(upper, a, a);
            swing(a, b, swung);
            mmul(swung, upper, fore);
        }
        move_set(&mv[bone[FORE + s]], fore, elbow, bent);
        move_set(&mv[bone[PAW + s]], face, paw, hand);
    }
    driven = calloc((size_t)m->nbones, 1);
    if (driven == NULL) {
        return 0;
    }
    for (i = 0; i < NAMED; i++) {
        driven[bone[i]] = 1;
    }
    memset(mv[bone[HIND]].m, 0, sizeof(mv[0].m));
    memcpy(mv[bone[HIND]].t, InHatch, sizeof(mv[0].t));
    for (i = 0; i < m->nbones; i++) {
        if (!driven[i]) {
            k = m->bone_parent[i];
            mv[i] = mv[k < 0 || k == bone[HIND] || !(k == bone[SPINE] || i > bone[SPINE]) ? bone[HIND] : k];
        }
    }
    free(driven);
    skin(p, m, bone[SPINE]);
    return 1;
}

static float Facing[REMASTER_POSE_SLOTS];

void remaster_pose_facing(int slot, float facing) {
    if (slot >= 0 && slot < REMASTER_POSE_SLOTS) {
        Facing[slot] = facing;
    }
}

int remaster_pose(int slot, int hero, int bank, const RemasterMesh *m, const SVECTOR *v, int n, RemasterPosed *out) {
    Pose *p;
    float now[JOINTS][3], trunk[3][3], was[3][3], is[3][3], yaw[3][3], head[3][3], a[3], b[3], up[3], across[3], to[3], l;
    const float *pelvis;
    uint8_t *driven;
    Move *mv;
    int j, k, i, s;
    float seconds = (float)((double)(platform_vblanks() % 21600000) / 60.0);
    RemasterEyes eyes;

    memset(&eyes, 0, sizeof(eyes));
    if (slot < 0 || slot >= REMASTER_POSE_SLOTS || m == NULL || v == NULL || n <= 0) {
        return 0;
    }
    p = &Poses[slot];
    if (hero == REMASTER_BEAR) {
        if (!pose_bear(p, m, v, n)) {
            return 0;
        }
        out->pos = p->pos;
        out->normal = p->normal;
        out->k = BEAR_K;
        out->mx = out->mz = out->my = out->foot = 0;
        return 1;
    }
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
        /* its eyes go ahead of its head: the way that's turning, eased */
        {
            float side = atan2f(sinf(atan2f(head[0][2], head[2][2]) + Facing[slot]), cosf(atan2f(head[0][2], head[2][2]) + Facing[slot])), by = side - p->side, t = seconds - p->shown;

            by = by > 3.14159265f ? by - 6.2831853f : by < -3.14159265f ? by + 6.2831853f : by;
            if (t > 0 && t < 0.5f) {
                by = by / t / 3;
                by = by < -1 ? -1 : by > 1 ? 1 : by;
                p->turning += (by - p->turning) * (t * 8 < 1 ? t * 8 : 1);
            } else if (t != 0) {
                p->turning = 0;
            }
            p->side = side;
            remaster_eyes_at(hero, slot, seconds, p->turning, 0, &eyes);
        }
    }
    for (s = 0; s < 2; s++) {
        const float *shoulder = &m->bone_at[p->bone[B_UPPER + s] * 3], *elbow = &m->bone_at[p->bone[B_FORE + s] * 3];
        const float *hand = &m->bone_at[p->bone[B_HAND + s] * 3], *hip = &m->bone_at[p->bone[B_THIGH + s] * 3];
        const float *knee = &m->bone_at[p->bone[B_CALF + s] * 3], *ankle = &m->bone_at[p->bone[B_FOOT + s] * 3];
        const float *toe = &m->bone_at[p->bone[B_TOE + s] * 3];
        float upper[3][3], fore[3][3], thigh[3][3], calf[3][3], turn[3][3], at[3], bent[3], foot[3], front[3] = { 0, 0, 1 }, l1, l2;

        if (p->rides) {
            /* what it holds is where the game's hero's hand is: its hand's put there, its elbow bent the game's way */
            float root[3], wrist[3], hint[3], along[3], la, lb, t;

            float palm[3];

            /* (its palm's put there, not its wrist: a bone of its own, or most of the way to its middle finger) */
            for (i = 0; i < m->nbones; i++) {
                if (m->bone_parent[i] == p->bone[B_HAND + s] && finger(m, i) == 2) {
                    palm[0] = hand[0] * 0.35f + m->bone_at[i * 3] * 0.65f;
                    palm[1] = hand[1] * 0.35f + m->bone_at[i * 3 + 1] * 0.65f;
                    palm[2] = hand[2] * 0.35f + m->bone_at[i * 3 + 2] * 0.65f;
                    hand = palm;
                    break;
                }
            }
            for (i = 0; i < m->nbones; i++) {
                if (m->bone_parent[i] == p->bone[B_HAND + s] && strstr(m->bone_name[i], "_HandAttach") != NULL) {
                    hand = &m->bone_at[i * 3];
                }
            }

            move_point(&mv[p->bone[B_PELVIS]], shoulder, root);
            memcpy(wrist, now[J_HAND + s], sizeof(wrist));
            vsub(elbow, shoulder, a);
            la = sqrtf(vdot(a, a));
            vsub(hand, elbow, b);
            lb = sqrtf(vdot(b, b));
            vsub(wrist, root, along);
            vsub(now[J_ELBOW + s], now[J_SHOULDER + s], hint);
            if (vunit(along)) {
                t = vdot(hint, along);
                hint[0] -= along[0] * t, hint[1] -= along[1] * t, hint[2] -= along[2] * t;
            }
            if (sqrtf(vdot(hint, hint)) < 0.1f * la) {
                hint[0] = s == 0 ? -0.6f : 0.6f, hint[1] = -0.6f, hint[2] = -0.5f;
                mapply(trunk, hint, hint);
            }
            two_bone(root, wrist, la, lb, hint, bent);
            memcpy(upper, trunk, sizeof(upper));
            vsub(bent, root, b);
            if (vunit(a) && vunit(b)) {
                mapply(trunk, a, a);
                swing(a, b, turn);
                mmul(turn, trunk, upper);
            }
            move_set(&mv[p->bone[B_UPPER + s]], upper, shoulder, root);
            driven[p->bone[B_UPPER + s]] = 1;
            memcpy(fore, upper, sizeof(fore));
            vsub(hand, elbow, a);
            vsub(wrist, bent, b);
            if (vunit(a) && vunit(b)) {
                mapply(upper, a, a);
                swing(a, b, turn);
                mmul(turn, upper, fore);
            }
            move_set(&mv[p->bone[B_FORE + s]], fore, elbow, bent);
            driven[p->bone[B_FORE + s]] = 1;
            goto leg;
        }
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
            if (wrist[1] < low && !p->legless) {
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
    leg:
        if (p->legless) {
            continue;
        }
        /* a leg: from where the trunk has its hip to the game's foot's place, which is its toes' (as high off the floor as
           they rest, and as much more as the game's foot is off its own) */
        move_point(&mv[p->bone[B_PELVIS]], hip, at);
        vsub(ankle, toe, a);
        mapply(yaw, a, a);
        foot[0] = now[J_FOOT + s][0] + a[0];
        foot[1] = toe[1] + (now[J_FOOT + s][1] - p->ref[J_FOOT + s][1]) + a[1];
        foot[2] = now[J_FOOT + s][2] + a[2];
        if (p->rides) {
            /* (its ankle, or its shoe on a peg, where the game's is) */
            memcpy(foot, now[J_FOOT + s], sizeof(foot));
            foot[1] += p->nset[J_KNEE + s] > 0 ? 0 : a[1] * 0.5f;
        }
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
        if (p->legless && !driven[i] && m->bone_at[i * 3 + 1] < pelvis[1] - 0.01f && below_hips(m, i, p->bone[B_PELVIS])) {
            /* what hangs from the hips (a leg, a coat's skirts, a tail) isn't drawn: its faces go to a point inside them */
            memset(mv[i].m, 0, sizeof(mv[i].m));
            memcpy(mv[i].t, now[J_HIPS], sizeof(mv[i].t));
        } else if (!driven[i]) {
            const float *c = p->curl != NULL ? p->curl[i] : NULL;
            float eye[3][3], mid[3], go[3];

            mv[i] = mv[m->bone_parent[i]];
            if (remaster_eye_bone(m, i, &eyes, eye, mid, go)) {
                float at[3], all[3][3], by[3] = { mid[0] + go[0], mid[1] + go[1], mid[2] + go[2] };

                move_point(&mv[i], by, at);
                mmul(mv[i].m, eye, all);
                move_set(&mv[i], all, mid, at);
            } else if (c != NULL && c[3] != 0) {
                float cs = cosf(c[3]), sn = sinf(c[3]), r = 1 - cs, at[3], all[3][3];
                const float bend[3][3] = { { cs + c[0] * c[0] * r, c[0] * c[1] * r - c[2] * sn, c[0] * c[2] * r + c[1] * sn },
                                           { c[1] * c[0] * r + c[2] * sn, cs + c[1] * c[1] * r, c[1] * c[2] * r - c[0] * sn },
                                           { c[2] * c[0] * r - c[1] * sn, c[2] * c[1] * r + c[0] * sn, cs + c[2] * c[2] * r } };

                move_point(&mv[i], &m->bone_at[i * 3], at);
                mmul(mv[i].m, bend, all);
                move_set(&mv[i], all, &m->bone_at[i * 3], at);
            }
        }
    }
    p->shown = seconds;
    free(driven);
    skin(p, m, p->bone[B_PELVIS]);
    out->pos = p->pos;
    out->normal = p->normal;
    out->k = p->k;
    out->mx = p->mx;
    out->mz = p->mz;
    out->my = p->my;
    out->foot = p->foot;
    return 1;
}
