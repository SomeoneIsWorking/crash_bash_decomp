/* A new hero's eyes (face.h). Nitro-Fueled's models rest with their lids half down, for that game's own moves to open them: left so, Crash looked
 * half asleep. Each lid has three bones along its edge and each eye one in its middle: a lid's turned about the line through that middle, across the
 * eye, so its edge slides over the ball, and the ball about its middle. */
#include <math.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "face.h"

static int named(const RemasterMesh *m, char side, const char *what) {
    char name[32];
    int i;

    SDL_snprintf(name, sizeof(name), "Bone_%c_%s", side, what);
    for (i = 0; i < m->nbones; i++) {
        if (SDL_strcasecmp(m->bone_name[i], name) == 0) {
            return i;
        }
    }
    return -1;
}

static void about(const float x[3], float angle, float out[3][3]) {
    float c = cosf(angle), s = sinf(angle), r = 1 - c;

    out[0][0] = c + x[0] * x[0] * r, out[0][1] = x[0] * x[1] * r - x[2] * s, out[0][2] = x[0] * x[2] * r + x[1] * s;
    out[1][0] = x[1] * x[0] * r + x[2] * s, out[1][1] = c + x[1] * x[1] * r, out[1][2] = x[1] * x[2] * r - x[0] * s;
    out[2][0] = x[2] * x[0] * r - x[1] * s, out[2][1] = x[2] * x[1] * r + x[0] * s, out[2][2] = c + x[2] * x[2] * r;
}

/* How high a point is round the eye from its middle, in radians up from straight out */
static float height_of(const float *p, const float *eye) {
    float out = sqrtf((p[0] - eye[0]) * (p[0] - eye[0]) + (p[2] - eye[2]) * (p[2] - eye[2]));

    return atan2f(p[1] - eye[1], out);
}

int remaster_eye_bone(const RemasterMesh *m, int b, const RemasterEyes *e, float turn[3][3], float at[3], float go[3]) {
    static const float RAD = 3.14159265f / 180;
    const char *name = m->bone_name[b], *what;
    int eye, in, out, k;
    float x[3], l, angle;
    char side;

    if (SDL_strncasecmp(name, "Bone_", 5) != 0 || (name[5] != 'L' && name[5] != 'R') || name[6] != '_') {
        return 0;
    }
    side = name[5];
    what = name + 7;
    if (SDL_strcasecmp(what, "eye") != 0 && SDL_strcasecmp(what, "surfPupil") != 0 && SDL_strcasecmp(what, "Pupil") != 0 && SDL_strcasecmp(what, "Iris") != 0 &&
        SDL_strncasecmp(what, "sclera", 6) != 0 && SDL_strcasestr(what, "brow") == NULL &&
        !(SDL_strncasecmp(what, "lid", 3) == 0 && what[3] >= '1' && what[3] <= '3' && what[4] == '_')) {
        return 0;
    }
    eye = named(m, side, "eyeRoot");
    in = named(m, side, "lidcrnr_in");
    out = named(m, side, "lidcrnr_out");
    if (eye < 0 || in < 0 || out < 0) {
        return 0;
    }
    memcpy(at, &m->bone_at[eye * 3], sizeof(float) * 3);
    go[0] = go[1] = go[2] = 0;
    if (SDL_strcasestr(what, "brow") != NULL) {
        for (k = 0; k < 9; k++) {
            turn[k / 3][k % 3] = k % 4 == 0;
        }
        go[1] = e->brow * ((m->bone_at[in * 3 + 2] + m->bone_at[out * 3 + 2]) / 2 - at[2]);
        return e->brow != 0;
    }
    if (SDL_strncasecmp(what, "lid", 3) != 0) {
        static const float Up[3] = { 0, 1, 0 }, Across[3] = { 1, 0, 0 };
        float one[3][3], two[3][3];
        int i, j;

        const int white = SDL_strncasecmp(what, "sclera", 6) == 0; /* (the white of an eye that's only its front: it stays) */

        /* the ball draws in under a shut lid, whose few points are a straight line across it */
        go[2] = -0.4f * e->shut * (m->bone_at[in * 3 + 2] + m->bone_at[out * 3 + 2] - at[2] * 2) / 2;
        about(Up, white ? 0 : (e->left - (at[0] > 0 ? e->in : -e->in)) * RAD, one);
        about(Across, white ? 0 : -e->up * RAD, two);
        for (i = 0; i < 3; i++) {
            for (j = 0; j < 3; j++) {
                turn[i][j] = one[i][0] * two[0][j] + one[i][1] * two[1][j] + one[i][2] * two[2][j];
            }
        }
        return 1;
    }
    /* across the eye from its right to its left (x up), so a turn the wrong way round is up */
    for (k = 0, l = 0; k < 3; k++) {
        x[k] = m->bone_at[out * 3 + k] - m->bone_at[in * 3 + k];
    }
    if (x[0] < 0) {
        x[0] = -x[0], x[1] = -x[1], x[2] = -x[2];
    }
    x[1] = 0;
    l = sqrtf(x[0] * x[0] + x[2] * x[2]);
    if (l <= 0) {
        return 0;
    }
    x[0] /= l, x[2] /= l;
    if (SDL_strcasecmp(what + 4, "_up") == 0) {
        char low[12];
        int under;

        SDL_snprintf(low, sizeof(low), "lid%c_low", what[3]);
        under = named(m, side, low);
        angle = e->upper * RAD;
        if (under >= 0) {
            float shut = height_of(&m->bone_at[under * 3], at) - height_of(&m->bone_at[b * 3], at);

            angle += (shut - angle) * e->shut;
        }
    } else {
        angle = e->lower * RAD * (1 - e->shut);
    }
    about(x, -angle, turn);
    return 1;
}

/* A number from 0 to 1 that's always the same for the same two */
static float chance(int a, int b) {
    uint32_t h = (uint32_t)a * 0x9E3779B1u ^ (uint32_t)b * 0x85EBCA77u;

    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return (float)(h >> 8) / 16777216.0f;
}

void remaster_eyes_at(int hero, int who, float seconds, float to_left, float to_up, RemasterEyes *e) {
    static const float Open[9][2] = { { 0, 0 }, { 23, -8 }, { 0, 0 }, { 2, 0 }, { 4, 0 }, { 14, -3 }, { 12, -3 }, { 15, -3 }, { 9, 0 } };
    int i = hero >= 1 && hero <= 8 ? hero : 0, turn;
    float t, from[2], to[2], k;

    memset(e, 0, sizeof(*e));
    e->upper = Open[i][0];
    e->lower = Open[i][1];
    if (hero == REMASTER_OXIDE) {
        e->upper = 10;
    }
    e->brow = i == 1 ? 0.3f : 0; /* (his are heavy, and the games look down on him) */
    e->in = i == 3 ? 5 : 0; /* (Cortex rests with his turned out) */
    /* a blink in every three seconds or so, now and then two */
    turn = (int)floorf(seconds / 3);
    t = seconds - (float)turn * 3 - chance(who * 7 + i, turn) * 2.3f;
    if (t > 0.26f && chance(who * 7 + i, turn + 5000) < 0.25f) {
        t -= 0.26f;
    }
    if (t > 0 && t < 0.2f) {
        e->shut = t < 0.07f ? t / 0.07f : t < 0.1f ? 1 : (0.2f - t) / 0.1f;
    }
    /* a look somewhere else every second and a half, quickly there and then held, and mostly the way it's turning */
    turn = (int)floorf(seconds / 1.5f);
    t = (seconds - (float)turn * 1.5f) / 0.1f;
    k = t < 1 ? t * t * (3 - 2 * t) : 1;
    from[0] = chance(who * 13 + i, turn - 1) * 2 - 1, from[1] = chance(who * 17 + i, turn - 1) * 2 - 1;
    to[0] = chance(who * 13 + i, turn) * 2 - 1, to[1] = chance(who * 17 + i, turn) * 2 - 1;
    e->left = (from[0] + (to[0] - from[0]) * k) * 5 + to_left * 7;
    e->up = (from[1] + (to[1] - from[1]) * k) * 3 + to_up * 5 - (i == 3 ? 6 : 0);
    e->left = e->left < -9 ? -9 : e->left > 9 ? 9 : e->left;
}
