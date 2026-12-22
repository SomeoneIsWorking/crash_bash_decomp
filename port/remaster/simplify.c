/* A model with fewer triangles (model.h, remaster_mesh_simplify): Nitro-Fueled's largest scenery has up to 170,000 in one model, half a
 * frame's (gfx.c, MAX_TRIS), for a piece the size of a hand on the screen. Edges are collapsed, the one that changes the shape least
 * first, by the usual measure (Garland and Heckbert's quadrics: how far a point moves from the planes of the faces it stood for): a
 * point is moved onto a neighbour, never to a new place, so what it's coloured and textured by there is what the model had. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "model.h"

/* A sum of squared distances to planes, each by its weight: the symmetric 4 by 4 matrix's ten */
typedef struct {
    double a[10];
} Quadric;

static void quadric_add(Quadric *q, const double n[3], double d, double w) {
    q->a[0] += w * n[0] * n[0], q->a[1] += w * n[0] * n[1], q->a[2] += w * n[0] * n[2], q->a[3] += w * n[0] * d;
    q->a[4] += w * n[1] * n[1], q->a[5] += w * n[1] * n[2], q->a[6] += w * n[1] * d;
    q->a[7] += w * n[2] * n[2], q->a[8] += w * n[2] * d, q->a[9] += w * d * d;
}

static double quadric_at(const Quadric *q, const float *p) {
    double x = p[0], y = p[1], z = p[2];
    double e = q->a[0] * x * x + q->a[4] * y * y + q->a[7] * z * z + q->a[9] +
               2 * (q->a[1] * x * y + q->a[2] * x * z + q->a[3] * x + q->a[5] * y * z + q->a[6] * y + q->a[8] * z);

    return e > 0 ? e : 0;
}

static void cross_of(const float *a, const float *b, const float *c, double n[3]) {
    double u[3] = { (double)b[0] - a[0], (double)b[1] - a[1], (double)b[2] - a[2] };
    double v[3] = { (double)c[0] - a[0], (double)c[1] - a[1], (double)c[2] - a[2] };

    n[0] = u[1] * v[2] - u[2] * v[1];
    n[1] = u[2] * v[0] - u[0] * v[2];
    n[2] = u[0] * v[1] - u[1] * v[0];
}

typedef struct {
    float cost;
    uint32_t from, to;
} Collapse;

static int by_cost(const void *a, const void *b) {
    float x = ((const Collapse *)a)->cost, y = ((const Collapse *)b)->cost;

    return x < y ? -1 : x > y;
}

/* The model's points that stand in one place are one place: place[v] is each point's, the first point there */
static int find_places(const RemasterMesh *m, uint32_t *place) {
    size_t size = 1, i;
    uint32_t *table;
    int v;

    while (size < (size_t)m->nvert * 2) {
        size *= 2;
    }
    table = malloc(sizeof(uint32_t) * size);
    if (table == NULL) {
        return 0;
    }
    memset(table, 0xFF, sizeof(uint32_t) * size);
    for (v = 0; v < m->nvert; v++) {
        uint32_t h = 2166136261u;
        const uint8_t *b = (const uint8_t *)&m->pos[v * 3];

        for (i = 0; i < 12; i++) {
            h = (h ^ b[i]) * 16777619u;
        }
        for (i = (h ^ h >> 15) & (size - 1); table[i] != 0xFFFFFFFFu && memcmp(&m->pos[table[i] * 3], b, 12) != 0; i = (i + 1) & (size - 1)) {
        }
        if (table[i] == 0xFFFFFFFFu) {
            table[i] = (uint32_t)v;
        }
        place[v] = table[i];
    }
    free(table);
    return 1;
}

/* The faces round each place: those of place p are round[start[p]] to round[start[p + 1]] */
static void find_round(const RemasterMesh *m, const uint32_t *place, uint32_t *start, uint32_t *round) {
    int i, sum = 0;

    memset(start, 0, sizeof(uint32_t) * ((size_t)m->nvert + 2));
    for (i = 0; i < m->ntri * 3; i++) {
        start[place[m->tri[i]] + 2]++;
    }
    for (i = 2; i < m->nvert + 2; i++) {
        sum += (int)start[i];
        start[i] = (uint32_t)sum;
    }
    for (i = 0; i < m->ntri * 3; i++) {
        round[start[place[m->tri[i]] + 1]++] = (uint32_t)(i / 3);
    }
}

/* Whether the point at place u can be put at place v, and if so what each of its points becomes there: one a face that goes has at v,
   or itself, moved (the picture stretches a little: only if strict is off). No face may turn over. */
#define MAX_CORNERS 32
static int can_collapse(const RemasterMesh *m, const uint32_t *place, const uint32_t *start, const uint32_t *round, const uint8_t *gone,
                        uint32_t u, uint32_t v, int strict, uint32_t from[MAX_CORNERS], uint32_t to[MAX_CORNERS], int *n, int *dying) {
    uint32_t i;
    int k, j;

    *n = *dying = 0;
    for (i = start[u]; i < start[u + 1]; i++) {
        const uint32_t *t = &m->tri[round[i] * 3];
        uint32_t cu = 0, cv = 0;
        int has_v = 0;

        if (gone[round[i]]) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            if (place[t[k]] == u) {
                cu = t[k];
            } else if (place[t[k]] == v) {
                cv = t[k];
                has_v = 1;
            }
        }
        if (!has_v) {
            continue;
        }
        (*dying)++;
        for (j = 0; j < *n && from[j] != cu; j++) {
        }
        if (j < *n) {
            if (to[j] != cv) {
                return 0; /* two sides of a seam at v, and only one at u */
            }
        } else if (*n < MAX_CORNERS) {
            from[*n] = cu;
            to[(*n)++] = cv;
        } else {
            return 0;
        }
    }
    if (*dying == 0) {
        return 0; /* no longer neighbours */
    }
    for (i = start[u]; i < start[u + 1]; i++) {
        const uint32_t *t = &m->tri[round[i] * 3];
        const float *p[3], *q[3];
        double was[3], is[3], dot, a, b;
        uint32_t cu = 0;
        int has_v = 0;

        if (gone[round[i]]) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            p[k] = q[k] = &m->pos[place[t[k]] * 3];
            if (place[t[k]] == u) {
                q[k] = &m->pos[v * 3];
                cu = t[k];
            }
            has_v |= place[t[k]] == v;
        }
        if (has_v) {
            continue;
        }
        for (j = 0; j < *n && from[j] != cu; j++) {
        }
        if (j == *n) {
            if (strict || *n == MAX_CORNERS) {
                return 0;
            }
            from[*n] = cu;
            to[(*n)++] = cu;
        }
        cross_of(p[0], p[1], p[2], was);
        cross_of(q[0], q[1], q[2], is);
        dot = was[0] * is[0] + was[1] * is[1] + was[2] * is[2];
        a = was[0] * was[0] + was[1] * was[1] + was[2] * was[2];
        b = is[0] * is[0] + is[1] * is[1] + is[2] * is[2];
        if (a > 0 && (dot <= 0 || dot * dot < 0.09 * a * b || b < a * 1e-8)) {
            return 0;
        }
    }
    return 1;
}

/* Each face's plane into its three places' measures, and at an edge that's a border, or a seam of the picture or the shading (its two
   faces have points of their own there), a wall along it, so the edge keeps its line */
static void find_quadrics(const RemasterMesh *m, const uint32_t *place, const uint32_t *start, const uint32_t *round, Quadric *q) {
    int t, k, j;

    for (t = 0; t < m->ntri; t++) {
        const uint32_t *c = &m->tri[t * 3];
        const float *p[3];
        double n[3], len;

        for (k = 0; k < 3; k++) {
            p[k] = &m->pos[place[c[k]] * 3];
        }
        cross_of(p[0], p[1], p[2], n);
        len = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (len <= 0) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            n[k] /= len;
        }
        for (k = 0; k < 3; k++) {
            quadric_add(&q[place[c[k]]], n, -(n[0] * p[0][0] + n[1] * p[0][1] + n[2] * p[0][2]), len);
        }
        for (k = 0; k < 3; k++) {
            uint32_t a = c[k], b = c[(k + 1) % 3], i;
            int others = 0, same = 0;
            double e[3], w[3], wl;

            for (i = start[place[a]]; i < start[place[a] + 1]; i++) {
                const uint32_t *o = &m->tri[round[i] * 3];

                for (j = 0; j < 3 && round[i] != (uint32_t)t; j++) {
                    if (place[o[j]] == place[b] && place[o[(j + 1) % 3]] == place[a]) {
                        others++;
                        same += o[j] == b && o[(j + 1) % 3] == a;
                    }
                }
            }
            if (others == 1 && same == 1) {
                continue;
            }
            for (j = 0; j < 3; j++) {
                e[j] = (double)p[(k + 1) % 3][j] - p[k][j];
            }
            w[0] = e[1] * n[2] - e[2] * n[1];
            w[1] = e[2] * n[0] - e[0] * n[2];
            w[2] = e[0] * n[1] - e[1] * n[0];
            wl = sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
            if (wl <= 0) {
                continue;
            }
            for (j = 0; j < 3; j++) {
                w[j] /= wl;
            }
            for (j = 0; j < 2; j++) {
                quadric_add(&q[place[j == 0 ? a : b]], w, -(w[0] * p[k][0] + w[1] * p[k][1] + w[2] * p[k][2]), wl * wl * (others == 0 ? 8 : 1));
            }
        }
    }
}

/* The faces that are left, and the points they use, put together at the front of the arrays */
static void close_up(RemasterMesh *m, const uint8_t *gone, uint32_t *renumber) {
    int t, k, p, nt = 0, nv = 0, np = 0;

    for (p = 0; p < m->nparts; p++) {
        int first = nt;

        for (t = m->parts[p].first; t < m->parts[p].first + m->parts[p].count; t++) {
            if (!gone[t]) {
                memmove(&m->tri[nt * 3], &m->tri[t * 3], sizeof(uint32_t) * 3);
                nt++;
            }
        }
        if (nt > first) {
            m->parts[np].first = first;
            m->parts[np].count = nt - first;
            m->parts[np++].image = m->parts[p].image;
        }
    }
    m->nparts = np;
    m->ntri = nt;
    memset(renumber, 0, sizeof(uint32_t) * (size_t)m->nvert);
    for (k = 0; k < nt * 3; k++) {
        renumber[m->tri[k]] = 1;
    }
    for (k = 0; k < m->nvert; k++) {
        if (!renumber[k]) {
            continue;
        }
        memmove(&m->pos[nv * 3], &m->pos[k * 3], sizeof(float) * 3);
        memmove(&m->normal[nv * 3], &m->normal[k * 3], sizeof(float) * 3);
        memmove(&m->uv[nv * 2], &m->uv[k * 2], sizeof(float) * 2);
        m->rgba[nv] = m->rgba[k];
        if (m->skin_bone != NULL && m->skin_share != NULL) {
            memmove(&m->skin_bone[nv * 4], &m->skin_bone[k * 4], 4);
            memmove(&m->skin_share[nv * 4], &m->skin_share[k * 4], 4);
        }
        if (m->surface != NULL) {
            m->surface[nv] = m->surface[k];
        }
        renumber[k] = (uint32_t)nv++;
    }
    m->nvert = nv;
    for (k = 0; k < nt * 3; k++) {
        m->tri[k] = renumber[m->tri[k]];
    }
}

void remaster_mesh_simplify(RemasterMesh *m, int most) {
    size_t nv = (size_t)m->nvert, nt = (size_t)m->ntri;
    uint32_t *place, *start, *round;
    Quadric *q;
    Collapse *list;
    uint8_t *gone, *held;
    int pass, i, k, left = m->ntri, strict = 1, covered = 0;

    for (i = 0; i < m->nparts; i++) {
        covered += m->parts[i].count;
    }
    /* (every face is of one part) */
    if (m->ntri <= most || most <= 0 || covered != m->ntri) {
        return;
    }
    place = malloc(sizeof(uint32_t) * nv);
    start = malloc(sizeof(uint32_t) * (nv + 2));
    round = malloc(sizeof(uint32_t) * nt * 3);
    q = calloc(nv, sizeof(*q));
    list = malloc(sizeof(*list) * nv);
    gone = calloc(nt, 1);
    held = malloc(nv);
    if (place == NULL || start == NULL || round == NULL || q == NULL || list == NULL || gone == NULL || held == NULL || !find_places(m, place)) {
        goto done;
    }
    for (i = 0; i < m->ntri; i++) {
        const uint32_t *t = &m->tri[i * 3];

        /* (one with no area from the start) */
        if (place[t[0]] == place[t[1]] || place[t[1]] == place[t[2]] || place[t[2]] == place[t[0]]) {
            gone[i] = 1;
            left--;
        }
    }
    find_round(m, place, start, round);
    find_quadrics(m, place, start, round, q);
    /* in passes: each place's cheapest move, the cheapest of those first, and none next to one just made */
    for (pass = 0; pass < 200 && left > most; pass++) {
        int n = 0, made = 0, limit;

        if (pass > 0) {
            find_round(m, place, start, round);
        }
        for (i = 0; i < m->nvert; i++) {
            Collapse best = { 0, 0, 0 };
            uint32_t j;
            int any = 0;

            for (j = start[i]; j < start[i + 1]; j++) {
                const uint32_t *t = &m->tri[round[j] * 3];

                for (k = 0; k < 3 && !gone[round[j]]; k++) {
                    uint32_t to = place[t[k]];
                    const float *a = &m->pos[i * 3], *b = &m->pos[to * 3];
                    double d = 0;
                    float cost;
                    int c;

                    if (to == (uint32_t)i) {
                        continue;
                    }
                    for (c = 0; c < 3; c++) {
                        d += ((double)a[c] - b[c]) * ((double)a[c] - b[c]);
                    }
                    /* (on a flat face every move costs nothing: the shortest first, so its triangles stay even) */
                    cost = (float)(quadric_at(&q[i], b) + d * d * 1e-6);
                    if (!any || cost < best.cost) {
                        any = 1;
                        best.cost = cost;
                        best.from = (uint32_t)i;
                        best.to = to;
                    }
                }
            }
            if (any) {
                list[n++] = best;
            }
        }
        qsort(list, (size_t)n, sizeof(*list), by_cost);
        memset(held, 0, nv);
        limit = strict == 1 ? n / 3 + 1 : n;
        for (i = 0; i < n && left > most && (i < limit || made == 0); i++) {
            uint32_t u = list[i].from, v = list[i].to, from[MAX_CORNERS], to[MAX_CORNERS], j;
            int count, dying;

            if (held[u] || held[v] || !can_collapse(m, place, start, round, gone, u, v, strict, from, to, &count, &dying)) {
                continue;
            }
            for (j = start[u]; j < start[u + 1]; j++) {
                uint32_t *t = &m->tri[round[j] * 3];
                int c;

                if (gone[round[j]]) {
                    continue;
                }
                if (place[t[0]] == v || place[t[1]] == v || place[t[2]] == v) {
                    gone[round[j]] = 1;
                    left--;
                    continue;
                }
                for (k = 0; k < 3; k++) {
                    for (c = 0; c < count && t[k] != from[c]; c++) {
                    }
                    if (c < count) {
                        t[k] = to[c];
                    }
                }
            }
            for (k = 0; k < count; k++) {
                if (to[k] == from[k]) {
                    /* a point with none to become: itself, at the other's place */
                    memcpy(&m->pos[from[k] * 3], &m->pos[v * 3], sizeof(float) * 3);
                    if (m->skin_bone != NULL && m->skin_share != NULL) {
                        /* (and it moves with the bones that place does) */
                        memcpy(&m->skin_bone[from[k] * 4], &m->skin_bone[v * 4], 4);
                        memcpy(&m->skin_share[from[k] * 4], &m->skin_share[v * 4], 4);
                    }
                    place[from[k]] = v;
                }
            }
            for (k = 0; k < 10; k++) {
                q[v].a[k] += q[u].a[k];
            }
            held[u] = held[v] = 1;
            made++;
        }
        if (made * 50 < n || made == 0) {
            /* few more to be had so: then with a picture's or the shading's seams let slip */
            if (!strict && made == 0) {
                break;
            }
            strict = 0;
        }
    }
    close_up(m, gone, start);
done:
    free(place);
    free(start);
    free(round);
    free(q);
    free(list);
    free(gone);
    free(held);
}

static int piece_root(int *of, int v) {
    while (of[v] != v) {
        of[v] = of[of[v]];
        v = of[v];
    }
    return v;
}

static void piece_join(int *of, int a, int b) {
    a = piece_root(of, a);
    b = piece_root(of, b);
    if (a < b) {
        of[b] = a;
    } else {
        of[a] = b;
    }
}

void remaster_mesh_pieces(const RemasterMesh *m, int *of) {
    int size = 1, v, t;
    int *at;

    while (size < m->nvert * 2) {
        size *= 2;
    }
    at = malloc(sizeof(int) * (size_t)size);
    for (v = 0; v < m->nvert; v++) {
        of[v] = v;
    }
    if (at == NULL) {
        return;
    }
    memset(at, -1, sizeof(int) * (size_t)size);
    for (v = 0; v < m->nvert; v++) {
        uint32_t h = 2166136261u, k;
        uint32_t q[3];

        memcpy(q, &m->pos[v * 3], sizeof(q));
        for (k = 0; k < 3; k++) {
            h = (h ^ q[k]) * 16777619u;
            h ^= h >> 15;
        }
        for (h &= (uint32_t)size - 1; at[h] >= 0 && memcmp(&m->pos[at[h] * 3], q, sizeof(q)) != 0; h = (h + 1) & ((uint32_t)size - 1)) {
        }
        if (at[h] >= 0) {
            piece_join(of, at[h], v);
        } else {
            at[h] = v;
        }
    }
    for (t = 0; t < m->ntri; t++) {
        piece_join(of, (int)m->tri[t * 3], (int)m->tri[t * 3 + 1]);
        piece_join(of, (int)m->tri[t * 3], (int)m->tri[t * 3 + 2]);
    }
    for (v = 0; v < m->nvert; v++) {
        of[v] = piece_root(of, v);
    }
    free(at);
}
