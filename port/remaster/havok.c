/* Nitro-Fueled's animations: its creatures' .hka files, which are Havok 2014's packed files (64-bit, low byte first). A file is a header,
 * three sections (the classes' names, their types, which are left out, and the data), and after the data its fixups: where each pointer
 * in it points, and which object is of which class. In the data are two skeletons (the first is only the moves' names, as its bones; the
 * second the creature's, often cut down to its first few bones), the moves (hkaSplineCompressedAnimation) and what
 * bone each of a move's tracks is for (hkaAnimationBinding).
 *
 * A move is in blocks of up to 256 frames. A block has four bytes a track saying how it's kept, then each track's place, turn and size:
 * a constant or a B-spline (its knots bytes, in frames), the places' and sizes' points 8 or 16 bits between two ends, the turns' four
 * numbers in 40 or 48 bits with the largest left out. Every frame is worked out as it's read.
 *
 * The files are the player's, but nothing in them is taken on trust: every read is checked against the file's end. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "havok.h"
#include "model.h"

typedef struct {
    const uint8_t *b;
    size_t size;
    uint32_t data, names;        /* where the two sections are */
    uint32_t local[2], global[2], object[2]; /* the data's fixups, each from and to, in the file */
    int bad;                     /* something was read past the end */
} File;

static uint32_t u32_at(File *f, size_t at) {
    if (at + 4 > f->size || at + 4 < at) {
        f->bad = 1;
        return 0;
    }
    return (uint32_t)f->b[at] | (uint32_t)f->b[at + 1] << 8 | (uint32_t)f->b[at + 2] << 16 | (uint32_t)f->b[at + 3] << 24;
}

static float f32_at(File *f, size_t at) {
    uint32_t v = u32_at(f, at);
    float x;

    memcpy(&x, &v, 4);
    return x > -1e9f && x < 1e9f ? x : 0; /* (nor any number that isn't one) */
}

static int u16_at(File *f, size_t at) {
    if (at + 2 > f->size || at + 2 < at) {
        f->bad = 1;
        return 0;
    }
    return f->b[at] | f->b[at + 1] << 8;
}

static int u8_at(File *f, size_t at) {
    if (at >= f->size) {
        f->bad = 1;
        return 0;
    }
    return f->b[at];
}

/* Where the pointer at that place of the data points, in the data, or 0 (nothing useful is at its start) */
static uint32_t to(File *f, uint32_t at) {
    uint32_t i;

    for (i = f->local[0]; i + 8 <= f->local[1]; i += 8) {
        if (u32_at(f, i) == at) {
            return u32_at(f, i + 4);
        }
    }
    for (i = f->global[0]; i + 12 <= f->global[1]; i += 12) {
        if (u32_at(f, i) == at) {
            return u32_at(f, i + 8);
        }
    }
    return 0;
}

static void name_at(File *f, uint32_t at, char out[32]) {
    int i;

    for (i = 0; i < 31 && at != 0 && (out[i] = (char)u8_at(f, (size_t)f->data + at + (size_t)i)) != 0; i++) {
    }
    out[i] = 0;
}

/* The nth object of a class, or 0 */
static uint32_t object_of(File *f, const char *class, int n) {
    uint32_t i;
    size_t len = strlen(class) + 1;

    for (i = f->object[0]; i + 12 <= f->object[1]; i += 12) {
        size_t at = (size_t)f->names + u32_at(f, i + 8);

        if (at + len <= f->size && memcmp(&f->b[at], class, len) == 0 && n-- == 0) {
            return u32_at(f, i);
        }
    }
    return 0;
}

static int open_file(File *f, const uint8_t *b, size_t size) {
    size_t at;

    memset(f, 0, sizeof(*f));
    f->b = b;
    f->size = size;
    if (size < 64 || u32_at(f, 0) != 0x57E0E057 || u32_at(f, 4) != 0x10C0C010 || u8_at(f, 16) != 8 || u32_at(f, 20) != 3) {
        return 0;
    }
    at = 64 + (size_t)u16_at(f, 62);
    f->names = u32_at(f, at + 20);
    at += 128;
    f->data = u32_at(f, at + 20);
    f->local[0] = f->data + u32_at(f, at + 24);
    f->local[1] = f->global[0] = f->data + u32_at(f, at + 28);
    f->global[1] = f->object[0] = f->data + u32_at(f, at + 32);
    f->object[1] = f->data + u32_at(f, at + 36);
    return !f->bad && f->local[0] <= f->local[1] && f->global[0] <= f->global[1] && f->object[0] <= f->object[1] && f->object[1] <= size;
}

/* --- a block's curves --- */

#define MOST_POINTS 300
typedef struct {
    int n, degree; /* its points, one for a constant */
    float at[MOST_POINTS][4];
    uint8_t knot[MOST_POINTS + 8];
} Curve;

static void curve_at(const Curve *c, float t, int size, float *out) {
    float basis[5] = { 1, 0, 0, 0, 0 };
    int span, lo, hi, i, j, k, p = c->degree, n = c->n - 1;

    if (c->n <= 1) {
        memcpy(out, c->at[0], sizeof(float) * (size_t)size);
        return;
    }
    if (t >= c->knot[n + 1]) {
        span = n;
    } else {
        for (lo = p, hi = n + 1; hi - lo > 1;) {
            span = (lo + hi) / 2;
            if (t < c->knot[span]) {
                hi = span;
            } else {
                lo = span;
            }
        }
        span = lo;
    }
    for (i = 1; i <= p; i++) {
        for (j = i - 1; j >= 0; j--) {
            float width = (float)(c->knot[span + i - j] - c->knot[span - j]);
            float a = width > 0 ? (t - (float)c->knot[span - j]) / width : 0, v = basis[j] * a;

            basis[j + 1] += basis[j] - v;
            basis[j] = v;
        }
    }
    for (k = 0; k < size; k++) {
        out[k] = 0;
        for (j = 0; j <= p; j++) {
            out[k] += basis[j] * c->at[span - j][k];
        }
    }
}

static size_t even(size_t at, size_t base, size_t to_a) {
    return base + (at - base + to_a - 1) / to_a * to_a;
}

/* A curve's start: how many points, of what degree, and its knots */
static size_t curve_head(File *f, size_t at, Curve *c) {
    int i;

    c->n = u16_at(f, at) + 1;
    c->degree = u8_at(f, at + 2);
    if (c->n > MOST_POINTS || c->degree < 1 || c->degree > 3 || c->degree >= c->n) {
        f->bad = 1;
        c->n = 1;
        return at;
    }
    at += 3;
    for (i = 0; i < c->n + c->degree + 1; i++) {
        c->knot[i] = (uint8_t)u8_at(f, at++);
    }
    return at;
}

/* Three numbers' curve (a place or a size): which are constant (type's bits 0 to 2) or on a spline (4 to 6), the rest as given */
static size_t vector_curve(File *f, size_t at, size_t base, int type, int wide, float other, Curve *c) {
    float from[3], range[3];
    int i, k;

    c->n = 1;
    for (k = 0; k < 3; k++) {
        c->at[0][k] = other;
    }
    if ((type & 0x70) == 0) {
        for (k = 0; k < 3; k++) {
            if (type >> k & 1) {
                c->at[0][k] = f32_at(f, at);
                at += 4;
            }
        }
        return even(at, base, 4);
    }
    at = even(curve_head(f, at, c), base, 4);
    for (k = 0; k < 3; k++) {
        from[k] = other;
        range[k] = 0;
        if (type >> (4 + k) & 1) {
            from[k] = f32_at(f, at);
            range[k] = f32_at(f, at + 4) - from[k];
            at += 8;
        } else if (type >> k & 1) {
            from[k] = f32_at(f, at);
            at += 4;
        }
    }
    for (i = 0; i < c->n; i++) {
        for (k = 0; k < 3; k++) {
            float part = 0;

            if (type >> (4 + k) & 1) {
                part = wide ? (float)u16_at(f, at) / 65535 : (float)u8_at(f, at) / 255;
                at += wide ? 2 : 1;
            }
            c->at[i][k] = from[k] + range[k] * part;
        }
    }
    return even(at, base, 4);
}

/* A turn: three of its four numbers, the largest left out, and which that is; in 40 bits or 48 */
static void turn_at(File *f, size_t at, int kind, float q[4]) {
    float v[3], w;
    int i, k, big, minus;

    if (kind == 1) {
        uint64_t x = u32_at(f, at) | (uint64_t)u8_at(f, at + 4) << 32;

        for (i = 0; i < 3; i++) {
            v[i] = (float)((int)(x >> (12 * i) & 0xFFF) - 2047) * 0.000345436f;
        }
        big = (int)(x >> 36 & 3);
        minus = (int)(x >> 38 & 1);
    } else {
        int x[3] = { u16_at(f, at), u16_at(f, at + 2), u16_at(f, at + 4) };

        for (i = 0; i < 3; i++) {
            v[i] = (float)((x[i] & 0x7FFF) - 16383) * 0.000043161f;
        }
        big = (x[1] >> 14 & 2) | (x[0] >> 15 & 1);
        minus = x[2] >> 15;
    }
    w = 1 - v[0] * v[0] - v[1] * v[1] - v[2] * v[2];
    w = w > 0 ? sqrtf(w) : 0;
    for (i = k = 0; i < 4; i++) {
        q[i] = i == big ? (minus ? -w : w) : v[k++];
    }
}

static size_t turn_curve(File *f, size_t at, size_t base, int type, int kind, Curve *c) {
    size_t size = kind == 1 ? 5 : 6, step = kind == 1 ? 1 : 2;
    int i;

    c->n = 1;
    c->at[0][0] = c->at[0][1] = c->at[0][2] = 0;
    c->at[0][3] = 1;
    if (type == 0) {
        return at;
    }
    if (kind != 1 && kind != 2) {
        f->bad = 1; /* (the other ways of keeping one aren't used in that game's files) */
        return at;
    }
    if (type & 0xF0) {
        at = curve_head(f, at, c);
    }
    at = even(at, base, step);
    for (i = 0; i < c->n && !f->bad; i++) {
        turn_at(f, at, kind, c->at[i]);
        at += size;
    }
    return even(at, base, 4);
}

/* --- a move --- */

/* What bone a track is for: the binding says which of the skeleton's, but many files' skeletons are cut down to their first bones, and
   the rest of their tracks are all bound to one that isn't the creature's ("BehaviorHack") */
static void track_name(File *f, uint32_t skeleton, int bone, char out[32]) {
    out[0] = 0;
    if (bone >= 0 && bone < (int)u32_at(f, (size_t)f->data + skeleton + 48)) {
        name_at(f, to(f, to(f, skeleton + 40) + (uint32_t)bone * 16), out);
        if (strcmp(out, "BehaviorHack") == 0) {
            out[0] = 0;
        }
    }
}

static int read_move(File *f, RemasterMove *m, uint32_t a) {
    size_t base = (size_t)f->data + a, data;
    int tracks = (int)u32_at(f, base + 20), blocks = (int)u32_at(f, base + 60), most = (int)u32_at(f, base + 64), masks = (int)u32_at(f, base + 68);
    int block, t, i, n, bound = 0;
    uint32_t offsets = to(f, a + 88), bones = 0, skeleton = object_of(f, "hkaSkeleton", 1);
    Curve *c;

    m->seconds = f32_at(f, base + 16);
    m->frames = (int)u32_at(f, base + 56);
    data = (size_t)f->data + to(f, a + 152);
    for (i = 0; (n = (int)object_of(f, "hkaAnimationBinding", i)) != 0; i++) {
        if (to(f, (uint32_t)n + 24) == a) {
            bones = to(f, (uint32_t)n + 32);
            bound = (int)u32_at(f, (size_t)f->data + (size_t)n + 40);
            break;
        }
    }
    if (f->bad || m->frames < 1 || m->frames > 4000 || tracks < 1 || tracks > 255 || blocks < 1 || most < 2 || masks < tracks * 4 || m->seconds <= 0 ||
        bound < tracks || skeleton == 0) {
        return 0;
    }
    m->tracks = tracks;
    m->name = calloc((size_t)tracks, sizeof(*m->name));
    m->pose = calloc((size_t)m->frames * (size_t)tracks * 7, sizeof(float));
    c = malloc(sizeof(*c) * 3);
    if (m->name == NULL || m->pose == NULL || c == NULL) {
        free(c);
        return 0;
    }
    for (t = 0; t < tracks; t++) {
        track_name(f, skeleton, u16_at(f, (size_t)f->data + bones + (size_t)t * 2), m->name[t]);
    }
    for (block = 0; block < blocks && !f->bad; block++) {
        size_t from = data + u32_at(f, (size_t)f->data + offsets + (size_t)block * 4), at = from + (size_t)masks;

        for (t = 0; t < tracks && !f->bad; t++) {
            size_t mask = from + (size_t)t * 4;
            int kinds = u8_at(f, mask);

            at = vector_curve(f, at, from, u8_at(f, mask + 1), kinds & 3, 0, &c[0]);
            at = turn_curve(f, at, from, u8_at(f, mask + 2), kinds >> 2 & 15, &c[1]);
            at = vector_curve(f, at, from, u8_at(f, mask + 3), kinds >> 6 & 3, 1, &c[2]);
            for (i = 0; i < most && !f->bad; i++) {
                int frame = block * (most - 1) + i;
                float *o, l;

                if (frame >= m->frames) {
                    break;
                }
                o = &m->pose[((size_t)frame * (size_t)tracks + (size_t)t) * 7];
                curve_at(&c[0], (float)i, 3, o);
                curve_at(&c[1], (float)i, 4, o + 3);
                l = sqrtf(o[3] * o[3] + o[4] * o[4] + o[5] * o[5] + o[6] * o[6]);
                if (l > 0) {
                    o[3] /= l, o[4] /= l, o[5] /= l, o[6] /= l;
                } else {
                    o[6] = 1;
                }
            }
        }
    }
    free(c);
    return !f->bad;
}

int havok_read(RemasterMove *m, const uint8_t *file, size_t size, const char *name) {
    File f;
    uint32_t names, at;
    int i, n, found = -1;

    memset(m, 0, sizeof(*m));
    if (!open_file(&f, file, size) || (names = object_of(&f, "hkaSkeleton", 0)) == 0) {
        return 0;
    }
    n = (int)u32_at(&f, (size_t)f.data + names + 48);
    at = to(&f, names + 40);
    for (i = 0; i < n && i < 512; i++) {
        char own[32];

        name_at(&f, to(&f, at + (uint32_t)i * 16), own);
        if (name == NULL) {
            remaster_note("remaster:   move %s", own);
        } else if (strncmp(own, name, 31) == 0 && strlen(own) == (strlen(name) < 31 ? strlen(name) : 31)) {
            found = i;
        }
    }
    if (found < 0 || (at = object_of(&f, "hkaSplineCompressedAnimation", found)) == 0 || !read_move(&f, m, at)) {
        havok_free(m);
        return 0;
    }
    return 1;
}

void havok_free(RemasterMove *m) {
    free(m->name);
    free(m->pose);
    memset(m, 0, sizeof(*m));
}
