/* The remaster layer's reader of Crash Team Racing Nitro-Fueled's files (nitro.h; docs/REMASTER.md). That game is made with Vicarious
 * Visions' Alchemy engine: its archives (.pak) hold files in LZMA-packed blocks, and its models and pictures are Alchemy objects
 * (.igz), sections of objects with tables that say which words are pointers, handles and strings. A driver is two archives:
 * driverNAME_outfit_default_skins.pak, with its model at a few levels of detail, and driverNAME_outfit_default_materials.pak, with its
 * materials and pictures. Each draw call of the model names its material by handle; the material leads to its pictures, and the one
 * that's a colour map (BC1 or BC3, in the PS4's tiles) is the part's picture here. The layouts were found by reading the files: they're
 * checked as they're read, and anything that isn't as expected leaves that hero to a stand-in.
 *
 * The model is read in its bind pose (a T for the drivers), z up and facing +x, in centimetres: here it's turned to glTF's axes (y up,
 * facing +z), as model.h has a hero's. */
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "../platform/folders.h"
#include "lzma.h"
#include "nitro.h"

#define PAK_MAGIC 0x1A414749u
#define PAK_BLOCK 32768
#define IGZ_MAGIC 0x49475A01u
#define MAX_SECTIONS 8
#define MAX_PAKS 512

/* --- archives --- */

typedef struct {
    char *path;          /* the file's, in the archive */
    uint64_t offset;
    uint32_t size, comp; /* comp: 0xFFFFFFFF for stored whole, or the packing (top 4 bits) and its first block's entry */
} PakFile;

typedef struct {
    SDL_IOStream *io;
    uint32_t version, sector;
    int count;
    PakFile *files;
    uint32_t *t32;
    uint16_t *t16;
    uint8_t *t8;
    uint32_t n32, n16, n8;
} Pak;

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static uint64_t rd64(const uint8_t *p) {
    return rd32(p) | (uint64_t)rd32(p + 4) << 32;
}

static void *read_at(SDL_IOStream *io, uint64_t at, size_t n) {
    uint8_t *b = malloc(n + 1);

    if (b == NULL || SDL_SeekIO(io, (Sint64)at, SDL_IO_SEEK_SET) < 0 || SDL_ReadIO(io, b, n) != n) {
        free(b);
        return NULL;
    }
    b[n] = 0;
    return b;
}

static void pak_close(Pak *k) {
    int i;

    if (k->io != NULL) {
        SDL_CloseIO(k->io);
    }
    for (i = 0; k->files != NULL && i < k->count; i++) {
        free(k->files[i].path);
    }
    free(k->files);
    free(k->t32);
    free(k->t16);
    free(k->t8);
    memset(k, 0, sizeof(*k));
}

static int pak_open(Pak *k, const char *path) {
    uint8_t h[56], *ent = NULL, *names = NULL;
    uint64_t names_at;
    uint32_t names_size;
    Sint64 total;
    int i, ok = 0;

    memset(k, 0, sizeof(*k));
    k->io = SDL_IOFromFile(path, "rb");
    if (k->io == NULL || SDL_ReadIO(k->io, h, sizeof(h)) != sizeof(h) || rd32(h) != PAK_MAGIC) {
        pak_close(k);
        return 0;
    }
    total = SDL_GetIOSize(k->io);
    k->version = rd32(h + 4);
    k->count = (int)rd32(h + 12);
    k->sector = rd32(h + 16);
    k->n32 = rd32(h + 28);
    k->n16 = rd32(h + 32);
    k->n8 = rd32(h + 36);
    names_at = rd64(h + 40);
    names_size = rd32(h + 48);
    if (k->count <= 0 || k->count > 1000000 || k->sector == 0 || names_at + names_size > (uint64_t)total || k->n32 > 0x1000000 ||
        k->n16 > 0x1000000 || k->n8 > 0x1000000) {
        pak_close(k);
        return 0;
    }
    ent = read_at(k->io, 56 + (uint64_t)k->count * 4, (size_t)k->count * 16 + k->n32 * 4 + k->n16 * 2 + k->n8);
    names = read_at(k->io, names_at, names_size);
    k->files = calloc((size_t)k->count, sizeof(*k->files));
    k->t32 = malloc(sizeof(uint32_t) * (k->n32 + 1));
    k->t16 = malloc(sizeof(uint16_t) * (k->n16 + 1));
    k->t8 = malloc(k->n8 + 1);
    if (ent != NULL && names != NULL && k->files != NULL && k->t32 != NULL && k->t16 != NULL && k->t8 != NULL) {
        const uint8_t *t = ent + (size_t)k->count * 16;

        ok = 1;
        for (i = 0; i < k->count && ok; i++) {
            const uint8_t *e = ent + (size_t)i * 16;
            uint32_t at;
            const char *s;
            size_t n;

            k->files[i].offset = rd32(e) | (uint64_t)(rd32(e + 4) & 0xFF) << 32;
            k->files[i].size = rd32(e + 8);
            k->files[i].comp = rd32(e + 12);
            /* the name table: a word each, where its two strings start (the archive's own name, then the file's path) */
            if ((uint64_t)i * 4 + 4 > names_size) {
                ok = 0;
                break;
            }
            at = rd32(names + (size_t)i * 4);
            if (at >= names_size) {
                ok = 0;
                break;
            }
            s = (const char *)names + at;
            s += strlen(s) + 1;
            if ((const uint8_t *)s >= names + names_size) {
                ok = 0;
                break;
            }
            n = strlen(s);
            k->files[i].path = malloc(n + 1);
            if (k->files[i].path == NULL) {
                ok = 0;
                break;
            }
            memcpy(k->files[i].path, s, n + 1);
        }
        for (i = 0; ok && i < (int)k->n32; i++) {
            k->t32[i] = rd32(t + (size_t)i * 4);
        }
        t += (size_t)k->n32 * 4;
        for (i = 0; ok && i < (int)k->n16; i++) {
            k->t16[i] = (uint16_t)(t[i * 2] | t[i * 2 + 1] << 8);
        }
        t += (size_t)k->n16 * 2;
        if (ok) {
            memcpy(k->t8, t, k->n8);
        }
    }
    free(ent);
    free(names);
    if (!ok) {
        pak_close(k);
    }
    return ok;
}

/* A file of the archive, whole: NULL if it can't be read */
static uint8_t *pak_read(Pak *k, const PakFile *f) {
    uint32_t blocks = (f->size + PAK_BLOCK - 1) / PAK_BLOCK, b;
    uint8_t *out, *packed = NULL;
    int shift;

    if (f->comp == 0xFFFFFFFFu) {
        return read_at(k->io, f->offset, f->size);
    }
    out = malloc((size_t)f->size + 1);
    packed = malloc(PAK_BLOCK * 2 + 16);
    if (out == NULL || packed == NULL) {
        free(out);
        free(packed);
        return NULL;
    }
    shift = f->size <= 127 * k->sector ? 7 : f->size <= 32767 * k->sector ? 15 : 31;
    for (b = 0; b < blocks; b++) {
        uint32_t idx = (f->comp & 0x0FFFFFFFu) + b, entry, n = f->size - b * PAK_BLOCK < PAK_BLOCK ? f->size - b * PAK_BLOCK : PAK_BLOCK;
        uint64_t at;
        uint8_t pre[4];
        uint32_t len;
        int pre_n = k->version >= 13 ? 4 : 2;

        if (shift == 7 ? idx >= k->n8 : shift == 15 ? idx >= k->n16 : idx >= k->n32) {
            goto broken;
        }
        entry = shift == 7 ? k->t8[idx] : shift == 15 ? k->t16[idx] : k->t32[idx];
        at = f->offset + (uint64_t)(shift == 31 ? entry & 0x7FFFFFFFu : entry & ((1u << shift) - 1)) * k->sector;
        if ((shift == 31 ? entry >> 31 : entry >> shift) == 0) {
            /* stored */
            if (SDL_SeekIO(k->io, (Sint64)at, SDL_IO_SEEK_SET) < 0 || SDL_ReadIO(k->io, out + (size_t)b * PAK_BLOCK, n) != n) {
                goto broken;
            }
            continue;
        }
        if (SDL_SeekIO(k->io, (Sint64)at, SDL_IO_SEEK_SET) < 0 || SDL_ReadIO(k->io, pre, (size_t)pre_n) != (size_t)pre_n) {
            goto broken;
        }
        len = pre_n == 4 ? rd32(pre) : (uint32_t)(pre[0] | pre[1] << 8);
        if (f->comp >> 28 != 2 || len > PAK_BLOCK * 2 || SDL_ReadIO(k->io, packed, len + 5) != len + 5 ||
            lzma_raw(packed, packed + 5, len, out + (size_t)b * PAK_BLOCK, n) != n) {
            goto broken; /* only LZMA is read: the drivers' archives have nothing else */
        }
    }
    free(packed);
    return out;
broken:
    free(packed);
    free(out);
    return NULL;
}

static const char *base_name(const char *p) {
    const char *s = p;

    for (; *p; p++) {
        if (*p == '/' || *p == '\\' || *p == ':') {
            s = p + 1;
        }
    }
    return s;
}

/* The archive's file named so (the end of its path, without letter case), or NULL */
static const PakFile *pak_find(const Pak *k, const char *name) {
    size_t n = strlen(name);
    int i;

    for (i = 0; i < k->count; i++) {
        const char *p = k->files[i].path;
        size_t m = strlen(p);

        if (m >= n && SDL_strcasecmp(p + m - n, name) == 0 && (m == n || strchr("/\\:", p[m - n - 1]) != NULL)) {
            return &k->files[i];
        }
    }
    return NULL;
}

/* --- Alchemy objects --- */

typedef struct {
    const uint8_t *b;
    size_t size;
    uint32_t sec_at[MAX_SECTIONS], sec_size[MAX_SECTIONS];
    int nsec;
    const uint8_t *tmet, *tstr, *exnm;
    uint32_t tmet_n, tstr_n, exnm_n, tmet_size, tstr_size;
    const char **types, **strs; /* tmet_n and tstr_n of them */
    uint32_t *objs;             /* objects' offsets in section 1, in order */
    uint32_t nobjs;
    uint32_t *rofs, *rhnd;      /* the words that are pointers, and handles, in section 1 (sorted) */
    uint32_t nrofs, nrhnd;
} Igz;

static void igz_free(Igz *g) {
    free(g->types);
    free(g->strs);
    free(g->objs);
    free(g->rofs);
    free(g->rhnd);
    memset(g, 0, sizeof(*g));
}

/* A fixup's packed offsets: 4-bit digits, 3 bits of number and a flag for more, each the step from the last in 4s */
static uint32_t *unpack(const uint8_t *body, uint32_t size, uint32_t count) {
    uint32_t *v = malloc(sizeof(uint32_t) * (count + 1)), last = 0, val = 0, n = 0, i;
    int shift = 0;

    if (v == NULL) {
        return NULL;
    }
    for (i = 0; i < size * 2 && n < count; i++) {
        uint8_t nib = i & 1 ? body[i / 2] >> 4 : body[i / 2] & 15;

        val |= (uint32_t)(nib & 7) << shift;
        if (nib & 8) {
            shift += 3;
        } else {
            last += val * 4;
            v[n++] = last;
            val = 0;
            shift = 0;
        }
    }
    for (; n < count; n++) {
        v[n] = 0xFFFFFFFFu;
    }
    return v;
}

static const char **strings(const uint8_t *body, uint32_t size, uint32_t count, int skip_pad) {
    const char **s = calloc(count + 1, sizeof(*s));
    uint32_t i = 0, n = 0;

    if (s == NULL) {
        return NULL;
    }
    while (n < count && i < size) {
        const uint8_t *e = memchr(body + i, 0, size - i);

        if (e == NULL) {
            break;
        }
        if (!skip_pad && e == body + i) {
            i++; /* the types' table: empty ones are padding */
            continue;
        }
        s[n++] = (const char *)body + i;
        i = (uint32_t)(e - body) + 1;
        if (skip_pad && i < size && body[i] == 0 && (i & 1)) {
            i++;
        }
    }
    for (; n < count; n++) {
        s[n] = "";
    }
    return s;
}

static int cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;

    return x < y ? -1 : x > y;
}

static int igz_open(Igz *g, const uint8_t *b, size_t size) {
    uint32_t p, end, i;
    const uint8_t *rvtb = NULL, *rofs = NULL, *rhnd = NULL;
    uint32_t rvtb_n = 0, rvtb_size = 0, rofs_n = 0, rofs_size = 0, rhnd_n = 0, rhnd_size = 0;

    memset(g, 0, sizeof(*g));
    g->b = b;
    g->size = size;
    if (size < 16 + MAX_SECTIONS * 16 || rd32(b) != IGZ_MAGIC) {
        return 0;
    }
    for (i = 0; i < MAX_SECTIONS; i++) {
        uint32_t at = rd32(b + 16 + i * 16 + 8), n = rd32(b + 16 + i * 16 + 12);

        if (at == 0 && n == 0) {
            break;
        }
        if ((uint64_t)at + n > size) {
            return 0;
        }
        g->sec_at[i] = at;
        g->sec_size[i] = n;
        g->nsec++;
    }
    if (g->nsec < 2) {
        return 0;
    }
    p = g->sec_at[0];
    end = p + g->sec_size[0];
    while (p + 16 <= end) {
        uint32_t count = rd32(b + p + 4), csize = rd32(b + p + 8), start = rd32(b + p + 12);
        const uint8_t *body = b + p + start;

        if (csize < 16 || start > csize || p + csize > end) {
            break;
        }
        if (memcmp(b + p, "TMET", 4) == 0) {
            g->tmet = body, g->tmet_n = count, g->tmet_size = csize - start;
        } else if (memcmp(b + p, "TSTR", 4) == 0) {
            g->tstr = body, g->tstr_n = count, g->tstr_size = csize - start;
        } else if (memcmp(b + p, "EXNM", 4) == 0) {
            g->exnm = body, g->exnm_n = csize - start >= count * 8 ? count : 0;
        } else if (memcmp(b + p, "RVTB", 4) == 0) {
            rvtb = body, rvtb_n = count, rvtb_size = csize - start;
        } else if (memcmp(b + p, "ROFS", 4) == 0) {
            rofs = body, rofs_n = count, rofs_size = csize - start;
        } else if (memcmp(b + p, "RHND", 4) == 0) {
            rhnd = body, rhnd_n = count, rhnd_size = csize - start;
        }
        p += csize;
    }
    if (g->tmet == NULL || rvtb == NULL) {
        return 0;
    }
    g->types = strings(g->tmet, g->tmet_size, g->tmet_n, 0);
    g->strs = strings(g->tstr != NULL ? g->tstr : (const uint8_t *)"", g->tstr_size, g->tstr_n, 1);
    g->objs = unpack(rvtb, rvtb_size, rvtb_n);
    g->nobjs = rvtb_n;
    g->rofs = rofs != NULL ? unpack(rofs, rofs_size, rofs_n) : calloc(1, sizeof(uint32_t));
    g->nrofs = rofs != NULL ? rofs_n : 0;
    g->rhnd = rhnd != NULL ? unpack(rhnd, rhnd_size, rhnd_n) : calloc(1, sizeof(uint32_t));
    g->nrhnd = rhnd != NULL ? rhnd_n : 0;
    if (g->types == NULL || g->strs == NULL || g->objs == NULL || g->rofs == NULL || g->rhnd == NULL) {
        igz_free(g);
        return 0;
    }
    qsort(g->objs, g->nobjs, sizeof(uint32_t), cmp_u32);
    qsort(g->rofs, g->nrofs, sizeof(uint32_t), cmp_u32);
    qsort(g->rhnd, g->nrhnd, sizeof(uint32_t), cmp_u32);
    return 1;
}

/* A word of section 1, at an offset there: 0 past its end */
static uint64_t s1_64(const Igz *g, uint64_t off) {
    return off + 8 <= g->sec_size[1] ? rd64(g->b + g->sec_at[1] + off) : 0;
}
static uint32_t s1_32(const Igz *g, uint64_t off) {
    return off + 4 <= g->sec_size[1] ? rd32(g->b + g->sec_at[1] + off) : 0;
}
/* A pointer's place in the file (its section in the top bits): NULL if it's outside it, or fewer than need bytes are left */
static const uint8_t *igz_at(const Igz *g, uint64_t ptr, uint64_t need) {
    int sec = (int)(ptr >> 27) + 1;
    uint64_t off = ptr & 0x7FFFFFF;

    if (sec >= g->nsec || off + need > g->sec_size[sec]) {
        return NULL;
    }
    return g->b + g->sec_at[sec] + off;
}

static const char *igz_type(const Igz *g, uint32_t obj) {
    uint64_t t = s1_64(g, obj);

    return t < g->tmet_n ? g->types[t] : "";
}

static int igz_first(const Igz *g, const char *type, uint32_t *obj) {
    uint32_t i;

    for (i = 0; i < g->nobjs; i++) {
        if (strcmp(igz_type(g, g->objs[i]), type) == 0) {
            *obj = g->objs[i];
            return 1;
        }
    }
    return 0;
}

static int in_sorted(const uint32_t *v, uint32_t n, uint32_t x) {
    uint32_t lo = 0, hi = n;

    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;

        if (v[mid] < x) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo < n && v[lo] == x;
}

/* A handle's name (EXNM: an object's name, and the namespace it's in, the file that has it, each a string) */
static const char *handle_name(const Igz *g, uint32_t h, const char **space) {
    uint32_t i = h & 0x7FFFFFFFu, ns, nm;

    if (!(h & 0x80000000u) || i >= g->exnm_n) {
        return NULL;
    }
    nm = rd32(g->exnm + i * 8) & 0x7FFFFFFFu;
    ns = rd32(g->exnm + i * 8 + 4) & 0x7FFFFFFFu;
    if (space != NULL) {
        *space = ns < g->tstr_n ? g->strs[ns] : "";
    }
    return nm < g->tstr_n ? g->strs[nm] : NULL;
}

/* --- pictures --- */

static int morton(int x, int y) {
    return (x & 1) | (y & 1) << 1 | (x & 2) << 1 | (y & 2) << 2 | (x & 4) << 2 | (y & 4) << 3;
}

static void bc1_block(const uint8_t *s, uint32_t px[16]) {
    uint32_t c0 = s[0] | s[1] << 8, c1 = s[2] | s[3] << 8, bits = rd32(s + 4), pal[4][3];
    int i, k;

    for (i = 0; i < 2; i++) {
        uint32_t c = i ? c1 : c0;

        pal[i][0] = ((c >> 11) & 31) * 255 / 31;
        pal[i][1] = ((c >> 5) & 63) * 255 / 63;
        pal[i][2] = (c & 31) * 255 / 31;
    }
    for (k = 0; k < 3; k++) {
        if (c0 > c1) {
            pal[2][k] = (2 * pal[0][k] + pal[1][k]) / 3;
            pal[3][k] = (pal[0][k] + 2 * pal[1][k]) / 3;
        } else {
            pal[2][k] = (pal[0][k] + pal[1][k]) / 2;
            pal[3][k] = 0;
        }
    }
    for (i = 0; i < 16; i++) {
        const uint32_t *c = pal[(bits >> (2 * i)) & 3];

        px[i] = c[0] | c[1] << 8 | c[2] << 16 | 0xFF000000u;
    }
}

/* An igImage2's top level, as RGBA: BC1 or BC3 (told apart by its size), in 8 by 8 tiles of blocks, each in Morton order */
static uint32_t *read_picture(const uint8_t *file, size_t size, int *w_out, int *h_out) {
    Igz g;
    uint32_t o, *rgba = NULL;
    const uint8_t *data;
    int w, h, bw, bh, aw, ah, bpb, x, y;

    if (!igz_open(&g, file, size)) {
        return NULL;
    }
    if (!igz_first(&g, "igImage2", &o) || g.nsec < 3) {
        igz_free(&g);
        return NULL;
    }
    w = (int)(s1_32(&g, o + 24) & 0xFFFF);
    h = (int)(s1_32(&g, o + 24) >> 16);
    bw = (w + 3) / 4;
    bh = (h + 3) / 4;
    aw = (bw + 7) / 8 * 8;
    ah = (bh + 7) / 8 * 8;
    bpb = g.sec_size[2] >= (uint32_t)(aw * ah * 16) ? 16 : 8;
    data = w > 0 && h > 0 && w <= 8192 && h <= 8192 ? igz_at(&g, s1_64(&g, o + 64), (uint64_t)aw * ah * bpb) : NULL;
    if (data != NULL) {
        rgba = malloc(sizeof(uint32_t) * (size_t)w * (size_t)h);
    }
    for (y = 0; rgba != NULL && y < bh; y++) {
        for (x = 0; x < bw; x++) {
            const uint8_t *blk = data + (size_t)(((y >> 3) * (aw / 8) + (x >> 3)) * 64 + morton(x & 7, y & 7)) * (size_t)bpb;
            uint32_t px[16];
            int i;

            bc1_block(blk + bpb - 8, px);
            if (bpb == 16) {
                uint32_t a[8];
                uint64_t bits = 0;

                a[0] = blk[0];
                a[1] = blk[1];
                for (i = 0; i < 6; i++) {
                    bits |= (uint64_t)blk[2 + i] << (8 * i);
                    a[2 + i] = a[0] > a[1] ? ((6 - i) * a[0] + (i + 1) * a[1]) / 7
                               : i < 4    ? ((4 - i) * a[0] + (i + 1) * a[1]) / 5
                               : i == 4   ? 0
                                          : 255;
                }
                for (i = 0; i < 16; i++) {
                    px[i] = (px[i] & 0xFFFFFF) | a[(bits >> (3 * i)) & 7] << 24;
                }
            }
            for (i = 0; i < 16; i++) {
                int px_x = x * 4 + (i & 3), px_y = y * 4 + (i >> 2);

                if (px_x < w && px_y < h) {
                    rgba[(size_t)px_y * w + px_x] = px[i];
                }
            }
        }
    }
    igz_free(&g);
    *w_out = w;
    *h_out = h;
    return rgba;
}

/* --- materials --- */

/* The colour map a material reaches, by its objects' pointers: the name of its picture's file, or NULL */
static const char *colour_map(const Igz *g, uint32_t obj) {
    uint32_t *stack = malloc(sizeof(uint32_t) * (g->nobjs + 1)), *seen = calloc(g->nobjs + 1, sizeof(uint32_t)), n = 0;
    const char *found = NULL;

    if (stack == NULL || seen == NULL) {
        free(stack);
        free(seen);
        return NULL;
    }
    stack[n++] = obj;
    while (n > 0 && found == NULL) {
        uint32_t x = stack[--n], lo = 0, hi = g->nobjs, end, f;

        while (lo < hi) { /* its place among the objects: the next one is where it ends */
            uint32_t mid = (lo + hi) / 2;

            if (g->objs[mid] <= x) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        if (lo == 0 || g->objs[lo - 1] != x || seen[lo - 1]) {
            continue;
        }
        seen[lo - 1] = 1;
        end = lo < g->nobjs ? g->objs[lo] : g->sec_size[1];
        for (f = x; f + 8 <= end; f += 8) {
            if (in_sorted(g->rhnd, g->nrhnd, f)) {
                const char *file = NULL;

                /* a picture is the object "image" in a file of its own; the full-size colour map, not the half-size ones nor the
                   fur's fibre pattern */
                if (handle_name(g, s1_32(g, f), &file) != NULL && SDL_strncmp(file, "ColorMap,", 9) == 0 &&
                    SDL_strstr(file, "FiberMap") == NULL) {
                    found = file;
                    break;
                }
            }
            if (in_sorted(g->rofs, g->nrofs, f) && n < g->nobjs) {
                stack[n++] = (uint32_t)(s1_64(g, f) & 0x7FFFFFF);
            }
        }
    }
    free(stack);
    free(seen);
    return found;
}

/* The material file's material called name: its colour map's file name, or NULL */
static const char *material_picture(const Igz *g, const char *name) {
    uint32_t names, list, n, i;

    if (!igz_first(g, "igNameList", &names) || !igz_first(g, "igObjectList", &list)) {
        return NULL;
    }
    n = (uint32_t)(s1_64(g, names + 16) & 0xFFFFFFFF);
    for (i = 0; i < n && i < 4096; i++) {
        uint64_t s = s1_64(g, names + 40 + 16 * (uint64_t)i);

        if (s < g->tstr_n && strcmp(g->strs[s], name) == 0) {
            return colour_map(g, (uint32_t)(s1_64(g, list + 40 + 8 * (uint64_t)i) & 0x7FFFFFF));
        }
    }
    return NULL;
}

/* --- the model --- */

static float half(uint16_t h) {
    int e = (h >> 10) & 31, m = h & 1023;
    float v = e == 0 ? (float)m / 16777216.0f : (float)(1024 + m) * SDL_powf(2, (float)(e - 25));

    return h & 0x8000 ? -v : v;
}

/* An element of a vertex: up to 4 floats, from its type (2 three floats, 1 two, 3 four; 42 two halves, 43 four) */
static int element(const uint8_t *p, int type, float out[4]) {
    int n = type == 1 ? 2 : type == 2 ? 3 : type == 3 ? 4 : type == 42 ? 2 : type == 43 ? 4 : 0, i;

    for (i = 0; i < n; i++) {
        if (type >= 42) {
            out[i] = half((uint16_t)(p[i * 2] | p[i * 2 + 1] << 8));
        } else {
            uint32_t u = rd32(p + i * 4);

            memcpy(&out[i], &u, 4);
        }
    }
    return n;
}

typedef struct {
    char *material; /* its material's name, and the namespace (the material file's name) */
    char *space;
} CallMaterial;

/* One draw call into m: its points turned to glTF's axes, its triangles; 0 if it isn't as expected */
static int read_call(const Igz *g, uint64_t call, RemasterMesh *m, int image) {
    uint64_t vb = s1_64(g, s1_64(g, call + 72) + 32), ib = s1_64(g, s1_64(g, call + 80) + 32), fmt, ep;
    uint32_t nv = (uint32_t)s1_64(g, vb + 96), stride, ni, isz, i, k;
    int pos_t = -1, pos_o = 0, nrm_t = -1, nrm_o = 0, uv_t = -1, uv_o = 0, base = m->nvert, first = m->ntri;
    const uint8_t *vdat, *idat;
    int wide;

    fmt = s1_64(g, vb + 48);
    stride = s1_32(g, fmt + 12);
    ep = s1_64(g, fmt + 24) & 0x7FFFFFF;
    for (k = 0; k < 32; k++) {
        const uint8_t *e = igz_at(g, ep + k * 12, 12);

        if (e == NULL || e[0] == 44) {
            break;
        }
        if (e[4] == 0 && e[5] == 0) {
            pos_t = e[0], pos_o = e[8] | e[9] << 8;
        } else if (e[4] == 1 && e[5] == 0) {
            nrm_t = e[0], nrm_o = e[8] | e[9] << 8;
        } else if (e[4] == 5 && e[5] == 0) {
            uv_t = e[0], uv_o = e[8] | e[9] << 8;
        }
    }
    ni = (uint32_t)s1_64(g, ib + 88);
    isz = (uint32_t)(s1_64(g, ib + 32) & 0xFFFFFF);
    wide = isz >= ni * 4; /* 32-bit indices only if there's room for them */
    vdat = igz_at(g, s1_64(g, vb + 40), (uint64_t)nv * stride);
    idat = igz_at(g, s1_64(g, ib + 40), (uint64_t)ni * (wide ? 4 : 2));
    if (vdat == NULL || idat == NULL || nv == 0 || stride == 0 || stride > 256 || pos_t < 0 || ni < 3 ||
        m->ntri + (int)(ni / 3) > REMASTER_MAX_TRIS || !remaster_mesh_reserve(m, m->nvert + (int)nv, m->ntri + (int)(ni / 3))) {
        return 0;
    }
    for (i = 0; i < nv; i++) {
        const uint8_t *v = vdat + (size_t)i * stride;
        float p[4] = { 0, 0, 0, 0 }, n[4] = { 0, 0, 1, 0 }, t[4] = { 0, 0, 0, 0 };
        int at = base + (int)i;

        if (pos_o + 12 > (int)stride || element(v + pos_o, pos_t, p) < 3) {
            return 0;
        }
        if (nrm_t >= 0 && nrm_o + 6 <= (int)stride) {
            element(v + nrm_o, nrm_t, n);
        }
        if (uv_t >= 0 && uv_o + 4 <= (int)stride) {
            element(v + uv_o, uv_t, t);
        }
        /* z up and facing +x, in centimetres, to y up and facing +z, in metres: a turn, x to z and z to y */
        m->pos[at * 3] = p[1] * 0.01f;
        m->pos[at * 3 + 1] = p[2] * 0.01f;
        m->pos[at * 3 + 2] = p[0] * 0.01f;
        m->normal[at * 3] = n[1];
        m->normal[at * 3 + 1] = n[2];
        m->normal[at * 3 + 2] = n[0];
        m->uv[at * 2] = t[0];
        m->uv[at * 2 + 1] = t[1];
        m->rgba[at] = 0xFFFFFFFFu;
    }
    m->nvert += (int)nv;
    for (i = 0; i + 2 < ni; i += 3) {
        for (k = 0; k < 3; k++) {
            uint32_t x = wide ? rd32(idat + (i + k) * 4) : (uint32_t)(idat[(i + k) * 2] | idat[(i + k) * 2 + 1] << 8);

            m->tri[m->ntri * 3 + (int)k] = (uint32_t)base + (x < nv ? x : 0);
        }
        m->ntri++;
    }
    if (nrm_t < 0) {
        remaster_mesh_face_normals(m, base);
    }
    return remaster_mesh_add_part(m, first, m->ntri - first, image);
}

/* --- finding a hero's archives --- */

/* What each hero is called in that game's archives' names (the game's hero_name order): not "roo", which is Ripper Roo's too, nor
   "kong". N. Brio, Koala Kong and Rilla Roo aren't drivers in Nitro-Fueled, so in practice they have none */
static const char *const HeroKeys[8][2] = {
    { "crash", NULL }, { "coco", NULL }, { "cortex", NULL }, { "brio", NULL },
    { "tiny", NULL },  { "koala", NULL }, { "dingo", NULL }, { "rilla", NULL },
};

typedef struct {
    char **paths;
    int n;
} PakList;

static SDL_EnumerationResult SDLCALL list_one(void *ud, const char *dir, const char *name) {
    PakList *l = ud;
    size_t n = strlen(name);

    if (n > 4 && SDL_strcasecmp(name + n - 4, ".pak") == 0 && l->n < MAX_PAKS) {
        char *p = SDL_malloc(strlen(dir) + n + 2);

        if (p != NULL) {
            SDL_snprintf(p, strlen(dir) + n + 2, "%s%s", dir, name);
            l->paths[l->n++] = p;
        }
    } else if (SDL_strcasecmp(name, "archives") == 0) {
        char sub[1024];

        SDL_snprintf(sub, sizeof(sub), "%s%s/", dir, name);
        SDL_EnumerateDirectory(sub, list_one, l);
    }
    return SDL_ENUM_CONTINUE;
}

/* The archive in the list for hero i whose name ends so (_outfit_default_skins.pak): the shortest such name, so Crash's own and not
   another driver's that has his name in it */
static const char *find_pak(const PakList *l, int i, const char *ending) {
    const char *best = NULL;
    size_t best_n = 0;
    int k, key;

    for (k = 0; k < l->n; k++) {
        const char *b = base_name(l->paths[k]);
        size_t n = strlen(b), e = strlen(ending);

        if (n <= e || SDL_strcasecmp(b + n - e, ending) != 0 || SDL_strncasecmp(b, "driver", 6) != 0) {
            continue;
        }
        for (key = 0; key < 2 && HeroKeys[i][key] != NULL; key++) {
            char low[256];
            size_t c;

            for (c = 0; c < n - e && c + 1 < sizeof(low); c++) {
                low[c] = (char)SDL_tolower((unsigned char)b[c]);
            }
            low[c] = 0;
            if (SDL_strstr(low + 6, HeroKeys[i][key]) != NULL && (best == NULL || n < best_n)) {
                best = l->paths[k];
                best_n = n;
            }
        }
    }
    return best;
}

/* The model at the least detail above the most (LOD 1), or the most if that's all there is */
static const PakFile *find_model(const Pak *k) {
    static const char *const Lods[] = { "_LOD_1_stripped.igz", "_LOD_0_stripped.igz", "_LOD_2_stripped.igz", "_LOD_1.igz", "_LOD_0.igz" };
    size_t l;
    int i;

    for (l = 0; l < sizeof(Lods) / sizeof(Lods[0]); l++) {
        for (i = 0; i < k->count; i++) {
            const char *p = k->files[i].path;
            size_t n = strlen(p), e = strlen(Lods[l]);

            if (n > e && SDL_strcasecmp(p + n - e, Lods[l]) == 0 && SDL_strcasestr(p, "driver") != NULL) {
                return &k->files[i];
            }
        }
    }
    return NULL;
}

/* A picture of the materials' archive by its file's name, into m: its index, or -1 */
static int add_picture(RemasterMesh *m, Pak *mats, const char *name, char **seen_names, int *seen_index, int *nseen) {
    char file[1024];
    const PakFile *f;
    uint8_t *b;
    uint32_t *rgba;
    int w = 0, h = 0, i, index = -1;

    for (i = 0; i < *nseen; i++) {
        if (strcmp(seen_names[i], name) == 0) {
            return seen_index[i];
        }
    }
    SDL_snprintf(file, sizeof(file), "%s.igz", name);
    f = pak_find(mats, file);
    b = f != NULL ? pak_read(mats, f) : NULL;
    rgba = b != NULL ? read_picture(b, f->size, &w, &h) : NULL;
    if (rgba != NULL) {
        index = remaster_mesh_add_image(m, rgba, w, h);
    }
    free(rgba);
    free(b);
    if (*nseen < 64) {
        seen_names[*nseen] = SDL_strdup(name);
        seen_index[*nseen] = index;
        (*nseen)++;
    }
    return index;
}

int nitro_read_hero(RemasterMesh *m, int hero, const char *dir) {
    PakList list;
    const char *skins_path, *mats_path;
    Pak skins, mats;
    const PakFile *mf;
    uint8_t *model = NULL, *matfile = NULL;
    Igz g, mg;
    int have_mg = 0, ok = 0, i, nseen = 0;
    uint32_t md;
    char *seen_names[64];
    int seen_index[64];

    memset(m, 0, sizeof(*m));
    memset(&skins, 0, sizeof(skins));
    memset(&mats, 0, sizeof(mats));
    memset(&g, 0, sizeof(g));
    if (hero < 1 || hero > 8 || dir == NULL) {
        return 0;
    }
    list.paths = SDL_calloc(MAX_PAKS, sizeof(char *));
    list.n = 0;
    if (list.paths == NULL) {
        return 0;
    }
    SDL_EnumerateDirectory(dir, list_one, &list);
    skins_path = find_pak(&list, hero - 1, "_outfit_default_skins.pak");
    mats_path = find_pak(&list, hero - 1, "_outfit_default_materials.pak");
    if (skins_path == NULL || !pak_open(&skins, skins_path)) {
        goto done;
    }
    if (mats_path != NULL && !pak_open(&mats, mats_path)) {
        SDL_Log("remaster: %s isn't an archive that can be read: no pictures", mats_path);
    }
    mf = find_model(&skins);
    model = mf != NULL ? pak_read(&skins, mf) : NULL;
    if (model == NULL || !igz_open(&g, model, mf->size) || !igz_first(&g, "igModelData", &md)) {
        SDL_Log("remaster: %s has no driver's model that can be read", skins_path);
        goto done;
    }
    {
        uint64_t n = s1_64(&g, md + 112), list_at = s1_64(&g, md + 128) & 0x7FFFFFF, c;

        for (c = 0; c < n && c < 256; c++) {
            uint64_t call = s1_64(&g, list_at + 8 * c) & 0x7FFFFFF;
            const char *space = NULL, *mat = handle_name(&g, s1_32(&g, call + 64), &space);
            const char *pic = NULL;
            int image = -1;

            /* its material's file, once: the handle's namespace up to its first comma (the rest says which model asked) */
            if (mat != NULL && space != NULL && mats.io != NULL && !have_mg) {
                char file[512];
                const PakFile *f;

                SDL_snprintf(file, sizeof(file), "%.*s.igz", (int)strcspn(space, ","), space);
                f = pak_find(&mats, file);
                matfile = f != NULL ? pak_read(&mats, f) : NULL;
                have_mg = matfile != NULL && igz_open(&mg, matfile, f->size) ? 1 : -1;
            }
            if (mat != NULL && have_mg == 1) {
                pic = material_picture(&mg, mat);
            }
            if (pic != NULL) {
                image = add_picture(m, &mats, pic, seen_names, seen_index, &nseen);
            }
            if (!read_call(&g, call, m, image)) {
                SDL_Log("remaster: %s's draw call %d isn't as expected: left out", mf->path, (int)c);
            }
        }
    }
    ok = remaster_mesh_finish(m);
done:
    if (have_mg == 1) {
        igz_free(&mg);
    }
    igz_free(&g);
    free(model);
    free(matfile);
    pak_close(&skins);
    pak_close(&mats);
    for (i = 0; i < nseen; i++) {
        SDL_free(seen_names[i]);
    }
    for (i = 0; i < list.n; i++) {
        SDL_free(list.paths[i]);
    }
    SDL_free(list.paths);
    return ok;
}

const char *nitro_folder(void) {
    static char path[1024];

    if (path[0] == '\0') {
        char note[1100];

        SDL_snprintf(path, sizeof(path), "%sremaster/nitro/", folders_user());
        if (!SDL_GetPathInfo(path, NULL)) {
            SDL_CreateDirectory(path);
        }
        SDL_snprintf(note, sizeof(note), "%sPUT NITRO-FUELED FILES HERE.txt", path);
        if (!SDL_GetPathInfo(note, NULL)) {
            static const char Text[] =
                "The remaster layer (F3 in a game) draws the heroes with their models from your own copy of\r\n"
                "Crash Team Racing Nitro-Fueled. Put that game's driver archives here, from its archives folder:\r\n"
                "\r\n"
                "    driver<NAME>_outfit_default_skins.pak and driver<NAME>_outfit_default_materials.pak\r\n"
                "\r\n"
                "for each hero (drivercrash_outfit_default_skins.pak and so on), or the whole archives folder.\r\n"
                "They're read when the remaster's look first shows a hero, and nothing is copied anywhere.\r\n"
                "A hero with a remaster/NAME.glb of its own uses that instead.\r\n";
            SDL_IOStream *io = SDL_IOFromFile(note, "wb");

            if (io != NULL) {
                SDL_WriteIO(io, Text, sizeof(Text) - 1);
                SDL_CloseIO(io);
            }
        }
    }
    return path;
}
