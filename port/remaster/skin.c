/* The game's own shape with one of Nitro-Fueled's surfaces on it ("skin=", model.h): for what must keep its shape to be played on (a
 * round floor, a deck with a piece gone, one that melts or tilts), which a sheet or a model of the other game's can't stand in for.
 * The game's faces, as it draws them this frame, become a model of the layer's: its picture laid over them from above on what faces up
 * and from the side on what doesn't, so many of the game's units to a copy, each face cut where one copy ends and the next begins (a
 * picture in the atlas can't repeat). */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "skin.h"

#define SMOOTH 0.72f /* two faces' edge is rounded if they turn by less than this (the cosine), and else sharp */

static void face_normal(const SkinFace *f, float n[3]) {
    float u[3], v[3], l;
    int i;

    for (i = 0; i < 3; i++) {
        u[i] = f->at[1][i] - f->at[0][i];
        v[i] = f->at[2][i] - f->at[0][i];
    }
    n[0] = u[1] * v[2] - u[2] * v[1];
    n[1] = u[2] * v[0] - u[0] * v[2];
    n[2] = u[0] * v[1] - u[1] * v[0];
    l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l > 0) {
        n[0] /= l, n[1] /= l, n[2] /= l;
    }
}

/* A corner of a piece of a face: where it is, which way it faces, its place in the picture and its colour */
typedef struct {
    float at[3], n[3], u, v, c[3];
} Corner;

static Corner between(const Corner *a, const Corner *b, float t) {
    Corner o;
    const float *p = (const float *)a, *q = (const float *)b;
    float *r = (float *)&o;
    size_t i;

    for (i = 0; i < sizeof(o) / sizeof(float); i++) {
        r[i] = p[i] + (q[i] - p[i]) * t;
    }
    return o;
}

/* What of a polygon is on one side of a line across the picture (axis 0: u, 1: v; more: past it) */
static int cut_at(const Corner *in, int n, Corner *out, int axis, float at, int more) {
    int i, m = 0;

    for (i = 0; i < n; i++) {
        const Corner *a = &in[i], *b = &in[(i + 1) % n];
        float da = (axis ? a->v : a->u) - at, db = (axis ? b->v : b->u) - at;

        da = more ? da : -da;
        db = more ? db : -db;
        if (da >= 0) {
            out[m++] = *a;
        }
        if ((da > 0 && db < 0) || (da < 0 && db > 0)) {
            out[m++] = between(a, b, da / (da - db));
        }
    }
    return m;
}

static int add_piece(RemasterMesh *m, const Corner *c, int n, float iu, float iv, int *rv, int *rt) {
    int i, k;

    if (m->nvert + n > *rv || m->ntri + n - 2 > *rt) {
        *rv = (m->nvert + n) * 2;
        *rt = (m->ntri + n) * 2;
        if (!remaster_mesh_reserve(m, *rv, *rt)) {
            return 0;
        }
    }
    for (i = 0; i < n; i++) {
        int v = m->nvert + i;
        uint32_t rgba = 0xFF000000u;

        memcpy(&m->pos[v * 3], c[i].at, sizeof(float) * 3);
        memcpy(&m->normal[v * 3], c[i].n, sizeof(float) * 3);
        m->uv[v * 2] = c[i].u - iu;
        m->uv[v * 2 + 1] = c[i].v - iv;
        for (k = 0; k < 3; k++) {
            rgba |= (uint32_t)(c[i].c[k] < 0 ? 0 : c[i].c[k] > 255 ? 255 : c[i].c[k]) << (k * 8);
        }
        m->rgba[v] = rgba;
    }
    for (i = 1; i + 1 < n; i++) {
        m->tri[m->ntri * 3] = (uint32_t)m->nvert;
        m->tri[m->ntri * 3 + 1] = (uint32_t)(m->nvert + i);
        m->tri[m->ntri * 3 + 2] = (uint32_t)(m->nvert + i + 1);
        m->ntri++;
    }
    m->nvert += n;
    return 1;
}

static int wanted(int which, const SkinFace *f, const float n[3]) {
    int k, red = 0, blue = 0;

    if (which == REMASTER_SKIN_UP || which == REMASTER_SKIN_SIDES) {
        return (n[1] > 0.6f) == (which == REMASTER_SKIN_UP);
    }
    for (k = 0; k < 3; k++) {
        red += f->colour[k][0];
        blue += f->colour[k][2];
    }
    return which == REMASTER_SKIN_ALL || (red * 10 > blue * 13) == (which == REMASTER_SKIN_WARM);
}

int remaster_skin_make(RemasterMesh *m, const SkinFace *faces, int n, const RemasterMesh *picture, float size, float keep, int which,
                       const float box[6]) {
    float (*normal)[3] = malloc(sizeof(*normal) * (size_t)(n > 0 ? n : 1));
    int f, k, i, j, rv = m->nvert, rt = m->ntri, ok = normal != NULL && size > 0;

    /* (the model before's arrays are used again, and its pictures are the sheet's) */
    m->nvert = m->ntri = m->nparts = 0;
    m->images = picture->images;
    m->nimages = picture->nimages;
    for (f = 0; ok && f < n; f++) {
        face_normal(&faces[f], normal[f]);
    }
    for (f = 0; ok && f < n; f++) {
        const float *fn = normal[f];
        Corner poly[16], part[16], cell[16];
        float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f }, x, y;

        for (k = 0; k < 3; k++) {
            const float *p = faces[f].at[k];

            /* (the box is in the game's axes, its height up: its z is away from the eye) */
            if (p[0] < box[0] || p[0] > box[1] || p[1] < box[2] || p[1] > box[3] || -p[2] < box[4] || -p[2] > box[5]) {
                break;
            }
        }
        if (k < 3 || !wanted(which, &faces[f], fn)) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            Corner *c = &poly[k];
            const float *p = faces[f].at[k];

            memset(c->n, 0, sizeof(c->n));
            for (i = 0; i < n; i++) {
                const float *o = normal[i];

                if (o[0] * fn[0] + o[1] * fn[1] + o[2] * fn[2] < SMOOTH) {
                    continue;
                }
                for (j = 0; j < 3; j++) {
                    if (memcmp(faces[i].at[j], p, sizeof(float) * 3) == 0) {
                        c->n[0] += o[0], c->n[1] += o[1], c->n[2] += o[2];
                        break;
                    }
                }
            }
            memcpy(c->at, p, sizeof(c->at));
            x = sqrtf(c->n[0] * c->n[0] + c->n[1] * c->n[1] + c->n[2] * c->n[2]);
            for (j = 0; j < 3; j++) {
                c->n[j] = x > 0 ? c->n[j] / x : fn[j];
                /* the game's own colour there, as much as it's kept: 128 a part is its picture's as it is */
                c->c[j] = 255 * (1 - keep + keep * (float)faces[f].colour[k][j] / 128);
            }
            /* from above, or from whichever side it faces */
            if (fabsf(fn[1]) > 0.6f) {
                c->u = p[0] / size, c->v = -p[2] / size;
            } else if (fabsf(fn[0]) > fabsf(fn[2])) {
                c->u = p[2] / size, c->v = -p[1] / size;
            } else {
                c->u = p[0] / size, c->v = -p[1] / size;
            }
            lo[0] = c->u < lo[0] ? c->u : lo[0], hi[0] = c->u > hi[0] ? c->u : hi[0];
            lo[1] = c->v < lo[1] ? c->v : lo[1], hi[1] = c->v > hi[1] ? c->v : hi[1];
        }
        if (hi[0] - lo[0] > 40 || hi[1] - lo[1] > 40) {
            continue; /* (a size that makes no sense) */
        }
        for (y = floorf(lo[1]); y < hi[1]; y++) {
            int na = cut_at(poly, 3, part, 1, y, 1), nr;

            na = cut_at(part, na, cell, 1, y + 1, 0);
            memcpy(part, cell, sizeof(Corner) * (size_t)na);
            for (x = floorf(lo[0]); na >= 3 && x < hi[0]; x++) {
                Corner a[16], b[16];

                nr = cut_at(part, na, a, 0, x, 1);
                nr = cut_at(a, nr, b, 0, x + 1, 0);
                if (nr >= 3) {
                    ok = add_piece(m, b, nr, x, y, &rv, &rt);
                }
                if (!ok) {
                    break;
                }
            }
        }
    }
    free(normal);
    if (!ok || m->ntri == 0 || !remaster_mesh_add_part(m, 0, m->ntri, 0)) {
        return 0;
    }
    return remaster_mesh_finish(m);
}
