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

/* --- archives --- */

typedef struct {
    char *path;          /* the file's, in the archive */
    uint64_t offset;
    uint32_t size, comp; /* comp: 0xFFFFFFFF for stored whole, or the packing (top 4 bits) and its first block's entry */
} PakFile;

typedef struct {
    SDL_IOStream *io;
    uint8_t *bytes;      /* the whole archive, for one that's a file of another (it's read from these), or NULL */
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
    free(k->bytes);
    memset(k, 0, sizeof(*k));
}

static int pak_open_io(Pak *k, SDL_IOStream *io, uint8_t *bytes);

static int pak_open(Pak *k, const char *path) {
    return pak_open_io(k, SDL_IOFromFile(path, "rb"), NULL);
}

/* An archive from a file of another (bytes, size: it's freed with it) */
static int pak_open_bytes(Pak *k, uint8_t *bytes, size_t size) {
    SDL_IOStream *io = bytes != NULL ? SDL_IOFromConstMem(bytes, size) : NULL;

    if (io == NULL) {
        free(bytes);
        return 0;
    }
    return pak_open_io(k, io, bytes);
}

static int pak_open_io(Pak *k, SDL_IOStream *io, uint8_t *bytes) {
    uint8_t h[56], *ent = NULL, *names = NULL;
    uint64_t names_at;
    uint32_t names_size;
    Sint64 total;
    int i, ok = 0;

    memset(k, 0, sizeof(*k));
    k->io = io;
    k->bytes = bytes;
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

/* Work shared among several threads: a file's packed blocks, each on its own, and a picture's rows. They're most of what reading a
   model takes, and an arena has a hundred. One job at a time (whoever reads holds model.c's lock): its parts are done by the
   reader and the others together, and the reader waits for the last. work: lzma_work_size() bytes, a thread's own, or NULL. */
#define MAX_HELPERS 6
static void (*JobPart)(void *job, int part, void *work);
static void *Job;
static int JobParts;
static SDL_AtomicInt NextPart;
static SDL_Semaphore *JobStart, *JobDone;

static void job_parts(void *work) {
    int i;

    while ((i = SDL_AddAtomicInt(&NextPart, 1)) < JobParts) {
        JobPart(Job, i, work);
    }
}

static int SDLCALL helper(void *unused) {
    void *work = malloc(lzma_work_size());

    (void)unused;
    for (;;) {
        SDL_WaitSemaphore(JobStart);
        job_parts(work);
        SDL_SignalSemaphore(JobDone);
    }
    return 0;
}

static void share_out(void (*part)(void *job, int part, void *work), void *job, int parts) {
    static void *work;
    static int helpers = -1;
    int i, others;

    if (work == NULL) {
        work = malloc(lzma_work_size());
    }
    if (helpers < 0) {
        int want = SDL_GetNumLogicalCPUCores() / 2 - 1;

        JobStart = SDL_CreateSemaphore(0);
        JobDone = SDL_CreateSemaphore(0);
        want = want > MAX_HELPERS ? MAX_HELPERS : want;
        for (helpers = 0; JobStart != NULL && JobDone != NULL && helpers < want; helpers++) {
            SDL_Thread *t = SDL_CreateThread(helper, "remaster helper", NULL);

            if (t == NULL) {
                break;
            }
            SDL_DetachThread(t);
        }
    }
    JobPart = part;
    Job = job;
    JobParts = parts;
    SDL_SetAtomicInt(&NextPart, 0);
    others = parts - 1 < helpers ? parts - 1 : helpers;
    for (i = 0; i < others; i++) {
        SDL_SignalSemaphore(JobStart);
    }
    job_parts(work);
    for (i = 0; i < others; i++) {
        SDL_WaitSemaphore(JobDone);
    }
}

typedef struct {
    const uint8_t *in; /* five bytes of properties, then the stream, len bytes */
    uint32_t len, size;
    uint8_t *out;
    int bad;
} Block;

static void unpack_block(void *blocks, int part, void *work) {
    Block *b = (Block *)blocks + part;

    b->bad = work == NULL || lzma_raw(b->in, b->in + 5, b->len, b->out, b->size, work) != b->size;
}

/* A file of the archive, whole: NULL if it can't be read */
static uint8_t *pak_read(Pak *k, const PakFile *f) {
    uint32_t blocks = (f->size + PAK_BLOCK - 1) / PAK_BLOCK, b;
    uint8_t *out, *packed = NULL;
    Block *list = NULL;
    size_t used = 0, room = 0;
    int shift, n_list = 0, i;

    if (f->comp == 0xFFFFFFFFu) {
        return read_at(k->io, f->offset, f->size);
    }
    out = malloc((size_t)f->size + 1);
    list = malloc(sizeof(*list) * ((size_t)blocks + 1));
    if (out == NULL || list == NULL) {
        goto broken;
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
        if (f->comp >> 28 != 2 || len > PAK_BLOCK * 2) {
            goto broken; /* only LZMA is read: the drivers' archives have nothing else */
        }
        if (used + len + 5 > room) {
            uint8_t *more;

            room = (used + len + 5) * 2;
            more = realloc(packed, room);
            if (more == NULL) {
                goto broken;
            }
            packed = more;
        }
        if (SDL_ReadIO(k->io, packed + used, len + 5) != len + 5) {
            goto broken;
        }
        list[n_list].len = len;
        list[n_list].size = n;
        list[n_list++].out = out + (size_t)b * PAK_BLOCK;
        used += len + 5;
    }
    /* (where each is, once they've stopped moving) */
    for (i = 0, used = 0; i < n_list; i++) {
        list[i].in = packed + used;
        used += list[i].len + 5;
    }
    share_out(unpack_block, list, n_list);
    for (i = 0; i < n_list; i++) {
        if (list[i].bad) {
            goto broken;
        }
    }
    free(list);
    free(packed);
    return out;
broken:
    free(list);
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

/* A block of 4 by 4 texels' colours. BC1's own (punch) has a see-through texel where its first colour isn't the greater; BC3's
   colours are always four */
static void bc1_block(const uint8_t *s, uint32_t px[16], int punch) {
    uint32_t c0 = s[0] | s[1] << 8, c1 = s[2] | s[3] << 8, bits = rd32(s + 4), pal[4][3];
    int i, k;

    for (i = 0; i < 2; i++) {
        uint32_t c = i ? c1 : c0;

        pal[i][0] = ((c >> 11) & 31) * 255 / 31;
        pal[i][1] = ((c >> 5) & 63) * 255 / 63;
        pal[i][2] = (c & 31) * 255 / 31;
    }
    for (k = 0; k < 3; k++) {
        if (c0 > c1 || !punch) {
            pal[2][k] = (2 * pal[0][k] + pal[1][k]) / 3;
            pal[3][k] = (pal[0][k] + 2 * pal[1][k]) / 3;
        } else {
            pal[2][k] = (pal[0][k] + pal[1][k]) / 2;
            pal[3][k] = 0;
        }
    }
    for (i = 0; i < 16; i++) {
        const uint32_t *c = pal[(bits >> (2 * i)) & 3];

        px[i] = c[0] | c[1] << 8 | c[2] << 16 | (punch && c0 <= c1 && ((bits >> (2 * i)) & 3) == 3 ? 0 : 0xFF000000u);
    }
}

/* A block of 4 by 4 texels of one value each, as BC3's alpha: two ends and six between, or four and the two limits */
static void value_block(const uint8_t *blk, uint32_t out[16]) {
    uint32_t a[8];
    uint64_t bits = 0;
    int i;

    a[0] = blk[0];
    a[1] = blk[1];
    for (i = 0; i < 6; i++) {
        bits |= (uint64_t)blk[2 + i] << (8 * i);
        a[2 + i] = a[0] > a[1] ? ((6 - i) * a[0] + (i + 1) * a[1]) / 7 : i < 4 ? ((4 - i) * a[0] + (i + 1) * a[1]) / 5 : i == 4 ? 0 : 255;
    }
    for (i = 0; i < 16; i++) {
        out[i] = a[(bits >> (3 * i)) & 7];
    }
}

/* A picture's blocks, eight rows of them a part (share_out) */
typedef struct {
    const uint8_t *data;
    uint32_t *rgba;
    int w, h, bw, aw, bpb, normal;
} PictureRows;

static void picture_row(void *rows, int part, void *work) {
    const PictureRows *r = rows;
    int x, y;

    (void)work;
    for (y = part * 8; y < part * 8 + 8 && y * 4 < r->h; y++) {
        for (x = 0; x < r->bw; x++) {
            const uint8_t *blk = r->data + (size_t)(((y >> 3) * (r->aw / 8) + (x >> 3)) * 64 + morton(x & 7, y & 7)) * (size_t)r->bpb;
            uint32_t px[16];
            int i;

            if (r->normal && r->bpb == 16) {
                uint32_t ny[16], nx[16];

                value_block(blk, ny);
                value_block(blk + 8, nx);
                for (i = 0; i < 16; i++) {
                    px[i] = nx[i] | ny[i] << 8 | 0xFFFF0000u;
                }
            } else {
                bc1_block(blk + r->bpb - 8, px, r->bpb == 8);
                if (r->bpb == 16) {
                    uint32_t a[16];

                    value_block(blk, a);
                    for (i = 0; i < 16; i++) {
                        px[i] = (px[i] & 0xFFFFFF) | a[i] << 24;
                    }
                }
            }
            for (i = 0; i < 16; i++) {
                int px_x = x * 4 + (i & 3), px_y = y * 4 + (i >> 2);

                if (px_x < r->w && px_y < r->h) {
                    r->rgba[(size_t)px_y * r->w + px_x] = px[i];
                }
            }
        }
    }
}

/* An igImage2's top level, as RGBA: BC1 or BC3 (told apart by its size), in 8 by 8 tiles of blocks, each in Morton order. A normal
   map's (normal) 16 bytes a block are two blocks of values, as BC5's: its y, up the picture, then its x, 128 for none of either; it
   comes back with x in red and y in green */
static uint32_t *read_picture(const uint8_t *file, size_t size, int *w_out, int *h_out, int normal) {
    Igz g;
    uint32_t o, *rgba = NULL;
    const uint8_t *data;
    int w, h, bw, bh, aw, ah, bpb;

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
    if (rgba != NULL) {
        PictureRows r = { data, rgba, w, h, bw, aw, bpb, normal };

        share_out(picture_row, &r, (bh + 7) / 8);
    }
    /* a BC1 picture with only a few see-through texels has none: they're its black ones (a leaf's picture is see-through all round) */
    if (rgba != NULL && bpb == 8) {
        size_t n = (size_t)w * (size_t)h, clear = 0, i;

        for (i = 0; i < n; i++) {
            clear += (rgba[i] >> 24) == 0;
        }
        for (i = 0; clear * 50 < n && i < n; i++) {
            rgba[i] |= 0xFF000000u;
        }
    }
    igz_free(&g);
    *w_out = w;
    *h_out = h;
    return rgba;
}

/* --- materials --- */

/* The objects one reaches by its pointers, itself first: their places among the file's objects, count of them, to be freed */
static uint32_t *reach(const Igz *g, uint32_t obj, uint32_t *count) {
    uint32_t *stack = malloc(sizeof(uint32_t) * (g->nobjs + 1)), *out = malloc(sizeof(uint32_t) * (g->nobjs + 1)), n = 0;
    uint8_t *seen = calloc(g->nobjs + 1, 1);

    *count = 0;
    if (stack == NULL || out == NULL || seen == NULL) {
        free(stack);
        free(out);
        free(seen);
        return NULL;
    }
    stack[n++] = obj;
    while (n > 0) {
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
        out[(*count)++] = lo - 1;
        end = lo < g->nobjs ? g->objs[lo] : g->sec_size[1];
        for (f = x; f + 8 <= end; f += 8) {
            if (in_sorted(g->rofs, g->nrofs, f) && n < g->nobjs) {
                stack[n++] = (uint32_t)(s1_64(g, f) & 0x7FFFFFF);
            }
        }
    }
    free(stack);
    free(seen);
    return out;
}

/* The colour map a material reaches, by its objects' pointers: the name of its picture's file, or NULL */
static const char *colour_map(const Igz *g, uint32_t obj) {
    uint32_t count, *objs = reach(g, obj, &count), i, f;
    const char *found = NULL;

    for (i = 0; objs != NULL && i < count && found == NULL; i++) {
        uint32_t x = g->objs[objs[i]], end = objs[i] + 1 < g->nobjs ? g->objs[objs[i] + 1] : g->sec_size[1];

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
        }
    }
    free(objs);
    return found;
}

/* A shader's setting is an igShaderConstantValue of some kind, its name in the object it points to. A material's points' colours
   aren't colours when it sways: a plant has how far each point moves there (its shader's vertexWibbleEnabled is on), and grass is of
   a shader that always does (material_read) */

/* The material file's material called name: 1 and its object, or 0 */
static int material_object(const Igz *g, const char *name, uint32_t *obj) {
    uint32_t names, list, n, i;

    if (!igz_first(g, "igNameList", &names) || !igz_first(g, "igObjectList", &list)) {
        return 0;
    }
    n = (uint32_t)(s1_64(g, names + 16) & 0xFFFFFFFF);
    for (i = 0; i < n && i < 4096; i++) {
        uint64_t s = s1_64(g, names + 40 + 16 * (uint64_t)i);

        if (s < g->tstr_n && strcmp(g->strs[s], name) == 0) {
            *obj = (uint32_t)(s1_64(g, list + 40 + 8 * (uint64_t)i) & 0x7FFFFFF);
            return 1;
        }
    }
    return 0;
}

/* What a draw call's material is, as far as it's read */
typedef struct {
    const char *maps[2]; /* its colour maps' files: one, or a blended material's two, the one that lies under first */
    int nmaps;
    int blended;         /* its shader (UberShaderBlended) mixes two pictures, stone and its moss, by each point's fourth colour value */
    int decal;           /* its shader (GBufferDecal) lays it over the faces under it: drawn only if its picture's edges are sharp
                            (a crate's lettering), as nothing here fades one in (a patch of mud on the ground) */
    int sways;           /* its points' colours are how far each moves, not colours (sways) */
    int flip;            /* the points' fourth value is the other way up */
    int solid;           /* its pictures' alpha isn't how much of them shows: it neither clips by it nor blends, and the alpha is a
                            height for its shader */
    const char *surface; /* its "Composite3" picture, or NULL: how glossy (green) and how much a metal (blue) it is at each texel */
    const char *normals[2]; /* each of maps' normal map, or NULL: the one of its "NormalMap" pictures named most like it */
} Material;

/* How far two pictures' names are the same, from where their files' are (after the kind, to its comma): a colour map's
   "textures@!actors!Playable!Crash!CrashFur_C`tga" and its normal map's "...CrashFur_N`tga" differ only at the end */
static int names_alike(const char *a, const char *b) {
    int n = 0;

    a = strchr(a, ',') != NULL ? strchr(a, ',') + 1 : a;
    b = strchr(b, ',') != NULL ? strchr(b, ',') + 1 : b;
    while (a[n] != 0 && a[n] == b[n]) {
        n++;
    }
    return n;
}

/* The file's material called name, read: 0 if it hasn't one. Its pictures are igGraphicsTexture objects, in the file in the order its
   shader takes them (a blended one's: the first colour map, the second, then their normal maps); whether it clips by alpha is its
   CAlphaClipBundle's flag, and whether it blends a bit of the material's own flags */
static int material_read(const Igz *g, const char *name, Material *mat) {
    uint32_t obj, count, *objs, i, f;
    const char *normals[16];
    int clip = -1, nnormals = 0, k, j;

    memset(mat, 0, sizeof(*mat));
    if (!material_object(g, name, &obj) || (objs = reach(g, obj, &count)) == NULL) {
        return 0;
    }
    qsort(objs, count, sizeof(uint32_t), cmp_u32);
    for (i = 0; i < count; i++) {
        uint32_t x = g->objs[objs[i]], end = objs[i] + 1 < g->nobjs ? g->objs[objs[i] + 1] : g->sec_size[1];
        const char *type = igz_type(g, x);

        if (strcmp(type, "igGraphicsTexture") == 0) {
            for (f = x; f + 8 <= end; f += 8) {
                const char *file = NULL;

                if (in_sorted(g->rhnd, g->nrhnd, f) && handle_name(g, s1_32(g, f), &file) != NULL && mat->surface == NULL &&
                    SDL_strncmp(file, "Composite3", 10) == 0) {
                    mat->surface = file;
                }
                if (in_sorted(g->rhnd, g->nrhnd, f) && handle_name(g, s1_32(g, f), &file) != NULL &&
                    SDL_strncmp(file, "NormalMap,", 10) == 0 && nnormals < (int)SDL_arraysize(normals)) {
                    normals[nnormals++] = file;
                }
                if (in_sorted(g->rhnd, g->nrhnd, f) && handle_name(g, s1_32(g, f), &file) != NULL &&
                    SDL_strncmp(file, "ColorMap,", 9) == 0 && SDL_strstr(file, "FiberMap") == NULL && mat->nmaps < 2 &&
                    (mat->nmaps == 0 || strcmp(mat->maps[0], file) != 0)) {
                    mat->maps[mat->nmaps++] = file;
                }
            }
        } else if (strcmp(type, "CAlphaClipBundle") == 0 && x + 28 <= end) {
            clip = (s1_32(g, x + 24) & 0xFF) != 0;
        } else if (SDL_strncmp(type, "igShaderConstantValue", 21) == 0 && in_sorted(g->rofs, g->nrofs, x + 16)) {
            uint64_t at = s1_64(g, (s1_64(g, x + 16) & 0x7FFFFFF) + 16);
            const char *setting = at < g->tstr_n ? g->strs[at] : "";
            int on = strcmp(type + 21, "Bool") == 0 && (s1_32(g, x + 24) & 0xFF) != 0;

            mat->blended |= SDL_strncasecmp(setting, "ubershaderblended", 17) == 0;
            mat->decal |= SDL_strncasecmp(setting, "gbufferdecal", 12) == 0;
            mat->sways |= SDL_strncasecmp(setting, "grassoutdoor", 12) == 0 || (on && SDL_strstr(setting, "vertexWibbleEnabled") != NULL);
            mat->flip |= on && SDL_strstr(setting, "flipVertAlphaHeight") != NULL;
        }
    }
    free(objs);
    if (!mat->blended || mat->nmaps < 2) {
        /* one picture: the one it's always been (a hero's material can reach more than one) */
        mat->maps[0] = colour_map(g, obj);
        mat->nmaps = mat->maps[0] != NULL;
    }
    mat->solid = mat->blended || (clip == 0 && !(s1_32(g, obj + 32) & 0x20));
    for (k = 0; k < mat->nmaps; k++) {
        int best = -1;

        for (j = 0; j < nnormals; j++) {
            if (best < 0 || names_alike(mat->maps[k], normals[j]) > names_alike(mat->maps[k], normals[best])) {
                best = j;
            }
        }
        mat->normals[k] = best >= 0 ? normals[best] : NULL;
    }
    return 1;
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

    if (type == 4) { /* four bytes, 0 to 255: a colour, red first */
        for (i = 0; i < 4; i++) {
            out[i] = (float)p[i] / 255.0f;
        }
        return 4;
    }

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

/* A prop's draw calls' vertex elements are logged, to see what a model has that isn't read yet (a level's models' colours) */
static int Describe;

/* A blended material's faces shared between its two pictures, the call's nv points from base and its triangles from first: each
   face is of the picture its points have more of (their fourth colour value: none is the first, all the second), and the faces of
   the first are shaded towards the second's colour by how much of it they'd have, so stone darkens into its moss. The second's faces
   have points of their own, as theirs aren't shaded. 0 if there's no memory */
static int split_layers(RemasterMesh *m, int base, int nv, int first, int image, int image2, int flip) {
    int ntri = m->ntri - first, t, k, c, na = 0, ncopy = 0;
    uint32_t *tris = malloc(sizeof(uint32_t) * 3 * (size_t)(ntri > 0 ? ntri : 1));
    int *copy = malloc(sizeof(int) * (size_t)nv);
    uint8_t *second = malloc((size_t)(ntri > 0 ? ntri : 1));
    float avg[2][3] = { { 0 } };
    int ok = tris != NULL && copy != NULL && second != NULL;

    for (k = 0; ok && k < 2; k++) {
        const RemasterImage *im = &m->images[k == 0 ? image : image2];
        double sum[3] = { 0, 0, 0 };
        size_t i, n = (size_t)im->w * (size_t)im->h;

        for (i = 0; i < n; i++) {
            for (c = 0; c < 3; c++) {
                sum[c] += (double)((im->rgba[i] >> (c * 8)) & 0xFF);
            }
        }
        for (c = 0; c < 3; c++) {
            avg[k][c] = n > 0 ? (float)(sum[c] / (double)n) : 255;
        }
    }
    for (k = 0; ok && k < nv; k++) {
        copy[k] = -1;
    }
    for (t = 0; ok && t < ntri; t++) {
        const uint32_t *i = &m->tri[(first + t) * 3];
        int a = 0;

        for (k = 0; k < 3; k++) {
            a += (int)(m->rgba[i[k]] >> 24);
        }
        second[t] = (uint8_t)(flip ? a < 3 * 128 : a >= 3 * 128);
        na += !second[t];
        for (k = 0; second[t] && k < 3; k++) {
            if (copy[(int)i[k] - base] < 0) {
                copy[(int)i[k] - base] = ncopy++;
            }
        }
    }
    ok = ok && remaster_mesh_reserve(m, m->nvert + ncopy, m->ntri);
    for (k = 0; ok && k < nv; k++) {
        int v = base + k, a = (int)(m->rgba[v] >> 24);
        float w = (float)(flip ? 255 - a : a) / 255.0f;
        uint32_t own = m->rgba[v], shaded = own & 0xFF000000u;

        for (c = 0; c < 3; c++) {
            float want = avg[0][c] + (avg[1][c] - avg[0][c]) * w, tint = avg[0][c] > 0 ? want / avg[0][c] : 1;

            shaded |= (uint32_t)((float)((own >> (c * 8)) & 0xFF) * (tint > 1 ? 1 : tint)) << (c * 8);
        }
        m->rgba[v] = shaded;
        if (copy[k] >= 0) {
            int to = m->nvert + copy[k];

            memcpy(&m->pos[to * 3], &m->pos[v * 3], sizeof(float) * 3);
            memcpy(&m->normal[to * 3], &m->normal[v * 3], sizeof(float) * 3);
            memcpy(&m->uv[to * 2], &m->uv[v * 2], sizeof(float) * 2);
            m->rgba[to] = own;
        }
    }
    if (ok) {
        int at[2] = { 0, na };

        /* the first picture's faces, then the second's */
        for (t = 0; t < ntri; t++) {
            const uint32_t *i = &m->tri[(first + t) * 3];
            uint32_t *out = &tris[at[second[t]]++ * 3];

            for (k = 0; k < 3; k++) {
                out[k] = second[t] ? (uint32_t)(m->nvert + copy[(int)i[k] - base]) : i[k];
            }
        }
        memcpy(&m->tri[first * 3], tris, sizeof(uint32_t) * 3 * (size_t)ntri);
        m->nvert += ncopy;
        ok = (na == 0 || remaster_mesh_add_part(m, first, na, image)) && (na == ntri || remaster_mesh_add_part(m, first + na, ntri - na, image2));
    }
    free(tris);
    free(copy);
    free(second);
    return ok;
}

/* One draw call into m: its points turned to glTF's axes, its triangles; 0 if it isn't as expected. plain: its points' colours
   aren't colours (a material that sways), so they're left white. image2: a blended material's second picture, or -1 */
/* A driver's skeleton (igSkeleton2: its bones' list, each a name, its parent's place in the list and its own among the blend
   matrices, and those matrices, each bone's as the model rests, inverted; rows, the fourth where it is), kept by the bones'
   places among the matrices, which is what a point's bones are counted in. Before the model's points are read: read_call
   then reads each point's bones too. 0, and none kept, if it isn't there or isn't as expected */
static int read_skeleton(const Igz *g, RemasterMesh *m) {
    uint32_t sk, n, i, nm;
    uint64_t list, arr, inv;
    short *slot = NULL; /* each list place's among the matrices */
    int ok = 0, k;

    if (!igz_first(g, "igSkeleton2", &sk)) {
        return 0;
    }
    list = s1_64(g, sk + 24) & 0x7FFFFFF;
    n = s1_32(g, list + 12);
    arr = s1_64(g, list + 32);
    nm = (uint32_t)(s1_64(g, sk + 32) & 0xFFFFFF) / 64;
    inv = s1_64(g, sk + 40);
    if (n == 0 || n > 1024 || nm == 0 || nm > 256 || igz_at(g, arr, (uint64_t)n * 8) == NULL || igz_at(g, inv, (uint64_t)nm * 64) == NULL) {
        return 0;
    }
    slot = malloc(sizeof(short) * n);
    m->bone_name = calloc(nm, sizeof(*m->bone_name));
    m->bone_parent = malloc(sizeof(short) * nm);
    m->bone_at = calloc(nm, sizeof(float) * 3);
    m->bone_order = calloc(nm, sizeof(short));
    m->bone_back = calloc(nm, sizeof(float) * 12);
    if (slot == NULL || m->bone_name == NULL || m->bone_parent == NULL || m->bone_at == NULL || m->bone_order == NULL ||
        m->bone_back == NULL) {
        goto done;
    }
    for (i = 0; i < nm; i++) {
        m->bone_parent[i] = -1;
    }
    for (i = 0; i < n; i++) {
        uint64_t b = rd64(igz_at(g, arr, (uint64_t)n * 8) + i * 8) & 0x7FFFFFF;
        int32_t parent = (int32_t)s1_32(g, b + 24), at = (int32_t)s1_32(g, b + 28);
        uint64_t name = s1_64(g, b + 16);
        float *q;
        float mat[16];

        slot[i] = (short)(at >= 0 && at < (int32_t)nm ? at : -1);
        if (slot[i] < 0) {
            continue;
        }
        /* (a parent's before its bone in the list; one that isn't, or has no matrix, is no parent) */
        m->bone_parent[at] = (short)(parent >= 0 && parent < (int32_t)i && slot[parent] < at ? slot[parent] : -1);
        SDL_strlcpy(m->bone_name[at], name < g->tstr_n ? g->strs[name] : "", sizeof(m->bone_name[at]));
        memcpy(mat, igz_at(g, inv, (uint64_t)nm * 64) + (size_t)at * 64, sizeof(mat));
        m->bone_order[at] = (short)i;
        for (k = 0; k < 9; k++) {
            m->bone_back[at * 12 + k] = mat[k % 3 * 4 + k / 3]; /* (its rows are the file's columns) */
        }
        memcpy(&m->bone_back[at * 12 + 9], &mat[12], sizeof(float) * 3);
        q = &m->bone_at[at * 3];
        /* where the joint is: the inverse's fourth row turned back by its first three (z up and facing +x, in centimetres, to
           y up and facing +z, in metres, as the points are) */
        q[2] = -(mat[12] * mat[0] + mat[13] * mat[1] + mat[14] * mat[2]) * 0.01f;
        q[0] = -(mat[12] * mat[4] + mat[13] * mat[5] + mat[14] * mat[6]) * 0.01f;
        q[1] = -(mat[12] * mat[8] + mat[13] * mat[9] + mat[14] * mat[10]) * 0.01f;
    }
    m->nbones = (int)nm;
    ok = 1;
done:
    free(slot);
    if (!ok) {
        free(m->bone_name);
        free(m->bone_parent);
        free(m->bone_at);
        free(m->bone_order);
        free(m->bone_back);
        m->bone_order = NULL;
        m->bone_back = NULL;
        m->bone_name = NULL;
        m->bone_parent = NULL;
        m->bone_at = NULL;
        m->nbones = 0;
    }
    return ok;
}

/* A point's bones (the model has a skeleton, read_skeleton): up to eight, each a share of 255 (a vertex's usage 6, two fours of
   bytes) and a place among its call's bones (usage 8, two fours of whole numbers), which is a run of the model's list of them
   (palette, n). The four it moves most with are kept, their shares made 255 together. */
static void read_skin(const uint8_t *v, int stride, const int w_o[2], const int i_o[2], const uint8_t *palette, uint32_t n, int nbones,
                      unsigned char *bone, unsigned char *share) {
    int best[4] = { -1, -1, -1, -1 }, bw[4] = { 0, 0, 0, 0 }, k, j, sum = 0, left = 255;

    for (k = 0; k < 8; k++) {
        int w, at, b;

        if (w_o[k / 4] < 0 || i_o[k / 4] < 0 || w_o[k / 4] + 4 > stride || i_o[k / 4] + 16 > stride) {
            continue;
        }
        w = v[w_o[k / 4] + k % 4];
        at = (int)rd32(v + i_o[k / 4] + (k % 4) * 4);
        if (w == 0 || at < 0 || (uint32_t)at >= n) {
            continue;
        }
        b = (int)rd32(palette + (size_t)at * 4);
        if (b < 0 || b >= nbones) {
            continue;
        }
        for (j = 0; j < 4 && bw[j] >= w; j++) {
        }
        if (j < 4) {
            memmove(&best[j + 1], &best[j], sizeof(int) * (size_t)(3 - j));
            memmove(&bw[j + 1], &bw[j], sizeof(int) * (size_t)(3 - j));
            best[j] = b;
            bw[j] = w;
        }
    }
    for (k = 0; k < 4; k++) {
        sum += bw[k];
    }
    for (k = 3; k >= 0 && sum > 0; k--) {
        int w = k == 0 ? left : bw[k] * 255 / sum;

        bone[k] = (unsigned char)(best[k] < 0 ? 0 : best[k]);
        share[k] = (unsigned char)(best[k] < 0 ? 0 : w);
        left -= best[k] < 0 || k == 0 ? 0 : w;
    }
}

static int read_call(const Igz *g, uint64_t call, RemasterMesh *m, int image, int image2, int flip, int plain, uint32_t skin_md) {
    uint64_t vb = s1_64(g, s1_64(g, call + 72) + 32), ib = s1_64(g, s1_64(g, call + 80) + 32), fmt, ep;
    uint32_t nv = (uint32_t)s1_64(g, vb + 96), stride, ni, isz, i, k;
    int pos_t = -1, pos_o = 0, nrm_t = -1, nrm_o = 0, uv_t = -1, uv_o = 0, col_t = -1, col_o = 0, base = m->nvert, first = m->ntri;
    int w_o[2] = { -1, -1 }, i_o[2] = { -1, -1 };
    const uint8_t *palette = NULL;
    uint32_t npalette = 0;
    char described[256] = "";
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
        } else if (e[4] == 4 && e[5] == 0) {
            col_t = e[0], col_o = e[8] | e[9] << 8;
        } else if (e[4] == 6 && e[5] < 2 && e[0] == 26) {
            w_o[e[5]] = e[8] | e[9] << 8;
        } else if (e[4] == 8 && e[5] < 2 && e[0] == 13) {
            i_o[e[5]] = e[8] | e[9] << 8;
        }
        if (Describe) {
            size_t n = strlen(described);

            SDL_snprintf(described + n, sizeof(described) - n, " %d/%d/%d@%d", e[4], e[5], e[0], e[8] | e[9] << 8);
        }
    }
    if (Describe) {
        remaster_note("remaster:  a draw call's points (usage/index/type@offset):%s, %u bytes each", described, stride);
    }
    ni = (uint32_t)s1_64(g, ib + 88);
    isz = (uint32_t)(s1_64(g, ib + 32) & 0xFFFFFF);
    wide = isz >= ni * 4; /* 32-bit indices only if there's room for them */
    vdat = igz_at(g, s1_64(g, vb + 40), (uint64_t)nv * stride);
    idat = igz_at(g, s1_64(g, ib + 40), (uint64_t)ni * (wide ? 4 : 2));
    if (vdat == NULL || idat == NULL || nv == 0 || stride == 0 || stride > 256 || pos_t < 0 || ni < 3 ||
        m->ntri + (int)(ni / 3) > (m->nbones > 0 ? REMASTER_MAX_TRIS : REMASTER_READ_TRIS) || !remaster_mesh_reserve(m, m->nvert + (int)nv, m->ntri + (int)(ni / 3))) {
        return 0;
    }
    /* its bones: a run of the model's list (the call says from where and how many) */
    if (skin_md != 0 && m->nbones > 0 && m->skin_bone != NULL) {
        uint32_t all = (uint32_t)s1_64(g, skin_md + 184), from = s1_32(g, call + 96) & 0xFFFF;

        npalette = s1_32(g, call + 96) >> 16;
        palette = from + npalette <= all ? igz_at(g, s1_64(g, skin_md + 200) + (uint64_t)from * 4, (uint64_t)npalette * 4) : NULL;
    }
    for (i = 0; i < nv; i++) {
        const uint8_t *v = vdat + (size_t)i * stride;
        float p[4] = { 0, 0, 0, 0 }, n[4] = { 0, 0, 1, 0 }, t[4] = { 0, 0, 0, 0 };
        int at = base + (int)i;

        if (palette != NULL) {
            read_skin(v, (int)stride, w_o, i_o, palette, npalette, m->nbones, &m->skin_bone[at * 4], &m->skin_share[at * 4]);
        }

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
        /* a colour of its own, as a level's models have: in floats (or halves) as read; else white */
        if (col_t >= 0 && col_o + 8 <= (int)stride && !plain) {
            float c[4] = { 1, 1, 1, 1 };

            if (element(v + col_o, col_t, c) >= 3) {
                uint32_t rgba = 0;
                int j;

                /* its fourth is kept too: not how much shows, but how much of a material's second picture (read_calls) */
                for (j = 0; j < 4; j++) {
                    float x = c[j] < 0 ? 0 : c[j] > 1 ? 1 : c[j];

                    rgba |= (uint32_t)(x * 255 + 0.5f) << (j * 8);
                }
                m->rgba[at] = rgba;
            }
        }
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
    /* with no colours on its points, it's all the first */
    if (image >= 0 && image2 >= 0 && col_t >= 0) {
        return split_layers(m, base, (int)nv, first, image, image2, flip);
    }
    return remaster_mesh_add_part(m, first, m->ntri - first, image);
}

/* --- finding a hero's archives --- */

/* What each hero's archives are called in that game, its driver's name, in the order to try (the game's hero_name order). The later
   Grand Prix drivers have short codes, and their archives are files of the update's own (update2.pak): N. Brio's model is NBO's, his
   materials NBrio's. */
static const char *const HeroKeys[REMASTER_FIGURES][4] = {
    { "crash" }, { "coco" }, { "cortex" }, { "nbo", "nbrio" },
    { "tinytiger", "tiny" }, { "kkg", "koalakong" }, { "dingodile" }, { "rra", "rrr", "rillaroo" },
    { "papupapu" }, { "komodojoe" }, { "kme", "komodomoe" }, { "nitrosoxide" }, { NULL },
};
/* and a word its model's name has, to know which of two codes is it */
static const char *const HeroWords[REMASTER_FIGURES] = { "crash", "coco", "cortex", "brio", "tiny", "koala", "dingo", "rilla",
                                                       "papu", "komodojoe", "moe", "oxide", "bear" };

#define MAX_SOURCES 1024

/* An archive that may hold a hero's: a file, or a file of a file (outer is then its index in the list, and inner its path in that) */
typedef struct {
    char *path;
    int outer;
    char *inner;
} Source;

typedef struct {
    Source s[MAX_SOURCES];
    int n;
} Sources;

static void add_source(Sources *l, const char *path, int outer, const char *inner) {
    if (l->n < MAX_SOURCES) {
        l->s[l->n].path = SDL_strdup(path);
        l->s[l->n].outer = outer;
        l->s[l->n].inner = inner != NULL ? SDL_strdup(inner) : NULL;
        l->n++;
    }
}

static int is_driver_archive(const char *name) {
    size_t n = strlen(name);

    return SDL_strncasecmp(name, "driver", 6) == 0 &&
           ((n > 25 && SDL_strcasecmp(name + n - 25, "_outfit_default_skins.pak") == 0) ||
            (n > 29 && SDL_strcasecmp(name + n - 29, "_outfit_default_materials.pak") == 0));
}

static SDL_EnumerationResult SDLCALL list_one(void *ud, const char *dir, const char *name) {
    Sources *l = ud;
    size_t n = strlen(name);
    char path[1024];

    SDL_snprintf(path, sizeof(path), "%s%s", dir, name);
    if (n > 4 && SDL_strcasecmp(name + n - 4, ".pak") == 0) {
        Pak k;
        int outer = l->n, i;

        add_source(l, path, -1, NULL);
        /* a pak that isn't a driver's may hold drivers' (the update's update2.pak does): only its table is read */
        if (!is_driver_archive(name) && pak_open(&k, path)) {
            for (i = 0; i < k.count; i++) {
                if (is_driver_archive(base_name(k.files[i].path))) {
                    add_source(l, path, outer, k.files[i].path);
                }
            }
            pak_close(&k);
        }
    } else if (SDL_strcasecmp(name, "archives") == 0) {
        SDL_strlcat(path, "/", sizeof(path));
        SDL_EnumerateDirectory(path, list_one, l);
    }
    return SDL_ENUM_CONTINUE;
}

/* Every archive in dir, and in the folders named in its folders.txt (a path a line: the game's own archives folder, say, to read them
   where they are) */
static void list_sources(Sources *l, const char *dir) {
    char note[1100];
    size_t size = 0;
    char *text, *line, *next;

    l->n = 0;
    SDL_EnumerateDirectory(dir, list_one, l);
    SDL_snprintf(note, sizeof(note), "%sfolders.txt", dir);
    text = SDL_LoadFile(note, &size);
    for (line = text; line != NULL && *line; line = next) {
        size_t n = strcspn(line, "\r\n");
        char folder[1024];

        next = line + n;
        next += strspn(next, "\r\n");
        while (n > 0 && (line[n - 1] == ' ' || line[n - 1] == '\t')) {
            n--;
        }
        if (n == 0 || n + 2 >= sizeof(folder) || line[0] == '#' || line[0] == ';') {
            continue;
        }
        SDL_snprintf(folder, sizeof(folder), "%.*s%s", (int)n, line, line[n - 1] == '/' || line[n - 1] == '\\' ? "" : "/");
        SDL_EnumerateDirectory(folder, list_one, l);
    }
    SDL_free(text);
}

static void free_sources(Sources *l) {
    int i;

    for (i = 0; i < l->n; i++) {
        SDL_free(l->s[i].path);
        SDL_free(l->s[i].inner);
    }
    l->n = 0;
}

/* Every archive, listed once (only the models' thread reads them): opening every archive's table takes most of a second */
static Sources *sources_in(const char *dir) {
    static Sources *list;
    static char *listed;

    if (list != NULL && listed != NULL && SDL_strcmp(listed, dir) == 0) {
        return list;
    }
    if (list == NULL) {
        list = SDL_calloc(1, sizeof(*list));
        if (list == NULL) {
            return NULL;
        }
    }
    nitro_close();
    free_sources(list);
    SDL_free(listed);
    listed = SDL_strdup(dir);
    list_sources(list, dir);
    return list;
}

/* The source called driver<key><ending> (no letter case), or -1 */
static int find_source(const Sources *l, const char *key, const char *ending) {
    char want[128];
    int i;

    SDL_snprintf(want, sizeof(want), "driver%s%s", key, ending);
    for (i = 0; i < l->n; i++) {
        const char *name = base_name(l->s[i].inner != NULL ? l->s[i].inner : l->s[i].path);

        if (SDL_strcasecmp(name, want) == 0) {
            return i;
        }
    }
    return -1;
}

static int open_source(Pak *k, const Sources *l, int i) {
    Pak outer;
    const PakFile *f;
    uint8_t *bytes;
    uint32_t size;

    if (l->s[i].outer < 0) {
        return pak_open(k, l->s[i].path);
    }
    if (!pak_open(&outer, l->s[i].path)) {
        return 0;
    }
    f = pak_find(&outer, l->s[i].inner);
    size = f != NULL ? f->size : 0;
    bytes = f != NULL ? pak_read(&outer, f) : NULL;
    pak_close(&outer);
    return bytes != NULL && pak_open_bytes(k, bytes, size);
}

/* The archives last read from, kept open: an arena's hundred models are in a handful of them, and opening one reads its whole table.
   Let go of once an arena is read (nitro_close): one inside another is in memory whole. Two are used at once at most. */
#define KEPT_PAKS 6
static struct {
    char *name; /* NULL: none */
    int used;
    Pak pak;
} Kept[KEPT_PAKS];

static void made_free(void);

void nitro_close(void) {
    int i;

    made_free();
    for (i = 0; i < KEPT_PAKS; i++) {
        if (Kept[i].name != NULL) {
            SDL_free(Kept[i].name);
            Kept[i].name = NULL;
            pak_close(&Kept[i].pak);
        }
    }
}

/* The archive of this name (no letter case), open, or NULL; not to be closed */
static Pak *kept_source(const Sources *l, const char *archive) {
    static int uses;
    int i, k, old = 0;

    for (k = 0; k < KEPT_PAKS; k++) {
        if (Kept[k].name != NULL && SDL_strcasecmp(Kept[k].name, archive) == 0) {
            Kept[k].used = ++uses;
            return &Kept[k].pak;
        }
        if (Kept[k].name == NULL || (Kept[old].name != NULL && Kept[k].used < Kept[old].used)) {
            old = k;
        }
    }
    for (i = 0; i < l->n; i++) {
        if (SDL_strcasecmp(base_name(l->s[i].inner != NULL ? l->s[i].inner : l->s[i].path), archive) == 0) {
            if (Kept[old].name != NULL) {
                made_free(); /* (some are known by its place) */
                SDL_free(Kept[old].name);
                Kept[old].name = NULL;
                pak_close(&Kept[old].pak);
            }
            if (!open_source(&Kept[old].pak, l, i)) {
                return NULL;
            }
            Kept[old].name = SDL_strdup(archive);
            Kept[old].used = ++uses;
            if (Kept[old].name == NULL) {
                pak_close(&Kept[old].pak);
                return NULL;
            }
            return &Kept[old].pak;
        }
    }
    return NULL;
}

/* A model file's level of detail, from its name's end: "lod", maybe "_", a digit, then "_stripped.igz" or ".igz", any letter case
   (CrashDriver_LOD_1_stripped.igz, DriverCortex_Lod1_stripped.igz, DriverTinyTiger_lod1_stripped.igz). -1 for another file. */
static int lod_of(const char *path) {
    const char *b = base_name(path), *p;
    size_t n = strlen(b);

    if (n > 13 && SDL_strcasecmp(b + n - 13, "_stripped.igz") == 0) {
        n -= 13;
    } else if (n > 4 && SDL_strcasecmp(b + n - 4, ".igz") == 0) {
        n -= 4;
    } else {
        return -1;
    }
    if (n < 4 || b[n - 1] < '0' || b[n - 1] > '9') {
        return -1;
    }
    p = b + n - 1;
    if (p - b >= 4 && p[-1] == '_') {
        p--;
    }
    if (p - b < 3 || SDL_strncasecmp(p - 3, "lod", 3) != 0) {
        return -1;
    }
    return b[n - 1] - '0';
}

/* The driver's model at the least detail above the most (LOD 1), or the nearest to it there is; not a cutscene's */
static const PakFile *find_model(const Pak *k) {
    static const int Order[] = { 1, 0, 2, 3, 4, 5, 6, 7, 8, 9 };
    size_t o;
    int i;

    for (o = 0; o < sizeof(Order) / sizeof(Order[0]); o++) {
        for (i = 0; i < k->count; i++) {
            const char *p = k->files[i].path;

            if (lod_of(p) == Order[o] && SDL_strcasestr(p, "driver") != NULL && SDL_strcasestr(p, "cutscene") == NULL) {
                return &k->files[i];
            }
        }
    }
    return NULL;
}

/* A picture of the materials' archive by its file's name, into m: its index, or -1 */
/* A material file by its name without .igz: that file, or one of that name with more after a comma (a level's material files are
   called for the model they're for, "C1_TNTCountdown_materials,TNTCrate,1.igz"). The one for this model (its file's name) before
   any other's: each has only the materials its own model uses */
static const PakFile *find_material(const Pak *k, const char *stem, const char *model) {
    char file[600];
    size_t n = strlen(stem), mn = model != NULL ? strcspn(model, ".") : 0;
    const PakFile *f, *any = NULL;
    int i;

    if (k == NULL) {
        return NULL;
    }
    SDL_snprintf(file, sizeof(file), "%s.igz", stem);
    f = pak_find(k, file);
    for (i = 0; f == NULL && i < k->count; i++) {
        const char *b = base_name(k->files[i].path);

        if (SDL_strncasecmp(b, stem, n) == 0 && b[n] == ',') {
            if (mn > 0 && SDL_strncasecmp(b + n + 1, model, mn) == 0 && b[n + 1 + mn] == ',') {
                f = &k->files[i];
            } else if (any == NULL) {
                any = &k->files[i];
            }
        }
    }
    return f != NULL ? f : any;
}

/* Whether a picture's see-through part has a sharp edge: nearly all of its texels are wholly there or not there at all, and some are
   each. A decal's lettering is; a patch that fades out isn't */
static int sharp_edged(const uint32_t *rgba, int w, int h) {
    int i, clear = 0, whole = 0, n = w * h;

    for (i = 0; i < n; i++) {
        int a = (int)(rgba[i] >> 24);

        clear += a < 32;
        whole += a > 223;
    }
    return n > 0 && whole > n / 50 && clear > n / 50 && n - clear - whole < n / 4;
}

/* A picture's file from mats (or also), read: to be freed, or NULL */
static uint32_t *find_picture(Pak *mats, Pak *also, const char *name, int *w, int *h, int normal) {
    char file[1024];
    const PakFile *f;
    uint8_t *b;
    uint32_t *rgba;

    SDL_snprintf(file, sizeof(file), "%s.igz", name);
    f = pak_find(mats, file);
    b = f != NULL ? pak_read(mats, f) : NULL;
    if (b == NULL && also != NULL && (f = pak_find(also, file)) != NULL) {
        b = pak_read(also, f);
    }
    rgba = b != NULL ? read_picture(b, f->size, w, h, normal) : NULL;
    free(b);
    return rgba;
}

/* The pictures lately made for models, as they are in them: a level's models share their textures, and an arena's hundred models had
   the same one read, unpacked and made small a dozen times. Only a prop's (a hero's are kept larger). Let go of with the archives
   they're from (nitro_close, or one of them giving way to another). */
typedef struct {
    char *key; /* the picture's, its normal map's and its gloss's names, and what's made of it */
    int index; /* 0 if it was made (im), -1 or -2 if not (add_picture) */
    RemasterImage im;
} MadePicture;
static MadePicture *Made;
static int NumMade, MadeRoom;

static void made_free(void) {
    int i;

    for (i = 0; i < NumMade; i++) {
        SDL_free(Made[i].key);
        free(Made[i].im.rgba);
        free(Made[i].im.surface);
    }
    free(Made);
    Made = NULL;
    NumMade = MadeRoom = 0;
}

static int copy_image(RemasterImage *to, const RemasterImage *from) {
    size_t n = sizeof(uint32_t) * (size_t)from->w * (size_t)from->h, ns = sizeof(uint32_t) * (size_t)from->sw * (size_t)from->sh;

    *to = *from;
    to->rgba = malloc(n);
    to->surface = from->surface != NULL ? malloc(ns) : NULL;
    if (to->rgba == NULL || (from->surface != NULL && to->surface == NULL)) {
        free(to->rgba);
        free(to->surface);
        memset(to, 0, sizeof(*to));
        return 0;
    }
    memcpy(to->rgba, from->rgba, n);
    if (from->surface != NULL) {
        memcpy(to->surface, from->surface, ns);
    }
    return 1;
}

static void made_keep(const char *key, const RemasterMesh *m, int index) {
    MadePicture *p;

    if (NumMade == MadeRoom) {
        MadePicture *more = realloc(Made, sizeof(*Made) * (size_t)(MadeRoom + 64));

        if (more == NULL) {
            return;
        }
        Made = more;
        MadeRoom += 64;
    }
    p = &Made[NumMade];
    memset(p, 0, sizeof(*p));
    p->index = index < 0 ? index : 0;
    if (index >= 0 && !copy_image(&p->im, &m->images[index])) {
        return;
    }
    p->key = SDL_strdup(key);
    if (p->key != NULL) {
        NumMade++;
    } else {
        free(p->im.rgba);
        free(p->im.surface);
    }
}

/* A picture made before, put in m: its index there, -1 or -2 (add_picture), or -3 if it isn't kept */
static int made_find(const char *key, RemasterMesh *m) {
    int i;

    for (i = 0; i < NumMade; i++) {
        if (strcmp(Made[i].key, key) == 0) {
            RemasterImage *grown, im;

            if (Made[i].index < 0) {
                return Made[i].index;
            }
            grown = realloc(m->images, sizeof(*grown) * (size_t)(m->nimages + 1));
            if (grown == NULL) {
                return -1;
            }
            m->images = grown;
            if (!copy_image(&im, &Made[i].im)) {
                return -1;
            }
            m->images[m->nimages] = im;
            return m->nimages++;
        }
    }
    return -3;
}

/* The picture's place in m's, read from mats (or also) the first time it's asked for; -1 if it isn't read. solid: its alpha isn't how
   much of it shows (Material), so it's whole. sharp: only if its edges are sharp (a decal's), or it's -2. normal, gloss: its
   material's normal map and composite (or NULL), for what its surface is like */
static int add_picture(RemasterMesh *m, Pak *mats, Pak *also, const char *name, int solid, int sharp, const char *normal,
                       const char *gloss, char **seen_names, int *seen_index, int *nseen) {
    char file[1024], key[1024], whole[3072] = "";
    const PakFile *f;
    uint8_t *b;
    uint32_t *rgba;
    int w = 0, h = 0, i, index = -1;

    SDL_snprintf(key, sizeof(key), "%c%s", solid ? '!' : sharp ? '#' : ' ', name);
    for (i = 0; i < *nseen; i++) {
        if (strcmp(seen_names[i], key) == 0) {
            return seen_index[i];
        }
    }
    if (m->max_side == 256) {
        /* (the archive too: two levels' pictures can have one name) */
        SDL_snprintf(whole, sizeof(whole), "%p %s|%s|%s", (void *)mats, key, normal != NULL ? normal : "", gloss != NULL ? gloss : "");
        index = made_find(whole, m);
        if (index != -3) {
            goto seen;
        }
        index = -1;
    }
    SDL_snprintf(file, sizeof(file), "%s.igz", name);
    f = pak_find(mats, file);
    b = f != NULL ? pak_read(mats, f) : NULL;
    if (b == NULL && also != NULL && (f = pak_find(also, file)) != NULL) {
        b = pak_read(also, f);
    }
    rgba = b != NULL ? read_picture(b, f->size, &w, &h, 0) : NULL;
    if (rgba != NULL && sharp && !sharp_edged(rgba, w, h)) {
        index = -2;
    } else if (rgba != NULL) {
        for (i = 0; solid && i < w * h; i++) {
            rgba[i] |= 0xFF000000u;
        }
        index = remaster_mesh_add_image(m, rgba, w, h);
    }
    if (index >= 0 && (normal != NULL || gloss != NULL)) {
        int nw = 0, nh = 0, gw = 0, gh = 0;
        uint32_t *n = normal != NULL ? find_picture(mats, also, normal, &nw, &nh, 1) : NULL;
        uint32_t *g = gloss != NULL ? find_picture(mats, also, gloss, &gw, &gh, 0) : NULL;

        remaster_mesh_image_surface(m, index, n, nw, nh, g, gw, gh);
        free(n);
        free(g);
    }
    free(rgba);
    free(b);
    if (whole[0] != '\0') {
        made_keep(whole, m, index);
    }
seen:
    if (*nseen < 64) {
        seen_names[*nseen] = SDL_strdup(key);
        seen_index[*nseen] = index;
        (*nseen)++;
    }
    return index;
}

/* A model's draw calls into m, each with its material's colour map from mats (NULL: none). A material's file is the handle's namespace up
   to its first comma (the rest says which model asked), read once while the calls go on asking for it */
static void read_calls(Igz *g, uint32_t md, Pak *mats, Pak *also, RemasterMesh *m, const char *what, int skin) {
    uint64_t n = s1_64(g, md + 112), list_at = s1_64(g, md + 128) & 0x7FFFFFF, c;
    char *seen_names[64], open_name[512] = "";
    int seen_index[64], nseen = 0, have_mg = 0, i, from, sw = 0, sh = 0, surface_n = 0;
    char surface_name[512] = "";
    uint32_t *surface = NULL;
    uint8_t *matfile = NULL;
    Igz mg;

    for (c = 0; c < n && c < 256; c++) {
        uint64_t call = s1_64(g, list_at + 8 * c) & 0x7FFFFFF;
        const char *space = NULL, *mat = handle_name(g, s1_32(g, call + 64), &space);
        int image = -1, image2 = -1;
        Material is;

        if (mat != NULL && space != NULL && mats != NULL) {
            char file[512];

            SDL_snprintf(file, sizeof(file), "%.*s", (int)strcspn(space, ","), space);
            if (SDL_strcasecmp(file, open_name) != 0) {
                const PakFile *f = find_material(mats, file, base_name(what));
                Pak *in = mats;

                if (f == NULL && (f = find_material(also, file, base_name(what))) != NULL) {
                    in = also;
                }
                if (have_mg == 1) {
                    igz_free(&mg);
                }
                free(matfile);
                SDL_strlcpy(open_name, file, sizeof(open_name));
                matfile = f != NULL ? pak_read(in, f) : NULL;
                have_mg = matfile != NULL && igz_open(&mg, matfile, f->size) ? 1 : -1;
            }
        }
        /* a shadow's: a box inside the model for the other game's shadows, never seen there */
        if (mat != NULL && SDL_strcasestr(mat, "shadow") != NULL) {
            continue;
        }
        memset(&is, 0, sizeof(is));
        if (mat != NULL && have_mg == 1) {
            material_read(&mg, mat, &is);
        }
        if (is.nmaps > 0) {
            image = add_picture(m, mats, also, is.maps[0], is.solid && !is.decal, is.decal, is.normals[0], is.surface, seen_names,
                                seen_index, &nseen);
        }
        if (is.decal && image < 0) {
            /* a decal that fades, or with no picture: left out */
            continue;
        }
        if (is.nmaps > 1) {
            image2 = add_picture(m, mats, also, is.maps[1], is.solid, 0, is.normals[1], NULL, seen_names, seen_index, &nseen);
        }
        from = m->nvert;
        if (!read_call(g, call, m, image, image2, is.flip, is.sways, skin ? md : 0)) {
            remaster_note("remaster: %s's draw call %d isn't as expected: left out", what, (int)c);
        }
        /* what its surface is like, at each of its points: its material's other picture there */
        if (is.surface != NULL && m->nvert > from) {
            if (strcmp(surface_name, is.surface) != 0) {
                char file[1024];
                const PakFile *f;
                uint8_t *b;

                free(surface);
                SDL_strlcpy(surface_name, is.surface, sizeof(surface_name));
                SDL_snprintf(file, sizeof(file), "%s.igz", is.surface);
                f = pak_find(mats, file);
                b = f != NULL ? pak_read(mats, f) : NULL;
                if (b == NULL && also != NULL && (f = pak_find(also, file)) != NULL) {
                    b = pak_read(also, f);
                }
                surface = b != NULL ? read_picture(b, f->size, &sw, &sh, 0) : NULL;
                free(b);
            }
            if (surface != NULL) {
                uint32_t *all = realloc(m->surface, sizeof(uint32_t) * (size_t)m->nvert);
                int v;

                if (all != NULL) {
                    if (surface_n < from) {
                        memset(all + surface_n, 0, sizeof(uint32_t) * (size_t)(from - surface_n));
                    }
                    for (v = from; v < m->nvert; v++) {
                        float u = m->uv[v * 2] - SDL_floorf(m->uv[v * 2]), w = m->uv[v * 2 + 1] - SDL_floorf(m->uv[v * 2 + 1]);
                        int x = (int)(u * (float)sw), y = (int)(w * (float)sh);

                        all[v] = surface[(y < sh ? y : sh - 1) * sw + (x < sw ? x : sw - 1)] | 0xFF000000u;
                    }
                    m->surface = all;
                    surface_n = m->nvert;
                }
            }
        }
    }
    free(surface);
    /* and none past the last that had one */
    if (m->surface != NULL && surface_n < m->nvert) {
        uint32_t *all = realloc(m->surface, sizeof(uint32_t) * (size_t)m->nvert);

        if (all != NULL) {
            memset(all + surface_n, 0, sizeof(uint32_t) * (size_t)(m->nvert - surface_n));
            m->surface = all;
        } else {
            free(m->surface);
            m->surface = NULL;
        }
    }
    if (have_mg == 1) {
        igz_free(&mg);
    }
    free(matfile);
    for (i = 0; i < nseen; i++) {
        SDL_free(seen_names[i]);
    }
}

int nitro_read_hero(RemasterMesh *m, int hero, const char *dir) {
    Sources *list;
    Pak skins, mats;
    const PakFile *mf = NULL;
    uint8_t *model = NULL;
    Igz g;
    int ok = 0, k, skins_at = -1, mats_at = -1;
    uint32_t md;
    const char *skins_path = "";

    memset(m, 0, sizeof(*m));
    memset(&skins, 0, sizeof(skins));
    memset(&mats, 0, sizeof(mats));
    memset(&g, 0, sizeof(g));
    if (hero < 1 || hero > REMASTER_FIGURES || dir == NULL) {
        return 0;
    }
    list = sources_in(dir);
    if (list == NULL) {
        return 0;
    }
    /* its model: the first of its names with one, and of two, the one whose model's name says it's this hero */
    for (k = 0; k < 4 && HeroKeys[hero - 1][k] != NULL; k++) {
        Pak try;
        const PakFile *f;
        int at = find_source(list, HeroKeys[hero - 1][k], "_outfit_default_skins.pak");

        if (at < 0 || !open_source(&try, list, at)) {
            continue;
        }
        f = find_model(&try);
        if (f != NULL && (skins_at < 0 || SDL_strcasestr(f->path, HeroWords[hero - 1]) != NULL)) {
            int better = skins_at < 0 || SDL_strcasestr(mf->path, HeroWords[hero - 1]) == NULL;

            if (better) {
                pak_close(&skins);
                skins = try;
                skins_at = at;
                mf = f;
                continue;
            }
        }
        pak_close(&try);
    }
    for (k = 0; k < 4 && HeroKeys[hero - 1][k] != NULL && mats_at < 0; k++) {
        mats_at = find_source(list, HeroKeys[hero - 1][k], "_outfit_default_materials.pak");
    }
    if (skins_at < 0) {
        int any = -1;

        for (k = 0; k < 4 && HeroKeys[hero - 1][k] != NULL && any < 0; k++) {
            any = find_source(list, HeroKeys[hero - 1][k], "_outfit_default_skins.pak");
        }
        if (any < 0) {
            remaster_note("remaster: no Nitro-Fueled archive for hero %d (driver%s_outfit_default_skins.pak)", hero, HeroKeys[hero - 1][0]);
        } else {
            remaster_note("remaster: %s has no driver's model that can be read",
                    list->s[any].inner != NULL ? list->s[any].inner : list->s[any].path);
        }
        goto done;
    }
    skins_path = list->s[skins_at].inner != NULL ? list->s[skins_at].inner : list->s[skins_at].path;
    if (mats_at >= 0 && !open_source(&mats, list, mats_at)) {
        remaster_note("remaster: %s isn't an archive that can be read: no pictures", list->s[mats_at].path);
    }
    model = mf != NULL ? pak_read(&skins, mf) : NULL;
    if (model == NULL || !igz_open(&g, model, mf->size) || !igz_first(&g, "igModelData", &md)) {
        remaster_note("remaster: %s has no driver's model that can be read", skins_path);
        goto done;
    }
    /* its skeleton first: its points' bones are read with them */
    if (!read_skeleton(&g, m)) {
        remaster_note("remaster: %s has no skeleton that can be read: the hero stands as its model rests", skins_path);
    }
    read_calls(&g, md, mats.io != NULL ? &mats : NULL, NULL, m, mf->path, 1);
    if (m->nbones > 0) {
        remaster_note("remaster: %s's skeleton, %d bones", base_name(mf->path), m->nbones);
    }
    ok = remaster_mesh_finish(m);
done:
    igz_free(&g);
    free(model);
    pak_close(&skins);
    pak_close(&mats);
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
                "The remaster layer (F3) draws the heroes with their models from your own copy of Crash Team\r\n"
                "Racing Nitro-Fueled. Put that game's driver archives here, from its archives folder\r\n"
                "(drivercrash_outfit_default_skins.pak, drivercrash_outfit_default_materials.pak and so on),\r\n"
                "and the update's update2.pak for N. Brio, Koala Kong and Rilla Roo, which are inside it.\r\n"
                "\r\n"
                "Or leave them where they are: write the folders that have them in a file here called\r\n"
                "folders.txt, one a line (the game's archives folder and the update's).\r\n"
                "\r\n"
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

int nitro_read_move(RemasterMove *m, const char *archive, const char *file, const char *move, const char *dir) {
    Sources *list = dir != NULL ? sources_in(dir) : NULL;
    Pak *k = list != NULL ? kept_source(list, archive) : NULL;
    const PakFile *f = k != NULL ? pak_find(k, file) : NULL;
    uint8_t *b = f != NULL ? pak_read(k, f) : NULL;
    int ok;

    memset(m, 0, sizeof(*m));
    ok = b != NULL && havok_read(m, b, f->size, move);
    if (!ok) {
        remaster_note("remaster: %s's %s has no move %s that can be read%s", archive, file, move, b != NULL ? "; it has:" : "");
        if (b != NULL) {
            havok_read(m, b, f->size, NULL);
        }
    }
    free(b);
    return ok;
}

uint32_t *nitro_read_image(const char *archive, const char *file, const char *dir, int *w, int *h) {
    return nitro_read_picture(archive, file, dir, w, h, 0);
}

uint32_t *nitro_read_picture(const char *archive, const char *file, const char *dir, int *w, int *h, int normal) {
    Sources *list = dir != NULL ? sources_in(dir) : NULL;
    Pak *k = list != NULL ? kept_source(list, archive) : NULL;
    const PakFile *f;
    uint8_t *b;
    uint32_t *rgba = NULL;

    if (k != NULL) {
        f = pak_find(k, file);
        b = f != NULL ? pak_read(k, f) : NULL;
        rgba = b != NULL ? read_picture(b, f->size, w, h, normal) : NULL;
        free(b);
    }
    return rgba;
}

int nitro_read_model(RemasterMesh *m, const char *archive, const char *file, const char *dir) {
    return nitro_read_figure(m, archive, file, dir, 0);
}

int nitro_read_figure(RemasterMesh *m, const char *archive, const char *file, const char *dir, int bones) {
    Sources *list;
    Pak *k, *shared = NULL;
    const PakFile *f;
    uint8_t *model = NULL;
    Igz g;
    uint32_t md;
    int ok = 0;

    memset(m, 0, sizeof(*m));
    memset(&g, 0, sizeof(g));
    list = dir != NULL ? sources_in(dir) : NULL;
    if (list == NULL) {
        return 0;
    }
    k = kept_source(list, archive);
    if (k == NULL) {
        remaster_note("remaster: no Nitro-Fueled archive %s for %s", archive, file);
        goto done;
    }
    f = pak_find(k, file);
    model = f != NULL ? pak_read(k, f) : NULL;
    if (model == NULL || !igz_open(&g, model, f->size) || !igz_first(&g, "igModelData", &md)) {
        remaster_note("remaster: %s has no model %s that can be read", archive, file);
        goto done;
    }
    /* a level's model has its materials and pictures in its own archive, or in the game's shared one */
    if (SDL_strcasecmp(archive, "permanent.pak") != 0) {
        shared = kept_source(list, "permanent.pak");
    }
    m->max_side = 256;
    if (bones && !read_skeleton(&g, m)) {
        remaster_note("remaster: %s's %s has no skeleton that can be read", archive, file);
    }
    Describe = 1;
    read_calls(&g, md, k, shared, m, f->path, bones);
    Describe = 0;
    ok = remaster_mesh_finish(m);
done:
    igz_free(&g);
    free(model);
    return ok;
}
