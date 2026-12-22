/* The game's own shape with one of Nitro-Fueled's surfaces on it ("skin=", model.h): for what must keep its shape to be played on (a
 * round floor, a deck with a piece gone, one that melts or tilts), which a sheet or a model of the other game's can't stand in for.
 * The game's faces, as it draws them this frame, become a model of the layer's: its picture laid over them from above on what faces up
 * and from the side on what doesn't, so many of the game's units to a copy, each face cut where one copy ends and the next begins (a
 * picture in the atlas can't repeat). It can lie as the game's own picture did instead ("own=": a kerb's stripes), or round the
 * middle ("round="), and a line can have only part of the floor, with a border of its own that wanders ("ring=", "edge="). */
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

/* A corner of a piece of a face: where it is, which way it faces, its place in the picture, its colour, and how far it is inside the
   part of the floor that the line has: past its near border and before its far one, and in its spots */
typedef struct {
    float at[3], n[3], u, v, c[3], in[4];
} Corner;

#define CELL 160.0f /* a face is cut this small where something changes across it (a border, its patches, a picture that goes round) */
enum { MOST_OUTLINE = 1024 };

/* The floor's outline: the edges of what faces up that no other such face has */
static float Outline[MOST_OUTLINE][4];
static int NumOutline;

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

/* A number of a corner's: its place (0 to 2), in the picture (U, V) or inside a border (IN, IN + 1) */
enum { U = 6, V, IN = 11 };

static float part_of(const Corner *c, int which) {
    return ((const float *)c)[which];
}

/* What of a polygon is on one side of a line across it (which: the number that's `at` along it; more: past it) */
static int cut_at(const Corner *in, int n, Corner *out, int which, float at, int more) {
    int i, m = 0;

    for (i = 0; i < n; i++) {
        const Corner *a = &in[i], *b = &in[(i + 1) % n];
        float da = part_of(a, which) - at, db = part_of(b, which) - at;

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

static int wanted(const RemasterFit *fit, const SkinFace *f, const float n[3]) {
    int k, i, red = 0, blue = 0, which = fit->skin_faces;

    if (fit->likes > 0) {
        for (i = 0; i < fit->likes; i++) {
            for (k = 0; k < 3 && abs((int)f->mean[k] - (int)(fit->like[i] >> (16 - k * 8) & 0xFF)) <= 2; k++) {
            }
            if (k == 3) {
                break;
            }
        }
        if (i == fit->likes) {
            return 0;
        }
    }
    if (which == REMASTER_SKIN_UP || which == REMASTER_SKIN_SIDES) {
        return (n[1] > 0.6f) == (which == REMASTER_SKIN_UP);
    }
    for (k = 0; k < 3; k++) {
        red += f->colour[k][0];
        blue += f->colour[k][2];
    }
    return which == REMASTER_SKIN_ALL || (red * 10 > blue * 13) == (which == REMASTER_SKIN_WARM);
}

static void find_outline(const SkinFace *faces, float (*normal)[3], int n) {
    int f, k, o, j;

    NumOutline = 0;
    for (f = 0; f < n; f++) {
        for (k = 0; k < 3 && normal[f][1] > 0.6f; k++) {
            const float *a = faces[f].at[k], *b = faces[f].at[(k + 1) % 3];
            int shared = 0;

            for (o = 0; o < n && !shared; o++) {
                for (j = 0; j < 3 && o != f && normal[o][1] > 0.6f && !shared; j++) {
                    /* (the next face along it runs the other way) */
                    shared = memcmp(faces[o].at[j], b, sizeof(float) * 3) == 0 && memcmp(faces[o].at[(j + 1) % 3], a, sizeof(float) * 3) == 0;
                }
            }
            if (!shared && NumOutline < MOST_OUTLINE) {
                float *e = Outline[NumOutline++];

                e[0] = a[0], e[1] = a[2], e[2] = b[0], e[3] = b[2];
            }
        }
    }
}

static float from_outline(float x, float z) {
    float best = 1e18f;
    int i;

    for (i = 0; i < NumOutline; i++) {
        const float *e = Outline[i];
        float dx = e[2] - e[0], dz = e[3] - e[1], l = dx * dx + dz * dz, t = l > 0 ? ((x - e[0]) * dx + (z - e[1]) * dz) / l : 0, px, pz;

        t = t < 0 ? 0 : t > 1 ? 1 : t;
        px = x - e[0] - dx * t;
        pz = z - e[1] - dz * t;
        best = px * px + pz * pz < best ? px * px + pz * pz : best;
    }
    return sqrtf(best);
}

/* How far inside a part's two borders a place is, each wandering */
static void inside(const float *from, float x, float z, float at, float in[2]) {
    float w = from[2] * ((remaster_noise(x / 420 + 5.3f, z / 420 + 1.9f) - 0.5f) * 1.5f + (remaster_noise(x / 110, z / 110) - 0.5f) * 0.5f);

    in[0] = from[0] > 0 ? at + w - from[0] : 1; /* (from the middle itself, or the very edge: nothing's cut there) */
    in[1] = from[1] - at - w;
}

static int add_cells(RemasterMesh *m, const Corner *poly, int n, int *rv, int *rt) {
    Corner part[32], cell[32], a[32], b[32];
    float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f }, x, y;
    int k;

    for (k = 0; k < n; k++) {
        const Corner *c = &poly[k];

        lo[0] = c->u < lo[0] ? c->u : lo[0], hi[0] = c->u > hi[0] ? c->u : hi[0];
        lo[1] = c->v < lo[1] ? c->v : lo[1], hi[1] = c->v > hi[1] ? c->v : hi[1];
    }
    if (hi[0] - lo[0] > 40 || hi[1] - lo[1] > 40) {
        return 1; /* (a size that makes no sense) */
    }
    /* (what's a hair past a copy's edge is that copy's) */
    for (y = floorf(lo[1] + 0.001f); y < hi[1] - 0.001f; y++) {
        int na = cut_at(poly, n, cell, V, y, 1), nr;

        na = cut_at(cell, na, part, V, y + 1, 0);
        for (x = floorf(lo[0] + 0.001f); na >= 3 && x < hi[0] - 0.001f; x++) {
            nr = cut_at(part, na, a, U, x, 1);
            nr = cut_at(a, nr, b, U, x + 1, 0);
            if (nr >= 3 && !add_piece(m, b, nr, x, y, rv, rt)) {
                return 0;
            }
        }
    }
    return 1;
}

int remaster_skin_make(RemasterMesh *m, const SkinFace *faces, int n, const RemasterMesh *picture, const RemasterFit *fit) {
    float (*normal)[3] = malloc(sizeof(*normal) * (size_t)(n > 0 ? n : 1));
    const float *box = fit->box, keep = fit->keep, size = fit->skin;
    float turn = fit->turn * 3.14159265f / 180, cs = cosf(turn), sn = sinf(turn);
    int f, k, i, j, rv = m->nvert, rt = m->ntri, ok = normal != NULL && size > 0;
    const int fine = fit->round > 0 || fit->ring[1] > 0 || fit->edge[1] > 0 || fit->spots[2] > 0 || fit->patch > 0 || fit->worn[0] > 0;

    /* (the model before's arrays are used again, and its pictures are the sheet's) */
    m->nvert = m->ntri = m->nparts = 0;
    m->images = picture->images;
    m->nimages = picture->nimages;
    for (f = 0; ok && f < n; f++) {
        face_normal(&faces[f], normal[f]);
    }
    if (ok && (fit->edge[1] > 0 || fit->worn[0] > 0)) {
        find_outline(faces, normal, n);
    }
    for (f = 0; ok && f < n; f++) {
        const float *fn = normal[f];
        Corner poly[3], row[32], cell[32], cut[32];
        int across = fabsf(fn[1]) <= 0.6f && fabsf(fn[0]) > fabsf(fn[2]) ? 2 : 0, along = fabsf(fn[1]) > 0.6f ? 2 : 1;
        float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f }, x, y;

        for (k = 0; k < 3; k++) {
            const float *p = faces[f].at[k];

            /* (the box is in the game's axes, its height up: its z is away from the eye) */
            if (p[0] < box[0] || p[0] > box[1] || p[1] < box[2] || p[1] > box[3] || -p[2] < box[4] || -p[2] > box[5]) {
                break;
            }
        }
        if (k < 3 || !wanted(fit, &faces[f], fn)) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            Corner *c = &poly[k];
            const float *p = faces[f].at[k];
            float u, v;

            memset(c, 0, sizeof(*c));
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
            c->at[1] += fit->raise;
            if (fit->own[0] > 0) {
                /* where the game's own picture has it: so many copies across and up its, or the other way round, or a band of it */
                u = faces[f].uv[k][fit->own[4] > 0];
                v = faces[f].uv[k][fit->own[4] <= 0];
                c->u = u * fit->own[0];
                c->v = fit->own[3] > fit->own[2] ? fit->own[2] + v * (fit->own[3] - fit->own[2]) : v * fit->own[1];
            } else {
                /* from above, or from whichever side it faces */
                u = p[across] / size;
                v = -p[along] / size;
                c->u = u * cs - v * sn;
                c->v = u * sn + v * cs;
            }
            p = c->at;
            lo[0] = p[across] < lo[0] ? p[across] : lo[0], hi[0] = p[across] > hi[0] ? p[across] : hi[0];
            lo[1] = p[along] < lo[1] ? p[along] : lo[1], hi[1] = p[along] > hi[1] ? p[along] : hi[1];
        }
        if (!fine) {
            ok = add_cells(m, poly, 3, &rv, &rt);
            continue;
        }
        for (y = floorf(lo[1] / CELL) * CELL; ok && y < hi[1]; y += CELL) {
            int na = cut_at(poly, 3, cell, along, y, 1);

            na = cut_at(cell, na, row, along, y + CELL, 0);
            for (x = floorf(lo[0] / CELL) * CELL; ok && na >= 3 && x < hi[0]; x += CELL) {
                int nr = cut_at(row, na, cut, across, x, 1);
                float first = 0;

                nr = cut_at(cut, nr, cell, across, x + CELL, 0);
                for (k = 0; k < nr; k++) {
                    Corner *c = &cell[k];
                    const float px = c->at[0], pz = c->at[2];
                    float away = 0, in[2];

                    if (fit->edge[1] > 0 || fit->worn[0] > 0) {
                        away = from_outline(px, pz);
                    }
                    c->in[0] = c->in[1] = c->in[2] = c->in[3] = 1;
                    if (fit->ring[1] > 0) {
                        inside(fit->ring, px, pz, sqrtf(px * px + pz * pz), c->in);
                    }
                    if (fit->edge[1] > 0) {
                        inside(fit->edge, px, pz, away, in);
                        c->in[0] = in[0] < c->in[0] || fit->ring[1] <= 0 ? in[0] : c->in[0];
                        c->in[1] = in[1] < c->in[1] || fit->ring[1] <= 0 ? in[1] : c->in[1];
                    }
                    if (fit->spots[2] > 0) {
                        const float s = fit->spots[2];
                        float w = remaster_noise(px / s + 2.7f, pz / s + 8.1f) * 0.75f + remaster_noise(px / s * 3.3f, pz / s * 3.3f) * 0.25f;

                        c->in[2] = fit->spots[0] > 0 ? w - fit->spots[0] : 1;
                        c->in[3] = fit->spots[1] < 1 ? fit->spots[1] - w : 1;
                    }
                    if (fit->round > 0) {
                        float t = atan2f(px, pz) / (2 * 3.14159265f);

                        /* (a cell across the back, where the turn ends, goes on past it) */
                        first = k == 0 ? t : first;
                        t += t - first > 0.5f ? -1 : t - first < -0.5f ? 1 : 0;
                        c->u = t * fit->round;
                        c->v = (along == 1 ? -c->at[1] : sqrtf(px * px + pz * pz)) / size;
                    }
                    if (fit->patch > 0) {
                        /* some of it a little darker, some warmer: no two parts of a floor are alike (ground_mesh's) */
                        float s = remaster_noise(px / 900 + 3.1f, pz / 900 + 7.3f) * 0.7f + remaster_noise(px / 320, pz / 320) * 0.3f - 0.5f;
                        float w = remaster_noise(px / 1200 + 11.7f, pz / 1200 + 5.9f) - 0.5f;

                        c->c[0] *= 1 + fit->patch * (s * 0.55f + w * 0.12f);
                        c->c[1] *= 1 + fit->patch * s * 0.55f;
                        c->c[2] *= 1 + fit->patch * (s * 0.55f - w * 0.16f);
                    }
                    if (away < fit->worn[0]) {
                        float w = 1 - away / fit->worn[0];

                        w = 1 - fit->worn[1] * w * w;
                        c->c[0] *= w, c->c[1] *= w, c->c[2] *= w;
                    }
                }
                for (k = 0; k < 4 && nr >= 3; k++) {
                    nr = cut_at(cell, nr, cut, IN + k, 0, 1);
                    memcpy(cell, cut, sizeof(*cell) * (size_t)nr);
                }
                ok = nr < 3 || add_cells(m, cell, nr, &rv, &rt);
            }
        }
    }
    free(normal);
    if (!ok || m->ntri == 0 || !remaster_mesh_add_part(m, 0, m->ntri, 0)) {
        return 0;
    }
    remaster_mesh_finish(m); /* (its extent. A floor's flat, which that takes for no model at all) */
    return 1;
}
