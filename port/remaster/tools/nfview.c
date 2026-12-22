/* nfview: Crash Team Racing Nitro-Fueled's models drawn to a PNG, to look at before one is swapped in for one of the game's
 * (docs/REMASTER.md, Looking into Nitro-Fueled's models). It reads them as the remaster layer does (nitro.c, model.c), from the
 * player's own archives, and draws each in a square of a grid with its number, from in front, to one side and above:
 *
 *   nfview [--nitro DIR] [--cell N] [--cols N] [--yaw DEG] [--pitch DEG] [--parts] [--plan] OUT.png ARCHIVE MODEL [ARCHIVE MODEL...]
 *   nfview ... OUT.png @LIST        (a file of "ARCHIVE MODEL" lines, # for a note)
 *
 * and prints each one's number, triangles, pictures and size (--parts: each part's picture and its points' colours too, for one
 * that comes out the wrong colour). DIR is the folder with the archives, or with a folders.txt that names
 * theirs (remaster/nitro/ in the user's folder by default). Not part of the game: built by name, cmake --build ... --target nfview. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#define CGLTF_IMPLEMENTATION
#include "cgltf.h"
#include "../../platform/folders.h"
#include "../face.h"
#include "../model.h"
#include "../nitro.h"

static char UserDir[1024];

/* model.c and nitro.c ask where the user's folder is (platform/folders.c, which isn't linked here) */
const char *folders_user(void) {
    return UserDir;
}

static int W, H, Cell = 320;
static uint8_t *Pixels; /* W * H * 3 */
static float *Depth;

static void put(int x, int y, uint32_t rgb) {
    if (x >= 0 && y >= 0 && x < W && y < H) {
        uint8_t *p = &Pixels[((size_t)y * (size_t)W + (size_t)x) * 3];

        p[0] = (uint8_t)rgb;
        p[1] = (uint8_t)(rgb >> 8);
        p[2] = (uint8_t)(rgb >> 16);
    }
}

/* A number in a corner of a square: digits of 3 by 5, three times the size */
static void number(int x, int y, int n) {
    static const uint16_t Digits[10] = { 075557, 026227, 071747, 071717, 055711, 074717, 074757, 071111, 075757, 075717 };
    char text[16];
    int i, r, c, k;

    SDL_snprintf(text, sizeof(text), "%d", n);
    for (i = 0; text[i] != 0; i++) {
        for (r = 0; r < 5; r++) {
            for (c = 0; c < 3; c++) {
                if (Digits[text[i] - '0'] >> (12 - r * 3 + (2 - c)) & 1) {
                    for (k = 0; k < 9; k++) {
                        put(x + i * 12 + c * 3 + k % 3, y + r * 3 + k / 3, 0xFFFFFF);
                    }
                }
            }
        }
    }
}

typedef struct {
    float x, y, z, u, v, r, g, b;
} Point;

static float edge(const Point *a, const Point *b, float x, float y) {
    return (b->x - a->x) * (y - a->y) - (b->y - a->y) * (x - a->x);
}

static void triangle(const Point *p, const RemasterImage *img, int x0, int y0) {
    float area = edge(&p[0], &p[1], p[2].x, p[2].y);
    int minx = (int)floorf(fminf(p[0].x, fminf(p[1].x, p[2].x))), maxx = (int)ceilf(fmaxf(p[0].x, fmaxf(p[1].x, p[2].x)));
    int miny = (int)floorf(fminf(p[0].y, fminf(p[1].y, p[2].y))), maxy = (int)ceilf(fmaxf(p[0].y, fmaxf(p[1].y, p[2].y)));
    int x, y, c;

    if (fabsf(area) < 1e-9f) {
        return;
    }
    minx = minx < x0 ? x0 : minx;
    miny = miny < y0 ? y0 : miny;
    maxx = maxx > x0 + Cell - 1 ? x0 + Cell - 1 : maxx;
    maxy = maxy > y0 + Cell - 1 ? y0 + Cell - 1 : maxy;
    for (y = miny; y <= maxy; y++) {
        for (x = minx; x <= maxx; x++) {
            float fx = (float)x + 0.5f, fy = (float)y + 0.5f;
            float w0 = edge(&p[1], &p[2], fx, fy) / area, w1 = edge(&p[2], &p[0], fx, fy) / area, w2 = edge(&p[0], &p[1], fx, fy) / area;
            float z, rgb[3], tex[3] = { 1, 1, 1 };
            size_t at = (size_t)y * (size_t)W + (size_t)x;

            if (w0 < 0 || w1 < 0 || w2 < 0) {
                continue;
            }
            z = w0 * p[0].z + w1 * p[1].z + w2 * p[2].z;
            if (z <= Depth[at]) {
                continue;
            }
            if (img != NULL) {
                float u = w0 * p[0].u + w1 * p[1].u + w2 * p[2].u, v = w0 * p[0].v + w1 * p[1].v + w2 * p[2].v;
                uint32_t t;

                u -= floorf(u);
                v -= floorf(v);
                t = img->rgba[(size_t)((int)(v * (float)img->h) % img->h) * (size_t)img->w + (size_t)((int)(u * (float)img->w) % img->w)];
                if ((t >> 24) < 128) {
                    continue;
                }
                tex[0] = (float)(t & 0xFF) / 255;
                tex[1] = (float)(t >> 8 & 0xFF) / 255;
                tex[2] = (float)(t >> 16 & 0xFF) / 255;
            }
            rgb[0] = (w0 * p[0].r + w1 * p[1].r + w2 * p[2].r) * tex[0];
            rgb[1] = (w0 * p[0].g + w1 * p[1].g + w2 * p[2].g) * tex[1];
            rgb[2] = (w0 * p[0].b + w1 * p[1].b + w2 * p[2].b) * tex[2];
            Depth[at] = z;
            for (c = 0; c < 3; c++) {
                Pixels[at * 3 + (size_t)c] = (uint8_t)(rgb[c] > 1 ? 255 : rgb[c] < 0 ? 0 : rgb[c] * 255);
            }
        }
    }
}

/* --plan: each model from above, its front (+z) down the picture, with a line at every tenth of its width and of its depth (the
   first, the middle and the last brighter): for choosing the rectangle of a wide ground a props line crops ("crop=") */
static int Plan;

static void plan_lines(const RemasterMesh *m, int x0, int y0) {
    float k = (float)(Cell - 16) / fmaxf(fmaxf(m->max[0] - m->min[0], m->max[2] - m->min[2]), 1e-6f);
    float left = (float)x0 + (float)Cell / 2 - (m->max[0] - m->min[0]) / 2 * k, top = (float)y0 + (float)Cell / 2 - (m->max[2] - m->min[2]) / 2 * k;
    int i, at, c;

    for (i = 0; i <= 10; i++) {
        int x = (int)(left + (m->max[0] - m->min[0]) * k * (float)i / 10), y = (int)(top + (m->max[2] - m->min[2]) * k * (float)i / 10);
        uint8_t shade = i % 5 == 0 ? 255 : 150;

        for (at = 0; at < Cell; at++) {
            for (c = 0; c < 3; c++) {
                if (x >= x0 && x < x0 + Cell) {
                    Pixels[((size_t)(y0 + at) * (size_t)W + (size_t)x) * 3 + (size_t)c] = c == 2 ? 0 : shade;
                }
                if (y >= y0 && y < y0 + Cell) {
                    Pixels[((size_t)y * (size_t)W + (size_t)(x0 + at)) * 3 + (size_t)c] = c == 2 ? 0 : shade;
                }
            }
        }
    }
}

/* One model in the square whose corner is x0, y0: turned by yaw and tipped by pitch, and sized to fill it */
static void draw(const RemasterMesh *m, int x0, int y0, float yaw, float pitch) {
    static const float Light[3] = { -0.45f, 0.70f, 0.55f };
    float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch), min[2] = { 1e30f, 1e30f }, max[2] = { -1e30f, -1e30f }, k;
    Point *pts = malloc(sizeof(*pts) * (size_t)m->nvert);
    int v, p, t, j;

    if (pts == NULL) {
        return;
    }
    for (v = 0; v < m->nvert; v++) {
        const float *q = &m->pos[v * 3], *n = &m->normal[v * 3];
        float x = q[0] * cy + q[2] * sy, z = -q[0] * sy + q[2] * cy, y = q[1] * cp - z * sp;
        float nx = n[0] * cy + n[2] * sy, nz = -n[0] * sy + n[2] * cy, ny = n[1] * cp - nz * sp, shade;
        uint32_t c = m->rgba[v];

        z = q[1] * sp + z * cp;
        nz = n[1] * sp + nz * cp;
        shade = 0.6f + 0.55f * fmaxf(0, nx * Light[0] + ny * Light[1] + nz * Light[2]);
        pts[v].x = x;
        pts[v].y = -y;
        pts[v].z = z;
        pts[v].u = m->uv[v * 2];
        pts[v].v = m->uv[v * 2 + 1];
        pts[v].r = (float)(c & 0xFF) / 255 * shade;
        pts[v].g = (float)(c >> 8 & 0xFF) / 255 * shade;
        pts[v].b = (float)(c >> 16 & 0xFF) / 255 * shade;
        min[0] = fminf(min[0], pts[v].x);
        min[1] = fminf(min[1], pts[v].y);
        max[0] = fmaxf(max[0], pts[v].x);
        max[1] = fmaxf(max[1], pts[v].y);
    }
    k = (float)(Cell - 16) / fmaxf(fmaxf(max[0] - min[0], max[1] - min[1]), 1e-6f);
    for (v = 0; v < m->nvert; v++) {
        pts[v].x = (float)x0 + (float)Cell / 2 + (pts[v].x - (min[0] + max[0]) / 2) * k;
        pts[v].y = (float)y0 + (float)Cell / 2 + (pts[v].y - (min[1] + max[1]) / 2) * k;
    }
    for (p = 0; p < m->nparts; p++) {
        const RemasterPart *part = &m->parts[p];
        const RemasterImage *img = part->image >= 0 ? &m->images[part->image] : NULL;

        for (t = part->first; t < part->first + part->count; t++) {
            Point tri[3];

            for (j = 0; j < 3; j++) {
                tri[j] = pts[m->tri[t * 3 + j]];
            }
            triangle(tri, img, x0, y0);
        }
    }
    free(pts);
}

/* The picture as a PNG: its rows stored as they are (no packing), which any viewer reads */
static uint32_t crc(uint32_t c, const uint8_t *p, size_t n) {
    static uint32_t table[256];
    size_t i;
    int k;

    if (table[1] == 0) {
        for (i = 0; i < 256; i++) {
            uint32_t x = (uint32_t)i;

            for (k = 0; k < 8; k++) {
                x = x & 1 ? 0xEDB88320u ^ (x >> 1) : x >> 1;
            }
            table[i] = x;
        }
    }
    for (i = 0; i < n; i++) {
        c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    }
    return c;
}

static void chunk(FILE *f, const char *type, const uint8_t *data, size_t n) {
    uint8_t head[8] = { (uint8_t)(n >> 24), (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n, (uint8_t)type[0], (uint8_t)type[1],
                        (uint8_t)type[2], (uint8_t)type[3] };
    uint32_t c = crc(crc(0xFFFFFFFFu, head + 4, 4), data, n) ^ 0xFFFFFFFFu;
    uint8_t tail[4] = { (uint8_t)(c >> 24), (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c };

    fwrite(head, 1, 8, f);
    fwrite(data, 1, n, f);
    fwrite(tail, 1, 4, f);
}

static int write_png(const char *path) {
    size_t row = (size_t)W * 3 + 1, raw = row * (size_t)H, blocks = (raw + 65534) / 65535, n = 2 + raw + blocks * 5 + 4, at = 2, done = 0;
    uint8_t *z = malloc(n), head[13] = { 0 };
    uint32_t a = 1, b = 0;
    FILE *f = fopen(path, "wb");
    size_t i;
    int y = 0, x = 0; /* where the next byte of the rows comes from */

    if (z == NULL || f == NULL) {
        free(z);
        if (f != NULL) {
            fclose(f);
        }
        return 0;
    }
    z[0] = 0x78;
    z[1] = 0x01;
    while (done < raw) {
        size_t len = raw - done > 65535 ? 65535 : raw - done;

        z[at++] = done + len == raw;
        z[at++] = (uint8_t)len;
        z[at++] = (uint8_t)(len >> 8);
        z[at++] = (uint8_t)~len;
        z[at++] = (uint8_t)(~len >> 8);
        for (i = 0; i < len; i++) {
            uint8_t byte = x == 0 ? 0 : Pixels[(size_t)y * (size_t)W * 3 + (size_t)(x - 1)];

            z[at++] = byte;
            a = (a + byte) % 65521;
            b = (b + a) % 65521;
            if (++x == (int)row) {
                x = 0;
                y++;
            }
        }
        done += len;
    }
    z[at++] = (uint8_t)(b >> 8);
    z[at++] = (uint8_t)b;
    z[at++] = (uint8_t)(a >> 8);
    z[at++] = (uint8_t)a;
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    head[0] = (uint8_t)(W >> 24);
    head[1] = (uint8_t)(W >> 16);
    head[2] = (uint8_t)(W >> 8);
    head[3] = (uint8_t)W;
    head[4] = (uint8_t)(H >> 24);
    head[5] = (uint8_t)(H >> 16);
    head[6] = (uint8_t)(H >> 8);
    head[7] = (uint8_t)H;
    head[8] = 8;
    head[9] = 2;
    chunk(f, "IHDR", head, 13);
    chunk(f, "IDAT", z, at);
    chunk(f, "IEND", head, 0);
    fclose(f);
    free(z);
    return 1;
}

/* Each part's picture and the colour of its points, and each picture's size and colour: for a model that's drawn the wrong colour */
static void describe(const RemasterMesh *m) {
    int p, i, t, c;

    for (i = 0; i < m->nimages; i++) {
        const RemasterImage *im = &m->images[i];
        double sum[4] = { 0 };
        size_t k, n = (size_t)im->w * (size_t)im->h;

        for (k = 0; k < n; k++) {
            for (c = 0; c < 4; c++) {
                sum[c] += (double)(im->rgba[k] >> (8 * c) & 0xFF);
            }
        }
        printf("   picture %d: %d by %d, colour %.0f %.0f %.0f, alpha %.0f%s\n", i, im->w, im->h, sum[0] / (double)n, sum[1] / (double)n,
               sum[2] / (double)n, sum[3] / (double)n, im->cutout ? ", see-through in places" : "");
    }
    for (p = 0; p < m->nparts; p++) {
        const RemasterPart *part = &m->parts[p];
        double sum[4] = { 0 }, up[2] = { 0 }, side[2] = { 0 };
        int lo = 255, hi = 0, low = 0;

        for (t = part->first * 3; t < (part->first + part->count) * 3; t++) {
            uint32_t v = m->tri[t];
            int a = (int)(m->rgba[v] >> 24);

            for (c = 0; c < 4; c++) {
                sum[c] += (double)(m->rgba[v] >> (8 * c) & 0xFF);
            }
            lo = a < lo ? a : lo;
            hi = a > hi ? a : hi;
            low += a < 128;
            /* the fourth on the faces that look up and on the others: moss lies on the tops */
            if (m->normal[v * 3 + 1] > 0.7f) {
                up[0] += a, up[1]++;
            } else {
                side[0] += a, side[1]++;
            }
        }
        printf("   part %d: %d triangles, picture %d, its points' colour %.0f %.0f %.0f %.0f (the fourth %d to %d, %d%% under half; "
               "%.0f on tops, %.0f on sides)\n",
               p, part->count, part->image, sum[0] / (part->count * 3.0), sum[1] / (part->count * 3.0), sum[2] / (part->count * 3.0),
               sum[3] / (part->count * 3.0), lo, hi, low * 100 / (part->count * 3), up[1] > 0 ? up[0] / up[1] : -1,
               side[1] > 0 ? side[0] / side[1] : -1);
        if (m->surface != NULL) {
            double q[3] = { 0 };
            int metal = 0;

            for (t = part->first * 3; t < (part->first + part->count) * 3; t++) {
                for (c = 0; c < 3; c++) {
                    q[c] += (double)(m->surface[m->tri[t]] >> (8 * c) & 0xFF);
                }
                metal += (m->surface[m->tri[t]] >> 16 & 0xFF) >= 128;
            }
            printf("      its surface: %.0f, glossy %.0f, metal %.0f (%d%% of its points a metal)\n", q[0] / (part->count * 3.0),
                   q[1] / (part->count * 3.0), q[2] / (part->count * 3.0), metal * 100 / (part->count * 3));
        }
    }
}

#define MAX_MODELS 256
static char *Archives[MAX_MODELS], *Files[MAX_MODELS];
static int Count;

static void add(const char *archive, const char *file) {
    if (Count < MAX_MODELS) {
        Archives[Count] = SDL_strdup(archive);
        Files[Count++] = SDL_strdup(file);
    }
}

static void add_list(const char *path) {
    char *text = SDL_LoadFile(path, NULL), *line, *next;

    for (line = text; line != NULL && *line; line = next) {
        size_t n = strcspn(line, "\r\n");
        char archive[128], file[512];

        next = line + n;
        next += strspn(next, "\r\n");
        line[n] = 0;
        if (line[0] != '#' && sscanf(line, "%127s %511[^\r\n]", archive, file) == 2) {
            add(archive, file);
        }
    }
    SDL_free(text);
}

/* Its loose parts, for "cut=" (model.h): each one's triangles and box */
static void list_pieces(const RemasterMesh *m) {
    int *of = malloc(sizeof(int) * (size_t)(m->nvert + 1)), *tris = calloc((size_t)m->nvert + 1, sizeof(int)), i, v, k;

    if (of != NULL && tris != NULL) {
        remaster_mesh_pieces(m, of);
        for (i = 0; i < m->ntri; i++) {
            tris[of[m->tri[i * 3]]]++;
        }
        for (i = 0; i < m->nvert; i++) {
            float lo[3], hi[3];

            if (of[i] != i || tris[i] < 8) {
                continue;
            }
            memcpy(lo, &m->pos[i * 3], sizeof(lo));
            memcpy(hi, lo, sizeof(hi));
            for (v = i; v < m->nvert; v++) {
                for (k = 0; k < 3 && of[v] == i; k++) {
                    lo[k] = fminf(lo[k], m->pos[v * 3 + k]);
                    hi[k] = fmaxf(hi[k], m->pos[v * 3 + k]);
                }
            }
            printf("   loose %d: %d triangles, x %.2f to %.2f, up %.2f to %.2f, z %.2f to %.2f\n", i, tris[i], lo[0], hi[0], lo[1], hi[1], lo[2], hi[2]);
        }
    }
    free(of);
    free(tris);
}

/* NFVIEW_FACE=UPPER,LOWER,SHUT,LEFT,UP: only a hero's head, with its eyes so (face.h) */
static void face(RemasterMesh *m) {
    RemasterEyes e = { 0, 0, 0, 0, 0, 0, 0 };
    float *pos = malloc(sizeof(float) * 3 * (size_t)m->nvert), eye = 0, lo[3], hi[3];
    int v, k, i, b, n = 0, p;

    for (b = 0; b < m->nbones; b++) {
        eye = SDL_strcasecmp(m->bone_name[b], "Bone_L_eyeRoot") == 0 ? m->bone_at[b * 3 + 1] : eye;
    }
    if (pos == NULL || eye == 0 || sscanf(getenv("NFVIEW_FACE"), "%f,%f,%f,%f,%f,%f,%f", &e.upper, &e.lower, &e.shut, &e.left, &e.up, &e.in, &e.brow) < 1) {
        free(pos);
        return;
    }
    for (v = 0; v < m->nvert; v++) {
        const float *q = &m->pos[v * 3];
        float sum = 0, o[3] = { 0, 0, 0 };

        for (i = 0; i < 4; i++) {
            float w = (float)m->skin_share[v * 4 + i] / 255, turn[3][3], at[3], go[3];

            if (w <= 0) {
                continue;
            }
            sum += w;
            if (remaster_eye_bone(m, m->skin_bone[v * 4 + i], &e, turn, at, go)) {
                for (k = 0; k < 3; k++) {
                    o[k] += w * (at[k] + go[k] + turn[k][0] * (q[0] - at[0]) + turn[k][1] * (q[1] - at[1]) + turn[k][2] * (q[2] - at[2]));
                }
            } else {
                o[0] += w * q[0], o[1] += w * q[1], o[2] += w * q[2];
            }
        }
        for (k = 0; k < 3; k++) {
            pos[v * 3 + k] = sum > 0 ? o[k] / sum : q[k];
        }
    }
    memcpy(m->pos, pos, sizeof(float) * 3 * (size_t)m->nvert);
    free(pos);
    eye -= m->min[1];
    lo[0] = -0.17f * eye, hi[0] = 0.17f * eye, lo[1] = m->min[1] + eye * 0.86f, hi[1] = m->min[1] + eye * 1.14f, lo[2] = 0, hi[2] = 10;
    for (p = 0; p < m->nparts; p++) {
        int first = n, t;

        for (t = m->parts[p].first; t < m->parts[p].first + m->parts[p].count; t++) {
            int in = 1;

            for (i = 0; i < 3; i++) {
                for (k = 0; k < 3; k++) {
                    float c = m->pos[m->tri[t * 3 + i] * 3 + k];

                    in &= c >= lo[k] && c <= hi[k];
                }
            }
            if (in) {
                memmove(&m->tri[n++ * 3], &m->tri[t * 3], sizeof(uint32_t) * 3);
            }
        }
        m->parts[p].first = first;
        m->parts[p].count = n - first;
    }
    m->ntri = n;
    /* (the rest of it is no part of the picture's size) */
    for (v = 0; v < m->nvert && n > 0; v++) {
        for (i = 0, k = 0; k < 3; k++) {
            i |= m->pos[v * 3 + k] < lo[k] || m->pos[v * 3 + k] > hi[k];
        }
        if (i) {
            memcpy(&m->pos[v * 3], &m->pos[m->tri[0] * 3], sizeof(float) * 3);
        }
    }
    lo[2] = lo[0], hi[2] = hi[0];
    memcpy(m->min, lo, sizeof(lo));
    memcpy(m->max, hi, sizeof(hi));
}

int main(int argc, char **argv) {
    const char *out = NULL, *nitro = NULL;
    float yaw = 30, pitch = 25;
    int cols = 5, i, rows, parts = 0;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--nitro") == 0 && i + 1 < argc) {
            nitro = argv[++i];
        } else if (strcmp(argv[i], "--cell") == 0 && i + 1 < argc) {
            Cell = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--cols") == 0 && i + 1 < argc) {
            cols = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--yaw") == 0 && i + 1 < argc) {
            yaw = (float)atof(argv[++i]);
        } else if (strcmp(argv[i], "--pitch") == 0 && i + 1 < argc) {
            pitch = (float)atof(argv[++i]);
        } else if (strcmp(argv[i], "--plan") == 0) {
            Plan = 1;
            yaw = 0;
            pitch = 90;
        } else if (strcmp(argv[i], "--parts") == 0) {
            parts = 1;
        } else if (out == NULL) {
            out = argv[i];
        } else if (argv[i][0] == '@') {
            add_list(argv[i] + 1);
        } else if (i + 1 < argc) {
            add(argv[i], argv[i + 1]);
            i++;
        }
    }
    if (out == NULL || Count == 0 || Cell < 32 || cols < 1) {
        fprintf(stderr, "nfview [--nitro DIR] [--cell N] [--cols N] [--yaw DEG] [--pitch DEG] [--parts] [--plan] OUT.png "
                        "ARCHIVE MODEL [ARCHIVE MODEL...] | @LIST\n");
        return 2;
    }
    if (nitro == NULL) {
        char *pref = SDL_GetPrefPath("CrashBash", "CrashBash");

        SDL_snprintf(UserDir, sizeof(UserDir), "%s", pref != NULL ? pref : "");
        SDL_free(pref);
        nitro = nitro_folder();
    }
    cols = Count < cols ? Count : cols;
    rows = (Count + cols - 1) / cols;
    W = cols * Cell;
    H = rows * Cell;
    Pixels = malloc((size_t)W * (size_t)H * 3);
    Depth = malloc(sizeof(float) * (size_t)W * (size_t)H);
    if (Pixels == NULL || Depth == NULL) {
        return 1;
    }
    for (i = 0; i < W * H; i++) {
        int dark = ((i % W) / Cell + (i / W) / Cell) & 1;

        Pixels[i * 3] = Pixels[i * 3 + 1] = (uint8_t)(dark ? 52 : 64);
        Pixels[i * 3 + 2] = (uint8_t)(dark ? 60 : 74);
        Depth[i] = -1e30f;
    }
    for (i = 0; i < Count; i++) {
        RemasterMesh m;
        int x0 = i % cols * Cell, y0 = i / cols * Cell;

        /* "hero N": a hero's driver, as the game reads it (1 to 8) */
        if (strcmp(Archives[i], "hero") == 0 ? nitro_read_hero(&m, atoi(Files[i]), nitro) : nitro_read_figure(&m, Archives[i], Files[i], nitro, getenv("NFVIEW_BONES") != NULL)) {
            /* NFVIEW_MOST=N: brought down to so many triangles, as the game's "most=N" */
            if (getenv("NFVIEW_MOST") != NULL) {
                Uint64 from = SDL_GetTicks();

                remaster_mesh_simplify(&m, atoi(getenv("NFVIEW_MOST")));
                printf("%d: simplified in %d ms\n", i, (int)(SDL_GetTicks() - from));
            }
            if (getenv("NFVIEW_FACE") != NULL && m.nbones > 0) {
                face(&m);
            }
            draw(&m, x0, y0, yaw * 3.14159265f / 180, pitch * 3.14159265f / 180);
            printf("%d: %s %s: %d triangles, %d pictures, %.2f wide, %.2f tall, %.2f deep\n", i, Archives[i], Files[i], m.ntri, m.nimages,
                   m.max[0] - m.min[0], m.max[1] - m.min[1], m.max[2] - m.min[2]);
            if (getenv("NFVIEW_BONES") != NULL) {
                int b;

                for (b = 0; b < m.nbones; b++) {
                    printf("%s%s(%d;%d) %.2f,%.2f,%.2f", b % 6 == 0 ? "\n   " : "  ", m.bone_name[b], m.bone_parent[b], m.bone_order[b], m.bone_at[b * 3],
                           m.bone_at[b * 3 + 1], m.bone_at[b * 3 + 2]);
                }
                printf("\n");
            }
            if (Plan || parts) {
                printf("   x %.2f to %.2f, up %.2f to %.2f, z %.2f to %.2f\n", m.min[0], m.max[0], m.min[1], m.max[1], m.min[2], m.max[2]);
            }
            if (Plan) {
                plan_lines(&m, x0, y0);
            }
            if (parts) {
                list_pieces(&m);
                describe(&m);
            }
        } else {
            printf("%d: %s %s: not read\n", i, Archives[i], Files[i]);
        }
        number(x0 + 6, y0 + 6, i);
        remaster_mesh_free(&m);
    }
    if (!write_png(out)) {
        fprintf(stderr, "nfview: can't write %s\n", out);
        return 1;
    }
    return 0;
}
